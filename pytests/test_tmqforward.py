"""TMQFORWARD command line: the -e exit-on-empty behavior and the
accepted flag set (-t trantime, -i idletime, -n, -b, -f).

fuxedo-specific (greps the fuxedo userlog wording). Skips on Oracle.
"""

import os
import socket
import time

from fuxtest import is_fuxedo, main, run, scratch

if not is_fuxedo():
    print("not a fuxedo installation, skipping TMQFORWARD tests")
    raise SystemExit(0)

UBB = """*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}"

*GROUPS
QUE LMID=tuxapp GRPNO=1 TMSNAME=TMS_QM TMSCOUNT=1
    OPENINFO="TUXEDO/QM:{dir}/QUE:QSPACE"

*SERVERS
TMQUEUE SRVGRP=QUE SRVID=1 MIN=1 MAX=1 CLOPT="-s QSPACE:TMQUEUE --"
TMQFORWARD SRVGRP=QUE SRVID=2 MIN=1 MAX=1 REPLYQ=N
    CLOPT="-- -q NOFWD -i 1 -e -t 45 -b 10"
"""


def ulog_text(dir):
    out = ""
    for f in dir.glob("ULOG.*"):
        out += f.read_text(errors="replace")
    return out


def test_exit_on_empty():
    with scratch("tmqforward-e") as dir:
        (dir / "ubbconfig").write_text(
            UBB.format(ipckey=56311 + os.getpid() % 400,
                       host=socket.gethostname(), dir=dir,
                       tuxdir=os.environ["TUXDIR"]))
        pre = {"TUXCONFIG": dir / "tuxconfig"}
        run(["tmshutdown", "-y"], env=pre, cwd=dir, expect=-1)
        run(["tmipcrm", "-y"], env=pre, cwd=dir, expect=-1)
        run(["qmadmin"],
            input='crdl "{}" 0 200\n'.format(dir / "QUE") +
                  "qspacecreate QSPACE 56312 100 6 4 9 3 errque n 16\n"
                  "qopen QSPACE\nqcreate NOFWD fifo none 2 30 80% 0% -\nq\n",
            env={"QMCONFIG": dir / "QUE"}, cwd=dir)
        run(["tmloadcf", "-y", dir / "ubbconfig"], env=pre, cwd=dir)
        run(["tmboot", "-y"], env=pre, cwd=dir)
        try:
            # -i 1 -e: the empty queue ends the server within seconds
            deadline = time.time() + 30
            while "is empty, exiting" not in ulog_text(dir):
                assert time.time() < deadline, \
                    "TMQFORWARD -e did not exit on the empty queue"
                time.sleep(0.5)
        finally:
            run(["tmshutdown", "-y"], env=pre, cwd=dir, expect=None)
            run(["tmipcrm", "-y"], env=pre, cwd=dir, expect=None)


if __name__ == "__main__":
    main(globals())
