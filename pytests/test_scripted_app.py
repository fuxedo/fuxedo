"""Scripted application scenario: real Python services, filtered MIB
replies, typed buffers and /Q, with offline checks before and after boot.
"""

import os
import socket
import time

import tuxedo as t

from fuxtest import is_fuxedo, main, run, scratch

if not is_fuxedo():
    print("not a fuxedo installation, skipping scripted application test")
    raise SystemExit(0)

UBB = """*RESOURCES
SECURITY NONE
MASTER SITE1
MODEL SHM
IPCKEY {ipckey}
SCANUNIT 5
SANITYSCAN 2
BLOCKTIME 3
MAXSERVERS 50
MAXSERVICES 100
MAXACCESSERS 100

*MACHINES
"{host}" LMID=SITE1 APPDIR="{work}:{bin}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}" TLOGDEVICE="{dir}/TLOG"

*GROUPS
GROUP1 LMID=SITE1 GRPNO=1 OPENINFO=NONE
QGROUP1 LMID=SITE1 GRPNO=2 TMSNAME=TMS_QM TMSCOUNT=2 OPENINFO="TUXEDO/QM:{dir}/QUE:QSPACE"

*SERVERS
TMQUEUE SRVGRP=QGROUP1 SRVID=10 MIN=2 MAX=2 CLOPT="-s QSPACE:TMQUEUE -- "
"upper_one.py" SRVGRP=GROUP1 SRVID=20 RQADDR=UPPERQ SECONDARYRQ=Y RESTART=Y MAXGEN=3
"upper_two.py" SRVGRP=GROUP1 SRVID=30 RESTART=Y MAXGEN=3
"field_one.py" SRVGRP=GROUP1 SRVID=40 RESTART=Y MAXGEN=3
"field_two.py" SRVGRP=GROUP1 SRVID=60 RESTART=Y MAXGEN=3
"""

SERVER = """#!/usr/bin/env python3
import sys
import tuxedo as t

class Server:
    def tpsvrinit(self, args):
        t.tpadvertise("{service}")
        if {secondary!r}:
            setattr(self, "TOUPPER_SECOND", self.TOUPPER)
            t.tpadvertisex("TOUPPER_SECOND", t.TPSECONDARYRQ)
        return 0

    def {service}(self, data):
        if {upper!r}:
            data = data.upper()
        else:
            nested = data["FIELD_FML32"][0]
            nested["SECURED_STRING"] = ["checked"]
            nested["SECURED_CARRAY"] = [b"checked"]
        return t.tpreturn(t.TPSUCCESS, 0, data)

t.run(Server(), sys.argv)
"""

FIELDS = """FIELD_SHORT 14100 short
FIELD_LONG 14101 long
FIELD_CHAR 14102 char
FIELD_FLOAT 14103 float
FIELD_DOUBLE 14104 double
FIELD_STRING 14105 string
FIELD_CARRAY 14106 carray
FIELD_FML32 14107 fml32
SECURED_STRING 14200 string
SECURED_CARRAY 14201 carray
"""


def filter_request(operation="GET"):
    return {
        "TA_CLASS": "T_SERVER",
        "TA_OPERATION": operation,
        "TA_FILTER": [t.Fldid32("TA_SERVERNAME"), t.Fldid32("TA_SRVID"),
                      t.Fldid32("TA_SRVGRP"), t.Fldid32("TA_STATE")],
    }


def server_reply():
    out = t.tpadmcall(filter_request()).data
    assert set(out) == {"TA_ERROR", "TA_MORE", "TA_OCCURS", "TA_CLASS",
                        "TA_SERVERNAME", "TA_SRVID", "TA_SRVGRP", "TA_STATE"}
    return out


def prepare(dir):
    work = dir / "work"
    bin = dir / "bin"
    work.mkdir()
    bin.mkdir()
    for filename, service, upper, secondary in (
            ("upper_one.py", "TOUPPER", True, True),
            ("upper_two.py", "TOUPPER_PY2", True, False),
            ("field_one.py", "FIELDMOD", False, False),
            ("field_two.py", "FIELDMOD_PY2", False, False)):
        path = bin / filename
        path.write_text(SERVER.format(service=service, upper=upper,
                                      secondary=secondary))
        path.chmod(0o755)
    (dir / "scriptfields").write_text(FIELDS)
    ubb = UBB.format(ipckey=68100 + os.getpid() % 500,
                     host=socket.gethostname(), dir=dir, work=work, bin=bin,
                     tuxdir=os.environ["TUXDIR"])
    (dir / "ubbconfig").write_text(ubb)
    env = {"TUXCONFIG": dir / "tuxconfig",
           "FLDTBLDIR32": os.pathsep.join(
               [str(dir), os.path.join(os.environ["TUXDIR"], "udataobj")]),
           "FIELDTBLS32": "scriptfields,tpadm,Usysfl32",
           "QMCONFIG": dir / "QUE"}
    os.environ.update({k: str(v) for k, v in env.items()})
    run(["tmloadcf", "-y", dir / "ubbconfig"], env=env, cwd=dir)
    run(["tmadmin"], env=env, cwd=dir,
        input="crdl -z %s -b 200\ncrlog -m SITE1\nq\n" % (dir / "TLOG"))
    run(["qmadmin"], env=env, cwd=dir, input=(
        "qspacecreate QSPACE 63890 400 8 10 10 100 \"\" n 16\n"
        "qcreate QNAME time none 3 5 100% 0% \"\"\nq\n"))
    return env


def test_scripted_application():
    with scratch("scripted-app") as dir:
        env = prepare(dir)

        # Offline reads contain every configured instance and no admin rows.
        offline = server_reply()
        assert set(offline["TA_SRVID"]) == {10, 11, 20, 30, 40, 60}
        assert set(offline["TA_STATE"]) == {"INACTIVE"}

        # Conversion, nested buffers and the catalog error are API contracts.
        def roundtrip(value):
            return t.tpimport(t.tpexport(value))

        assert roundtrip({"FIELD_SHORT": [32767, 32768]}) == {
            "FIELD_SHORT": [32767, -32768]}
        assert roundtrip({"FIELD_LONG": [2147483647, 2147483648]}) == {
            "FIELD_LONG": [2147483647, -2147483648]}
        assert roundtrip({"FIELD_CHAR": "ABC"}) == {"FIELD_CHAR": ["A"]}
        assert abs(roundtrip({"FIELD_FLOAT": "1.234"})["FIELD_FLOAT"][0] -
                   1.234) < 0.000001
        assert roundtrip({"FIELD_DOUBLE": [1.234, 5.678]}) == {
            "FIELD_DOUBLE": [1.234, 5.678]}
        assert roundtrip({"FIELD_STRING": b"string\x00ignored"}) == {
            "FIELD_STRING": ["string"]}
        binary = b"string\x00preserved"
        assert roundtrip({"FIELD_CARRAY": binary}) == {"FIELD_CARRAY": [binary]}
        nested = {"FIELD_FML32": {"FIELD_SHORT": 7, "FIELD_STRING": "nested"}}
        assert roundtrip(nested) == {
            "FIELD_FML32": [{"FIELD_SHORT": [7], "FIELD_STRING": ["nested"]}]}
        deep = {"FIELD_FML32": {"FIELD_FML32": [
            {"FIELD_SHORT": 0, "FIELD_STRING": "x" * 128}] * 1000}}
        assert len(roundtrip(deep)["FIELD_FML32"][0]["FIELD_FML32"]) == 1000
        assert t.Fldid32("FIELD_SHORT") == 14100
        assert t.Fmkfldid32(t.FLD_STRING, 123) == 167772283
        try:
            t.tpexport({"FIELD_UNDEFINED": "value"})
            raise AssertionError("undefined field name was accepted")
        except t.Fml32Exception as e:
            assert e.code == 5
            assert str(e) == "LIBFML_CAT:5: ERROR: Unknown field number or type"

        run(["tmboot", "-y"], env=env, cwd=dir)
        try:
            time.sleep(1)
            online = server_reply()
            assert set(online["TA_SRVID"]) == {
                0, 10, 11, 20, 30, 40, 60, 30001, 30002}

            # An update attempt cannot change a filtered view of the servers.
            try:
                t.tpcall(".TMIB", {
                    "TA_CLASS": "T_SERVER", "TA_OPERATION": "SET",
                    "TA_SRVGRP": "MISSING", "TA_SRVID": 999,
                    "TA_STATE": "ACTIVE"})
            except t.XatmiException:
                pass
            assert server_reply() == online

            # Dynamic primary and secondary advertisements are visible.
            admin = run(["tmadmin", "-r"], env=env, cwd=dir,
                        input="psr\npsc\nq\n")
            for service in ("TOUPPER", "TOUPPER_PY2", "FIELDMOD",
                            "FIELDMOD_PY2", "TOUPPER_SECOND"):
                display = service if len(service) <= 12 else service[:11] + "+"
                assert any(line.startswith(display + " ")
                           for line in admin.stdout.splitlines()), \
                    f"{service} missing from psc:\n{admin.stdout}"
            assert "#S.UPPERQ" in admin.stdout

            # Each configured Python service is advertised and callable.
            for service in ("TOUPPER", "TOUPPER_PY2", "TOUPPER_SECOND"):
                reply = t.tpcall(service, "Hello, world!")
                assert reply.data == "HELLO, WORLD!"
            for service in ("FIELDMOD", "FIELDMOD_PY2"):
                reply = t.tpcall(service, {
                    "FIELD_FML32": {"SECURED_STRING": ["secret"],
                                    "SECURED_CARRAY": [b"secret"]}})
                nested = reply.data["FIELD_FML32"][0]
                assert nested["SECURED_STRING"] == ["checked"]
                assert nested["SECURED_CARRAY"] == [b"checked"]

            try:
                t.tpcall("NO_SUCH_SERVICE", "x")
                raise AssertionError("unknown service call succeeded")
            except t.XatmiException as e:
                assert e.code == t.TPENOENT

            cd = t.tpacall(".TMIB", filter_request())
            t.tpcancel(cd)
            cd = t.tpacall(".TMIB", filter_request())
            assert t.tpgetrply(cd).data["TA_CLASS"] == ["T_SERVER"]
            try:
                t.tpgetrply(cd)
                raise AssertionError("descriptor was reused after getrply")
            except t.XatmiException:
                pass

            ctl = t.TPQCTL()
            t.tpenqueue("QSPACE", "QNAME", ctl, {"FIELD_FML32": nested})
            ctl, queued = t.tpdequeue("QSPACE", "QNAME", ctl)
            assert queued["FIELD_FML32"][0]["SECURED_STRING"] == ["checked"]
            t.tpterm()
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)

        stopped = server_reply()
        assert set(stopped["TA_SRVID"]) == {10, 11, 20, 30, 40, 60}
        assert set(stopped["TA_STATE"]) == {"INACTIVE"}


if __name__ == "__main__":
    main(globals())
