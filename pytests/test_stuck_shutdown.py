"""Shutdown of servers that never return from a service on their own.

Pinned against Oracle 12.2.2:
- tmshutdown without -w queues the shutdown request and waits
  unbounded for the server to finish its in-flight service; no
  signals are involved (a 300s service kept it waiting 302s)
- tmshutdown -w <d> prints "timeout" after <d> seconds, sends
  SIGTERM, waits another <d>, sends SIGKILL, and prints
  "SIGTERM ... SIGKILL"; either way the command exits 0 once the
  process is gone. A server that catches SIGTERM to break its loop
  (the legacy pattern) unwinds during the escalation window and
  tpsvrdone still runs
- the spare-thread pattern is the clean alternative: an idle
  dispatch context is torn down during shutdown, tpsvrthrdone()
  runs, and the application uses it to break the looping service
- the MIB T_SERVER setstate INACTIVE waits TA_MIBTIMEOUT (default
  20s) for the orderly exit; a wedged server answers TAESYSTEM with
  TA_STATE=ACTIVE and stays running - the request completes when
  the service eventually returns
"""

import os
import socket
import sys
import time

import itertools

# unique board key per boot inside one process: a
# bulletin board left behind by an escalated
# shutdown must never be reused by the next domain
_KEYS = itertools.count(os.getpid() % 997)
from fuxtest import load_boot, main, run, scratch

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
sigsrv SRVGRP=GROUP1 SRVID=1 MIN=1 MAX=1 CLOPT="-A"
sparesrv SRVGRP=GROUP1 SRVID=2 MIN=1 MAX=1 MINDISPATCHTHREADS=2 MAXDISPATCHTHREADS=2 CLOPT="-A"
ignsrv SRVGRP=GROUP1 SRVID=3 MIN=1 MAX=1 CLOPT="-A"

*SERVICES
SIG_LOOP
SPARE_LOOP
IGN_LOOP
"""

SIGSRV = r"""
#include <atmi.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <userlog.h>

static volatile int got_term = 0;
static void onterm(int s) { got_term = 1; }

void SIG_LOOP(TPSVCINFO *info) {
  signal(SIGTERM, onterm);
  got_term = 0;
  while (!got_term) usleep(20000);
  userlog("SIG_LOOP leaving on SIGTERM");
  tpreturn(TPSUCCESS, 0, NULL, 0, 0);
}

void PING(TPSVCINFO *info) { tpreturn(TPSUCCESS, 0, NULL, 0, 0); }

int tpsvrinit(int argc, char **argv) {
  if (tpadvertise("SIG_LOOP", SIG_LOOP) == -1) return -1;
  if (tpadvertise("PING", PING) == -1) return -1;
  return 0;
}
void tpsvrdone() { userlog("SIGSRV_TPSVRDONE"); }
"""

SPARESRV = r"""
#include <atmi.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <userlog.h>

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int shutting_down = 0;
static unsigned thr_done = 0;

int tpsvrthrinit(int argc, char **argv) { return 0; }

void tpsvrthrdone() {
  __sync_add_and_fetch(&thr_done, 1);
  pthread_mutex_lock(&mu);
  shutting_down = 1;
  pthread_cond_broadcast(&cv);
  pthread_mutex_unlock(&mu);
}

void SPARE_LOOP(TPSVCINFO *info) {
  pthread_mutex_lock(&mu);
  while (!shutting_down) pthread_cond_wait(&cv, &mu);
  pthread_mutex_unlock(&mu);
  userlog("SPARE_LOOP leaving, thrdone=%u", thr_done);
  tpreturn(TPSUCCESS, 0, NULL, 0, 0);
}

int tpsvrinit(int argc, char **argv) {
  if (tpadvertise("SPARE_LOOP", SPARE_LOOP) == -1) return -1;
  return 0;
}
void tpsvrdone() { userlog("SPARESRV_TPSVRDONE thrdone=%u", thr_done); }
"""

IGNSRV = r"""
#include <atmi.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include <userlog.h>

void IGN_LOOP(TPSVCINFO *info) {
  signal(SIGTERM, SIG_IGN);
  for (;;) usleep(20000);
}

int tpsvrinit(int argc, char **argv) {
  if (tpadvertise("IGN_LOOP", IGN_LOOP) == -1) return -1;
  return 0;
}
void tpsvrdone() { userlog("IGNSRV_TPSVRDONE"); }
"""

MIBSET = """
import sys
import tuxedo as t
t.tpinit(None, "tpsysadm", None, None, 0)
r = t.tpcall(".TMIB", {
    "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET",
    "TA_SRVID": %s, "TA_SRVGRP": "GROUP1", "TA_STATE": "%s",
    %s
}).data
print("TA_ERROR=%%s TA_STATE=%%s" %% (r.get("TA_ERROR", ["?"])[0],
                                     r.get("TA_STATE", ["?"])[0]))
t.tpterm()
"""

ONECALL = r"""
#include <atmi.h>
#include <stdio.h>
#include <string.h>
int main(int argc, char **argv) {
  if (tpinit((TPINIT *)0) == -1) return 1;
  char *buf = tpalloc("STRING", NULL, 16);
  strcpy(buf, "go");
  if (tpacall(argv[1], buf, 0, TPNOTRAN | TPNOREPLY) == -1) {
    printf("tpacall fail %s\n", tpstrerror(tperrno));
    return 1;
  }
  return 0;
}
"""


def compile_tool(dir, tool, src, out, services=(), extra=()):
    c = dir / (out + ".c")
    c.write_text(src)
    args = [tool, "-o", str(dir / out), "-f", str(c), *extra]
    # the platform resolves runtime tpadvertise against the buildserver
    # dispatch table: every advertised service needs its -s svc:func
    # entry even when -A later re-advertises it
    for svc in services:
        args += ["-s", "%s:%s" % (svc, svc)]
    proc = run(args, cwd=dir, expect=None)
    assert (dir / out).exists(), \
        "compile of %s produced no binary (rc=%d)\n%s\n%s" % \
        (out, proc.returncode, proc.stdout, proc.stderr)


def compile_all(dir):
    compile_tool(dir, "buildserver", SIGSRV, "sigsrv", services=("SIG_LOOP", "PING"))
    compile_tool(dir, "buildserver", SPARESRV, "sparesrv", services=("SPARE_LOOP",), extra=("-t",))
    compile_tool(dir, "buildserver", IGNSRV, "ignsrv", services=("IGN_LOOP",))
    compile_tool(dir, "buildclient", ONECALL, "onecall")


def boot(dir):
    ubb = UBB.format(ipckey=57111 + next(_KEYS) % 400,
                     host=socket.gethostname(), dir=dir,
                     tuxdir=os.environ["TUXDIR"])
    (dir / "ubbconfig").write_text(ubb)
    return load_boot(dir, {"FLDTBLDIR32": os.path.join(
        os.environ["TUXDIR"], "udataobj"), "FIELDTBLS32": "tpadm"})


def ulog_text(dir):
    text = ""
    for f in sorted(dir.glob("ULOG.*")):
        text += f.read_text(errors="replace")
    return text


def test_w_escalation_stops_signal_approach_server():
    """A looping service that catches SIGTERM unwinds during the -w
    escalation window: "timeout" then "SIGTERM ... SIGKILL" print,
    the command exits 1, the loop broke on the signal, and tpsvrdone
    still ran (no SIGKILL was needed)."""
    with scratch("sigstop") as dir:
        compile_all(dir)
        env = boot(dir)
        try:
            run([str(dir / "onecall"), "SIG_LOOP"], env=env, cwd=dir)
            time.sleep(1)

            started = time.time()
            # escalation fires, so the exit code is 1 like the platform
            proc = run(["tmshutdown", "-w", "3", "-s", "sigsrv", "-y"],
                       env=env, cwd=dir, expect=1)
            waited = time.time() - started
            out = proc.stdout + proc.stderr
            assert "timeout" in out, out
            assert "SIGTERM ... SIGKILL" in out, out
            assert waited < 15, "escalation took %.1fs" % waited

            text = ulog_text(dir)
            assert "SIG_LOOP leaving on SIGTERM" in text, text[-2000:]
            assert "SIGSRV_TPSVRDONE" in text, text[-2000:]
        finally:
            run(["tmshutdown", "-k", "KILL", "-y"], env=env, cwd=dir,
                expect=None)
            run(["tmipcrm", "-y"], env=env, cwd=dir, expect=None)


def test_spare_thread_approach_stops_via_plain_tmshutdown():
    """The correct pattern for a looping service: an idle dispatch
    context is torn down during shutdown, tpsvrthrdone() sets the
    break flag, the service returns, and the polite tmshutdown
    completes in seconds without any signal."""
    with scratch("sparestop") as dir:
        compile_all(dir)
        env = boot(dir)
        try:
            run([str(dir / "onecall"), "SPARE_LOOP"], env=env, cwd=dir)
            time.sleep(1)

            started = time.time()
            proc = run(["tmshutdown", "-s", "sparesrv", "-y"], env=env,
                       cwd=dir)
            waited = time.time() - started
            assert "shutdown succeeded" in (proc.stdout + proc.stderr)
            assert waited < 15, "tmshutdown took %.1fs" % waited

            text = ulog_text(dir)
            # the loop broke because tpsvrthrdone had already run on
            # the idle context
            assert "SPARE_LOOP leaving, thrdone=1" in text, text[-2000:]
            assert "SPARESRV_TPSVRDONE" in text, text[-2000:]
        finally:
            run(["tmshutdown", "-k", "KILL", "-y"], env=env, cwd=dir,
                expect=None)
            run(["tmipcrm", "-y"], env=env, cwd=dir, expect=None)


def test_mib_inactive_times_out_and_leaves_wedged_server_running():
    """The MIB setstate contract: an idle server stops gracefully with
    TAUPDATED/INACTIVE; a server that ignores SIGTERM and never
    returns answers TAESYSTEM with TA_STATE=ACTIVE and keeps running,
    and the pending request still completes once nothing blocks it."""
    with scratch("mibstop") as dir:
        compile_all(dir)
        env = boot(dir)
        try:
            # idle server: graceful stop, successful reply
            out = run([sys.executable, "-c", MIBSET % ("2", "INACTIVE", "")],
                      env=env, cwd=dir)
            assert "TA_ERROR=1" in out.stdout and "TA_STATE=INACTIVE" in \
                out.stdout, out.stdout
            text = ulog_text(dir)
            assert "SPARESRV_TPSVRDONE" in text, text[-2000:]

            # wedged server: timeout answer, server keeps running
            run([str(dir / "onecall"), "IGN_LOOP"], env=env, cwd=dir)
            time.sleep(1)
            started = time.time()
            out = run([sys.executable, "-c",
                       MIBSET % ("3", "INACTIVE", "'TA_MIBTIMEOUT': 3,")],
                      env=env, cwd=dir)
            waited = time.time() - started
            assert "TA_ERROR=-10" in out.stdout and "TA_STATE=ACTIVE" in \
                out.stdout, out.stdout
            assert 2 < waited < 10, "timeout answer took %.1fs" % waited

            proc = run(["bash", "-c", "ps -eo args | grep -q '[i]gnsrv'"],
                       env=env, cwd=dir, expect=None)
            assert proc.returncode == 0, "wedged server must stay running"

            # the request is still pending: SIGKILL cleanup ends it
            proc = run(["tmshutdown", "-w", "2", "-s", "ignsrv", "-y"],
                       env=env, cwd=dir, expect=1)
            assert "SIGTERM ... SIGKILL" in (proc.stdout + proc.stderr)
        finally:
            run(["tmshutdown", "-k", "KILL", "-y"], env=env, cwd=dir,
                expect=None)
            run(["tmipcrm", "-y"], env=env, cwd=dir, expect=None)


def test_k_term_caught_by_busy_server_leaves_it_running():
    """Pinned on 12.2.2: -k TERM only sends the signal. A server busy
    in a loop that catches SIGTERM breaks the loop and keeps serving;
    the result word and the count line print anyway, exit code 0."""
    with scratch("ktermcatch") as dir:
        compile_tool(dir, "buildserver", SIGSRV, "sigsrv", services=("SIG_LOOP", "PING"))
        compile_all(dir)
        env = boot(dir)
        try:
            run([str(dir / "onecall"), "SIG_LOOP"], env=env, cwd=dir)
            time.sleep(1)
            proc = run(["tmshutdown", "-k", "TERM", "-s", "sigsrv", "-y"],
                       env=env, cwd=dir)
            out = proc.stdout + proc.stderr
            assert ":  SIGTERM" in out or ":	SIGTERM" in out, out
            assert "1 process stopped." in out, out
            assert proc.returncode == 0
            # the loop broke on the signal, but the server keeps running
            # and the service stays advertised
            assert "SIG_LOOP leaving on SIGTERM" in ulog_text(dir)
            psr = run(["tmadmin"], input="psr\nq\n", env=env, cwd=dir,
                      expect=None)
            assert "sigsrv" in psr.stdout, psr.stdout
            psc = run(["tmadmin"], input="psc\nq\n", env=env, cwd=dir,
                      expect=None)
            assert "SIG_LOOP" in psc.stdout, psc.stdout
        finally:
            run(["tmshutdown", "-k", "KILL", "-y"], env=env, cwd=dir,
                expect=None)
            run(["tmipcrm", "-y"], env=env, cwd=dir, expect=None)


if __name__ == "__main__":
    main(globals())
