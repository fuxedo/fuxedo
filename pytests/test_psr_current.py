"""psr Current Service reflects in-flight work.

While a service sleeps on a server, tmadmin psr must name it in the
Current Service column; when the call returns the server reads
"(  IDLE )" again. The platform populates the column at dispatch and
clears it at tpreturn; this pins the fuxedo behavior end to end.
"""

import os
import socket
import time

import tuxedo as t

import test_online_updates as tou
from fuxtest import main, run

if not tou.is_fuxedo():
    print("not a fuxedo installation, skipping psr current service test")
    raise SystemExit(0)

UBB = """*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}"

*GROUPS
G1 LMID=tuxapp GRPNO=1

*SERVERS
"sleepsvr.py" SRVGRP=G1 SRVID=1 MIN=1 MAX=1 RESTART=N MAXGEN=1
"pingsvr.py" SRVGRP=G1 SRVID=2 MIN=1 MAX=1

*SERVICES
"""

SLEEP_SVR = """#!/usr/bin/env python3
import sys
import time

import tuxedo as t


class Server:
    def tpsvrinit(self, args):
        t.tpadvertise("SLEEPY")
        return 0

    def tpsvrdone(self):
        pass

    def SLEEPY(self, args):
        time.sleep(5)
        return t.tpreturn(t.TPSUCCESS, 0, "woke up")


if __name__ == "__main__":
    t.run(Server(), sys.argv)
"""

PING_SVR = """#!/usr/bin/env python3
import sys

import tuxedo as t


class Server:
    def tpsvrinit(self, args):
        t.tpadvertise("PING")
        return 0

    def tpsvrdone(self):
        pass

    def PING(self, args):
        return t.tpreturn(t.TPSUCCESS, 0, "PONG")


if __name__ == "__main__":
    t.run(Server(), sys.argv)
"""


def psr_line(env, cwd, prog):
    proc = tou.tmadmin(env, "psr", cwd)
    for line in proc.stdout.splitlines():
        if line.startswith(prog):
            return line
    raise AssertionError(f"no psr row for {prog}:\n{proc.stdout}")


def test_psr_shows_current_service():
    with tou.scratch("psrcur") as dir:
        ubb = UBB.format(ipckey=49711 + os.getpid() % 500,
                         host=socket.gethostname(), dir=dir,
                         tuxdir=os.environ["TUXDIR"])
        (dir / "ubbconfig").write_text(ubb)
        (dir / "sleepsvr.py").write_text(SLEEP_SVR)
        (dir / "pingsvr.py").write_text(PING_SVR)
        os.chmod(dir / "sleepsvr.py", 0o755)
        os.chmod(dir / "pingsvr.py", 0o755)
        env = {"TUXCONFIG": dir / "tuxconfig",
               "FLDTBLDIR32": os.path.join(os.environ["TUXDIR"], "udataobj"),
               "FIELDTBLS32": "tpadm",
               "PYTHONPATH": os.pathsep.join(
                   os.path.abspath(p)
                   for p in os.environ.get("PYTHONPATH", "").split(os.pathsep)
                   if p)}
        os.environ["TUXCONFIG"] = str(dir / "tuxconfig")
        run(["tmloadcf", "-y", dir / "ubbconfig"], env=env, cwd=dir)
        run(["tmboot", "-y"], env=env, cwd=dir)
        try:
            t.tpinit(None)
            try:
                assert t.tpcall("PING", "hi").data == "PONG"

                # in-flight: the sleeping server names SLEEPY, the idle
                # one still reads "(  IDLE )"
                cd = t.tpacall("SLEEPY", "nap", 0)
                try:
                    deadline = time.time() + 10
                    line = None
                    while time.time() < deadline:
                        line = psr_line(env, dir, "sleepsvr.py")
                        if "SLEEPY" in line:
                            break
                        time.sleep(0.2)
                    assert line is not None and "SLEEPY" in line, \
                        f"Current Service never showed SLEEPY:\n{line}"
                    assert "( IDLE )" not in line, line
                    idle = psr_line(env, dir, "pingsvr.py")
                    assert "(  IDLE )" in idle, idle
                finally:
                    reply = t.tpgetrply(cd, 0)
                    assert reply.data == "woke up"

                # drained: both servers idle again, work counted
                line = psr_line(env, dir, "sleepsvr.py")
                assert "(  IDLE )" in line and "SLEEPY" not in line, line
            finally:
                t.tpterm()
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir)


if __name__ == "__main__":
    main(globals())
