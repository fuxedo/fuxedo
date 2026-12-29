"""Request-queue naming compatibility: per-instance queues and the
group TMS queue, pinned on 12.2.2 (a booted domain with a
multi-instance application server, a multi-instance TMQUEUE, and a
TMSCOUNT=2 queue group).
"""

import os
import socket
import time

import tuxedo as t

from fuxtest import load_boot, main, run, scratch

UBB = """*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}"

*GROUPS
APP LMID=tuxapp GRPNO=1
QUE LMID=tuxapp GRPNO=2 OPENINFO="TUXEDO/QM:{dir}/QUE:QSPACE" TMSNAME=TMS_QM TMSCOUNT=2

*SERVERS
pingsvr SRVGRP=APP SRVID=5 MIN=2 MAX=2
TMQUEUE SRVGRP=QUE SRVID=10 MIN=2 MAX=2 CLOPT="-s QSPACE:TMQUEUE -- "
"""

SERVER = """#!/usr/bin/env python3
import sys
import tuxedo as t

class Server:
    def tpsvrinit(self, args):
        t.tpadvertise("PING")
        return 0
    def tpsvrdone(self):
        pass
    def PING(self, data):
        return t.tpreturn(t.TPSUCCESS, 0, "PONG")

t.run(Server(), sys.argv)
"""


def test_queue_names_match_platform():
    with scratch("queue-names") as dir:
        (dir / "pingsvr").write_text(SERVER)
        os.chmod(dir / "pingsvr", 0o755)
        (dir / "ubbconfig").write_text(
            UBB.format(host=socket.gethostname(), dir=dir,
                       tuxdir=os.environ["TUXDIR"],
                       ipckey=47000 + os.getpid() % 2000))
        env = load_boot(
            dir, boot=False,
            env={"PYTHONPATH": os.pathsep.join(
                     p for p in os.environ.get("PYTHONPATH", "").split(
                         os.pathsep) if p),
                 "FLDTBLDIR32": os.path.join(os.environ["TUXDIR"], "udataobj"),
                 "FIELDTBLS32": "tpadm,Usysfl32"})
        device = str(dir / "QUE")
        run(["qmadmin", device],
            input='crdl "{}" 0 2000\n'
                  'qspacecreate QSPACE 4445 200 12 7 5 11 errq n 16\n'
                  'q\n'.format(device), env=env, cwd=dir)
        run(["tmboot", "-y"], env=env, cwd=dir)
        import tuxedo as t
        deadline = time.time() + 20
        while True:
            try:
                if t.tpcall("PING", "x").data == "PONG":
                    break
            except t.XatmiException:
                pass
            assert time.time() < deadline, "PING did not advertise"
            time.sleep(0.3)

        # the stored names, as status tooling reads them through the
        # MIB: every instance of a server has its own
        # five-digit-zero-padded <group>.<srvid> queue, and the
        # group's TMS servers share one <group>_TMS queue
        resp = t.tpadmcall({
            "TA_CLASS": "T_SERVER", "TA_OPERATION": "GET",
            "TA_STATE": "ACT",
            "TA_FILTER": [t.Fldid32(n) for n in
                          ("TA_SERVERNAME", "TA_SRVID", "TA_RQADDR")],
        }).data
        rq = {}
        for i in range(len(resp["TA_SERVERNAME"])):
            rq.setdefault(resp["TA_SERVERNAME"][i], []).append(
                resp["TA_RQADDR"][i])
        assert sorted(rq["pingsvr"]) == ["00001.00005", "00001.00006"], rq
        assert sorted(rq["TMQUEUE"]) == ["00002.00010", "00002.00011"], rq
        assert rq["TMS_QM"] == ["QUE_TMS", "QUE_TMS"], rq
        assert rq["BBL"] == [str(env["TUXCONFIG"] and
                                 int(open(dir / "ubbconfig").read().split(
                                     "IPCKEY")[1].split()[0]))], rq

        # psr shows the same names
        out = run(["tmadmin"], input="psr\nq\n", env=env, cwd=dir).stdout
        for needle in ("TMS_QM         QUE_TMS", "00001.00005",
                       "00001.00006", "00002.00010", "00002.00011"):
            assert needle in out, (needle, out)

        # the T_QUEUE view answers with the same names, so the
        # server/queue join tooling relies on matches
        q = t.tpadmcall({
            "TA_CLASS": "T_QUEUE", "TA_OPERATION": "GET",
            "TA_FLAGS": t.MIB_LOCAL,
            "TA_FILTER": [t.Fldid32("TA_RQADDR")],
        }).data
        for name in rq["pingsvr"] + rq["TMQUEUE"] + ["QUE_TMS"]:
            assert name in q["TA_RQADDR"], (name, q["TA_RQADDR"])


if __name__ == "__main__":
    main(globals())
