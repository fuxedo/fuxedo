"""Runtime admin updates against a running domain.

Covers the pinned Oracle facts:
tmadmin adv/unadv/suspend/resume are direct bulletin-board writes,
services become invisible to clients (TPENOENT) while T_SERVER TA_STATE
stays ACTIVE, suspend/resume flips visibility for the whole server, all
changes are temporary (lost at reboot), MIB SET from a client is
TPEPROTO while the application runs, every tmadmin command is
audit-logged, -r attaches read-only, and crdl/crlog work as interactive
commands (the customer installer drives them through tmadmin stdin).
"""

import os
import socket

os.environ.setdefault("FLDTBLDIR32",
                      os.path.join(os.environ["TUXDIR"], "udataobj"))
os.environ.setdefault("FIELDTBLS32", "tpadm")

import tuxedo as t

from fuxtest import is_fuxedo, load_boot, main, run, scratch

if not is_fuxedo():
    print("not a fuxedo installation, skipping online update tests")
    raise SystemExit(0)

UBB = """*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}" TLOGDEVICE="{dir}/TLOG"

*GROUPS
G1 LMID=tuxapp GRPNO=1

*SERVERS
"onlinesvr.py" SRVGRP=G1 SRVID=1 MIN=1 MAX=1 REPLYQ=Y
"""

SERVER = """#!/usr/bin/env python3
import sys

import tuxedo as t


class Server:
    def tpsvrinit(self, args):
        t.tpadvertise("ECHO")
        t.tpadvertise("PING")
        return 0

    def tpsvrdone(self):
        pass

    def ECHO(self, args):
        return t.tpreturn(t.TPSUCCESS, 0, args)

    def PING(self, args):
        return t.tpreturn(t.TPSUCCESS, 0, "PONG")


if __name__ == "__main__":
    t.run(Server(), sys.argv)
"""


def tmadmin(env, script, dir):
    return run(["tmadmin"], input=script + "\nquit\n", env=env, cwd=dir)


def call(svc):
    try:
        return t.tpcall(svc, "hi").data
    except t.XatmiException as e:
        return e.code


def server_state(env):
    out = t.tpadmcall({
        "TA_CLASS": "T_SERVER",
        "TA_OPERATION": "GET",
        "TA_SRVGRP": "G1",
        "TA_SRVID": 1,
    }).data
    return out["TA_STATE"][0]


def advertised(svc):
    out = t.tpadmcall({
        "TA_CLASS": "T_SERVICE",
        "TA_OPERATION": "GET",
    }).data
    return svc in out.get("TA_SERVICENAME", [])


def boot(dir):
    ubb = UBB.format(ipckey=47711 + os.getpid() % 500,
                     host=socket.gethostname(), dir=dir,
                     tuxdir=os.environ["TUXDIR"])
    # stale IPC from a crashed run poisons the next boot (semaphore ids
    # get reused with the wrong shape); scrub first, always
    (dir / "ubbconfig").write_text(ubb)
    (dir / "onlinesvr.py").write_text(SERVER)
    os.chmod(dir / "onlinesvr.py", 0o755)
    # absolute paths: servers run with cwd=appdir and python
    # resolves a relative PYTHONPATH against their directory
    env = load_boot(dir, {"FLDTBLDIR32": os.path.join(os.environ["TUXDIR"], "udataobj"),
                          "FIELDTBLS32": "tpadm",
                          "PYTHONPATH": os.pathsep.join(
                              os.path.abspath(p)
                              for p in os.environ.get("PYTHONPATH", "").split(os.pathsep)
                              if p)})
    # runtime MIB SETs require the administrator client, the way the
    # customer's tooling joins (tpsysadm); the first attach wins, so
    # this must precede any in-process ATMI call
    try:
        t.tpinit(None, "tpsysadm", None, None, 0)
    except t.XatmiException:
        pass
    # tmboot returns before the servers advertise; poll like a client
    import time
    deadline = time.time() + 30
    while call("PING") != "PONG":
        assert time.time() < deadline, "server did not advertise in time"
        time.sleep(0.5)
    return env


def test_online_updates():
    # one domain per process on purpose: this process caches its bulletin
    # board attachment, so all live checks run against the first boot and
    # the reboot check runs in a fresh subprocess
    with scratch("online") as dir:
        env = boot(dir)
        try:
            live = t.tpcall(".TMIB", {
                "TA_CLASS": "T_SERVER", "TA_OPERATION": "GET",
                "TA_STATE": "ACT"}).data
            assert live["TA_LMID"] == ["tuxapp", "tuxapp"], live
            assert set(live["TA_STATE"]) == {"ACTIVE"}, live

            # --- unadv/adv visibility ---
            assert call("ECHO") == "hi"
            assert call("PING") == "PONG"
            tmadmin(env, "unadv -g G1 -i 1 ECHO", dir)
            assert call("ECHO") == t.TPENOENT
            assert call("PING") == "PONG"
            assert not advertised("ECHO")
            tmadmin(env, "adv -g G1 -i 1 ECHO", dir)
            assert call("ECHO") == "hi"
            assert advertised("ECHO")

            # --- suspend/resume: services hidden, server stays ACTIVE ---
            tmadmin(env, "suspend -g G1 -i 1", dir)
            assert call("ECHO") == t.TPENOENT
            assert call("PING") == t.TPENOENT
            assert server_state(env) == "ACTIVE"
            tmadmin(env, "resume -g G1 -i 1", dir)
            assert call("ECHO") == "hi"
            assert call("PING") == "PONG"
            assert server_state(env) == "ACTIVE"

            # --- unknown targets fail ---
            proc = tmadmin(env, "suspend -g G1 -i 99", dir)
            assert "no such server" in proc.stdout
            proc = tmadmin(env, "adv -g G1 -i 1 NOSUCHSVC", dir)
            assert "NOSUCHSVC" in proc.stdout

            # --- MIB SET from a client is TPEPROTO while running ---
            try:
                t.tpadmcall({
                    "TA_CLASS": "T_SERVER",
                    "TA_OPERATION": "SET",
                    "TA_SRVGRP": "G1",
                    "TA_SRVID": 1,
                    "TA_MAXGEN": 9,
                })
                raise AssertionError("runtime MIB SET must fail")
            except t.XatmiException as e:
                assert e.code == t.TPEPROTO, e.code

            # --- audit trail + read-only mode ---
            tmadmin(env, "unadv -g G1 -i 1 ECHO", dir)
            assert call("ECHO") == t.TPENOENT
            ulog = " ".join(p.read_text() for p in dir.glob("ULOG.*"))
            assert "Command: unadv -g G1 -i 1 ECHO" in ulog
            proc = run(["tmadmin", "-r"], input="psr\n"
                       "resume -g G1 -i 1\nquit\n",
                       env=env, cwd=dir)
            assert "cannot become administrator" in proc.stdout
            assert "Prog Name" in proc.stdout  # psr still works
            assert "not allowed in read-only mode" in proc.stdout
            assert call("ECHO") == t.TPENOENT  # resume was refused

            # --- crdl/crlog as interactive commands ---
            proc = tmadmin(env, "crdl -b 100 -z %s" % (dir / "TLOG"), dir)
            assert (dir / "TLOG").is_file(), \
                "crdl failed: %s %s" % (proc.stdout, proc.stderr)
            proc = tmadmin(env, "crlog -m tuxapp", dir)
            assert "TLOG" in proc.stdout
            proc = tmadmin(env, "crlog -m NOPE", dir)
            assert "not found" in proc.stdout

            # --- runtime changes are temporary: gone after a reboot ---
            tmadmin(env, "unadv -g G1 -i 1 ECHO", dir)
            assert call("ECHO") == t.TPENOENT

            # --- machine reports ACTIVE while the domain runs (12.2 pin) ---
            out = t.tpadmcall({
                "TA_CLASS": "T_MACHINE", "TA_OPERATION": "GET"}).data
            assert out["TA_STATE"] == ["ACTIVE"]

            # --- .TMIB without TA_CLASS fails with the error in the reply ---
            # (12.2 pin: TPESVCFAIL, TA_ERROR=-3/TAEINVAL, TA_BADFLD=TA_CLASS)
            r = t.tpcall(".TMIB", {"TA_OPERATION": "GET"})
            assert r.rval == t.TPESVCFAIL, r.rval
            assert r.data["TA_ERROR"] == [-3]
            assert r.data["TA_BADFLD"] == [t.Fldid32("TA_CLASS")]

            # --- runtime T_SERVER SET through .TMIB (12.2 pins) ---
            def mib_set(**kv):
                req = {"TA_CLASS": "T_SERVER", "TA_OPERATION": "SET",
                       "TA_SRVGRP": "G1", "TA_SRVID": 1}
                req.update(kv)
                return t.tpcall(".TMIB", req)

            # INA stops the server gracefully
            r = mib_set(TA_STATE="INA")
            assert r.rval == 0 and r.data["TA_ERROR"] == [1], r.data
            assert server_state(env) == "INACTIVE"
            assert call("PING") == t.TPENOENT
            # ACT boots it again
            r = mib_set(TA_STATE="ACT")
            assert r.rval == 0 and r.data["TA_ERROR"] == [1], r.data
            # the boot is asynchronous: poll the state the way a
            # status tool would instead of reading it once
            import time
            deadline = time.time() + 20
            while server_state(env) != "ACTIVE":
                assert time.time() < deadline, "server did not become ACTIVE"
                time.sleep(0.2)
            assert call("PING") == "PONG"
            # ACT on a running server is a no-op
            r = mib_set(TA_STATE="ACT")
            assert r.rval == 0 and r.data["TA_ERROR"] == [0], r.data
            # SUS is not a valid SET value
            r = mib_set(TA_STATE="SUS")
            assert r.rval == t.TPESVCFAIL and r.data["TA_ERROR"] == [-3], \
                r.data
            # DEA kills; the reply carries no TA_ERROR (platform quirk)
            r = mib_set(TA_STATE="DEA")
            assert r.rval == 0 and "TA_ERROR" not in r.data, r.data
            assert server_state(env) == "INACTIVE"
            r = mib_set(TA_STATE="ACT")
            assert r.data["TA_ERROR"] == [1]
            assert call("PING") == "PONG"
            # attribute update with the MAXGEN warning
            r = mib_set(TA_RESTART="Y")
            assert r.rval == 0 and r.data["TA_ERROR"] == [1], r.data
            assert "WARNING" in r.data["TA_STATUS"][0]
            # unknown keys fail
            r = t.tpcall(".TMIB", {"TA_CLASS": "T_SERVER",
                                   "TA_OPERATION": "SET",
                                   "TA_SRVGRP": "G1", "TA_SRVID": 99,
                                   "TA_STATE": "ACT"})
            assert r.rval == t.TPESVCFAIL and r.data["TA_ERROR"] == [-3], \
                r.data
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir)

        # a reboot re-derives everything from the untouched TUXCONFIG; the
        # check runs in a fresh process because this one keeps its bulletin
        # board attachment from the first boot
        env = {"TUXCONFIG": dir / "tuxconfig"}
        run(["tmboot", "-y"], env=env, cwd=dir)
        try:
            run(["python3", "-c",
                 "import os,sys; os.environ['TUXCONFIG']=sys.argv[1];"
                 "import tuxedo as t; assert t.tpcall('ECHO', 'hi').data == 'hi'",
                 str(dir / "tuxconfig")],
                env=env, cwd=dir)
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir)


if __name__ == "__main__":
    main(globals())
