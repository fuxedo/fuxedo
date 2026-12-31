"""tmloadcf(1) / tmunloadcf(1) CLI compatibility tests.

Vendor neutral. Assertions that differ between fuxedo and Oracle today are
gated with is_fuxedo() and marked as gaps to close (see tasks.md P0).
"""

import os
import socket

from fuxtest import is_fuxedo, main, run, scratch

UBB = """*RESOURCES
IPCKEY {ipckey}
MASTER tuxapp
MODEL SHM
SECURITY NONE

*MACHINES
"{host}" LMID=tuxapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}"

*GROUPS
G1 LMID=tuxapp GRPNO=1

*SERVERS
sleeper SRVGRP=G1 SRVID=1
"""


def write_ubb(dir):
    ubb = dir / "ubbconfig"
    ubb.write_text(
        UBB.format(host=socket.gethostname(), dir=dir,
                   tuxdir=os.environ["TUXDIR"],
                   ipckey=32769 + os.getpid() % 1000))
    return ubb


# what tmunloadcf must preserve per group and server, pinned on 12.2.2
# (the platform's own unload of RT_UBB, including its materialized
# defaults: every group carries TMSCOUNT and MRM, an explicit count
# survives, an omitted one defaults to 3 with or without a TMSNAME)
RT_UBB = """*RESOURCES
IPCKEY {ipckey}
MASTER rtapp
MODEL SHM
SECURITY NONE

*MACHINES
"{host}" LMID=rtapp APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}" TLOGDEVICE="{dir}/TLOG"

*GROUPS
PLAIN LMID=rtapp GRPNO=1
TMS LMID=rtapp GRPNO=2 TMSNAME=TMS_QM TMSCOUNT=2
DEFTMS LMID=rtapp GRPNO=3 TMSNAME=TMS_QM OPENINFO="TUXEDO/QM:/tmp/QS:QSPACE"

*SERVERS
worker SRVGRP=PLAIN SRVID=10 MIN=2 MAX=3 GRACE=99 RESTART=Y MAXGEN=7 CLOPT="-A -- -x 1"
other SRVGRP=TMS SRVID=20
"""

GROUP_GOLDEN = {
    "PLAIN": {"GRPNO": "1", "TMSCOUNT": "3", "MRM": "N"},
    "TMS": {"GRPNO": "2", "TMSNAME": "TMS_QM", "TMSCOUNT": "2", "MRM": "N"},
    "DEFTMS": {"GRPNO": "3", "TMSNAME": "TMS_QM", "TMSCOUNT": "3",
               "MRM": "N", "OPENINFO": "TUXEDO/QM:/tmp/QS:QSPACE"},
}
SERVER_GOLDEN = {
    "worker": {"SRVGRP": "PLAIN", "SRVID": "10", "MIN": "2", "MAX": "3",
               "MAXGEN": "7", "GRACE": "99", "RESTART": "Y",
               "CLOPT": "-A -- -x 1"},
    "other": {"SRVGRP": "TMS", "SRVID": "20", "MIN": "1", "MAX": "1",
              "MAXGEN": "1", "GRACE": "86400", "RESTART": "N",
              "CLOPT": "-A"},
}


def parse_unload(text):
    # section -> entity -> {KEY: VALUE}; one entity spans the line that
    # names it plus any indented continuation lines (the platform's
    # layout), fuxedo's is a single line per entity
    import shlex
    sections = {}
    section = None
    entity = None
    for line in text.splitlines():
        line = line.strip()
        if not line:
            continue
        if line.startswith("*"):
            section = line.strip("*").strip()
            sections[section] = {}
            entity = None
            continue
        if section is None:
            continue
        toks = shlex.split(line)
        if not toks:
            continue
        if "=" not in toks[0]:
            entity = toks[0]
            sections[section].setdefault(entity, {})
            toks = toks[1:]
        for tok in toks:
            if "=" in tok:
                key, _, value = tok.partition("=")
                sections[section][entity][key] = value
    return sections


def test_unload_roundtrip_and_platform_shape():
    with scratch("unload-rt") as dir:
        ubb = dir / "ubbconfig"
        ubb.write_text(
            RT_UBB.format(host=socket.gethostname(), dir=dir,
                          tuxdir=os.environ["TUXDIR"],
                          ipckey=40000 + os.getpid() % 20000))
        env = {"TUXCONFIG": dir / "tuxconfig"}
        run(["tmloadcf", "-y", ubb], env=env)
        first = run(["tmunloadcf"], env=env).stdout

        # the unload is a loadable configuration whose own unload is
        # identical: a value dropped on unload (the group TMSCOUNT
        # drift) changes the second pass
        (dir / "ubb2").write_text(first)
        run(["tmloadcf", "-y", "ubb2"], env=env, cwd=dir)
        second = run(["tmunloadcf"], env=env).stdout
        assert second == first

        # the effective values match the platform's own unload of the
        # same configuration (golden captured on 12.2.2)
        parsed = parse_unload(second)
        for name, want in GROUP_GOLDEN.items():
            got = parsed.get("GROUPS", {}).get(name, {})
            for key, value in want.items():
                assert got.get(key) == value, (name, key, got.get(key),
                                               value, second)
        for name, want in SERVER_GOLDEN.items():
            got = parsed.get("SERVERS", {}).get(name, {})
            for key, value in want.items():
                assert got.get(key) == value, (name, key, got.get(key),
                                               value, second)


# what dmunloadcf must preserve per entry, pinned on 12.2.2 (the
# platform's own unload of RT_DMCONFIG, including its materialized
# defaults: unlimited MAXRETRY spells MAXLONG, TYPE and DMTLOGSIZE are
# load-only and never emitted, unknown sections like DM_EVT_IN are
# dropped on load)
DM_UBB = """*RESOURCES
IPCKEY {ipckey}
MASTER dmrt
MODEL SHM
SECURITY NONE

*MACHINES
"{host}" LMID=dmrt APPDIR="{dir}" TUXCONFIG="{dir}/tuxconfig" TUXDIR="{tuxdir}"

*GROUPS
GW LMID=dmrt GRPNO=1

*SERVERS
GWADM SRVGRP=GW SRVID=1
GWTDOMAIN SRVGRP=GW SRVID=2
"""

RT_DMCONFIG = """*DM_LOCAL_DOMAINS
DOM1 TYPE=TDOMAIN ACCESSPOINTID="dom1.id" GWGRP=GW CONNECTION_POLICY=ON_STARTUP DMTLOGDEV="{dir}/TLOG" DMTLOGNAME="DMTLOG_DOM1" BLOCKTIME=60
*DM_REMOTE_DOMAINS
DOM2 TYPE=TDOMAIN ACCESSPOINTID="dom2.id"
*DM_TDOMAIN
DOM1 NWADDR="//{host}:7119" CONNECTION_POLICY=ON_STARTUP MAXRETRY=3
DOM2 NWADDR="//{host}:7219"
*DM_EXPORT
ECHO LACCESSPOINT=DOM1
*DM_IMPORT
REVERSE LACCESSPOINT=DOM1 RACCESSPOINT=DOM2
"""

DM_GOLDEN = [
    ("DM_LOCAL", "DOM1", {
        "GWGRP": "GW", "ACCESSPOINTID": "dom1.id", "BLOCKTIME": "60",
        "DMTLOGDEV": "{DIR}/TLOG", "DMTLOGNAME": "DMTLOG_DOM1",
        "MAXTRAN": "100", "MAXRETRY": "MAXLONG", "RETRY_INTERVAL": "60",
        "CONNECTION_POLICY": "ON_STARTUP"}),
    ("DM_REMOTE", "DOM2", {"ACCESSPOINTID": "dom2.id"}),
    ("DM_TDOMAIN", "DOM1", {
        "NWADDR": "//{HOST}:7119", "CONNECTION_POLICY": "ON_STARTUP",
        "MAXRETRY": "3"}),
    ("DM_TDOMAIN", "DOM2", {"NWADDR": "//{HOST}:7219"}),
    ("DM_EXPORT", "ECHO", {"LACCESSPOINT": "DOM1"}),
    ("DM_IMPORT", "REVERSE", {
        "LACCESSPOINT": "DOM1", "RACCESSPOINT": "DOM2"}),
]


def test_dmunload_roundtrip_and_platform_shape():
    with scratch("dm-unload-rt") as dir:
        ubb = dir / "ubbconfig"
        ubb.write_text(
            DM_UBB.format(host=socket.gethostname(), dir=dir,
                          tuxdir=os.environ["TUXDIR"],
                          ipckey=40000 + os.getpid() % 20000))
        env = {"TUXCONFIG": dir / "tuxconfig",
               "BDMCONFIG": dir / "bdmconfig"}
        run(["tmloadcf", "-y", ubb], env=env)
        # fuxedo validates the DMTLOGDEV at load; create the device up
        # front (crdl on the platform creates its own file)
        run(["tmadmin"], input='crdl -b 100 -z %s\nq\n' % (dir / "TLOG"),
            env=env, cwd=dir)
        dmc = dir / "dmconfig"
        dmc.write_text(
            RT_DMCONFIG.format(host=socket.gethostname(), dir=dir))
        run(["dmloadcf", "-y", dmc], env=env, cwd=dir)
        first = run(["dmunloadcf"], env=env).stdout

        # the unload is a loadable configuration whose own unload is
        # identical: a value or section dropped on unload breaks the
        # second pass (the platform's DM_EVT_IN/OUT sections must
        # survive a reload, for example)
        (dir / "dmconfig2").write_text(first)
        run(["dmloadcf", "-y", "dmconfig2"], env=env, cwd=dir)
        second = run(["dmunloadcf"], env=env).stdout
        assert second == first

        # the effective values match the platform's own unload of the
        # same configuration (golden captured on 12.2.2)
        parsed = parse_unload(second)
        host = socket.gethostname()
        for section, entity, want in DM_GOLDEN:
            got = parsed.get(section, {}).get(entity, {})
            for key, value in want.items():
                observed = got.get(key, "")
                observed = observed.replace(str(dir), "{DIR}")
                observed = observed.replace(host, "{HOST}")
                assert observed == value, (section, entity, key,
                                           observed, value, second)


def test_help():
    proc = run(["tmloadcf", "-h"], expect=-1)
    usage = proc.stdout + proc.stderr
    for flag in ("-n", "-y", "-c"):
        assert flag in usage


def test_syntax_check():
    with scratch("tmloadcf-n") as dir:
        ubb = write_ubb(dir)
        tuxconfig = dir / "tuxconfig"
        run(["tmloadcf", "-n", ubb], env={"TUXCONFIG": tuxconfig})
        assert not tuxconfig.exists()


def test_load_and_unload():
    with scratch("tmloadcf-y") as dir:
        ubb = write_ubb(dir)
        tuxconfig = dir / "tuxconfig"
        run(["tmloadcf", "-y", ubb], env={"TUXCONFIG": tuxconfig})
        assert tuxconfig.exists()
        proc = run(["tmunloadcf"], env={"TUXCONFIG": tuxconfig})
        assert "*RESOURCES" in proc.stdout
        assert str(32769 + os.getpid() % 1000) in proc.stdout
        # loading twice with -y works on both
        run(["tmloadcf", "-y", ubb], env={"TUXCONFIG": tuxconfig})


def test_group_tmscount_unload():
    # tmunloadcf emits the effective TMSCOUNT and MRM=N for every
    # group, like the platform: the configured count when set, 2 when a
    # group has a TMSNAME without one, 3 for groups without a TMS
    # (pinned on 12.2.2); the unloaded text loads back cleanly
    with scratch("tmloadcf-tmscount") as dir:
        ubb = write_ubb(dir)
        # a group with a TMSNAME needs a machine TLOGDEVICE on the
        # platform
        text = ubb.read_text().replace(
            'TUXDIR="{tuxdir}"'.format(tuxdir=os.environ["TUXDIR"]),
            'TUXDIR="{tuxdir}" TLOGDEVICE="{dir}/TLOG"'.format(
                tuxdir=os.environ["TUXDIR"], dir=dir))
        text = text.replace(
            "G1 LMID=tuxapp GRPNO=1",
            'G1 LMID=tuxapp GRPNO=1\n'
            'G2 LMID=tuxapp GRPNO=2 TMSNAME=TMS_QM TMSCOUNT=5\n'
            'G3 LMID=tuxapp GRPNO=3 TMSNAME=TMS_QM')
        ubb.write_text(text)
        tuxconfig = dir / "tuxconfig"
        run(["tmloadcf", "-y", ubb], env={"TUXCONFIG": tuxconfig})
        proc = run(["tmunloadcf"], env={"TUXCONFIG": tuxconfig})
        groups = parse_unload(proc.stdout)["GROUPS"]
        assert groups["G1"]["TMSCOUNT"] == "3" and groups["G1"]["MRM"] == "N"
        assert (groups["G2"]["TMSNAME"] == "TMS_QM" and
                groups["G2"]["TMSCOUNT"] == "5")
        # the platform default is 3, with or without a TMSNAME
        assert (groups["G3"]["TMSNAME"] == "TMS_QM" and
                groups["G3"]["TMSCOUNT"] == "3")
        # round-trip: the emitted text is a valid configuration again
        ubb2 = dir / "ubbconfig2"
        ubb2.write_text(proc.stdout)
        run(["tmloadcf", "-y", ubb2], env={"TUXCONFIG": tuxconfig})


def test_ipc_resources_flag():
    with scratch("tmloadcf-c") as dir:
        ubb = write_ubb(dir)
        tuxconfig = dir / "tuxconfig"
        proc = run(["tmloadcf", "-c", ubb], env={"TUXCONFIG": tuxconfig})
        out = proc.stdout.lower()
        assert "ipc" in out or "resources" in out
        assert not tuxconfig.exists()


def test_load_from_stdin():
    with scratch("tmloadcf-stdin") as dir:
        ubb = write_ubb(dir)
        tuxconfig = dir / "tuxconfig"
        run(["tmloadcf", "-y", "-"], input=ubb.read_text(),
            env={"TUXCONFIG": tuxconfig})
        assert tuxconfig.exists()
        proc = run(["tmunloadcf"], env={"TUXCONFIG": tuxconfig})
        assert str(32769 + os.getpid() % 1000) in proc.stdout


def test_missing_tuxconfig_env():
    with scratch("tmloadcf-env") as dir:
        ubb = write_ubb(dir)
        env = {k: v for k, v in os.environ.items() if k != "TUXCONFIG"}
        proc = run(["tmloadcf", "-y", ubb], expect=-1, env=env)
        # fuxedo exits -1, Oracle exits 1
        assert proc.returncode in (1, 255)


def test_bad_config_fails():
    with scratch("tmloadcf-bad") as dir:
        ubb = dir / "ubbconfig"
        ubb.write_text("*RESOURCES\nIPCKEY not_a_number\n")
        tuxconfig = dir / "tuxconfig"
        run(["tmloadcf", "-y", ubb], expect=-1, env={"TUXCONFIG": tuxconfig})
        assert not tuxconfig.exists()


def test_syntax_error_trailer():
    # the catalog trailer after the caret block is what load-error
    # parsers key on (pinned on 12.2.2 and 22.1)
    with scratch("tmloadcf-syntax") as dir:
        tuxconfig = dir / "tuxconfig"
        proc = run(["tmloadcf", "-y", "-"], input="garbage\n",
                   expect=-1, env={"TUXCONFIG": tuxconfig})
        assert "CMDTUX_CAT:866: ERROR" in proc.stderr


def test_load_while_running_fails():
    # reloading a live domain's config is refused with the platform's
    # code (pinned on 12.2.2 and 22.1)
    with scratch("tmloadcf-active") as dir:
        ubb = write_ubb(dir)
        tuxconfig = dir / "tuxconfig"
        env = {"TUXCONFIG": tuxconfig, "APPDIR": str(dir)}
        run(["tmloadcf", "-y", ubb], env=env)
        run(["tmboot", "-y"], env=env, cwd=dir, expect=None)
        try:
            proc = run(["tmloadcf", "-y", ubb], expect=-1, env=env)
            assert "CMDTUX_CAT:883: ERROR" in proc.stderr
        finally:
            run(["tmshutdown", "-y"], env=env, cwd=dir, expect=None)


if __name__ == "__main__":
    main(globals())
