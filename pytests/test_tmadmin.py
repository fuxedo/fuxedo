import sys

import tuxedo as t

from fuxtest import is_fuxedo, main, run
import test_qconditions as queues


def tmadmin(script, config=False):
    state = queues.domain()
    args = ["tmadmin"]
    if config:
        args.append("-c")
    return run(args, input=script + "\nquit\n", env=state["env"],
               cwd=state["dir"])


def test_zz_inlog():
    run([sys.executable, "-c", "import test_tmadmin as m; m.inlog_body()"])


def inlog_body():
    state = queues.domain()
    t.tpterm()
    run(["tmshutdown", "-y", "-w", "5"], env=state["env"], cwd=state["dir"],
        expect=None)
    proc = run(["tmadmin"], input="inlog -yes -m tuxapp\nquit\n",
               env=state["env"], cwd=state["dir"])
    assert "ERROR" not in proc.stderr, proc.stdout + proc.stderr
    queues.stop_domain()


def test_zz_log_lifecycle():
    run([sys.executable, "-c", "import test_tmadmin as m; m.log_body()"])


def log_body():
    state = queues.domain()
    log = state["dir"] / "TLOG"
    proc = tmadmin(f"lidl -z {log}\nindl -yes -z {log} 0\n"
                   f"dsdl -yes -z {log} 0\n",
                   config=True)
    errors = [line for line in proc.stderr.splitlines()
              if "ERROR" in line and "TMADMIN_CAT:516" not in line]
    assert not errors, proc.stdout + proc.stderr
    queues.stop_domain()


def test_session_defaults_and_modes():
    proc = tmadmin(
        "default -g QUE -i 1\ndefault\npsr\npsc\n"
        "default -q 00002.00001\npq\n"
        "default -g * -i * -q *\necho on\nverbose on\n")
    assert ("Group: QUE, server id: 1" in proc.stdout or
            "Group Name: QUE" in proc.stdout)
    server = proc.stdout.split("psc", 1)[0]
    assert "TMQUEUE" in server
    assert "BBL" not in server
    assert "QSPACE" in proc.stdout
    assert "Echo" in proc.stdout
    assert "Verbose" in proc.stdout
    queues.stop_domain()


COMMIT_SCRIPT = """
import tuxedo as t
import test_qconditions as q
from fuxtest import run

q.domain()
t.tpbegin(20, 0)
q.enqueue('QTX', 'commit-admin')
state = q._state
proc = run(['tmadmin'], input='committrans -yes -g QUE 0\\nquit\\n',
           env=state['env'], cwd=state['dir'])
assert 'Transaction 0 committed' in proc.stdout, proc.stdout + proc.stderr
assert q.dequeue('QTX')[1] == 'commit-admin'
"""


ABORT_SCRIPT = """
import tuxedo as t
import test_qconditions as q
from fuxtest import run

q.domain()
t.tpbegin(20, 0)
q.enqueue('QTX', 'abort-admin')
state = q._state
proc = run(['tmadmin'], input='aborttrans -yes -g QUE 0\\nquit\\n',
           env=state['env'], cwd=state['dir'])
assert 'Transaction 0 aborted' in proc.stdout, proc.stdout + proc.stderr
q.empty('QTX')
"""


def test_crdl_quoted_device():
    if not is_fuxedo():
        print("skipping quoted crdl on this platform")
        return
    state = queues.domain()
    log = state["dir"] / "quoted-tlog"
    proc = run(["tmadmin"],
               input=f'crdl -z "{log}" -b 50\ncrlog -m "tuxapp"\nquit\n',
               env=state["env"], cwd=state["dir"])
    assert (log / ".tlog").is_file(), proc.stdout + proc.stderr
    assert not any(p.name.startswith('"') for p in state["dir"].iterdir())
    queues.stop_domain()


def test_transaction_resolution():
    if not is_fuxedo():
        print("skipping prepared transaction administration on this platform")
        return
    run([sys.executable, "-c", COMMIT_SCRIPT])
    run([sys.executable, "-c", ABORT_SCRIPT])


if __name__ == "__main__":
    main(globals())
