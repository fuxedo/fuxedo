import atexit
import os
import socket
import subprocess
import sys
import time

import tuxedo as t

from fuxtest import is_fuxedo, main, run, scratch

UBB = """*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}
BLOCKTIME 10

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}" TLOGDEVICE="{dir}/TLOG" TLOGSIZE=100

*GROUPS
QUE LMID=tuxapp GRPNO=2 OPENINFO="TUXEDO/QM:{dir}/QUE:QSPACE" TMSNAME=TMS_QM TMSCOUNT=2

*SERVERS
TMQUEUE SRVGRP=QUE SRVID=1 CLOPT="-s QSPACE:TMQUEUE -- "
"""

QUEUES = (
    ("QFIFO", "fifo"),
    ("QLIFO", "lifo"),
    ("QPRIO", "priority"),
    ("QTOP", "priority"),
    ("QSEL", "fifo"),
    ("QDELAY", "time"),
    ("QEMPTY", "fifo"),
    ("QWAIT", "fifo"),
    ("QTX", "fifo"),
    ("QRETRY", "fifo"),
    ("QFULL", "fifo"),
    ("ERRORQ", "fifo"),
)

_state = None


def enqueue(queue, data, **ctlargs):
    ctlargs.setdefault("flags", t.TPQMSGID)
    return t.tpenqueue("QSPACE", queue, t.TPQCTL(**ctlargs), data)


def dequeue(queue, **ctlargs):
    return t.tpdequeue("QSPACE", queue, t.TPQCTL(**ctlargs))


def empty(queue):
    try:
        dequeue(queue)
    except t.QmException as e:
        assert e.code == t.QMENOMSG, e.code
    else:
        raise AssertionError("queue %s unexpectedly returned a message" % queue)


def stop_domain():
    global _state
    if _state is None:
        return
    state, _state = _state, None
    subprocess.run(["tmshutdown", "-y"], cwd=state["dir"], env=state["env"],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   timeout=60)
    if not is_fuxedo():
        for option in ("-S", "-M"):
            subprocess.run(["ipcrm", option, str(state["qipckey"])],
                           stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
    state["scratch"].__exit__(None, None, None)


def domain():
    global _state
    if _state is not None:
        return _state

    holder = scratch("qconditions")
    directory = holder.__enter__()
    qipckey = 61000 + os.getpid() % 1000
    (directory / "ubbconfig").write_text(UBB.format(
        ipckey=55000 + os.getpid() % 1000, host=socket.gethostname(),
        dir=directory, tuxdir=os.environ["TUXDIR"]))
    env = dict(os.environ, TUXCONFIG=str(directory / "tuxconfig"),
               QMCONFIG=str(directory / "QUE"))
    _state = {"scratch": holder, "dir": directory, "env": env,
              "qipckey": qipckey}
    atexit.register(stop_domain)
    run(["tmipcrm", "-y"], env=env, cwd=directory, expect=-1)
    if not is_fuxedo():
        for option in ("-S", "-M"):
            subprocess.run(["ipcrm", option, str(qipckey)],
                           stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
    script = [
        "crdl %s 0 5000" % (directory / "QUE"),
        "qspacecreate QSPACE %d 500 30 20 20 10 ERRORQ n 16" % qipckey,
        "qopen QSPACE",
    ]
    for name, order in QUEUES:
        outoforder = "top,msgid" if name == "QTOP" else "none"
        retries = {"QTX": 3, "QRETRY": 2}.get(name, 0)
        delay = 1 if name == "QRETRY" else 0
        script.append("qcreate %s %s %s %d %d 100%% 0%% none" %
                      (name, order, outoforder, retries, delay))
    script.append("quit")
    queues = run(["qmadmin"], input="\n".join(script) + "\n",
                 env=env, cwd=directory)
    run(["tmloadcf", "-y", directory / "ubbconfig"], env=env, cwd=directory)
    log = run(["tmadmin"], input="crdl -b 500 -z %s\ncrlog -m tuxapp\nquit\n" %
              (directory / "TLOG"), env=env, cwd=directory)
    tlog = directory / "TLOG"
    assert tlog.is_file() if is_fuxedo() else tlog.exists(), \
        (log.stdout, log.stderr)
    os.environ["TUXCONFIG"] = str(directory / "tuxconfig")
    boot = run(["tmboot", "-y"], env=env, cwd=directory, expect=None)
    if boot.returncode != 0:
        logs = "\n".join(path.read_text() for path in directory.glob("ULOG.*"))
        raise AssertionError((boot.stdout, boot.stderr, log.stdout,
                              log.stderr, logs))

    deadline = time.monotonic() + 60
    while True:
        try:
            empty("QEMPTY")
            break
        except t.XatmiException:
            pass
        if time.monotonic() >= deadline:
            logs = "\n".join(path.read_text()
                             for path in directory.glob("ULOG.*"))
            raise AssertionError(("TMQUEUE did not advertise", queues.stdout,
                                  queues.stderr, logs))
        time.sleep(0.2)

    return _state


def test_01_queue_ordering():
    domain()
    for value in ("first", "second", "third"):
        enqueue("QFIFO", value)
    assert [dequeue("QFIFO")[1] for _ in range(3)] == [
        "first", "second", "third"]

    for value in ("first", "second", "third"):
        enqueue("QLIFO", value)
    assert [dequeue("QLIFO")[1] for _ in range(3)] == [
        "third", "second", "first"]

    enqueue("QPRIO", "low", flags=t.TPQMSGID | t.TPQPRIORITY, priority=90)
    enqueue("QPRIO", "normal")
    enqueue("QPRIO", "high", flags=t.TPQMSGID | t.TPQPRIORITY, priority=10)
    assert [dequeue("QPRIO")[1] for _ in range(3)] == [
        "low", "normal", "high"]

    enqueue("QTOP", "first")
    enqueue("QTOP", "second")
    enqueue("QTOP", "urgent", flags=t.TPQMSGID | t.TPQTOP)
    assert [dequeue("QTOP")[1] for _ in range(3)] == [
        "urgent", "first", "second"]


def test_02_selection_and_peek():
    domain()
    enqueue("QSEL", "before")
    selected = enqueue("QSEL", "selected", flags=t.TPQMSGID | t.TPQCORRID,
                       corrid="request-7")
    after = enqueue("QSEL", "after")

    ctl, data = dequeue("QSEL", flags=t.TPQGETBYCORRID | t.TPQPEEK,
                        corrid="request-7")
    assert data == "selected"
    ctl, data = dequeue("QSEL", flags=t.TPQGETBYMSGID,
                        msgid=selected.msgid)
    assert data == "selected" and ctl.msgid == selected.msgid

    ctl, data = dequeue("QSEL", flags=t.TPQGETBYMSGID | t.TPQPEEK,
                        msgid=after.msgid)
    assert data == "after"
    ctl, data = dequeue("QSEL", flags=t.TPQGETBYMSGID, msgid=after.msgid)
    assert data == "after"

    assert dequeue("QSEL")[1] == "before"
    empty("QSEL")


def test_03_availability_and_errors():
    domain()
    empty("QEMPTY")
    enqueue("QDELAY", "later", flags=t.TPQMSGID | t.TPQTIME_REL, deq_time=2)
    empty("QDELAY")
    time.sleep(2.1)
    assert dequeue("QDELAY")[1] == "later"

    now = int(time.time())
    enqueue("QDELAY", "newer", flags=t.TPQMSGID | t.TPQTIME_ABS,
            deq_time=now)
    enqueue("QDELAY", "older", flags=t.TPQMSGID | t.TPQTIME_ABS,
            deq_time=now - 1)
    assert dequeue("QDELAY")[1] == "older"
    assert dequeue("QDELAY")[1] == "newer"

    try:
        dequeue("QEMPTY", flags=t.TPQGETBYMSGID, msgid="not-a-message-id")
    except t.QmException as e:
        assert e.code == t.QMENOMSG, e.code
    else:
        raise AssertionError("an unmatched message id returned a message")

    try:
        dequeue("NO_SUCH_QUEUE")
    except t.QmException as e:
        assert e.code == t.QMEBADQUEUE, e.code
    else:
        raise AssertionError("a missing queue was accepted")

    try:
        enqueue("QEMPTY", "bad priority", flags=t.TPQPRIORITY, priority=101)
    except t.QmException as e:
        assert e.code == t.QMEINVAL, e.code
    else:
        raise AssertionError("an invalid priority was accepted")


def test_04_wait_for_selected_message():
    state = domain()
    child = subprocess.Popen(
        [sys.executable, "-c",
         "import time; time.sleep(1.5); import tuxedo as t; "
         "t.tpenqueue('QSPACE', 'QWAIT', t.TPQCTL(flags=t.TPQCORRID, "
         "corrid='wait-9'), 'arrived')"],
        cwd=state["dir"], env=state["env"])
    try:
        started = time.monotonic()
        ctl, data = dequeue(
            "QWAIT", flags=t.TPQGETBYCORRID | t.TPQWAIT | t.TPQTIME_REL,
            corrid="wait-9", deq_time=5)
        elapsed = time.monotonic() - started
        assert data == "arrived"
        assert elapsed < 5, elapsed
    finally:
        assert child.wait(timeout=15) == 0

    started = time.monotonic()
    try:
        dequeue("QWAIT", flags=t.TPQGETBYCORRID | t.TPQWAIT | t.TPQTIME_REL,
                corrid="absent", deq_time=2)
    except t.QmException as e:
        assert e.code == t.QMEABORTED, e.code
    else:
        raise AssertionError("queue wait did not expire")
    assert time.monotonic() - started >= 1


def test_05_transactional_visibility_and_rollback():
    domain()
    t.tpbegin(10, 0)
    enqueue("QTX", "committed-one")
    enqueue("QTX", "committed-two")
    try:
        t.tpdequeue("QSPACE", "QTX", t.TPQCTL(), t.TPNOTRAN)
    except t.QmException as e:
        assert e.code == t.QMENOMSG, e.code
    else:
        raise AssertionError("an uncommitted enqueue became visible")
    t.tpcommit()
    assert dequeue("QTX")[1] == "committed-one"
    assert dequeue("QTX")[1] == "committed-two"

    t.tpbegin(10, 0)
    enqueue("QTX", "aborted")
    t.tpabort()
    empty("QTX")

    # the staged (transactional) enqueue validates TPQPRIORITY range
    # like the direct path and the platform's tpenqueue
    t.tpbegin(10, 0)
    try:
        enqueue("QTX", "bad priority", flags=t.TPQPRIORITY, priority=101)
    except t.QmException as e:
        assert e.code == t.QMEINVAL, e.code
    else:
        raise AssertionError("an invalid priority was accepted")
    t.tpabort()
    empty("QTX")

    enqueue("QTX", "restore me")
    t.tpbegin(10, 0)
    assert dequeue("QTX")[1] == "restore me"
    t.tpabort()
    deadline = time.monotonic() + 5
    while True:
        try:
            assert dequeue("QTX")[1] == "restore me"
            break
        except t.QmException as e:
            assert e.code == t.QMENOMSG and time.monotonic() < deadline
            time.sleep(0.2)

    enqueue("QTX", "remove me")
    t.tpbegin(10, 0)
    assert dequeue("QTX")[1] == "remove me"
    t.tpcommit()
    empty("QTX")


def test_06_capacity_and_retry_exhaustion():
    domain()
    for index in range(10):
        enqueue("QFULL", "full-%d" % index)
    try:
        enqueue("QFULL", "overflow")
    except t.QmException as e:
        assert e.code == t.QMENOSPACE, e.code
    else:
        raise AssertionError("queue space accepted a message above its limit")
    try:
        t.tpenqueue("QSPACE", "QFULL", t.TPQCTL(), "blocked", t.TPNOBLOCK)
    except t.QmException as e:
        assert e.code == t.QMENOSPACE, e.code
    else:
        raise AssertionError("a full nonblocking enqueue did not fail")
    for _ in range(10):
        dequeue("QFULL")

    enqueue("QRETRY", "retry")
    for _ in range(2):
        t.tpbegin(10, 0)
        assert dequeue("QRETRY")[1] == "retry"
        t.tpabort()
        time.sleep(1.2)
        assert dequeue("QRETRY", flags=t.TPQPEEK)[1] == "retry"

    t.tpbegin(10, 0)
    assert dequeue("QRETRY")[1] == "retry"
    t.tpabort()
    time.sleep(1.2)
    empty("QRETRY")
    assert dequeue("ERRORQ")[1] == "retry"


def test_06_server_queue_counters():
    # T_SERVER GET carries TA_NUMENQUEUE/TA_NUMDEQUEUE per server (the
    # status tooling sums them into "# Calls"); pinned on 12.2.2
    domain()

    def counters():
        resp = t.tpadmcall({
            "TA_CLASS": "T_SERVER",
            "TA_OPERATION": "GET",
            "TA_STATE": "ACT",
            "TA_FLAGS": t.MIB_LOCAL,
            "TA_FILTER": [t.Fldid32(n) for n in (
                "TA_SERVERNAME", "TA_SRVID", "TA_NUMENQUEUE",
                "TA_NUMDEQUEUE")],
        }).data
        # every row carries both keys
        assert len(resp["TA_NUMENQUEUE"]) == len(resp["TA_SERVERNAME"])
        assert len(resp["TA_NUMDEQUEUE"]) == len(resp["TA_SERVERNAME"])
        row = resp["TA_SERVERNAME"].index("TMQUEUE")
        return resp["TA_NUMENQUEUE"][row], resp["TA_NUMDEQUEUE"][row]

    before = counters()
    enqueue("QFULL", "counted")
    enqueue("QFULL", "counted")
    dequeue("QFULL")
    after = counters()
    assert after[0] - before[0] == 2, (before, after)
    assert after[1] - before[1] == 1, (before, after)


if __name__ == "__main__":
    main(globals())
