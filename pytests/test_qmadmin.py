"""qmadmin(1) CLI tests plus filesystem interop with the python module.

fuxedo-specific: Oracle qmadmin manages raw devices and cannot operate on
queue space folders. Skips (exit 0) when TUXDIR points at Oracle Tuxedo.
"""

import os
import time

import tuxedo as t

from fuxtest import is_fuxedo, main, run, scratch

if not is_fuxedo():
    print("not a fuxedo installation, skipping qmadmin tests")
    raise SystemExit(0)


def qmadmin(dir, script):
    return run(["qmadmin"], input=script,
               env={"QMCONFIG": dir / "qdevice"})


def output_lines(proc):
    lines = [line[2:] if line.startswith("> ") else line
             for line in proc.stdout.splitlines()]
    return [line for line in lines
            if line and line != "qmadmin - fuxedo queue administration"]


def test_create_open_close_delete():
    with scratch("qmadmin-space") as dir:
        device = dir / "qdevice"
        proc = qmadmin(dir, "\n".join([
            f"crdl {device} 0 5000",
            "qspacecreate QS1 42000 5000 30 20 30 20000 ERRORQ y 16",
            "qspacelist QS1",
            "ipcs QS1",
            "qopen QS1",
            "qclose",
            "qspacedelete -y QS1",
            "q",
        ]) + "\n")
        assert "Queue space QS1 created" in proc.stdout
        lines = output_lines(proc)
        assert "IPC key: 42000" in lines
        assert "Extent 0: 5000 blocks" in lines
        assert f"{'    Maximum messages:':<36}{20000:>6}{20000 * 208:>14} bytes" in lines
        assert "semaphore id: 0 (emulated)" in lines
        assert "Copyright" not in proc.stdout
        assert "Queue space QS1 deleted" in proc.stdout
        assert not (dir / "qdevice" / "QS1").exists()


def test_destroy_aliases():
    with scratch("qmadmin-destroy") as dir:
        device = dir / "qdevice"
        proc = qmadmin(dir, f"crdl {device} 0 500\nqspacecreate QS1 42000 500 10 5 5 100 ERRORQ n 16\nqcreate Q1 fifo none 0 0 100% 0% ""\nqopen QS1\nqdestroy -y Q1\nqclose\nqspacedestroy -f -y QS1\nq\n")
        assert "not found" not in proc.stdout, proc.stdout
        assert "Queue Q1 deleted" in proc.stdout, proc.stdout
        assert "Queue space QS1 deleted" in proc.stdout
        assert not (dir / "qdevice" / "QS1").exists()


def test_queue_lifecycle():
    with scratch("qmadmin-queue") as dir:
        device = dir / "qdevice"
        qmadmin(dir, f"crdl {device} 0 500\nqspacecreate QS1 42000 500 10 5 5 100 ERRORQ y 16\nqopen QS1\nqcreate Q1 priority top,msgid 1 30 100m 50m\nq\n")
        assert (dir / "qdevice" / "QS1" / "Q1" / ".meta").exists()
        proc = qmadmin(dir, "qopen QS1\nqset Q1\nqinfo\nqlist\nq\n")
        assert output_lines(proc) == [
            f"QMCONFIG={dir / 'qdevice'}",
            "Queue set to Q1",
            "Queue Q1: 0 Persistent Messages using 0 pages.",
            "                      0 Nonpersistent Messages using 0 bytes.",
            "                      0 Messages in total using 0 bytes.",
            "Messages on queue Q1:",
        ], output_lines(proc)
        proc = qmadmin(dir, "qopen QS1\nqdelete -y Q1\nqset Q1\nqinfo\nq\n")
        assert "Queue Q1 deleted" in proc.stdout
        assert "Q_CAT:1574" in proc.stdout


def test_emulated_device_commands():
    with scratch("qmadmin-dev") as dir:
        proc = qmadmin(dir, "crdl /dev/rawfs 0 80000\ncrdl /home/queues/FS 0 600\nlidl\nqprinttrans\nq\n")
        assert "Created device /dev/rawfs, offset 0, size 80000" in proc.stdout
        assert "device 1:" in proc.stdout
        assert "No transactions found" in proc.stdout


def test_device_list_persists_across_sessions():
    with scratch("qmadmin-device-persist") as dir:
        qmadmin(dir, f"crdl {dir / 'qdevice'} 0 2000\nq\n")
        proc = qmadmin(dir, "lidl\nq\n")
        assert output_lines(proc) == [
            f"QMCONFIG={dir / 'qdevice'}",
            "device 0:",
            f"        name: {dir / 'qdevice'}",
            "        start: 0",
            "        size: 2000",
        ]


def test_message_written_by_python_is_visible():
    with scratch("qmadmin-py") as dir:
        device = dir / "qdevice"
        qmadmin(dir, f"crdl {device} 0 500\nqspacecreate QS1 42000 500 10 5 5 100 ERRORQ\nqopen QS1\nqcreate Q1\nq\n")
        device = dir / "qdevice"
        os.environ["QMCONFIG"] = str(device)

        # enqueue through the python module
        t.tpenqueue("QS1", "Q1", t.TPQCTL(), {"TA_OPERATION": ["from-python"]})

        queue = device / "QS1" / "Q1"
        messages = [f for f in queue.iterdir() if not f.name.startswith(".")]
        assert len(messages) == 1

        saved = (queue / messages[0].name).read_bytes()
        proc = qmadmin(dir, "qopen QS1\nqset Q1\nqscan\nqlist\nqprint {id}\nqdeletemsg -y {id}\nqscan\nqlist\nq\n".format(id=messages[0].name))
        # the stored length is the private /Q persistence image, not the
        # public wire export; the exact byte count is fuxedo-internal
        assert any(
            line.startswith(
                f"Msgid {messages[0].name}, priority 50, retrycnt 0, msglen ")
            for line in output_lines(proc))
        assert "  Delivery qos: persistent,      Reply qos: default" in output_lines(proc)
        assert "Message id: " + messages[0].name in proc.stdout
        assert "payload: " in proc.stdout
        assert "Message " + messages[0].name + " deleted" in proc.stdout

        proc = qmadmin(dir, "qopen QS1\nqset Q1\nqscan\nqlist\nq\n")
        assert "priority 50" not in proc.stdout

        # and the python module can read a message re-injected by external
        # tooling: the payload is the private persistence image, so reuse
        # the bytes tpenqueue stored instead of a public wire export
        (queue / "050.0000000000000099").write_bytes(saved)
        ctl, data = t.tpdequeue("QS1", "Q1", t.TPQCTL())
        assert data == {"TA_OPERATION": ["from-python"]}


def test_scan_filters_message_listing():
    with scratch("qmadmin-scan") as dir:
        device = dir / "qdevice"
        qmadmin(dir, f"crdl {device} 0 500\nqspacecreate QS1 42000 500 10 5 5 100 ERRORQ\nqopen QS1\nqcreate Q1\nq\n")
        os.environ["QMCONFIG"] = str(dir / "qdevice")
        t.tpenqueue("QS1", "Q1", t.TPQCTL(), "selected")
        msgid = next(f.name for f in (dir / "qdevice" / "QS1" / "Q1").iterdir()
                     if not f.name.startswith("."))

        selected = qmadmin(dir, f"qopen QS1\nqset Q1\nqscan -m {msgid}\nqlist\nq\n")
        assert msgid in selected.stdout
        missing = qmadmin(dir, f"qopen QS1\nqset Q1\nqscan -m absent\nqlist\nq\n")
        assert msgid not in missing.stdout
        reset = qmadmin(dir, "qopen QS1\nqset Q1\nqscan none\nqlist\nq\n")
        assert msgid in reset.stdout


def test_dot_prefixed_names_rejected():
    with scratch("qmadmin-dot") as dir:
        device = dir / "qdevice"
        proc = qmadmin(dir, f"crdl {device} 0 500\nqspacecreate .bad 1 1 1 1 1 1\nq\n")
        assert "QMEINVAL" in proc.stdout or "created" not in proc.stdout


def test_error_codes_match_oracle():
    # codes and wording pinned against qmadmin(1) on Oracle Tuxedo 12.2.2
    # and the admin tooling that parses its output
    with scratch("qmadmin-errors") as dir:
        device = dir / "qdevice"

        proc = qmadmin(dir, "qopen NOSUCH\nq\n")
        assert (f"Q_CAT:1241: ERROR: Failed to open queue space NOSUCH "
                f"on config {device}") in proc.stdout

        proc = qmadmin(dir, f"crdl {device} 0 500\nqspacecreate QS1 42000 500 10 5 5 100 ERRORQ y 16\n"
                            "qspacecreate QS2 42000 500 10 5 5 100 ERRORQ y 16\nq\n")
        assert "Queue space QS1 created" in proc.stdout
        assert ("Q_CAT:1473: ERROR: Queue space creation - ipckey is already "
                "used -- choose another one or check existing semaphores"
                ) in proc.stdout
        assert not (device / "QS2").exists()

        proc = qmadmin(dir, "qopen QS1\nqset NOSUCHQ\n"
                            'qcreate BAD/NAME priority none 0 0 100% 0% ""\n'
                            'qcreate .dot priority none 0 0 100% 0% ""\nq\n')
        assert proc.stdout.count("Q_CAT:1574: ERROR: Invalid queue name") == 3


def test_qspacecreate_failure_reports_1428():
    with scratch("qmadmin-1428") as dir:
        # a regular file where a directory component is expected fails
        # mkdir with ENOTDIR for any user, root included
        (dir / "blocker").write_text("not a directory")
        device = dir / "blocker" / "qdevice"
        proc = run(["qmadmin"],
                   input="qspacecreate QS3 42001 500 10 5 5 100 ERRORQ y 16\nq\n",
                   env={"QMCONFIG": device})
        assert (f"Q_CAT:1428: ERROR: Queue space creation - failed to create "
                f"table QS3.00, size 500 on config {device}") in proc.stdout
        assert "Q_CAT:1295: ERROR: Queue space creation failed" in proc.stdout
        assert not (dir / "QS3").exists()


if __name__ == "__main__":
    main(globals())


def test_command_sweep():
    # every qmadmin command must be recognized; each runs in its own
    # scratch space and process, so prompt-answer commands get "q" as
    # their answer and abort instead of blocking the sweep
    commands = [
        "help", "h", "echo", "verbose", "v",
        "qspacelist", "qspl", "ipcs", "lidl",
        "qopen", "qclose",
        "qset", "qunset", "qinfo", "qi", "qlist", "ql",
        "qcreate", "qc", "qdelete", "qdestroy",
        "qscan", "qprint", "qdeletemsg",
        "qchangeprio", "qchangequeue", "qchangetime",
        "qchangeexptime", "qchangeexp",
        "qspacechange", "qspc", "qspch",
        "qaborttrans", "qcommittrans", "qprinttrans",
        "trans", "procs", "messages", "queues",
        "name", "offset", "order", "size",
        "retries", "retrydelay", "errorq", "cmd", "ll",
    ]
    for cmd in commands:
        with scratch("qmadmin-sweep") as dir:
            qmadmin(dir, "qspacecreate QS1 42000 500 10 5 5 100 ERRORQ y 16\n"
                          "qopen QS1\nqcreate Q1 fifo none 0 0 100% 0% \"\"\nq\n")
            proc = qmadmin(dir, f"qopen QS1\n{cmd}\nq\n")
            assert f"Command {cmd} not found" not in proc.stdout, cmd
