"""Book ch.6 flow: create TUXCONFIG from scratch via tpadmcall (pp. 82-83).

tpadmcall SET operates on the TUXCONFIG file directly, no shared
memory involved (offline mode). The suite is a blackbox: every change
is verified through tpadmcall GETs and through tmunloadcf, which prints
the text form on both platforms. Runs unmodified on fuxedo and Oracle
12.2.2.
"""

import os

import tuxedo as t

from fuxtest import is_fuxedo, main, run, scratch

# every test builds a fresh TUXCONFIG file; the platform pins the
# pathname at client-init, so the session must restart per test
REINIT_BETWEEN_TESTS = True


def test_create_tuxconfig_from_scratch():
    with scratch("tpadmcall") as dir:
        tuxconfig = dir / "tuxconfig"
        os.environ["TUXCONFIG"] = str(tuxconfig)
        assert not tuxconfig.exists()

        t.tpadmcall({
            "TA_CLASS": "T_DOMAIN",
            "TA_OPERATION": "SET",
            "TA_STATE": "NEW",
            "TA_MASTER": "tuxapp",
            "TA_MODEL": "SHM",
            "TA_IPCKEY": 32769,
        })
        assert tuxconfig.exists()

        # T_DOMAIN creation implicitly creates the T_MACHINE record
        out = t.tpadmcall({"TA_CLASS": "T_MACHINE", "TA_OPERATION": "GET"}).data
        assert out["TA_LMID"][0] == "tuxapp"
        assert out["TA_TUXCONFIG"][0] == str(tuxconfig)

        t.tpadmcall({
            "TA_CLASS": "T_GROUP",
            "TA_OPERATION": "SET",
            "TA_STATE": "NEW",
            "TA_SRVGRP": "GROUP1",
            "TA_GRPNO": 1,
            "TA_LMID": "tuxapp",
        })

        t.tpadmcall({
            "TA_CLASS": "T_SERVER",
            "TA_OPERATION": "SET",
            "TA_STATE": "NEW",
            "TA_SRVGRP": "GROUP1",
            "TA_SERVERNAME": "ping.py",
            "TA_SRVID": 1,
            "TA_MIN": 2,
            "TA_MAX": 2,
            "TA_REPLYQ": "Y",
            "TA_MAXGEN": 2,
            "TA_RESTART": "Y",
            "TA_GRACE": 0,
            "TA_RQADDR": "ping",
        })

        proc = run(["tmunloadcf"], env={"TUXCONFIG": tuxconfig})
        # both platforms print the text form; the platform pads with
        # tabs and quotes names, so match on the normalized shape
        text = proc.stdout.replace('"', '')
        text = " ".join(text.split())
        assert "*RESOURCES" in text
        assert "IPCKEY 32769" in text
        assert "*MACHINES" in text
        assert "*GROUPS" in text
        assert "GROUP1 LMID=tuxapp GRPNO=1" in text
        assert "*SERVERS" in text
        assert "ping.py SRVGRP=GROUP1 SRVID=1" in text
        assert "RQADDR=ping" in text
        assert "REPLYQ=Y" in text
        assert "MAXGEN=2" in text
        assert "RESTART=Y" in text


def test_get_and_getnext():
    with scratch("tpadmcall-get") as dir:
        tuxconfig = dir / "tuxconfig"
        os.environ["TUXCONFIG"] = str(tuxconfig)
        _populate()

        out = t.tpadmcall({
            "TA_CLASS": "T_DOMAIN", "TA_OPERATION": "GET"}).data
        assert out["TA_MASTER"][0] == "tuxapp"
        assert int(out["TA_IPCKEY"][0]) == 32769

        out = t.tpadmcall({
            "TA_CLASS": "T_GROUP", "TA_OPERATION": "GET"}).data
        assert out["TA_SRVGRP"] == ["GROUP1", "GROUP2"]

        # pinned on Oracle 12.2.2: offline MIB has no cursor, so GETNEXT
        # answers TPEMIB until a bulletin board exists; fuxedo serves the
        # file directly and allows the walk
        try:
            out = t.tpadmcall({
                "TA_CLASS": "T_SERVER", "TA_OPERATION": "GETNEXT",
                "TA_CURSOR": "0"}).data
        except t.XatmiException as e:
            assert not is_fuxedo(), e
            assert "TPEMIB" in str(e), e
            return
        assert out["TA_SERVERNAME"][0] == "one.py"
        out = t.tpadmcall({
            "TA_CLASS": "T_SERVER", "TA_OPERATION": "GETNEXT",
            "TA_CURSOR": out["TA_CURSOR"][0]}).data
        assert out["TA_SERVERNAME"][0] == "two.py"


def test_set_updates_and_invalid_deletes():
    with scratch("tpadmcall-set") as dir:
        tuxconfig = dir / "tuxconfig"
        os.environ["TUXCONFIG"] = str(tuxconfig)
        _populate()

        # pinned on Oracle 12.2.2: TA_MIN changes the instance table
        # and is rejected offline (TPEMIB); fuxedo applies it to the
        # file. TA_GRACE updates on both.
        if not is_fuxedo():
            try:
                t.tpadmcall({
                    "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET",
                    "TA_SRVGRP": "GROUP1", "TA_SRVID": 1, "TA_MIN": 5})
            except t.XatmiException as e:
                assert "TPEMIB" in str(e), e
            else:
                raise AssertionError(
                    "offline TA_MIN update must fail on the platform")
        else:
            t.tpadmcall({
                "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET",
                "TA_SRVGRP": "GROUP1", "TA_SRVID": 1, "TA_MIN": 5})
            out = t.tpadmcall({
                "TA_CLASS": "T_SERVER", "TA_OPERATION": "GET"}).data
            assert int(out["TA_MIN"][0]) == 5

        t.tpadmcall({
            "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET",
            "TA_SRVGRP": "GROUP1", "TA_SRVID": 1, "TA_GRACE": 5})
        out = t.tpadmcall({
            "TA_CLASS": "T_SERVER", "TA_OPERATION": "GET"}).data
        assert int(out["TA_GRACE"][0]) == 5

        # pinned on Oracle 12.2.2 and matched by fuxedo: invalidating a
        # group that still has servers answers TPEMIB; an empty group
        # invalidates cleanly
        try:
            t.tpadmcall({
                "TA_CLASS": "T_GROUP", "TA_OPERATION": "SET",
                "TA_SRVGRP": "GROUP1", "TA_STATE": "INV"})
        except t.XatmiException as e:
            assert "TPEMIB" in str(e), e
        else:
            raise AssertionError("INV on a busy group must fail")

        t.tpadmcall({
            "TA_CLASS": "T_GROUP", "TA_OPERATION": "SET",
            "TA_SRVGRP": "GROUP2", "TA_STATE": "INV"})
        out = t.tpadmcall({
            "TA_CLASS": "T_GROUP", "TA_OPERATION": "GET"}).data
        assert out["TA_SRVGRP"] == ["GROUP1"]


def test_offline_states_and_no_synthesized_servers():
    # pinned on Oracle 12.2.2 with the application down: the file view
    # reports INACTIVE everywhere and lists only the configured SERVERS
    # entries - no BBL/TMS rows (those appear once the domain boots)
    with scratch("tpadmcall-offline") as dir:
        tuxconfig = dir / "tuxconfig"
        os.environ["TUXCONFIG"] = str(tuxconfig)
        _populate()

        out = t.tpadmcall({"TA_CLASS": "T_MACHINE", "TA_OPERATION": "GET"}).data
        assert out["TA_STATE"] == ["INACTIVE"]
        out = t.tpadmcall({"TA_CLASS": "T_DOMAIN", "TA_OPERATION": "GET"}).data
        assert out["TA_STATE"] == ["INACTIVE"]
        out = t.tpadmcall({"TA_CLASS": "T_SERVER", "TA_OPERATION": "GET"}).data
        assert set(out["TA_SRVID"]) == {1, 2}
        assert set(out["TA_STATE"]) == {"INACTIVE"}

        for operation in ("GET", "GETNEXT"):
            # offline GETNEXT has no cursor on the platform (TPEMIB);
            # fuxedo walks the file directly
            try:
                active = t.tpadmcall({
                    "TA_CLASS": "T_SERVER", "TA_OPERATION": operation,
                    "TA_STATE": "ACT"}).data
            except t.XatmiException as e:
                assert operation == "GETNEXT" and not is_fuxedo(), e
                assert "TPEMIB" in str(e), e
                break
            assert active["TA_OCCURS"] == [0], active
            assert "TA_SRVID" not in active, active
            inactive = t.tpadmcall({
                "TA_CLASS": "T_SERVER", "TA_OPERATION": operation,
                "TA_STATE": "INA"}).data
            if operation == "GETNEXT":
                assert inactive["TA_SRVID"] == [1], inactive
                inactive = t.tpadmcall({
                    "TA_CLASS": "T_SERVER", "TA_OPERATION": operation,
                    "TA_STATE": "INA",
                    "TA_CURSOR": inactive["TA_CURSOR"][0]}).data
                assert inactive["TA_SRVID"] == [2], inactive
            else:
                assert set(inactive["TA_SRVID"]) == {1, 2}, inactive


def test_filter_and_expanded_instances():
    with scratch("tpadmcall-filter") as dir:
        tuxconfig = dir / "tuxconfig"
        os.environ["TUXCONFIG"] = str(tuxconfig)
        _populate()
        t.tpadmcall({
            "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET", "TA_STATE": "NEW",
            "TA_SRVGRP": "GROUP2", "TA_SERVERNAME": "many.py", "TA_SRVID": 10,
            "TA_MIN": 2, "TA_MAX": 4})

        request = {
            "TA_CLASS": "T_SERVER", "TA_OPERATION": "GET",
            "TA_FILTER": [t.Fldid32("TA_SERVERNAME"), t.Fldid32("TA_SRVID"),
                          t.Fldid32("TA_STATE")],
        }
        out = t.tpadmcall(request).data
        assert set(out) == {"TA_ERROR", "TA_MORE", "TA_OCCURS", "TA_CLASS",
                            "TA_SERVERNAME", "TA_SRVID", "TA_STATE"}
        assert out["TA_CLASS"] == ["T_SERVER"]
        assert out["TA_SRVID"] == [1, 2, 10, 11, 12, 13]
        assert out["TA_OCCURS"] == [6]
        assert out["TA_STATE"] == ["INACTIVE"] * 6

        # GETNEXT rejects TA_FILTER on the platform (TPEMIB), and the
        # offline file has no cursor at all, so the walk only runs on
        # fuxedo; Oracle's answer is pinned above
        if is_fuxedo():
            request = {
                "TA_CLASS": "T_SERVER", "TA_OPERATION": "GETNEXT",
                "TA_CURSOR": "0",
            }
            ids = []
            while True:
                out = t.tpadmcall(request).data
                if out["TA_OCCURS"] == [0]:
                    break
                ids.extend(out["TA_SRVID"])
                request["TA_CURSOR"] = out["TA_CURSOR"][0]
            assert ids == [1, 2, 10, 11, 12, 13]
        else:
            try:
                t.tpadmcall({
                    "TA_CLASS": "T_SERVER", "TA_OPERATION": "GETNEXT",
                    "TA_CURSOR": "0"})
            except t.XatmiException as e:
                assert "TPEMIB" in str(e), e
            else:
                raise AssertionError(
                    "offline GETNEXT must fail on the platform")


def _populate():
    t.tpadmcall({
        "TA_CLASS": "T_DOMAIN", "TA_OPERATION": "SET", "TA_STATE": "NEW",
        "TA_MASTER": "tuxapp", "TA_MODEL": "SHM", "TA_IPCKEY": 32769})
    t.tpadmcall({
        "TA_CLASS": "T_GROUP", "TA_OPERATION": "SET", "TA_STATE": "NEW",
        "TA_SRVGRP": "GROUP1", "TA_GRPNO": 1, "TA_LMID": "tuxapp"})
    t.tpadmcall({
        "TA_CLASS": "T_GROUP", "TA_OPERATION": "SET", "TA_STATE": "NEW",
        "TA_SRVGRP": "GROUP2", "TA_GRPNO": 2, "TA_LMID": "tuxapp"})
    t.tpadmcall({
        "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET", "TA_STATE": "NEW",
        "TA_SRVGRP": "GROUP1", "TA_SERVERNAME": "one.py", "TA_SRVID": 1})
    t.tpadmcall({
        "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET", "TA_STATE": "NEW",
        "TA_SRVGRP": "GROUP1", "TA_SERVERNAME": "two.py", "TA_SRVID": 2})


if __name__ == "__main__":
    main(globals())
