#!/usr/bin/env python3
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
BUILD = Path(os.environ.get("JOLT_BUILD", str(ROOT / "build"))).resolve()
TUXDIR = Path(os.environ.get("TUXDIR", "")).resolve()


def run(args, cwd, env, check=True):
    result = subprocess.run([str(arg) for arg in args], cwd=str(cwd), env=env,
                            capture_output=True, text=True)
    if check and result.returncode != 0:
        raise RuntimeError("{} exited {}\n{}\n{}".format(
            " ".join(str(arg) for arg in args), result.returncode,
            result.stdout, result.stderr))
    return result


def main():
    if not TUXDIR or not (TUXDIR / "bin/tmloadcf").exists():
        raise SystemExit("TUXDIR must point to a Fuxedo installation")
    if not (TUXDIR / "bin/JSL").exists():
        raise SystemExit("TUXDIR does not contain JSL; install the current Fuxedo build")
    java = shutil.which("java")
    if java is None:
        raise SystemExit("java is not installed")

    (ROOT / "tmp").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="integration-", dir=str(ROOT / "tmp")) as temporary:
        work = Path(temporary)
        home = work / "home"
        home.mkdir()
        fields = work / "joltfields"
        fields.write_text("""ACCOUNT_ID 10000 long
SBALANCE 10001 string
RESP_CODE 10002 string
RESP_MSG 10003 string
TXLEVEL 10004 long
BANK_NAME 10005 string
AMOUNT 10006 double
ACTIVE 10007 short
DATA 10008 carray
AUDIT 10009 fml32
""")
        repository = work / "services.jolt"
        repository.write_text("""service=TOUPPER
export=Y
inbuf=STRING
outbuf=STRING
param=STRING
type=string
access=inout

service=INQUIRY
export=Y
inbuf=FML32
outbuf=FML32
param=ACCOUNT_ID
type=integer
access=inout
param=SBALANCE
type=string
access=out
count=2
param=BANK_NAME
type=string
access=inout
param=AMOUNT
type=double
access=inout
param=ACTIVE
type=boolean
access=inout
param=DATA
type=carray
access=inout
param=AUDIT
type=fml32
access=inout

service=FAIL
export=Y
inbuf=FML32
outbuf=FML32
param=RESP_CODE
type=string
access=out
param=RESP_MSG
type=string
access=out

service=TXCHECK
export=Y
inbuf=FML32
outbuf=FML32
param=TXLEVEL
type=integer
access=out

service=NOT_EXPORTED
export=N
inbuf=STRING
outbuf=STRING
param=STRING
type=string
access=inout
""")
        env = os.environ.copy()
        env.update({
            "TUXDIR": str(TUXDIR),
            "TUXCONFIG": str(work / "tuxconfig"),
            "PATH": str(TUXDIR / "bin") + os.pathsep + os.environ.get("PATH", ""),
            "LD_LIBRARY_PATH": str(TUXDIR / "lib"),
            "FLDTBLDIR32": str(work) + os.pathsep + str(TUXDIR / "udataobj"),
            "FIELDTBLS32": "joltfields",
            "TMPDIR": str(work),
        })
        run(["tmipcrm", "-y"], work, env, check=False)
        run(["buildserver", "-o", "example_server",
             "-s", "TOUPPER,INQUIRY,TXCHECK,FAIL",
             "-f", ROOT / "tests/example_server.c"], work, env)

        listener = socket.socket()
        listener.bind(("127.0.0.1", 0))
        port = listener.getsockname()[1]
        listener.close()
        ipckey = 40000 + os.getpid() % 20000
        (work / "ubbconfig").write_text(f"""*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}
MAXSERVERS 30
MAXSERVICES 30

*MACHINES
"{socket.gethostname()}" LMID=tuxapp APPDIR="{work}" TUXCONFIG="{work}/tuxconfig" TUXDIR="{TUXDIR}" ULOGPFX="{work}/ULOG" MAXWSCLIENTS=10

*GROUPS
APP LMID=tuxapp GRPNO=1 TMSNAME=TMS TMSCOUNT=2

*SERVERS
example_server SRVGRP=APP SRVID=1 CLOPT="-A"
JSL SRVGRP=APP SRVID=20 CLOPT="-A -- -n //127.0.0.1:{port + 1} -s {port} -m 0 -M 2 -w JSH -x 10 -I 5 -j ANY -K none -r {repository}"
""")
        try:
            run(["tmloadcf", "-y", work / "ubbconfig"], work, env)
            run(["tmboot", "-y"], work, env)
            deadline = time.time() + 30
            while True:
                probe = subprocess.run([str(TUXDIR / "bin/tmadmin")], cwd=str(work), env=env,
                                       input="psc\nquit\n", capture_output=True, text=True)
                if all(name in probe.stdout for name in (".FUXJOLT", "TOUPPER", "INQUIRY")):
                    break
                if time.time() >= deadline:
                    raise RuntimeError("services did not advertise\n" + probe.stdout + probe.stderr)
                time.sleep(0.2)

            java_env = {
                "PATH": os.environ.get("PATH", ""),
                "HOME": str(home),
                "FUXKEYS": str(home / ".fuxkeys"),
                "WSNADDR": f"//127.0.0.1:{port}",
            }
            classpath = str(BUILD / "test-classes") + os.pathsep + str(
                BUILD / "jolt.jar")
            for iteration in (1, 2):
                result = run([java, "-ea", "-cp", classpath, "examples.ExampleSuite"],
                             work, java_env)
                print(result.stdout, end="")
                print(f"Integration iteration {iteration}: PASS")
        except Exception:
            for log in work.glob("ULOG*"):
                print(log.read_text())
            raise
        finally:
            run(["tmshutdown", "-y"], work, env, check=False)
            run(["tmipcrm", "-y"], work, env, check=False)


if __name__ == "__main__":
    main()
