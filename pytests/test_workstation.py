"""Workstation clients: WSL listener + WSNADDR clients.

A domain boots with a WSL server in its own group; clients run in
subprocesses with WSNADDR set and no TUXCONFIG, over TLS with
trust-on-first-use pins in ~/.fuxkeys (redirected into the scratch
directory).
"""

import os
import socket
import subprocess
import sys

import tuxedo as t

import test_online_updates as tou
from fuxtest import main, run, scratch

if not tou.is_fuxedo():
    print("not a fuxedo installation, skipping workstation tests")
    raise SystemExit(0)

UBB = """*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}" MAXWSCLIENTS=1

*GROUPS
APP LMID=tuxapp GRPNO=1 TMSNAME=TMS TMSCOUNT=2
WS  LMID=tuxapp GRPNO=3

*SERVERS
"onlinesvr.py" SRVGRP=APP SRVID=1 MIN=1 MAX=1
TMUSREVT SRVGRP=APP SRVID=2 CLOPT="-A"
WSL SRVGRP=WS SRVID=1 CLOPT="-n //localhost:{port} -- "

*SERVICES
"""

SERVER = """#!/usr/bin/env python3
import sys

import tuxedo as t


class Server:
    def tpsvrinit(self, args):
        t.tpadvertise("PING")
        t.tpadvertise("ECHOF")
        return 0

    def tpsvrdone(self):
        pass

    def PING(self, args):
        # rcode carries the transaction level so the caller can verify
        # the call ran inside its transaction
        return t.tpreturn(t.TPSUCCESS, 7 + t.tpgetlev(), b"PONG")

    def ECHOF(self, args):
        return t.tpreturn(t.TPSUCCESS, 0, args)


if __name__ == "__main__":
    t.run(Server(), sys.argv)
"""

CLIENT = """
import sys
import tuxedo as t

t.tpinit(None)
out = t.tpcall("PING", b"hi")
assert out.data == b"PONG", out.data
assert out.rcode == 7, out.rcode
# a second call exercises reply correlation on a warm link
out = t.tpcall("PING", b"again")
assert out.data == b"PONG", out.data

# a client-side encode of a >32-bit long must not desync the
# connection's reply descriptors; the 12.x wire is 32-bit signed, so
# the encode fails TPESYSTEM, while the 22.x zero-extended wire carries
# the value and the call succeeds - accept either and pin the follow-up
# correlation either way
try:
    out = t.tpcall("ECHOF", {"TA_SRVID": 0x123456789})
    # the 22.x wire carries longs zero-extended at 32 bits: the value
    # truncates rather than failing the encode
    assert out.data["TA_SRVID"] == [0x23456789], out.data
except t.XatmiException as e:
    assert e.code == t.TPESYSTEM, e.code
out = t.tpcall("ECHOF", {"TA_SRVID": 42})
assert out.data["TA_SRVID"] == [42], out.data

# workstation transactions: begin on the connection, the WSL drives
# the two-phase commit domain-side
t.tpbegin(30, 0)
assert t.tpgetlev() == 1, t.tpgetlev()
out = t.tpcall("PING", b"tx")
assert out.data == b"PONG", out.data
assert out.rcode == 8, out.rcode
t.tpcommit(0)
assert t.tpgetlev() == 0, t.tpgetlev()
out = t.tpcall("PING", b"after")
assert out.rcode == 7, out.rcode

# abort path
t.tpbegin(30, 0)
t.tpcall("PING", b"tx2")
t.tpabort(0)
assert t.tpgetlev() == 0, t.tpgetlev()

# nested begin and commit-without-begin are protocol errors
t.tpbegin(30, 0)
try:
    t.tpbegin(30, 0)
    raise AssertionError("nested tpbegin must fail")
except t.XatmiException as e:
    assert e.code == t.TPEPROTO, e.code
t.tpabort(0)
try:
    t.tpcommit(0)
    raise AssertionError("tpcommit without begin must fail")
except t.XatmiException as e:
    assert e.code == t.TPEPROTO, e.code

# events over the workstation link: tppost routes through the WSL to
# the event server, which matches subscribers and delivers
t.tppost("WS_EVENT", b"from-ws")

# begin timeout is enforced domain-side: the WSL reaps the transaction,
# so the late commit has nothing to commit
import time
t.tpbegin(2, 0)
time.sleep(5)
try:
    t.tpcommit(0)
    raise AssertionError("timed-out transaction must not commit")
except t.XatmiException as e:
    assert e.code in (t.TPEABORT, t.TPEPROTO), e.code
t.tpterm()
"""


def test_workstation_client():
    port = 27101 + os.getpid() % 500
    with scratch("wsdom") as dir:
        ubb = UBB.format(ipckey=51111 + os.getpid() % 500,
                         host=socket.gethostname(), dir=dir,
                         tuxdir=os.environ["TUXDIR"], port=port)
        (dir / "ubbconfig").write_text(ubb)
        (dir / "onlinesvr.py").write_text(SERVER)
        os.chmod(dir / "onlinesvr.py", 0o755)
        (dir / "home").mkdir()
        env = {"TUXCONFIG": dir / "tuxconfig",
               "FLDTBLDIR32": os.path.join(os.environ["TUXDIR"], "udataobj"),
               "FIELDTBLS32": "tpadm",
               "PYTHONPATH": os.pathsep.join(
                   os.path.abspath(p)
                   for p in os.environ.get("PYTHONPATH", "").split(os.pathsep)
                   if p)}
        run(["tmipcrm", "-y"], env=env, cwd=dir, expect=-1)
        run(["tmloadcf", "-y", dir / "ubbconfig"], env=env, cwd=dir)
        run(["tmboot", "-y"], env=env, cwd=dir)
        try:
            import time
            os.environ["TUXCONFIG"] = str(dir / "tuxconfig")
            deadline = time.time() + 30
            while True:
                try:
                    out = t.tpadmcall({"TA_CLASS": "T_SERVICE",
                                       "TA_OPERATION": "GET"}).data
                    if "PING" in out.get("TA_SERVICENAME", []):
                        break
                except t.XatmiException:
                    pass
                assert time.time() < deadline, "PING did not advertise"
                time.sleep(0.5)
            wsenv = {"WSNADDR": f"//localhost:{port}",
                     "HOME": dir / "home"}
            run([sys.executable, "-c", CLIENT], env=wsenv, cwd=dir / "home")

            # wud32: ud32 over the workstation link
            fenv = {"FLDTBLDIR32": os.path.join(os.environ["TUXDIR"],
                                                "udataobj"),
                    "FIELDTBLS32": "tpadm"}
            out = run(["wud32"], env={**wsenv, **fenv}, cwd=dir / "home",
                      input="SRVCNM\tECHOF\nTA_SRVID\t42\n\n")
            assert "TA_SRVID" in out.stdout and "42" in out.stdout, out.stdout
            refused = run(["wud32"], env={"HOME": dir / "home", **fenv},
                          cwd=dir / "home", expect=None,
                          input="SRVCNM\tECHOF\n\n")
            assert refused.returncode != 0, "wud32 without WSNADDR must fail"

            # MAXWSCLIENTS 1 on the machine entry: a second concurrent
            # client is refused while the first holds the slot
            sleeper = subprocess.Popen(
                [sys.executable, "-c",
                 "import tuxedo as t\nt.tpinit(None)\nimport time\n"
                 "time.sleep(15)\n"],
                env={**os.environ, **{k: str(v) for k, v in wsenv.items()}},
                cwd=dir / "home")
            try:
                time.sleep(2)
                refused = subprocess.run(
                    [sys.executable, "-c",
                     "import tuxedo as t\nt.tpinit(None)\n"],
                    env={**os.environ, **{k: str(v) for k, v in
                                          wsenv.items()}},
                    cwd=dir / "home", capture_output=True, text=True)
                assert refused.returncode != 0, (
                    "second client must be refused at the MAXWSCLIENTS limit")
            finally:
                sleeper.kill()
                sleeper.wait()
            # the client pinned the server identity, the server kept its
            # own keys under the application directory
            pins = (dir / "home" / ".fuxkeys" / "pins")
            assert any(p.name.startswith("wsl_localhost")
                       for p in pins.iterdir()), list(pins.iterdir())
            assert (dir / ".fuxkeys" /
                    f"identity-wsl_{port}.pem").exists()
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)


if __name__ == "__main__":
    main(globals())
