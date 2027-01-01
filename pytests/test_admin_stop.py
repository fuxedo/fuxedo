"""The .TMIB admin stop reply gates on the server's process death.

The platform's stop contract (pinned on 12.2.2): a T_SERVER SET to
INACTIVE returns only after the target process is gone, so tooling can
stop a server and boot it again immediately - a plain stop followed by
`tmboot -s` of the same server must not meet the duplicate refusal.
The server flips its bulletin-board state at the top of its exit path
and can still run teardown (destructors, atexit) for seconds before
the process actually dies; a reply that fires on the state flag alone
lands inside that window.
"""

import os
import pathlib
import socket
import time

import tuxedo as t

from fuxtest import load_boot, main, run, scratch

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
slowsvr SRVGRP=G1 SRVID=1
"""

# the destructor models teardown that outlives the state flip: the
# server reports INActive and only then sleeps on its way out
SLOW_SVR = """#include <atmi.h>
#include <unistd.h>
__attribute__((destructor)) static void slow_exit(void) { sleep(3); }
void PING(TPSVCINFO *svcinfo) { (void)svcinfo; tpreturn(TPSUCCESS, 0, NULL, 0, 0); }
int tpsvrinit(int argc, char **argv) { (void)argc; (void)argv; tpadvertisex("PING", PING, 0); return 0; }
"""


def mib_set(state):
    return t.tpcall(".TMIB", {
        "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET",
        "TA_SRVGRP": "G1", "TA_SRVID": 1, "TA_STATE": state})


def test_stop_reply_waits_for_process_death():
    with scratch("adminstop") as dir:
        (dir / "ubbconfig").write_text(UBB.format(
            host=socket.gethostname(), dir=dir,
            tuxdir=os.environ["TUXDIR"],
            ipckey=33769 + os.getpid() % 1000))
        (dir / "slowsvr.c").write_text(SLOW_SVR)
        env = {"APPDIR": str(dir), "CC": "gcc"}
        run(["buildserver", "-o", dir / "slowsvr", "-f", dir / "slowsvr.c",
             "-s", "PING"], env=env, cwd=dir)
        env = load_boot(dir)

        try:
            t.tpinit(None, "tpsysadm")
            pid = t.tpadmcall({
                "TA_CLASS": "T_SERVER", "TA_OPERATION": "GET",
                "TA_SRVGRP": "G1", "TA_SRVID": 1}).data["TA_PID"][0]
            assert pid > 0, pid

            r = mib_set("INA")
            assert r.data["TA_ERROR"] == [1], r.data
            # the reply means the process is gone, not merely flagged:
            # an immediate re-boot must succeed, and the old pid must
            # be dead already (the slow teardown still has seconds to
            # run when the flag flips)
            assert not os.path.exists(f"/proc/{pid}"), \
                f"pid {pid} outlived the stop reply"

            proc = run(["tmboot", "-s", "slowsvr"], env=env, cwd=dir,
                       expect=None)
            assert "1 process started." in proc.stderr, \
                proc.stdout + proc.stderr
            assert "Duplicate server" not in proc.stderr, \
                proc.stderr
        finally:
            t.tpterm()
            run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)




MT_UBB = """*RESOURCES
IPCKEY {ipckey}
MASTER tuxapp
MODEL SHM
SECURITY NONE

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}"

*GROUPS
G1 LMID=tuxapp GRPNO=1

*SERVERS
mtsvr SRVGRP=G1 SRVID=1 MIN=1 MAX=1 MINDISPATCHTHREADS=2 MAXDISPATCHTHREADS=2
"""

MT_SVR = """#include <atmi.h>
#include <stdio.h>
void PING(TPSVCINFO *svcinfo) { (void)svcinfo; tpreturn(TPSUCCESS, 0, NULL, 0, 0); }
int tpsvrinit(int argc, char **argv) { (void)argc; (void)argv; tpadvertisex("PING", PING, 0); return 0; }
void tpsvrdone(void) {
  FILE *f = fopen("svrdone.txt", "w");
  if (f != NULL) { fputs("done\\n", f); fclose(f); }
}
"""


def test_multithreaded_stop_reaches_the_main_thread():
    """A .stop won by a dispatch thread of a multithreaded server
    still brings the whole server down.

    The stop flag lives on the server object the dispatch loop checks
    at its head; a dispatch thread that wins the .stop hands the reply
    duty to the main thread and must wake it from its receive - a
    multithreaded server otherwise parks its main thread in the
    queue wait past the stop flag and outlives its shutdown (pinned on
    a customer server with MINDISPATCHTHREADS=2 that stayed up
    forever once the racing thread lost the draw). The cycle repeats:
    the race is about which thread the kernel hands the message.
    """
    with scratch("mtstop") as dir:
        (dir / "ubbconfig").write_text(MT_UBB.format(
            host=socket.gethostname(), dir=dir,
            tuxdir=os.environ["TUXDIR"],
            ipckey=33769 + os.getpid() % 1000))
        (dir / "mtsvr.c").write_text(MT_SVR)
        env = {"APPDIR": str(dir), "CC": "gcc"}
        run(["buildserver", "-t", "-o", dir / "mtsvr", "-f", dir / "mtsvr.c",
             "-s", "PING"], env=env, cwd=dir)
        env = load_boot(dir)

        try:
            t.tpinit(None, "tpsysadm")
            for round_no in range(4):
                r = mib_set("INA")
                assert r.data["TA_ERROR"] == [1], (round_no, r.data)
                deadline = time.time() + 20
                while True:
                    st = t.tpadmcall({
                        "TA_CLASS": "T_SERVER", "TA_OPERATION": "GET",
                        "TA_SRVGRP": "G1", "TA_SRVID": 1}).data["TA_STATE"][0]
                    if st == "INACTIVE":
                        break
                    assert time.time() < deadline, \
                        f"round {round_no}: server still {st}"
                    time.sleep(0.2)
                # the shutdown must run the server's own done path: a
                # server killed on its way out (a signal landing where
                # no handler is installed, a join abandoned) leaves no
                # tpsvrdone - the shape the install-tests mtserver row
                # pins, reproducible here through the marker file
                marker = pathlib.Path(dir) / "svrdone.txt"
                deadline = time.time() + 10
                while not marker.exists():
                    assert time.time() < deadline, \
                        f"round {round_no}: tpsvrdone marker missing"
                    time.sleep(0.1)
                marker.unlink()
                proc = run(["tmboot", "-s", "mtsvr"], env=env, cwd=dir,
                           expect=None)
                assert "1 process started." in proc.stderr, \
                    (round_no, proc.stdout + proc.stderr)
        finally:
            t.tpterm()
            run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)


if __name__ == "__main__":
    main(globals())
