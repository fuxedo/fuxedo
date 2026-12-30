"""Admin stop of a server trapped in a crash-restart loop.

A server that boots, crashes, and is respawned by the BBL until MAXGEN
(here a watchdog thread kills each instance a second after a good
tpsvrinit, the shape of the customer's VOL_STAT run) keeps cycling
while it is being stopped. The setstate INACTIVE must win: the entry
settles INACTIVE at the next death, the BBL does not restart it, and
the call answers TAUPDATED/INACTIVE within the timeout. Before the fix
each restart reactivated the entry, the setstate waited out
TA_MIBTIMEOUT and answered TAESYSTEM/ACTIVE, and the loop ran on.
"""

import os
import socket
import time

from fuxtest import is_fuxedo, load_boot, main, run, scratch

UBB = """*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}
MAXACCESSERS 40

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}"

*GROUPS
GROUP1 LMID=tuxapp GRPNO=1

*SERVERS
crasher SRVGRP=GROUP1 SRVID=1 MIN=1 MAX=1 RESTART=Y MAXGEN=100 GRACE=3600 CLOPT="-A"
"""

CRASHER = r"""
#include <atmi.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
#include <userlog.h>

static void *watchdog(void *arg) {
  sleep(1);
  kill(getpid(), SIGKILL);
  return 0;
}

int tpsvrinit(int argc, char **argv) {
  pthread_t tid;
  pthread_create(&tid, 0, watchdog, 0);
  pthread_detach(tid);
  userlog("CRASHER_INIT");
  return 0;
}
"""


def test_setstate_inactive_wins_over_restart_loop():
    if not is_fuxedo():
        print("skipping restart-loop stop on this platform")
        return
    with scratch("restartloop") as dir:
        (dir / "crasher.c").write_text(CRASHER)
        env = dict(os.environ)
        run(["buildserver", "-o", "crasher", "-f", "crasher.c"],
            cwd=dir, env=env)
        (dir / "ubbconfig").write_text(UBB.format(
            ipckey=58000 + os.getpid() % 1000, host=socket.gethostname(),
            dir=dir, tuxdir=os.environ["TUXDIR"]))
        load_boot(dir)

        ulog = next(dir.glob("ULOG.*"))
        restarts = lambda: ulog.read_text().count("Restarting crasher")
        deadline = time.monotonic() + 30
        while restarts() < 3:
            assert time.monotonic() < deadline, "no restart loop"
            time.sleep(0.5)
        before = restarts()

        proc = run(["python3", "-c", SET_INACTIVE],
                   env={**env, "DIR": str(dir)})
        assert "SETTLED INACTIVE" in proc.stdout, proc.stdout + proc.stderr

        time.sleep(3)
        assert restarts() == before, (
            "the BBL restarted the server after the stop: %d -> %d"
            % (before, restarts()))

        # the loop stays stopped: a later boot attempt starts it again
        run(["tmboot", "-y", "-s", "crasher"], env=dict(
            os.environ, TUXCONFIG=str(dir / "tuxconfig")), cwd=dir)
        time.sleep(3)
        assert restarts() > before, "tmboot did not start the server again"


SET_INACTIVE = """
import os
import time

import tuxedo as t

os.environ["TUXCONFIG"] = os.environ["DIR"] + "/tuxconfig"
t.tpinit(None, "tpsysadm", None, None, 0)
started = time.monotonic()
cd = t.tpacall(".TMIB", {
    "TA_CLASS": "T_SERVER",
    "TA_SRVGRP": "GROUP1",
    "TA_SRVID": 1,
    "TA_OPERATION": "SET",
    "TA_STATE": "INACTIVE",
    "TA_MIBTIMEOUT": 15,
}, flags=t.TPNOTRAN | t.TPSIGRSTRT)
r = t.tpgetrply(cd, flags=t.TPSIGRSTRT)
assert r.data["TA_ERROR"] == [1], r.data
assert r.data["TA_STATE"] == ["INACTIVE"], r.data
elapsed = time.monotonic() - started
assert elapsed < 10, "setstate took %.1fs (restart loop not settling)" % elapsed
print("SETTLED INACTIVE in %.1fs" % elapsed)
"""


if __name__ == "__main__":
    main(globals())
