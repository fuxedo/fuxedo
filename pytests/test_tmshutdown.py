"""tmshutdown output contract for the default, -w and -k paths.

Pinned against Oracle 12.2.2:
- the per-server rows and the "N process(es) stopped." count line go
  to stderr; stdout stays empty
- a default shutdown prints "shutdown succeeded" per server once the
  orderly exit completes, and tpsvrdone runs
- -w is pinned in pytests/test_stuck_shutdown.py (escalation rows,
  exit 1)
- -k TERM/-k KILL print ":  SIGTERM" / ":  SIGKILL"; the exit code
  stays 0 either way, and a server that catches or ignores the signal
  is left running (a caught SIGTERM breaks a service loop but is not
  a shutdown request - nothing was queued for the runtime)
"""

import os
import socket
import subprocess
import time

import itertools
from pathlib import Path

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
quitsrv SRVGRP=GROUP1 SRVID=1 MIN=1 MAX=1 CLOPT="-A"
loopsvr SRVGRP=GROUP1 SRVID=2 MIN=1 MAX=1 CLOPT="-A"

*SERVICES
PING
SIG_LOOP
"""

QUITSVR = r"""
#include <atmi.h>
#include <string.h>
#include <userlog.h>

void PING(TPSVCINFO *info) { tpreturn(TPSUCCESS, 0, NULL, 0, 0); }

int tpsvrinit(int argc, char **argv) {
  if (tpadvertise("PING", PING) == -1) return -1;
  return 0;
}
void tpsvrdone() { userlog("QUITSVR_TPSVRDONE"); }
"""

LOOPSRV = r"""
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
void tpsvrdone() { userlog("LOOPSRV_TPSVRDONE"); }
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


def boot(dir):
    ubb = UBB.format(ipckey=58111 + next(_KEYS) % 400,
                     host=socket.gethostname(), dir=dir,
                     tuxdir=os.environ["TUXDIR"])
    (dir / "ubbconfig").write_text(ubb)
    return load_boot(dir, {"FLDTBLDIR32": os.path.join(
        os.environ["TUXDIR"], "udataobj"), "FIELDTBLS32": "tpadm"})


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


def busy_call(dir, env, service):
    # tmboot returns before the servers advertise; poll like a client
    deadline = time.time() + 20
    dumped = False
    while True:
        proc = run([str(dir / "onecall"), service], env=env, cwd=dir,
                   expect=None)
        if proc.returncode == 0:
            return
        if not dumped:
            dumped = True
            e2 = {**os.environ, **{k: str(v) for k, v in env.items()}}
            st = subprocess.run(
                ["bash", "-c",
                 "echo psr:; echo psr | tmadmin 2>&1 | tail -4; "
                 "echo psc:; echo psc | tmadmin 2>&1 | grep -iE 'sig_loop|ping'"],
                cwd=dir, env=e2, capture_output=True, text=True)
            print("FIRST-FAIL STATE:\n%s" % st.stdout, flush=True)
        if time.time() >= deadline:
            e2 = {**os.environ, **{k: str(v) for k, v in env.items()}}
            st = subprocess.run(
                ["bash", "-c",
                 "echo psr:; echo psr | tmadmin 2>&1 | tail -5; "
                 "echo psc:; echo psc | tmadmin 2>&1 | grep -iE 'sig_loop|ping'; "
                 "tail -3 ULOG.* 2>/dev/null"],
                cwd=dir, env=e2, capture_output=True, text=True)
            raise AssertionError("service %s did not come up: %s\n%s"
                                 % (service, proc.stdout, st.stdout))
        time.sleep(0.5)


def ulog_text(dir):
    text = ""
    for f in sorted(dir.glob("ULOG.*")):
        text += f.read_text(errors="replace")
    return text


def server_up(dir, env, name):
    # match within this scratch domain only: same-named servers from
    # other suites must not satisfy the check
    proc = subprocess.run(["pgrep", "-x", name], cwd=dir, capture_output=True,
                          text=True)
    for line in proc.stdout.splitlines():
        pid = line.strip()
        if not pid:
            continue
        try:
            if os.readlink("/proc/%s/cwd" % pid) == str(dir):
                return True
        except OSError:
            continue
    return False


def wait_gone(dir, name, timeout_s=10):
    # a SIGKILLed server shows as a zombie until the BBL reaps it
    deadline = time.time() + timeout_s
    while time.time() < deadline:
        if not server_up(dir, env=None, name=name):
            return True
        time.sleep(0.5)
    return not server_up(dir, env=None, name=name)


def test_default_full_shutdown_succeeds_with_count_line():
    with scratch("tmshutdef") as dir:
        compile_tool(dir, "buildserver", QUITSVR, "quitsrv", services=("PING",))
        compile_tool(dir, "buildserver", LOOPSRV, "loopsvr", services=("SIG_LOOP", "PING"))
        env = boot(dir)
        proc = run(["tmshutdown", "-y"], env=env, cwd=dir)
        out = proc.stdout + proc.stderr
        assert "Server Id = 1" in out and "shutdown succeeded" in out, out
        assert "Server Id = 2" in out, out
        # BBL stops last and counts too
        assert "Server Id = 0" in out, out
        # the count line matches the platform shape
        assert "3 processes stopped." in out, out
        assert proc.returncode == 0
        # orderly exits ran tpsvrdone on both servers
        text = ulog_text(dir)
        assert "QUITSVR_TPSVRDONE" in text, text[-1500:]
        assert "LOOPSRV_TPSVRDONE" in text, text[-1500:]


def test_k_term_stops_idle_server_gracefully():
    with scratch("tmshutkterm") as dir:
        compile_tool(dir, "buildserver", QUITSVR, "quitsrv", services=("PING",))
        compile_tool(dir, "buildserver", LOOPSRV, "loopsvr", services=("SIG_LOOP", "PING"))
        env = boot(dir)
        try:
            proc = run(["tmshutdown", "-k", "TERM", "-s", "quitsrv", "-y"],
                       env=env, cwd=dir)
            out = proc.stdout + proc.stderr
            assert ":  SIGTERM" in out or ":	SIGTERM" in out, out
            assert "1 process stopped." in out, out
            assert proc.returncode == 0
            assert not server_up(dir, env, "quitsrv")
            assert "QUITSVR_TPSVRDONE" in ulog_text(dir)
        finally:
            # bounded cleanup only: -k KILL never waits on a reply, and
            # tmipcrm mops the board up if an escalated shutdown left it
            run(["tmshutdown", "-k", "KILL", "-y"], env=env, cwd=dir,
                expect=None)
            run(["tmipcrm", "-y"], env=env, cwd=dir, expect=None)


def test_k_kill_stops_busy_server_without_term():
    with scratch("tmshutkkill") as dir:
        compile_tool(dir, "buildserver", QUITSVR, "quitsrv", services=("PING",))
        compile_tool(dir, "buildserver", LOOPSRV, "loopsvr", services=("SIG_LOOP", "PING"))
        compile_tool(dir, "buildclient", ONECALL, "onecall")
        env = boot(dir)
        try:
            busy_call(dir, env, "SIG_LOOP")
            time.sleep(1)
            proc = run(["tmshutdown", "-k", "KILL", "-s", "loopsvr", "-y"],
                       env=env, cwd=dir)
            out = proc.stdout + proc.stderr
            assert ":  SIGKILL" in out or ":	SIGKILL" in out, out
            assert "1 process stopped." in out, out
            assert proc.returncode == 0
            assert wait_gone(dir, "loopsvr")
            # no SIGTERM preceded the kill: the loop never unwound
            assert "SIG_LOOP leaving on SIGTERM" not in ulog_text(dir)
        finally:
            # bounded cleanup only: -k KILL never waits on a reply, and
            # tmipcrm mops the board up if an escalated shutdown left it
            run(["tmshutdown", "-k", "KILL", "-y"], env=env, cwd=dir,
                expect=None)
            run(["tmipcrm", "-y"], env=env, cwd=dir, expect=None)


def test_k_term_stops_idle_server_gracefully():
    """-k TERM on an idle server: the platform's default applies, the
    orderly shutdown runs (tpsvrdone), the result word and count line
    print, exit code 0."""
    with scratch("tmshutktermidle") as dir:
        compile_tool(dir, "buildserver", QUITSVR, "quitsrv", services=("PING",))
        compile_tool(dir, "buildserver", LOOPSRV, "loopsvr", services=("SIG_LOOP", "PING"))
        env = boot(dir)
        try:
            proc = run(["tmshutdown", "-k", "TERM", "-s", "quitsrv", "-y"],
                       env=env, cwd=dir)
            out = proc.stdout + proc.stderr
            assert ":  SIGTERM" in out or ":	SIGTERM" in out, out
            assert "1 process stopped." in out, out
            assert proc.returncode == 0
            assert not server_up(dir, env, "quitsrv")
            assert "QUITSVR_TPSVRDONE" in ulog_text(dir)
        finally:
            run(["tmshutdown", "-k", "KILL", "-y"], env=env, cwd=dir,
                expect=None)
            run(["tmipcrm", "-y"], env=env, cwd=dir, expect=None)


def test_maxservers_bounds_the_instance_table_tail_clipped():
    """The BBL takes one of the MAXSERVERS slots and the excess server
    entries drop from the tail at boot (pinned on 12.2.2: MAXSERVERS=8
    with ten configured entries boots the first seven plus the BBL);
    the saved configuration keeps every entry, and the load warns about
    the overflow."""
    with scratch("maxsrvclip") as dir:
        compile_tool(dir, "buildserver", QUITSVR, "stubborn",
                     services=("PING",))
        servers = "\n".join(
            'stubborn SRVGRP=GROUP1 SRVID=%d MIN=1 MAX=1 CLOPT="-A"'
            % (100 + i) for i in range(10))
        ubb = UBB.replace("IPCKEY {ipckey}", "IPCKEY {ipckey}\nMAXSERVERS 8")
        ubb = ubb.format(ipckey=58111 + next(_KEYS) % 400,
                         host=socket.gethostname(), dir=dir,
                         tuxdir=os.environ["TUXDIR"])
        ubb = ubb.replace(
            'quitsrv SRVGRP=GROUP1 SRVID=1 MIN=1 MAX=1 CLOPT="-A"\n'
            'loopsvr SRVGRP=GROUP1 SRVID=2 MIN=1 MAX=1 CLOPT="-A"',
            servers)
        (dir / "ubbconfig").write_text(ubb)
        env = load_boot(dir, {"FLDTBLDIR32": os.path.join(
            os.environ["TUXDIR"], "udataobj"), "FIELDTBLS32": "tpadm"},
            boot=False)
        proc = run(["tmloadcf", "-y", "ubbconfig"], env=env, cwd=dir,
                   expect=None)
        assert proc.returncode == 0, proc.stderr
        if (Path(os.environ["TUXDIR"]) / "lib" / "libfuxedo.so").exists():
            # fuxedo warns about the overflow at load; the platform
            # stays silent and only reports the dropped entries at boot
            # (pinned on 12.2.2)
            assert "warning" in (proc.stdout + proc.stderr).lower(), \
                proc.stdout + proc.stderr
        # the dropped instances report as per-server failures and the
        # command exits 1, like the platform (pinned on 12.2.2; the
        # wording differs - a bare "Failed." there, the 1685 row here)
        boot = run(["tmboot", "-y"], env=env, cwd=dir, expect=None)
        assert boot.returncode == 1, boot.stderr
        fail_rows = sum(
            1 for l in boot.stderr.splitlines()
            if l.strip() == "Failed." or
            "server initialization failed" in l)
        assert fail_rows == 3, boot.stderr
        try:
            psr = run(["tmadmin"], input="psr\nq\n", env=env, cwd=dir,
                      expect=None)
            rows = [l for l in psr.stdout.splitlines()
                    if l.startswith("stubborn")]
            assert len(rows) == 7, psr.stdout
            ids = sorted(int(l.split()[3]) for l in rows)
            assert ids == list(range(100, 107)), ids
            # the saved configuration still carries every entry
            unload = run(["tmunloadcf"], env=env, cwd=dir)
            assert unload.stdout.count("SRVID=") == 10, unload.stdout
        finally:
            run(["tmshutdown", "-k", "KILL", "-y"], env=env, cwd=dir,
                expect=None)
            run(["tmipcrm", "-y"], env=env, cwd=dir, expect=None)


if __name__ == "__main__":
    main(globals())
