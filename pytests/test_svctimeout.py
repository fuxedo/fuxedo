"""SVCTIMEOUT enforcement and live queue depth.

*SERVICES SVCTIMEOUT=n: a call running past n seconds gets the server
SIGKILLed by the BBL and the caller answered TPESVCERR (detail
TPED_SVCTIMEOUT on the C API). Oracle detects at SCANUNIT cadence;
fuxedo's one-second watchdog tick answers sooner, so the tests allow
generous margins. Live queue depth: T_QUEUE TA_NQUEUED and printqueue
"# Queued" track the kernel queue, so queued-but-undispatched work is
visible.
"""

import os
import socket
import subprocess
import time

import tuxedo as t

import test_online_updates as tou
from fuxtest import main, run, scratch

if not tou.is_fuxedo():
    print("not a fuxedo installation, skipping svctimeout tests")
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
"svr.py" SRVGRP=G1 SRVID=1 MIN=1 MAX=1 RESTART=N

*SERVICES
SLEEPY SVCTIMEOUT=2
"""

SVR = """#!/usr/bin/env python3
import sys
import time

import tuxedo as t


class Server:
    def __init__(self):
        self.nap = int(sys.argv[sys.argv.index("--") + 1]) if "--" in sys.argv else 30

    def tpsvrinit(self, args):
        t.tpadvertise("SLEEPY")
        return 0

    def tpsvrdone(self):
        pass

    def SLEEPY(self, data):
        time.sleep(self.nap)
        return t.tpreturn(t.TPSUCCESS, 0, data)


if __name__ == "__main__":
    t.run(Server(), sys.argv)
"""

# the depth test parks work behind the sleeper: a short nap and no
# SVCTIMEOUT so the server survives the assertions
UBB_DEPTH = UBB.replace("SLEEPY SVCTIMEOUT=2", "SLEEPY").replace(
    '"svr.py" SRVGRP=G1 SRVID=1 MIN=1 MAX=1 RESTART=N',
    '"svr.py" SRVGRP=G1 SRVID=1 MIN=1 MAX=1 RESTART=N CLOPT="-A -- 5"')


def boot(dir, ubb):
    (dir / "svr.py").write_text(SVR)
    os.chmod(dir / "svr.py", 0o755)
    (dir / "ubbconfig").write_text(ubb)
    env = {"TUXCONFIG": dir / "tuxconfig"}
    run(["tmshutdown", "-y"], env=env, cwd=dir, expect=-1)
    run(["tmipcrm", "-y"], env=env, cwd=dir, expect=-1)
    run(["tmloadcf", "-y", dir / "ubbconfig"], env=env, cwd=dir)
    os.environ["TUXCONFIG"] = str(dir / "tuxconfig")
    run(["tmboot", "-y"], env=env, cwd=dir)
    import time as _t
    deadline = _t.time() + 30
    while True:
        try:
            out = t.tpadmcall({"TA_CLASS": "T_SVCGRP", "TA_OPERATION": "GET",
                               "TA_SERVICENAME": "SLEEPY"}).data
            names = out.get("TA_SERVICENAME", [])
            states = out.get("TA_STATE", [])
            if "SLEEPY" in names and states[names.index("SLEEPY")] == "ACT":
                break
        except t.XatmiException:
            pass
        assert _t.time() < deadline, "SLEEPY not advertised in time"
        _t.sleep(0.5)
    return env


def server_state():
    out = t.tpadmcall({"TA_CLASS": "T_SERVER", "TA_OPERATION": "GET",
                       "TA_SRVGRP": "G1", "TA_SRVID": 1}).data
    return out["TA_STATE"][0]


def test_svctimeout_kills_server():
    _spawn(_svctimeout_body)


def test_queue_depth_is_live():
    _spawn(_depth_body)


def _spawn(body):
    # one domain per process: the fuxedo client caches its bulletin
    # board attachment, so a second boot in the same process would
    # route calls into the dead first domain (same rule as
    # test_online_updates)
    if os.environ.get("SVCTO_SUB") == body.__name__:
        body()
        return
    import sys
    env = dict(os.environ, SVCTO_SUB=body.__name__)
    proc = subprocess.run(
        [sys.executable, "-c",
         "import test_svctimeout as m; m.%s()" % body.__name__],
        env=env, cwd=os.path.dirname(os.path.abspath(__file__)))
    assert proc.returncode == 0, "%s failed: %d" % (body.__name__,
                                                    proc.returncode)


def _svctimeout_body():
    with scratch("svctimeout") as dir:
        ubb = UBB.format(ipckey=60111 + os.getpid() % 300,
                         host=socket.gethostname(), dir=dir,
                         tuxdir=os.environ["TUXDIR"])
        env = boot(dir, ubb)
        try:
            t.tpinit(None)
            try:
                t.tpcall("SLEEPY", "wait for it", t.TPNOTIME)
                raise AssertionError("SLEEPY outlived its SVCTIMEOUT")
            except t.XatmiException as e:
                assert e.code == t.TPESVCERR, e.code

            # the server was killed and, RESTART=N, stays down
            deadline = time.time() + 30
            while server_state() == "ACTIVE":
                assert time.time() < deadline, "killed server still ACTIVE"
                time.sleep(0.5)

            # and the service is gone with it
            try:
                t.tpcall("SLEEPY", "again", t.TPNOTIME)
                raise AssertionError("dead server must not serve")
            except t.XatmiException as e:
                assert e.code == t.TPENOENT, e.code
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir)


def _depth_body():
    with scratch("qdepth") as dir:
        ubb = UBB_DEPTH.format(ipckey=60411 + os.getpid() % 300,
                               host=socket.gethostname(), dir=dir,
                               tuxdir=os.environ["TUXDIR"])
        env = boot(dir, ubb)
        try:
            t.tpinit(None)
            # the sleeper takes the first call; park two more behind it
            t.tpacall("SLEEPY", "one", t.TPNOREPLY)
            t.tpacall("SLEEPY", "two", t.TPNOREPLY)
            t.tpacall("SLEEPY", "three", t.TPNOREPLY)
            deadline = time.time() + 15
            while True:
                out = t.tpadmcall({"TA_CLASS": "T_QUEUE",
                                   "TA_OPERATION": "GET"}).data
                if max(out.get("TA_NQUEUED", [0])) >= 2:
                    break
                assert time.time() < deadline, \
                    "queue depth never rose: %r" % out
                time.sleep(0.5)
            proc = tou.tmadmin(env, "pq", dir)
            assert " 2 " in proc.stdout or "  2" in proc.stdout, proc.stdout
        finally:
            run(["tmshutdown", "-y", "-k", "KILL"], env=env, cwd=dir,
                expect=None)


if __name__ == "__main__":
    main(globals())
