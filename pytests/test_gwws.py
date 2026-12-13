"""GWWS REST gateway end to end.

Inbound: HTTP requests become tpcalls per the SALTDEPLOY REST section
(200/400/404/405/500-with-rcode-envelope status mapping). Outbound:
advertised service names become HTTP POSTs to the configured endpoint.
wsloadcf/wsunloadcf round trip the SALTCONFIG.

Fuxedo-only: the SALTCONFIG file uses the fuxedo magic+text format.
"""

import http.client
import http.server
import json
import os
import socket
import threading

import tuxedo as t

from fuxtest import is_fuxedo, main, run, scratch

UBB = """*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}
SCANUNIT 5
BLOCKTIME 30
MAXACCESSERS 30
MAXSERVERS 20
MAXSERVICES 40

*MACHINES
"{host}" LMID=tuxapp
	TUXCONFIG="{dir}/tuxconfig"
	TUXDIR="{tuxdir}"
	APPDIR="{dir}"
	ENVFILE="{dir}/envfile"

*GROUPS
G1 LMID=tuxapp GRPNO=1

*SERVERS
"svc.py" SRVGRP=G1 SRVID=1 MIN=1 MAX=1
GWWS SRVGRP=G1 SRVID=2 MIN=1 MAX=1 CLOPT="-A -- -i GW1"
"""

ENVFILE = """SALTCONFIG={dir}/saltconfig
"""


FLDS = """*base 6000
MY_NAME 1 string
MY_DEPT 2 long
MY_ARGS 3 fml32
MY_VALUE 4 string
"""

SVC_PY = """#!/usr/bin/env python3
import sys

import tuxedo as t


class Server:
    def tpsvrinit(self, argv):
        t.tpadvertise("UPPER")
        t.tpadvertise("ECHOFML")
        t.tpadvertise("FAILER")
        t.tpadvertise("ECHOS")
        return 0

    def UPPER(self, req):
        req["MY_NAME"] = [req["MY_NAME"][0].upper()]
        return t.tpreturn(t.TPSUCCESS, 0, req)

    def ECHOFML(self, req):
        req["MY_VALUE"] = ["seen"]
        return t.tpreturn(t.TPSUCCESS, 0, req)

    def FAILER(self, req):
        return t.tpreturn(t.TPFAIL, 42, req)

    def ECHOS(self, req):
        return t.tpreturn(t.TPSUCCESS, 0, req)


t.run(Server(), sys.argv)
"""

SALTDEPLOY = """<SALTDEPLOY>
<Deployment>
<WSGateway>
<GWInstance id="GW1">
<Inbound>
<HTTP>
<Network http="127.0.0.1:{port}"/>
<Service name="upper">
<Method name="POST" service="UPPER" inputbuffer="FML32"/>
<Method name="GET" service="UPPER" inputbuffer="FML32"/>
</Service>
<Service name="echofml">
<Method name="POST" service="ECHOFML" inputbuffer="FML32"/>
</Service>
<Service name="failer">
<Method name="POST" service="FAILER" inputbuffer="FML32"/>
</Service>
<Service name="echos">
<Method name="POST" service="ECHOS" inputbuffer="STRING"/>
</Service>
</HTTP>
</Inbound>
<Outbound>
<HTTP>
<Service name="EXTOUT" method="POST" address="http://127.0.0.1:{extport}/ext" outputbuffer="FML32" content-type="application/json"/>
</HTTP>
</Outbound>
</GWInstance>
</WSGateway>
</Deployment>
</SALTDEPLOY>
"""


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def http_request(port, method, path, body=None, headers=None, conn=None):
    own = conn is None
    conn = conn or http.client.HTTPConnection("127.0.0.1", port, timeout=30)
    conn.request(method, path, body=body, headers=headers or {})
    resp = conn.getresponse()
    data = resp.read()
    status = resp.status
    if own:
        conn.close()
    return status, data


def boot(dir):
    port = free_port()
    extport = free_port()
    # the in-process python client needs the same environment the
    # subprocesses get; the process environment also wins over ENVFILE
    # for fuxedo (the pytests Makefile exports its own field table
    # variables), so the field tables go here and only SALTCONFIG stays
    # in the ENVFILE
    os.environ["TUXCONFIG"] = str(dir / "tuxconfig")
    os.environ["FLDTBLDIR32"] = str(dir)
    os.environ["FIELDTBLS32"] = "gwws.flds"
    ubb = UBB.format(ipckey=63311 + os.getpid() % 300, host=socket.gethostname(),
                     dir=dir, tuxdir=os.environ["TUXDIR"])
    (dir / "ubbconfig").write_text(ubb)
    (dir / "envfile").write_text(ENVFILE.format(dir=dir))
    (dir / "gwws.flds").write_text(FLDS)
    (dir / "svc.py").write_text(SVC_PY)
    (dir / "deploy.xml").write_text(
        SALTDEPLOY.format(port=port, extport=extport))
    os.chmod(dir / "svc.py", 0o755)

    pre = {"TUXCONFIG": dir / "tuxconfig"}
    run(["tmshutdown", "-y"], env=pre, cwd=dir, expect=-1)
    run(["tmipcrm", "-y"], env=pre, cwd=dir, expect=-1)
    run(["tmloadcf", "-y", "ubbconfig"], env=pre, cwd=dir)
    env = {"TUXCONFIG": dir / "tuxconfig", "SALTCONFIG": dir / "saltconfig"}
    run(["wsloadcf", "-y", "deploy.xml"], env=env, cwd=dir)
    run(["tmboot", "-y"], env=env, cwd=dir)
    return env, port, extport


def test_gwws_inbound_rest():
    if not is_fuxedo():
        print("skipping GWWS test on non-fuxedo install")
        return
    with scratch("gwws") as dir:
        env, port, extport = boot(dir)
        try:
            # POST with a JSON body: fields map through the field table
            status, data = http_request(
                port, "POST", "/upper", json.dumps({"MY_NAME": "hello"}),
                {"Content-Type": "application/json"})
            assert status == 200, data
            assert json.loads(data) == {"MY_NAME": "HELLO"}

            # GET takes fields from the query string
            status, data = http_request(port, "GET", "/upper?MY_NAME=hi")
            assert status == 200, data
            assert json.loads(data) == {"MY_NAME": "HI"}

            # nested objects become embedded FML32 buffers
            body = json.dumps({"MY_ARGS": {"MY_DEPT": 5}})
            status, data = http_request(port, "POST", "/echofml", body,
                                        {"Content-Type": "application/json"})
            assert status == 200, data
            assert json.loads(data) == {"MY_ARGS": {"MY_DEPT": 5},
                                        "MY_VALUE": "seen"}

            # STRING inputbuffer passes the raw body through
            status, data = http_request(port, "POST", "/echos", "plain text",
                                        {"Content-Type": "text/plain"})
            assert status == 200, data
            assert data == b"plain text"

            # TPFAIL becomes 500 with the rcode/data envelope
            status, data = http_request(port, "POST", "/failer", "{}",
                                        {"Content-Type": "application/json"})
            assert status == 500, data
            assert json.loads(data) == {"rcode": 42, "data": {}}

            # unknown path, disallowed method, malformed input
            status, _ = http_request(port, "GET", "/nope")
            assert status == 404
            status, _ = http_request(port, "PUT", "/upper", "{}")
            assert status == 405
            status, _ = http_request(port, "POST", "/upper", "not json",
                                     {"Content-Type": "application/json"})
            assert status == 400
            status, _ = http_request(port, "POST", "/upper",
                                     json.dumps({"NOSUCH": 1}),
                                     {"Content-Type": "application/json"})
            assert status == 400

            # keep-alive: two requests share one connection
            conn = http.client.HTTPConnection("127.0.0.1", port, timeout=30)
            try:
                s1, d1 = http_request(port, "GET", "/upper?MY_NAME=a",
                                      conn=conn)
                s2, d2 = http_request(port, "GET", "/upper?MY_NAME=b",
                                      conn=conn)
                assert (s1, json.loads(d1)) == (200, {"MY_NAME": "A"})
                assert (s2, json.loads(d2)) == (200, {"MY_NAME": "B"})
            finally:
                conn.close()
        finally:
            t.tpterm()
            run(["tmshutdown", "-y"], env=env, cwd=dir)


def test_gwws_outbound_rest():
    if not is_fuxedo():
        print("skipping GWWS test on non-fuxedo install")
        return
    received = {}

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_POST(self):
            n = int(self.headers.get("Content-Length", 0))
            received["body"] = self.rfile.read(n)
            received["type"] = self.headers.get("Content-Type")
            out = json.dumps({"MY_DEPT": 9}).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(out)))
            self.end_headers()
            self.wfile.write(out)

        def log_message(self, *args):
            pass

    with scratch("gwwsout") as dir:
        env, port, extport = boot(dir)
        web = http.server.HTTPServer(("127.0.0.1", extport), Handler)
        thread = threading.Thread(target=web.serve_forever, daemon=True)
        thread.start()
        try:
            reply = t.tpcall("EXTOUT", {"MY_DEPT": 5})
            assert reply.data == {"MY_DEPT": [9]}, reply.data
            assert json.loads(received["body"]) == {"MY_DEPT": 5}
            assert received["type"] == "application/json"
        finally:
            t.tpterm()
            web.shutdown()
            thread.join(timeout=10)
            run(["tmshutdown", "-y"], env=env, cwd=dir)


def test_wsloadcf_roundtrip():
    if not is_fuxedo():
        print("skipping wsloadcf test on non-fuxedo install")
        return
    with scratch("wsloadcf") as dir:
        (dir / "deploy.xml").write_text(SALTDEPLOY.format(port=18080,
                                                         extport=18081))
        env = {"SALTCONFIG": dir / "saltconfig"}
        run(["wsloadcf", "-y", "deploy.xml"], env=env, cwd=dir)
        out = run(["wsunloadcf"], env=env, cwd=dir).stdout
        again = {"SALTCONFIG": dir / "saltconfig2"}
        (dir / "deploy2.xml").write_text(out)
        run(["wsloadcf", "-y", "deploy2.xml"], env=again, cwd=dir)
        assert (dir / "saltconfig").read_bytes() == \
            (dir / "saltconfig2").read_bytes()
        # syntax-only mode writes nothing
        env3 = {"SALTCONFIG": dir / "saltconfig3"}
        run(["wsloadcf", "-n", "deploy.xml"], env=env3, cwd=dir)
        assert not (dir / "saltconfig3").exists()
        # malformed input fails cleanly
        (dir / "bad.xml").write_text("<SALTDEPLOY>")
        p = run(["wsloadcf", "-y", "bad.xml"], env=env, cwd=dir, expect=1)
        assert "wsloadcf:" in p.stderr


if __name__ == "__main__":
    main(globals())
