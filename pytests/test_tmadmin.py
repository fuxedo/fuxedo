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


def test_boot_mode_and_readonly_gating():
    if not is_fuxedo():
        print("skipping tmadmin mode gating pins on this platform")
        return
    state = queues.domain()
    env, dir = state["env"], state["dir"]
    run(["tmshutdown", "-y", "-w", "5"], env=env, cwd=dir, expect=None)

    # no bulletin board: boot-mode banner, board-reading commands
    # refused, booting from inside the session attaches to the live
    # board and ungates the session
    proc = run(["tmadmin"], input="psr\nboot -y\npsr\nquit\n",
               env=env, cwd=dir)
    assert "No bulletin board exists. Entering boot mode." in proc.stderr
    assert "psr: invalid command" in proc.stdout
    assert "Attaching to active bulletin board." in proc.stdout
    assert "Prog Name" in proc.stdout  # the second psr answers

    # read-only against the live board: banner, mutations refused,
    # domain untouched
    proc = run(["tmadmin", "-r"], input="boot\nshutdown\nquit\n",
               env=env, cwd=dir)
    assert ("tmadmin: cannot become administrator, limited to "
            "read-only commands") in proc.stdout
    assert "boot: not allowed in read-only mode" in proc.stdout
    assert "shutdown: not allowed in read-only mode" in proc.stdout
    run(["pgrep", "-x", "BBL"], expect=0)
    queues.stop_domain()


def test_changetrace_shapes():
    # pinned on 12.2.2: the command lexer unquotes arguments ("10" is
    # ten), a targeted change answers one line per server, a
    # machine-wide change answers the machine line, and failures carry
    # the platform's catalog codes on stderr
    proc = tmadmin('changetrace -i "1" -g "QUE" "*:ulog:dye"')
    assert "Trace configuration of server 1 in group QUE changed" in proc.stdout

    proc = tmadmin('changetrace -m all "off"')
    assert ("Trace configuration of clients and servers changed on "
            "machine tuxapp") in proc.stdout

    # the chtr alias answers the same shapes
    proc = tmadmin('chtr -i "1" -g "QUE" "off"')
    assert "Trace configuration of server 1 in group QUE changed" in proc.stdout

    # a second positional spec is a duplicate-arguments error
    proc = tmadmin('changetrace -i "1" -g "QUE" "*:ulog:dye" extra')
    assert "TMADMIN_CAT:114: ERROR: Duplicate arguments." in proc.stderr

    proc = tmadmin("changetrace -i abc -m all")
    assert "Trace configuration" not in proc.stdout
    assert ("TMADMIN_CAT:1198: ERROR: -i option: argument must be "
            "numeric.") in proc.stderr
    assert "TMADMIN_CAT:112: ERROR: Invalid option." in proc.stderr

    proc = tmadmin('changetrace -g NOPE "off"')
    assert ("TMADMIN_CAT:164: ERROR: Invalid server group name."
            in proc.stderr)

    proc = tmadmin("changetrace")
    assert ("TMADMIN_CAT:145: ERROR: Syntax error on command line."
            in proc.stderr)
    assert ("changetrace (chtr) [-m machine] [-g groupname [-R rmid]] "
            "[-i srvid] [-s servicename] newspec") in proc.stderr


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
# TMQFORWARD holds its own idle transaction in the same group, so the
# enqueue's index is not necessarily 0: resolve every active index
proc = run(['tmadmin'], input='committrans -yes -g QUE 0\\n'
           'committrans -yes -g QUE 1\\nquit\\n',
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
# see COMMIT_SCRIPT: the group's idle transaction shares the table
proc = run(['tmadmin'], input='aborttrans -yes -g QUE 0\\n'
           'aborttrans -yes -g QUE 1\\nquit\\n',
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
    assert log.is_file(), proc.stdout + proc.stderr
    assert not any(p.name.startswith('"') for p in state["dir"].iterdir())
    queues.stop_domain()


def test_banner_file_stderr():
    # an installation-supplied $TUXDIR/udataobj/banner.txt goes to
    # stderr, the platform's banner stream; a missing file prints
    # nothing
    if not is_fuxedo():
        print("skipping banner file pin on this platform")
        return
    state = queues.domain()
    env, dir = state["env"], state["dir"]
    fake_tuxdir = dir / "fake-tuxdir"
    (fake_tuxdir / "udataobj").mkdir(parents=True)
    proc = run(["tmadmin", "-r"], input="q\n",
               env={**env, "TUXDIR": str(fake_tuxdir)}, cwd=dir)
    assert proc.stderr == "", proc.stderr
    (fake_tuxdir / "udataobj" / "banner.txt").write_text(
        "custom installation banner\n")
    proc = run(["tmadmin", "-r"], input="q\n",
               env={**env, "TUXDIR": str(fake_tuxdir)}, cwd=dir)
    assert proc.stderr == "custom installation banner\n", proc.stderr
    queues.stop_domain()


def test_transaction_resolution():
    if not is_fuxedo():
        print("skipping prepared transaction administration on this platform")
        return
    run([sys.executable, "-c", COMMIT_SCRIPT])
    run([sys.executable, "-c", ABORT_SCRIPT])


if __name__ == "__main__":
    main(globals())
