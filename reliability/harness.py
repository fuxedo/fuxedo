#!/usr/bin/env python3
"""Fuxedo reliability harness: Jepsen-shaped, single machine.

Workload: a queue-move invariant with a seeded nemesis killing things.

  producer -> tpenqueue("QS", "IN", opid)          (own transaction)
  PUMP svc -> begin; dequeue IN; enqueue OUT; commit/abort per payload
  checker  -> every committed op-id is in OUT exactly once

Faults: SIGKILL and SIGSTOP/SIGCONT on BBL / TMSQM / PUMP, double-taps
inside the restart window, and occasional whole-domain kills
(tmshutdown -k KILL) followed by tmboot. Convergence is driven by
retrying the drain, not by fixed sleeps.

Usage:
  python3 reliability/harness.py --minutes 10      # smoke run
  python3 reliability/harness.py --minutes 480     # overnight slice
  python3 reliability/harness.py --ops 500 --seed 42 --no-nemesis

Ctrl+C stops the nemesis, drains, checks the invariant, reports, and
shuts the domain down. Every run directory (domain, ULOG, ledger,
report.json) stays under reliability/scratch/ for postmortem.

The first run installs the current tree into reliability/scratch/install
and builds the tuxedo-python module; both are reused afterwards.
"""

import argparse
import faulthandler
import json
import os
import pathlib
import random
import signal
import subprocess
import sys
import threading
import time

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
SCRATCH = HERE / "scratch"
INSTALL = SCRATCH / "install"
PYBUILD = SCRATCH / "pybuild"

TARGETS = ["BBL", "TMSQM", "pump"]


class HarnessStop(Exception):
    pass

UBB = """*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}
SCANUNIT 2
MAXACCESSERS 30
MAXSERVERS 20
MAXSERVICES 20
MAXGTT 40

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" \
TUXDIR="{tuxdir}" TLOGDEVICE="{dir}/tlog" TLOGNAME=tlog TLOGSIZE=200

*GROUPS
G1 LMID=tuxapp GRPNO=1 OPENINFO="TUXEDO/QM:{dir}/queues:QS" \
TMSNAME=TMSQM TMSCOUNT=2

*SERVERS
pump SRVGRP=G1 SRVID=1 CLOPT="-A" MIN=1 MAX=1 RESTART=Y MAXGEN=100 GRACE=86400
"""

PUMP_C = r"""
#include <string.h>
#include <atmi.h>

void PUMP(TPSVCINFO *rqst) {
  char *data = rqst->data;
  TPQCTL ctl = {};
  long len = 256;
  char *msg = tpalloc((char *)"STRING", NULL, 256);

  if (tpbegin(30, TPNOFLAGS) == -1) {
    tpreturn(TPFAIL, 0, rqst->data, 0, 0);
  }
  if (tpdequeue((char *)"QS", (char *)"IN", &ctl, (char **)&msg, &len,
                TPNOFLAGS) == -1) {
    tpabort(TPNOFLAGS);
    strcpy(data, "EMPTY");
    tpreturn(TPSUCCESS, 0, rqst->data, (long)strlen(data) + 1, 0);
  }
  TPQCTL enq = {};
  if (tpenqueue((char *)"QS", (char *)"OUT", &enq, msg, len, TPNOFLAGS) ==
      -1) {
    tpabort(TPNOFLAGS);
    strcpy(data, "ENQFAIL");
    tpreturn(TPSUCCESS, 0, rqst->data, (long)strlen(data) + 1, 0);
  }
  if (strcmp(data, "abort") == 0) {
    if (tpabort(TPNOFLAGS) == -1) {
      strcpy(data, "ABORTFAIL");
    } else {
      strcpy(data, "ABORTED");
    }
  } else {
    if (tpcommit(TPNOFLAGS) == -1) {
      strcpy(data, "COMMITFAIL");
    } else {
      strcpy(data, "COMMITTED");
    }
  }
  tpreturn(TPSUCCESS, 0, rqst->data, (long)strlen(data) + 1, 0);
}
"""


def sh(args, **kw):
    return subprocess.run([str(a) for a in args], capture_output=True,
                          text=True, **kw)


def log(msg):
    print(f"[{time.strftime('%H:%M:%S')}] {msg}", flush=True)


def ensure_install(rebuild=False):
    """Install the current tree and build tuxedo-python once."""
    SCRATCH.mkdir(exist_ok=True)
    tuxdir = INSTALL / "usr" / "local"
    if rebuild and INSTALL.exists():
        subprocess.run(["rm", "-rf", str(INSTALL)], check=True)
    if not (tuxdir / "bin" / "tmboot").exists():
        log(f"installing tree into {INSTALL}")
        subprocess.run(["make", "install", f"DESTDIR={INSTALL}"],
                       cwd=ROOT, check=True, stdout=subprocess.DEVNULL)
    os.environ["TUXDIR"] = str(tuxdir)
    os.environ["PATH"] = f"{tuxdir / 'bin'}:{os.environ['PATH']}"
    os.environ["LD_LIBRARY_PATH"] = (f"{tuxdir / 'lib'}:"
                                     + os.environ.get("LD_LIBRARY_PATH", ""))
    udataobj = tuxdir / "udataobj"
    if udataobj.is_dir():
        os.environ["FLDTBLDIR32"] = str(udataobj)
        os.environ["FIELDTBLS32"] = "tpadm"
    pyv = f"{sys.version_info.major}{sys.version_info.minor}"
    built = list(PYBUILD.glob(f"lib.*cpython-{pyv}"))
    if not built:
        src = pathlib.Path(os.environ.get(
            "TUXEDO_PYTHON", ROOT.parent / "tuxedo-python"))
        if not (src / "setup.py").exists():
            raise SystemExit(f"tuxedo-python sources not found at {src}")
        log(f"building tuxedo-python module from {src}")
        subprocess.run([sys.executable, "setup.py", "build",
                        "--build-base", str(PYBUILD)], cwd=src, check=True,
                       stdout=subprocess.DEVNULL)
        built = list(PYBUILD.glob(f"lib.*cpython-{pyv}"))
    sys.path.insert(0, str(built[0]))
    # this process started before TUXDIR existed, so its loader never
    # saw LD_LIBRARY_PATH; load the library globally up front and the
    # module's dependency resolves against it
    import ctypes
    ctypes.CDLL(str(tuxdir / "lib" / "libfuxedo.so.0"),
                mode=ctypes.RTLD_GLOBAL)
    return tuxdir


def find_pids(name):
    pids = []
    for p in pathlib.Path("/proc").iterdir():
        if not p.name.isdigit():
            continue
        try:
            if (p / "comm").read_text().strip() == name:
                pids.append(int(p.name))
                continue
            raw = (p / "cmdline").read_bytes().split(b"\0")
            if raw and raw[0]:
                import os.path
                if os.path.basename(raw[0].decode(errors="ignore")) == name:
                    pids.append(int(p.name))
        except OSError:
            continue
    return pids


class Nemesis(threading.Thread):
    """Seeded fault injector; never touches the tuxedo module."""

    def __init__(self, rnd, interval, state, events):
        super().__init__(daemon=True)
        self.rnd = rnd
        self.interval = interval
        self.state = state
        self.events = events
        self.stop = threading.Event()
        self.stopped = {}  # pid -> SIGCONT resume time

    def resume_due(self):
        now = time.time()
        for pid, when in list(self.stopped.items()):
            if now >= when:
                try:
                    os.kill(pid, signal.SIGCONT)
                except OSError:
                    pass
                del self.stopped[pid]
                self.events.append({"t": now, "fault": "cont", "pid": pid})

    def act(self):
        now = time.time()
        roll = self.rnd.random()
        if roll < 0.04:
            self.state["phase"] = "booting"
            self.events.append({"t": now, "fault": "domain-kill"})
            sh(["tmshutdown", "-y", "-k", "KILL"])
            time.sleep(3)
            r = sh(["tmboot", "-y"])
            if r.returncode != 0:
                # stale IPC after an unclean death: one ipcrm, then boot
                # again; needing it is itself a reportable event
                self.events.append({"t": time.time(),
                                    "fault": "needed-ipcrm"})
                sh(["tmipcrm", "-y"])
                r = sh(["tmboot", "-y"])
            self.events.append({"t": time.time(), "fault": "domain-boot",
                                "rc": r.returncode})
            self.state["phase"] = "running"
            return
        target = self.rnd.choice(TARGETS)
        pids = find_pids(target)
        if not pids:
            return
        pid = self.rnd.choice(pids)
        if roll < 0.20:
            try:
                os.kill(pid, signal.SIGSTOP)
                self.stopped[pid] = now + self.rnd.uniform(3, 8)
                self.events.append({"t": now, "fault": "stop",
                                    "target": target, "pid": pid})
            except OSError:
                pass
        else:
            try:
                os.kill(pid, signal.SIGKILL)
            except OSError:
                return
            self.events.append({"t": now, "fault": "kill",
                                "target": target, "pid": pid})
            if self.rnd.random() < 0.25:
                # double-tap inside the restart window
                time.sleep(self.rnd.uniform(0.5, 2.0))
                try:
                    os.kill(pid, signal.SIGKILL)
                    self.events.append({"t": time.time(), "fault": "rekill",
                                        "target": target, "pid": pid})
                except OSError:
                    pass

    def run(self):
        while not self.stop.is_set():
            self.resume_due()
            if self.state.get("phase") == "running":
                try:
                    self.act()
                except Exception as e:  # the nemesis never dies silently
                    self.events.append({"t": time.time(),
                                        "fault": "nemesis-error",
                                        "error": str(e)})
            self.stop.wait(self.rnd.uniform(self.interval * 0.5,
                                            self.interval * 1.5))


class Sampler(threading.Thread):
    """RSS sampling of the domain processes; report-only."""

    def __init__(self, out):
        super().__init__(daemon=True)
        self.out = out
        self.stop = threading.Event()

    def run(self):
        while not self.stop.is_set():
            for name in TARGETS:
                for pid in find_pids(name):
                    try:
                        rss = 0
                        for line in (pathlib.Path("/proc") / str(pid)
                                     / "status").read_text().splitlines():
                            if line.startswith("VmRSS:"):
                                rss = int(line.split()[1])
                                break
                        self.out.write(json.dumps(
                            {"t": time.time(), "proc": name, "pid": pid,
                             "rss_kb": rss}) + "\n")
                        self.out.flush()
                    except OSError:
                        continue
            self.stop.wait(5)


def ipcs_counts():
    counts = {}
    for kind in ("-q", "-s", "-m"):
        r = sh(["ipcs", kind])
        counts[kind] = max(0, len(r.stdout.splitlines()) - 3)
    return counts


def boot_domain(run_dir, tuxdir):
    run_dir.mkdir(parents=True, exist_ok=True)
    (run_dir / "ipcs-before.json").write_text(json.dumps(ipcs_counts()))
    host = subprocess.run(["uname", "-n"], capture_output=True,
                          text=True).stdout.strip()
    (run_dir / "ubbconfig").write_text(UBB.format(
        ipckey=random.randint(20000, 60000), host=host, dir=run_dir,
        tuxdir=tuxdir))
    (run_dir / "pump.c").write_text(PUMP_C)
    (run_dir / "queues" / "QS" / "IN").mkdir(parents=True)
    (run_dir / "queues" / "QS" / "OUT").mkdir(parents=True)
    os.environ["TUXCONFIG"] = str(run_dir / "tuxconfig")
    os.environ["QMCONFIG"] = str(run_dir / "queues")
    for args in (["crdl", "-o", "0", "-s", "200", "tlog"],
                 ["buildserver", "-o", "pump", "-f", "pump.c", "-s", "PUMP",
                  "-r", "TUXEDO/QM"],
                 ["buildtms", "-o", "TMSQM", "-r", "TUXEDO/QM"],
                 ["tmloadcf", "-y", "ubbconfig"],
                 ["tmboot", "-y"]):
        r = sh(args, cwd=run_dir)
        if r.returncode != 0:
            raise SystemExit(f"setup failed: {args}\n{r.stdout}{r.stderr}")


def wait_servers(t, deadline_s=120):
    """Poll .TMIB until every booted server is active again."""
    end = time.time() + deadline_s
    last = None
    while time.time() < end:
        try:
            mib = t.tpcall(".TMIB", {"TA_CLASS": "T_SERVER",
                                     "TA_OPERATION": "GET"}).data
            last = mib
            names = mib.get("TA_SERVERNAME", [])
            states = mib.get("TA_STATE", [])
            active = sum(1 for s in states if "ACT" in str(s))
            if len(names) >= 4 and active == len(names):
                return True, None
        except Exception as e:
            last = {"error": repr(e)}
        time.sleep(1)
    return False, last


def pump_move(t, mode):
    r = t.tpcall("PUMP", mode)
    return r.data if isinstance(r.data, str) else str(r.data)


def drain(t, ledger, deadline_s, stop=None):
    """Move IN -> OUT until EMPTY, retrying through server deaths."""
    end = time.time() + deadline_s
    outcomes = {}
    while time.time() < end:
        if stop is not None and stop.is_set():
            raise HarnessStop
        try:
            word = pump_move(t, "commit")
            outcomes[word] = outcomes.get(word, 0) + 1
            ledger.append({"t": time.time(), "op": "pump", "result": word})
            if word == "EMPTY":
                return outcomes
        except Exception as e:
            code = getattr(e, "args", [None, type(e).__name__])[1]
            ledger.append({"t": time.time(), "op": "pump",
                           "result": f"error:{code}"})
            n = outcomes.get(f"error:{code}", 0) + 1
            outcomes[f"error:{code}"] = n
            if n == 1 or n % 25 == 0:
                log(f"drain: pump error {code} x{n}")
            time.sleep(1)
    return outcomes


def read_queue(t, qname):
    ids = []
    while True:
        try:
            _, data = t.tpdequeue("QS", qname, t.TPQCTL(), t.TPNOBLOCK)
            ids.append(data if isinstance(data, str) else str(data))
        except Exception as e:
            args = getattr(e, "args", ())
            code = args[1] if len(args) > 1 else None
            if code != t.QMENOMSG:
                ids.append(f"<dequeue-error:{code or e}>")
            break
    return ids


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--minutes", type=float, default=10)
    ap.add_argument("--ops", type=int, default=0,
                    help="stop after this many enqueued ops (default: time)")
    ap.add_argument("--seed", type=int, default=None)
    ap.add_argument("--fault-interval", type=float, default=8)
    ap.add_argument("--no-nemesis", action="store_true")
    ap.add_argument("--rebuild", action="store_true")
    args = ap.parse_args()

    seed = args.seed if args.seed is not None else int(time.time())
    rnd = random.Random(seed)
    tuxdir = ensure_install(rebuild=args.rebuild)

    import tuxedo as t

    run_dir = SCRATCH / f"run-{seed}-{int(time.time())}"
    run_dir.mkdir(parents=True, exist_ok=True)
    log(f"run dir {run_dir}, seed {seed}")

    stop = threading.Event()
    state = {"phase": "booting"}
    events = []
    ledger = []
    nemesis = Nemesis(rnd, args.fault_interval, state, events)
    rss_file = open(run_dir / "rss.jsonl", "a")
    sampler = Sampler(rss_file)

    def shutdown(signum=None, frame=None):
        stop.set()
        nemesis.stop.set()

    signal.signal(signal.SIGINT, shutdown)
    signal.signal(signal.SIGTERM, shutdown)
    faulthandler.register(signal.SIGUSR1)

    boot_domain(run_dir, tuxdir)

    t.tpinit(None)
    t.tpsblktime(5, t.TPBLK_ALL | t.TPBLK_SECOND)
    state["phase"] = "running"
    if not args.no_nemesis:
        nemesis.start()
    sampler.start()

    # hard cap: a run that wedges (for example a client blocked past its
    # blocktime while the domain is down) must not stall an overnight
    # loop; the watchdog reaps the whole process and the pass is marked
    cap_s = args.minutes * 60 + 8 * 60
    watchdog = threading.Thread(
        target=lambda: (time.sleep(cap_s), os._exit(2)), daemon=True)
    watchdog.start()

    deadline = time.time() + args.minutes * 60
    enqueued = 0
    aborted_moves = 0
    enq_errors = {"n": 0}
    heartbeat = time.time()
    try:
        while not stop.is_set() and (args.ops == 0 or enqueued < args.ops) \
                and time.time() < deadline:
            opid = f"{seed}-{enqueued}"
            try:
                t.tpenqueue("QS", "IN", t.TPQCTL(), opid)
                ledger.append({"t": time.time(), "op": "enq",
                               "opid": opid, "result": "ok"})
                enqueued += 1
            except Exception as e:
                enq_err = getattr(e, "args", e)
                ledger.append({"t": time.time(), "op": "enq", "opid": opid,
                               "result": f"error:{enq_err}"})
                if enq_errors["n"] == 0 or enq_errors["n"] % 50 == 0:
                    log(f"enqueue error x{enq_errors['n']}: {enq_err}")
                enq_errors["n"] += 1
                time.sleep(0.5)
            if time.time() - heartbeat > 30:
                log(f"heartbeat enqueued={enqueued} "
                    f"enq_errors={enq_errors['n']}")
                heartbeat = time.time()
            if enqueued % 25 == 0:
                drain(t, ledger, deadline_s=60, stop=stop)
                if rnd.random() < 0.3:
                    try:
                        pump_move(t, "abort")
                        aborted_moves += 1
                    except Exception:
                        pass
            else:
                time.sleep(0.05)
    except HarnessStop:
        log("stopped")
    finally:
        state["phase"] = "draining"
        stop.set()
        nemesis.stop.set()
        if nemesis.is_alive():
            nemesis.join(timeout=15)
        log("final drain")
        final = drain(t, ledger, deadline_s=600, stop=None)
        up, mib_probe = wait_servers(t)
        sampler.stop.set()
        sampler.join(timeout=10)
        rss_file.close()

        (run_dir / "ledger.jsonl").write_text(
            "\n".join(json.dumps(x) for x in ledger) + "\n")
        (run_dir / "faults.json").write_text(json.dumps(events, indent=1))

        out_ids = read_queue(t, "OUT")
        committed = [x["opid"] for x in ledger
                     if x["op"] == "enq" and x["result"] == "ok"]
        seen, dups = set(), set()
        for oid in out_ids:
            if oid in seen:
                dups.add(oid)
            seen.add(oid)
        lost = set(committed) - seen
        extra = seen - set(committed)
        leftover_in = read_queue(t, "IN")

        ulog_lines = sum(len(u.read_text().splitlines())
                         for u in run_dir.glob("ULOG*"))

        rss_stats = {}
        for line in (run_dir / "rss.jsonl").read_text().splitlines():
            s = json.loads(line)
            st = rss_stats.setdefault(s["proc"], {"min": None, "max": 0,
                                                  "last": 0, "n": 0})
            st["min"] = s["rss_kb"] if st["min"] is None else min(
                st["min"], s["rss_kb"])
            st["max"] = max(st["max"], s["rss_kb"])
            st["last"] = s["rss_kb"]
            st["n"] += 1

        report = {
            "seed": seed, "enqueued": enqueued,
            "aborted_moves": aborted_moves,
            "final_drain": final, "servers_up": up,
            "checker": {"committed": len(committed), "in_out": len(out_ids),
                        "lost": sorted(lost), "duplicates": sorted(dups),
                        "extra": sorted(extra),
                        "leftover_in": leftover_in},
            "faults": len(events),
            "fault_kinds": sorted({e["fault"] for e in events}),
            "needed_ipcrm": any(e["fault"] == "needed-ipcrm"
                                for e in events),
            "rss_kb": rss_stats,
            "ulog_lines": ulog_lines,
            "ipcs_delta": None,
            "mib_probe": mib_probe,
            "pass": (not lost and not dups and not extra
                     and not leftover_in
                     and final.get("EMPTY", 0) >= 1),
        }
        (run_dir / "report.json").write_text(json.dumps(report, indent=1))
        print(json.dumps(report, indent=1))
        try:
            t.tpterm()
        except Exception:
            pass
        sh(["tmshutdown", "-y"])
        for _ in range(15):
            if all(not find_pids(n) for n in TARGETS):
                break
            time.sleep(1)
        sh(["tmshutdown", "-y", "-k", "KILL"])
        for _ in range(10):
            if all(not find_pids(n) for n in TARGETS):
                break
            time.sleep(1)
        sh(["tmipcrm", "-y"])
        before = json.loads((run_dir / "ipcs-before.json").read_text())
        after = ipcs_counts()
        report["ipcs_delta"] = {k: after[k] - before[k] for k in before}
        report["ipc_leak"] = any(report["ipcs_delta"].values())
        (run_dir / "report.json").write_text(json.dumps(report, indent=1))
        # the delta is a triage signal, not a verdict: still-attached
        # 'dest' segments from earlier crashed experiments show up in
        # the after-snapshot on a well-used machine
        sys.exit(0 if report["pass"] else 1)


if __name__ == "__main__":
    main()
