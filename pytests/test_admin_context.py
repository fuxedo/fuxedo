"""The .TMIB admin gate reads the calling tpinit context, not the pid.

The customer's tooling joins a domain with two client names from one
process: a monitoring identity and the "tpsysadm" administrator. Each
join is a separate client context in the bulletin board's accesser
table, and every context of one process shares the same pid. The admin
decision must come from the context that issued the .TMIB call: Oracle
admits the SET when that context's cltname is "tpsysadm"
(LIBTMIB_CAT:147 otherwise), regardless of what the process's other
contexts are called or which accesser slot they occupy.

Regression this pins: fuxedo looked the caller up by pid and took the
FIRST accesser slot matching it, so a non-admin context that joined
early made every later admin SET answer "SET requires an administrator
client" (the customer's queue-server stops flaked exactly this way),
and an admin context that joined early let every later non-admin
context through.
"""

import os
import socket
import sys
import threading
import time

os.environ.setdefault("FLDTBLDIR32",
                      os.path.join(os.environ["TUXDIR"], "udataobj"))
os.environ.setdefault("FIELDTBLS32", "tpadm")

import tuxedo as t

from fuxtest import is_fuxedo, load_boot, main, run, scratch

# fuxedo-only: the multi-context join order against one bulletin board
# is fuxedo's client model; the per-context admin decision itself is
# the platform's LIBTMIB_CAT:147 contract (pinned on 12.2.2)
if not is_fuxedo():
    print("not a fuxedo installation, skipping admin context tests")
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
"ctxsvr.py" SRVGRP=G1 SRVID=1 MIN=1 MAX=1 REPLYQ=Y
"""

SERVER = """#!/usr/bin/env python3
import sys

import tuxedo as t


class Server:
    def tpsvrinit(self, args):
        t.tpadvertise("PING")
        return 0

    def PING(self, args):
        return t.tpreturn(t.TPSUCCESS, 0, "PONG")


if __name__ == "__main__":
    t.run(Server(), sys.argv)
"""


def mib_set(state):
    return t.tpcall(".TMIB", {
        "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET",
        "TA_SRVGRP": "G1", "TA_SRVID": 1, "TA_STATE": state})


def mib_state():
    return t.tpadmcall({
        "TA_CLASS": "T_SERVER", "TA_OPERATION": "GET",
        "TA_SRVGRP": "G1", "TA_SRVID": 1}).data["TA_STATE"][0]


def test_admin_gate_uses_the_calling_context():
    import time

    with scratch("adminctx") as dir:
        ubb = UBB.format(ipckey=47711 + os.getpid() % 500,
                         host=socket.gethostname(), dir=dir,
                         tuxdir=os.environ["TUXDIR"])
        (dir / "ubbconfig").write_text(ubb)
        (dir / "ctxsvr.py").write_text(SERVER)
        os.chmod(dir / "ctxsvr.py", 0o755)
        env = load_boot(dir, {"FLDTBLDIR32": os.path.join(os.environ["TUXDIR"], "udataobj"),
                              "FIELDTBLS32": "tpadm",
                              "PYTHONPATH": os.pathsep.join(
                                  os.path.abspath(p)
                                  for p in os.environ.get("PYTHONPATH", "").split(os.pathsep)
                                  if p)}, boot=False)
        run(["tmboot", "-y"], env=env, cwd=dir)

        # The monitoring identity joins FIRST so its accesser slot
        # precedes the admin one - the ordering that made the
        # customer's stops fail. tmboot ran as a subprocess, so this
        # is still this process's first join and the slot lands early.
        t.tpinit(None, "monagent", None, None, 0)

        # the monitoring context's slot must exist before the admin
        # context joins, or it could land earlier in the table
        assert mib_state() == "ACTIVE"

        done = threading.Event()
        outcome = {}

        def admin_work():
            try:
                t.tpinit(None, "tpsysadm", None, None, 0)
                r = mib_set("INA")
                outcome["admin_ina"] = (r.rval, r.data)
                r = mib_set("ACT")
                outcome["admin_act"] = (r.rval, r.data)
            except Exception as e:  # noqa: BLE001 - reported in main
                outcome["admin_error"] = repr(e)
            finally:
                done.set()

        w = threading.Thread(target=admin_work)
        w.start()
        assert done.wait(60), "admin thread hung"
        w.join()

        try:
            assert "admin_error" not in outcome, outcome["admin_error"]
            # the admin context stops the server even though this
            # process's first-joined context is a non-admin one
            assert outcome["admin_ina"][0] == 0, outcome["admin_ina"]
            assert outcome["admin_ina"][1]["TA_ERROR"] == [1], \
                outcome["admin_ina"]
            deadline = time.time() + 20
            while mib_state() != "ACTIVE":
                assert time.time() < deadline, "server did not boot again"
                time.sleep(0.2)
            assert outcome["admin_act"][1]["TA_ERROR"] == [1], \
                outcome["admin_act"]

            # the monitoring context is refused even though the same
            # pid holds a tpsysadm context in another thread (the
            # platform's answer for the permission violation carries
            # TA_ERROR=-5/TAESYSTEM plus the LIBTMIB_CAT:147 status;
            # the status wording is fuxedo's own)
            r = mib_set("INA")
            assert r.rval == t.TPESVCFAIL, (r.rval, r.data)
            assert r.data["TA_ERROR"] == [-5], r.data
            assert "administrator" in r.data["TA_STATUS"][0], r.data
            assert mib_state() == "ACTIVE"
        finally:
            proc = run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)
            assert proc.returncode == 0, proc.stderr


def test_tpadmcall_vs_tmib_contracts():
    """The C tpadmcall never applies runtime SETs; the .TMIB service
    applies them from an admin context. The tpinit usrname takes no
    part in the gate: the owner uid and the calling context's cltname
    decide, so a tpsysadm context under an unrelated usrname is
    admitted (the shape of the customer's tooling, which joins with a
    user identity and the admin client name in the same call)."""
    with scratch("admintpc") as dir:
        ubb = UBB.format(ipckey=47711 + os.getpid() % 500,
                         host=socket.gethostname(), dir=dir,
                         tuxdir=os.environ["TUXDIR"])
        (dir / "ubbconfig").write_text(ubb)
        (dir / "ctxsvr.py").write_text(SERVER)
        os.chmod(dir / "ctxsvr.py", 0o755)
        env = load_boot(dir, {"FLDTBLDIR32": os.path.join(os.environ["TUXDIR"], "udataobj"),
                              "FIELDTBLS32": "tpadm",
                              "PYTHONPATH": os.pathsep.join(
                                  os.path.abspath(p)
                                  for p in os.environ.get("PYTHONPATH", "").split(os.pathsep)
                                  if p)}, boot=False)
        run(["tmboot", "-y"], env=env, cwd=dir)

        # the monitoring identity joins first, under an unrelated
        # usrname, so neither context matches the owner by name
        t.tpinit("anyuser", "monagent", None, None, 0)
        assert mib_state() == "ACTIVE"

        done = threading.Event()
        outcome = {}

        def admin_work():
            try:
                t.tpinit("anyuser", "tpsysadm", None, None, 0)
                r = mib_set("INA")
                outcome["ina"] = (r.rval, dict(r.data))
                # the C tpadmcall refuses runtime SETs with TPEPROTO
                # even from the tpsysadm context: only the .TMIB
                # service path applies them (pinned on 12.2.2)
                try:
                    t.tpadmcall({
                        "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET",
                        "TA_SRVGRP": "G1", "TA_SRVID": 1,
                        "TA_STATE": "ACT",
                    })
                    outcome["c_set"] = "unexpected success"
                except t.XatmiException as e:
                    outcome["c_set"] = e.code
                # reads stay open to any context
                outcome["read"] = mib_state()
            except Exception as e:  # noqa: BLE001 - reported in main
                outcome["error"] = repr(e)
            finally:
                done.set()

        w = threading.Thread(target=admin_work)
        w.start()
        assert done.wait(60), "admin thread hung"
        w.join()

        try:
            assert "error" not in outcome, outcome["error"]
            # the usrname does not gate the admin context
            assert outcome["ina"][0] == 0, outcome
            assert outcome["ina"][1]["TA_ERROR"] == [1], outcome
            # the C tpadmcall SET is refused from the same context that
            # the .TMIB service just admitted
            assert outcome["c_set"] == t.TPEPROTO, outcome
            # the refused C SET left the state the .TMIB INA produced
            assert outcome["read"] == "INACTIVE", outcome
            assert mib_state() == "INACTIVE"
        finally:
            proc = run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)
            assert proc.returncode == 0, proc.stderr


IMPLICIT_JOIN_CLIENT = """#!/usr/bin/env python3
import sys

import tuxedo as t

# no tpinit at all: the bindings probe tpgetctxt and run their own
# join with the administrator client name when the thread has none
r = t.tpcall(".TMIB", {
    "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET",
    "TA_SRVGRP": "G1", "TA_SRVID": 1, "TA_STATE": sys.argv[1]})
print("rval=%d TA_ERROR=%s TA_STATUS=%s" % (
    r.rval, r.data.get("TA_ERROR"), r.data.get("TA_STATUS")))
"""


def test_implicit_join_admin_client():
    """A process that never calls tpinit still administers servers.

    The customer's pytest fixtures stop and boot servers through the
    bindings without any explicit join: the bindings ask tpgetctxt
    whether the thread has a context and, when it does not, run their
    own tpinit with the "tpsysadm" client name. A tpgetctxt that
    reports a context on a thread that never joined silences that
    join, and the platform's lazy empty-name join then meets the
    LIBTMIB_CAT:147 admin gate - the customer's server stops failed
    with "SET requires an administrator client" exactly this way.
    """
    with scratch("implicitjoin") as dir:
        ubb = UBB.format(ipckey=47711 + os.getpid() % 500,
                         host=socket.gethostname(), dir=dir,
                         tuxdir=os.environ["TUXDIR"])
        (dir / "ubbconfig").write_text(ubb)
        (dir / "ctxsvr.py").write_text(SERVER)
        os.chmod(dir / "ctxsvr.py", 0o755)
        (dir / "mibclient.py").write_text(IMPLICIT_JOIN_CLIENT)
        os.chmod(dir / "mibclient.py", 0o755)
        env = load_boot(dir, {"FLDTBLDIR32": os.path.join(os.environ["TUXDIR"], "udataobj"),
                              "FIELDTBLS32": "tpadm",
                              "PYTHONPATH": os.pathsep.join(
                                  os.path.abspath(p)
                                  for p in os.environ.get("PYTHONPATH", "").split(os.pathsep)
                                  if p)}, boot=False)
        run(["tmboot", "-y"], env=env, cwd=dir)

        try:
            # a fresh interpreter, first call in the process, no
            # tpinit: the implicit join must carry the admin name
            proc = run([sys.executable, "mibclient.py", "INA"],
                       env=env, cwd=dir, expect=None)
            assert proc.returncode == 0, proc.stderr
            assert "TA_ERROR=[1]" in proc.stdout, proc.stdout
            assert mib_state() == "INACTIVE"

            proc = run([sys.executable, "mibclient.py", "ACT"],
                       env=env, cwd=dir, expect=None)
            assert proc.returncode == 0, proc.stderr
            assert "TA_ERROR=[1]" in proc.stdout, proc.stdout
            deadline = time.time() + 20
            while mib_state() != "ACTIVE":
                assert time.time() < deadline, "server did not boot again"
                time.sleep(0.2)
        finally:
            proc = run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)
            assert proc.returncode == 0, proc.stderr


if __name__ == "__main__":
    main(globals())
