"""A Python service with no tpsvrinit is advertised through its CLOPT -s
entry and the dynamic PY dispatch record, without any ENVFILE.
"""

import os
import socket

import tuxedo as t

from fuxtest import is_fuxedo, main, run, scratch

if not is_fuxedo():
    print("not a fuxedo installation, skipping implicit service test")
    raise SystemExit(0)

UBB = """*RESOURCES
SECURITY NONE
MASTER tuxapp
MODEL SHM
IPCKEY {ipckey}

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}"

*GROUPS
G1 LMID=tuxapp GRPNO=1

*SERVERS
"implicit.py" SRVGRP=G1 SRVID=1 CLOPT="-s IMPLICIT:PY"
"""

SERVER = """#!/usr/bin/env python3
import sys
import tuxedo as t

class Server:
    def IMPLICIT(self, data):
        return t.tpreturn(t.TPSUCCESS, 0, data.upper())

t.run(Server(), sys.argv)
"""


def test_clopt_advertises_dynamic_python_service():
    with scratch("implicit-service") as dir:
        (dir / "ubbconfig").write_text(UBB.format(
            ipckey=68611 + os.getpid() % 300, host=socket.gethostname(),
            dir=dir, tuxdir=os.environ["TUXDIR"]))
        (dir / "implicit.py").write_text(SERVER)
        (dir / "implicit.py").chmod(0o755)
        env = {"TUXCONFIG": dir / "tuxconfig"}
        run(["tmloadcf", "-y", dir / "ubbconfig"], env=env, cwd=dir)
        run(["tmboot", "-y"], env=env, cwd=dir)
        try:
            os.environ["TUXCONFIG"] = str(dir / "tuxconfig")
            admin = run(["tmadmin", "-r"], env=env, cwd=dir,
                        input="psr\npsc\nq\n")
            assert t.tpcall("IMPLICIT", "hello").data == "HELLO"
            admin = run(["tmadmin", "-r"], env=env, cwd=dir,
                        input="psc\nq\n")
            assert "IMPLICIT" in admin.stdout
            assert "PY" in admin.stdout
            t.tpterm()
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir)


if __name__ == "__main__":
    main(globals())
