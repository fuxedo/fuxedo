"""tmboot(1) status pins: per-server boot lines carry the platform's
catalog codes, the shape boot-time tooling parses (pinned on 12.2.2
and 22.1).
"""

import os
import socket

from fuxtest import main, run, scratch

UBB = """*RESOURCES
IPCKEY {ipckey}
MASTER tuxapp
MODEL SHM
SECURITY NONE

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}"

*GROUPS
G1 LMID=tuxapp GRPNO=1

*SERVERS
failsvr SRVGRP=G1 SRVID=1
"""

FAIL_SVR = """#include <atmi.h>
int tpsvrinit(int argc, char **argv) { (void)argc; (void)argv; return -1; }
void FAIL(TPSVCINFO *svcinfo) { (void)svcinfo; }
"""


def test_init_failure_and_duplicate_codes():
    with scratch("tmboot-codes") as dir:
        (dir / "ubbconfig").write_text(UBB.format(
            host=socket.gethostname(), dir=dir,
            tuxdir=os.environ["TUXDIR"],
            ipckey=33769 + os.getpid() % 1000))
        (dir / "failsvr.c").write_text(FAIL_SVR)
        env = {"TUXCONFIG": str(dir / "tuxconfig"), "APPDIR": str(dir),
               "CC": "gcc"}
        run(["buildserver", "-o", dir / "failsvr", "-f", dir / "failsvr.c",
             "-s", "FAIL"], env=env, cwd=dir)
        run(["tmloadcf", "-y", "ubbconfig"], env=env, cwd=dir)
        try:
            # a tpsvrinit failure prints the initialization code in
            # place of the process-id line; both platforms write boot
            # status to stderr, and the summary counts only servers
            # that started
            proc = run(["tmboot", "-y"], env=env, cwd=dir, expect=None)
            boot = proc.stdout + proc.stderr
            assert "CMDTUX_CAT:1685: ERROR" in boot, boot
            assert "1 process started." in proc.stderr  # BBL only
            # re-booting a live domain answers with the duplicate code,
            # which boot parsers treat as a soft success
            proc = run(["tmboot", "-y"], env=env, cwd=dir, expect=None)
            boot = proc.stdout + proc.stderr
            assert "CMDTUX_CAT:821: INFO: Duplicate server." in proc.stderr
            assert "0 processes started." in proc.stderr
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)


if __name__ == "__main__":
    main(globals())
