import os
import socket
import time

import tuxedo as t

from fuxtest import load_boot, main, run, scratch

UBB = """*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}"

*GROUPS
G1 LMID=tuxapp GRPNO=1
G2 LMID=tuxapp GRPNO=2

*SERVERS
"filter_server.py" SRVGRP=G1 SRVID=1
"filter_server.py" SRVGRP=G2 SRVID=7 RQADDR=FILTERQ SEQUENCE=20

*SERVICES
PING
"""

SERVER = """#!/usr/bin/env python3
import sys
import tuxedo as t

class Server:
    def tpsvrinit(self, args):
        t.tpadvertise("PING")
        t.tpadvertise("PONG2")
        return 0
    def PING(self, args):
        return t.tpreturn(t.TPSUCCESS, 0, "PONG")

t.run(Server(), sys.argv)
"""


def mib_get(cls, operation="GET", **filters):
    request = {"TA_CLASS": cls, "TA_OPERATION": operation}
    request.update(filters)
    return t.tpcall(".TMIB", request).data


def occurs(data):
    return int(data.get("TA_OCCURS", [0])[0])


def check_key(cls, data, key):
    if key not in data or not data[key]:
        return
    value = data[key][0]
    if key == "TA_SERVERNAME":
        value = os.path.basename(value)
    selected = mib_get(cls, **{key: value})
    assert occurs(selected) >= 1, (cls, key, value, selected)
    assert all((os.path.basename(item) if key == "TA_SERVERNAME" else item) == value
               for item in selected.get(key, [])), (cls, key, selected)


def boot_domain(dir):
    (dir / "filter_server.py").write_text(SERVER)
    os.chmod(dir / "filter_server.py", 0o755)
    (dir / "ubbconfig").write_text(UBB.format(
        ipckey=53000 + os.getpid() % 500, host=socket.gethostname(), dir=dir,
        tuxdir=os.environ["TUXDIR"]))
    env = load_boot(dir, {"FLDTBLDIR32": os.path.join(os.environ["TUXDIR"], "udataobj"),
                          "FIELDTBLS32": "tpadm,Usysfl32"})
    deadline = time.time() + 30
    while True:
        try:
            if t.tpcall("PING", "ping").data == "PONG":
                break
        except t.XatmiException:
            pass
        assert time.time() < deadline, "PING did not advertise"
        time.sleep(0.2)
    return env


def test_runtime_filter_keys():
    with scratch("mib-filter-live") as dir:
        env = boot_domain(dir)
        try:
            target = mib_get("T_SERVER", TA_SRVGRP="G2", TA_SRVID=7)
            assert occurs(target) == 1, target
            for key in ("TA_SERVERNAME", "TA_GRPNO", "TA_STATE", "TA_SEQUENCE",
                        "TA_CONV", "TA_RQADDR", "TA_LMID", "TA_PID",
                        "TA_SRVGRP", "TA_SRVID"):
                check_key("T_SERVER", target, key)
            assert occurs(mib_get("T_SERVER", TA_SRVID=999)) == 0

            for cls, keys in {
                "T_QUEUE": ("TA_SERVERNAME", "TA_STATE", "TA_LMID", "TA_SOURCE"),
                "T_SERVICE": ("TA_STATE",),
                "T_SVCGRP": ("TA_GRPNO", "TA_STATE", "TA_LMID", "TA_SVCTYPE"),
                "T_GROUP": ("TA_GRPNO", "TA_LMID", "TA_STATE", "TA_CURLMID", "TA_TMSNAME"),
                "T_MSG": ("TA_LMID", "TA_MSGID", "TA_STATE"),
            }.items():
                data = mib_get(cls)
                assert occurs(data) >= 1, (cls, data)
                for key in keys:
                    check_key(cls, data, key)

            client = mib_get("T_CLIENT", TA_PID=os.getpid())
            assert occurs(client) == 1, client
            for key in ("TA_STATE", "TA_CLTNAME", "TA_IDLETIME", "TA_LMID",
                        "TA_PID", "TA_USRNAME"):
                check_key("T_CLIENT", client, key)
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)
            # detach the in-process client so a later test in this
            # process can attach to a fresh board
            try:
                t.tpterm()
            except t.XatmiException:
                pass


def test_serverctxt_and_currservice():
    # pinned on a booted 12.2.2 domain: T_SERVERCTXT lists only
    # multithreaded servers (all fuxedo servers are single-context, so
    # the class answers zero rows), and T_SERVER reports TA_CURRSERVICE
    # only with MIB_LOCAL - without the flag the field is omitted
    with scratch("mib-serverctxt-live") as dir:
        env = boot_domain(dir)
        try:
            plain = mib_get("T_SERVER")
            assert occurs(plain) >= 2, plain
            assert "TA_CURRSERVICE" not in plain

            local = mib_get("T_SERVER", TA_FLAGS=t.MIB_LOCAL)
            assert occurs(local) == occurs(plain)
            assert "TA_CURRSERVICE" in local
            assert all(isinstance(v, str) for v in local["TA_CURRSERVICE"])

            ctxt = mib_get("T_SERVERCTXT")
            assert ctxt["TA_ERROR"] == [0], ctxt
            assert occurs(ctxt) == 0, ctxt
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)
            try:
                t.tpterm()
            except t.XatmiException:
                pass


def test_svcgrp_servicename_filter():
    # pinned on a booted 12.2.2 domain: T_SVCGRP GET honors
    # TA_SERVICENAME, narrowing to the rows of that advertisement; a
    # name nobody advertises answers zero rows, not an error. Guards
    # the CACHEMGM_NOTIFY provider-count walk (an unfiltered answer
    # there listed the BBL and looped restarting server 0 group 0)
    with scratch("mib-svcgrp-filter") as dir:
        env = boot_domain(dir)
        try:
            all_rows = mib_get("T_SVCGRP")
            # the platform's unfiltered answer carries only application
            # services; fuxedo also lists its admin advertisements
            assert occurs(all_rows) >= 4, all_rows

            for name in ("PING", "PONG2"):
                selected = mib_get("T_SVCGRP", TA_SERVICENAME=name)
                assert occurs(selected) == 2, (name, selected)
                assert all(n == name for n in selected["TA_SERVICENAME"])
                assert set(selected["TA_SRVID"]) == {1, 7}, selected
                assert set(selected["TA_SRVGRP"]) == {"G1", "G2"}, selected

            none = mib_get("T_SVCGRP", TA_SERVICENAME="NO_SUCH_SVC")
            assert occurs(none) == 0, none
            assert none["TA_ERROR"] == [0], none
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)
            try:
                t.tpterm()
            except t.XatmiException:
                pass


def records(page):
    out = []
    for index in range(occurs(page)):
        row = {}
        for key, values in page.items():
            if key in ("TA_OCCURS", "TA_MORE", "TA_CURSOR", "TA_ERROR"):
                continue
            row[key] = [values[index] if len(values) > 1 else values[0]]
        out.append(row)
    return out


def next_rows(cls, **filters):
    request = {"TA_CLASS": cls, "TA_OPERATION": "GET",
               "TA_STATE": "INA", **filters}
    try:
        reply = t.tpadmcall(request)
        initial = reply.data
        more = int(initial.get("TA_MORE", [0])[0])
        if reply.rval == 0 and not more:
            return records(initial)
    except t.XatmiException:
        pass

    out = t.tpcall(".TMIB", request).data
    rows = []
    while True:
        rows.extend(records(out))
        if not int(out.get("TA_MORE", [0])[0]):
            return rows
        cursor = out["TA_CURSOR"][0]
        out = t.tpcall(".TMIB", {
            "TA_CLASS": cls, "TA_OPERATION": "GETNEXT", "TA_STATE": "INA",
            "TA_CURSOR": cursor, **filters}).data


def test_offline_filter_keys():
    with scratch("mib-filter-offline") as dir:
        ubb = UBB.format(
            ipckey=54000 + os.getpid() % 500, host=socket.gethostname(), dir=dir,
            tuxdir=os.environ["TUXDIR"])
        ubb = ubb.replace('"filter_server.py" SRVGRP=G1 SRVID=1\n',
                          '"filter_server.py" SRVGRP=G1 SRVID=1 MIN=1 MAX=30\n')
        (dir / "ubbconfig").write_text(ubb)
        env = {"TUXCONFIG": dir / "tuxconfig",
               "FLDTBLDIR32": os.path.join(os.environ["TUXDIR"], "udataobj"),
               "FIELDTBLS32": "tpadm,Usysfl32"}
        run(["tmipcrm", "-y"], env=env, cwd=dir, expect=-1)
        run(["tmloadcf", "-y", dir / "ubbconfig"], env=env, cwd=dir)
        os.environ["TUXCONFIG"] = str(dir / "tuxconfig")

        rows = next_rows("T_SERVER")
        assert len(rows) == 31, rows
        target = next(row for row in rows
                      if row["TA_SRVGRP"] == ["G2"] and row["TA_SRVID"] == [7])
        for key in ("TA_SERVERNAME", "TA_GRPNO", "TA_STATE", "TA_SEQUENCE",
                    "TA_CONV", "TA_RQADDR", "TA_LMID", "TA_SRVGRP", "TA_SRVID"):
            if key not in target:
                continue
            value = target[key][0]
            selected = next_rows("T_SERVER", **{key: value})
            assert len(selected) >= 1, (key, value)
            assert all(key in row and row[key] == [value]
                       for row in selected), (key, selected)
        assert next_rows("T_SERVER", TA_SRVID=999) == []

        groups = next_rows("T_GROUP")
        assert len(groups) == 2, groups
        for key in ("TA_GRPNO", "TA_LMID", "TA_STATE", "TA_CURLMID", "TA_TMSNAME"):
            if key not in groups[0]:
                continue
            value = groups[0][key][0]
            selected = next_rows("T_GROUP", **{key: value})
            assert selected and all(row[key] == [value] for row in selected)


if __name__ == "__main__":
    main(globals())
