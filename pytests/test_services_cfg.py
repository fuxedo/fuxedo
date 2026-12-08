"""*SERVICES configuration and the T_SERVICE / T_SVCGRP split.

Oracle-pinned semantics (12.2.2, probed live): T_SERVICE GET lists the
CONFIGURED services from the ubb *SERVICES section, including ones no
server advertises; T_SVCGRP and psc list only runtime advertisements.
tmunloadcf round-trips the section.
"""

import os
import socket

import tuxedo as t

import test_online_updates as tou
from fuxtest import main, run, scratch

if not tou.is_fuxedo():
    print("not a fuxedo installation, skipping services config tests")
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
"pingsvr.py" SRVGRP=G1 SRVID=1 MIN=1 MAX=1

*SERVICES
LENCHECK SVCTIMEOUT=15 LOAD=40
IDLESRVC PRIO=60 TRANTIME=45
"""

PING_SVR = """#!/usr/bin/env python3
import sys

import tuxedo as t


class Server:
    def tpsvrinit(self, args):
        t.tpadvertise("LENCHECK")
        return 0

    def tpsvrdone(self):
        pass

    def LENCHECK(self, data):
        return t.tpreturn(t.TPSUCCESS, 0, data)


if __name__ == "__main__":
    t.run(Server(), sys.argv)
"""


def boot(dir, ubb):
    (dir / "ubbconfig").write_text(ubb)
    os.chmod(dir / "pingsvr.py", 0o755)
    env = {"TUXCONFIG": dir / "tuxconfig"}
    run(["tmshutdown", "-y"], env=env, cwd=dir, expect=-1)
    run(["tmipcrm", "-y"], env=env, cwd=dir, expect=-1)
    run(["tmloadcf", "-y", dir / "ubbconfig"], env=env, cwd=dir)
    os.environ["TUXCONFIG"] = str(dir / "tuxconfig")
    run(["tmboot", "-y"], env=env, cwd=dir)
    return env


def test_services_configured_listed():
    with scratch("svccfg") as dir:
        (dir / "pingsvr.py").write_text(PING_SVR)
        ubb = UBB.format(ipckey=59111 + os.getpid() % 300,
                         host=socket.gethostname(), dir=dir,
                         tuxdir=os.environ["TUXDIR"])
        env = boot(dir, ubb)
        try:
            t.tpinit(None)

            svc = t.tpadmcall({"TA_CLASS": "T_SERVICE",
                               "TA_OPERATION": "GET"}).data
            names = svc["TA_SERVICENAME"]
            occurs = svc["TA_OCCURS"][0]
            assert occurs == len(names)
            # the configured service appears even though only LENCHECK
            # is advertised; every row is ACT, like the platform
            assert "LENCHECK" in names and "IDLESRVC" in names
            assert svc["TA_STATE"] == ["ACT"] * occurs

            i = names.index("LENCHECK")
            assert svc["TA_SVCTIMEOUT"][i] == 15
            assert svc["TA_LOAD"][i] == 40
            j = names.index("IDLESRVC")
            assert svc["TA_PRIO"][j] == 60
            assert svc["TA_TRANTIME"][j] == 45

            # advertisements: configured-but-unadvertised stays out
            ads = t.tpadmcall({"TA_CLASS": "T_SVCGRP",
                               "TA_OPERATION": "GET"}).data
            assert "LENCHECK" in ads["TA_SERVICENAME"]
            assert "IDLESRVC" not in ads["TA_SERVICENAME"]

            proc = tou.tmadmin(env, "psc", dir)
            assert "LENCHECK" in proc.stdout
            assert "IDLESRVC" not in proc.stdout

            # unadvertise the configured service: it leaves the
            # advertisement views but stays in T_SERVICE (the
            # platform's IDLESRVC semantics); a runtime-only
            # advertisement drops from T_SERVICE entirely
            tou.tmadmin(env, "unadv -g G1 -i 1 LENCHECK", dir)
            svc = t.tpadmcall({"TA_CLASS": "T_SERVICE",
                               "TA_OPERATION": "GET"}).data
            names = svc["TA_SERVICENAME"]
            assert "LENCHECK" in names and "IDLESRVC" in names
            ads = t.tpadmcall({"TA_CLASS": "T_SVCGRP",
                               "TA_OPERATION": "GET"}).data
            assert ads["TA_OCCURS"] == [0] or \
                "LENCHECK" not in ads.get("TA_SERVICENAME", [])
            tou.tmadmin(env, "adv -g G1 -i 1 LENCHECK", dir)
            assert t.tpcall("LENCHECK", "hi").data == "hi"

            out = run(["tmunloadcf"], env=env, cwd=dir)
            assert "IDLESRVC" in out.stdout and "LENCHECK" in out.stdout
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir)


def test_services_dup_rejected():
    with scratch("svccfgdup") as dir:
        (dir / "pingsvr.py").write_text(PING_SVR)
        ubb = UBB.format(ipckey=59411 + os.getpid() % 300,
                         host=socket.gethostname(), dir=dir,
                         tuxdir=os.environ["TUXDIR"])
        ubb += "LENCHECK\n"  # duplicate of the configured entry
        (dir / "ubbconfig").write_text(ubb)
        env = {"TUXCONFIG": dir / "tuxconfig"}
        run(["tmloadcf", "-y", dir / "ubbconfig"], env=env, cwd=dir,
            expect=-1)


if __name__ == "__main__":
    main(globals())
