# Fuxedo compatibility coverage

Fuxedo is tested against Oracle Tuxedo behavior, not just claimed
compatible. The suites below run twice: against fuxedo (`make check`,
`make installcheck`) and against the real 12.2.2 and 22.1 libraries in
CI (`check-compat`, `check-compat-221`). Where 12.x and 22.x differ, the
tests detect the generation at runtime and pin both.

The pytests rows marked "runs on fuxedo and Oracle" execute unchanged
against either install, which is how they are pinned during training:
build the Python binding against the target TUXDIR (`python3 setup.py
build` in the tuxedo-python tree), put that build directory plus
`pytests/` on PYTHONPATH, and run the test file with TUXDIR, PATH and
LD_LIBRARY_PATH pointing at the target install. The same recipe works
for a classroom Oracle install and a fuxedo prefix.

## Buffer formats (FML/VIEW)

| Suite | Pins |
|---|---|
| `tests/compat/fml32` | FML32 field ops, packing (25-bit ids), name resolution, export/import incl. boundary values and 12.x/22.x long narrowing |
| `tests/compat/impexp` (runs on fuxedo and Oracle, goldens from 12.2.2) | tpexport/tpimport in the platform's portable wire format, byte-exact: FML32 images (big-endian records sorted by field id, every field type, nested FML32 self-delimiting images, the allocation-class buflen word, the trailer rule for STRING/DOUBLE/FML32 payloads), STRING (length word, empty strings carry no data bytes), CARRAY (raw bytes under the PKCS#7-data OID, DER padded); TPEX_STRING is base64 of the DER with the trailing pad covered. Both flag generations, the 22.x TPEX_XDR64LONG long-wide variant probed at runtime (22.x goldens pending from the CI record pass). Legacy fuxedo-format imports still read; a NULL import target allocates, pinned on a booted 12.2.2 domain (the old pin requiring a caller buffer was backwards) |
| `tests/compat/fml16` | FML16 ops, 16-bit packing, 16/32 interop |
| `tests/compat/view32`, `view16` | VIEW compilers, ACM/ALM counts, view<->FML conversion |
| `tests/compat/fuzz` | Random FML16/32 histories model-checked op-by-op; export/import snapshots byte-exact; per-type boundary table |
| `tests/compat/xmlfml` | FML<->XML conversion |
| `tests/compat/base64` | Buffer export string encoding |

## API behavior

| Suite | Pins |
|---|---|
| `tests/compat/xatmi` | tpalloc/tptypes/tprealloc semantics, error strings, tuxenv family |
| `tests/compat/tx` | The TxRPC trio without a context: tx_info TX_PROTOCOL_ERROR, tx_open TX_FAIL, tx_close TX_OK, no throws across the ABI |
| `tests/compat/errno` | tperrno preservation matrix: which calls clobber a latched failure (tpfree/tprealloc/tptypes/tpexport) and which preserve it (tpalloc, FML), malformed-import TPESYSTEM, tpterm success value |
| `tests/compat/flags` | Flag-word validation for every call family, without a session |
| `tests/compat/hardening` | Argument validation, re-typed fields, Ferror codes, tpconvert |
| `tests/compat/expr` | Boolean expression parser |
| `tests/compat/atmiheader` | Header self-containment and C linkage |

## Build tools

| Suite | Pins |
|---|---|
| `install-tests/build` (spy) | buildclient/buildserver/buildtms command lines captured by a spy compiler and diffed against pinned golden files from 12.2.2 and 22.1, incl. RM file lflag emission |

## Administration and runtime

| Suite | Pins |
|---|---|
| `tests/impl/mib` | TM_MIB classes, tpadmcall; runtime T_SERVER answers TA_BASESRVID/TA_MIN/TA_CLOPT and SET takes the long TA_STATE forms (ACTIVE/INACTIVE/DEACTIVATED, TA_STATE in the reply); T_SERVER GET always carries TA_GRPNO, and T_SERVERCTXT GET succeeds with zero rows since only multithreaded servers appear in it (pinned on a booted 12.2.2 domain: one row per active dispatch context, TA_CURRSERVICE showing the in-flight service, single-context servers never listed); single-context servers report TA_CURRSERVICE through T_SERVER and only with TA_FLAGS=MIB_LOCAL - without the flag the platform omits the field, and servers configured with MAXDISPATCHTHREADS>1 get a placeholder there. The deciding factor is MAXDISPATCHTHREADS, not the build flag: a -t binary with MAXDISPATCHTHREADS=1 keeps the single-context shape, and a non-t binary with MAXDISPATCHTHREADS>1 is excluded from T_SERVERCTXT with a placeholder in T_SERVER. Runtime SETs through .TMIB require the administrator client name on top of the owner uid: a same-uid client that joined without the "tpsysadm" cltname gets a permissions violation (LIBTMIB_CAT:147 on 12.2.2), fuxedo answers TAEPERM |
| `tests/impl/tlog` | The transaction log device as a single file: meta header, named-log directory, fixed page slots (unnamed entry is the machine TLOG sized by crdl, each DMTLOGNAME entry owns a window inside the one DMTLOGDEV file); create/open/offset, reopen durability, circular wrap, latest-outcome-wins, heuristic terminal records, named entries (allocation, idempotent reopen, window independence, file growth), corrupt-device reinit, unknown-name refusal, two-process append serialization. Crash recovery through the real TMS path: `install-tests/xafail` (scripted XA failures, kill -KILL, reboot resolves in-doubt from the machine TLOG), `pytests/test_gwtdomain.py` (DMTLOG named entries, crafted crash states), `install-tests/tpforward`, `pytests/test_qconditions.py` (crdl/crlog CLI), plus the bankapp verification run against Oracle XA |
| `install-tests/tools` (with `pytests/test_tmloadcf.py`) | tmloadcf/dmloadcf CLI: piped stdin loads, parser failures in the platform's shape (offending line, caret, "syntax error") plus the catalog trailer (`CMDTUX_CAT:866` / `CMDGW_CAT:1545`) load-error parsers key on, semantic refusals with the platform's codes (`CMDTUX_CAT:883` active node, `CMDTUX_CAT:868` non-master, `CMDTUX_CAT:8422` missing SECURITY); tmunloadcf emits the effective group TMSCOUNT and MRM=N (configured value or the uniform default 3, with or without a TMSNAME) and the unloaded text round-trips through tmloadcf unchanged (unload -> load -> unload is textually identical, and the effective group/server values match the platform's own unload of the same configuration, golden captured on 12.2.2); the layout matches the platform too: RESOURCES keys tab-padded to a column-16 value start, strings and entity names quoted, and per-entity continuation lines; the same holds for the domain configuration: dmunloadcf is textually idempotent through dmloadcf and matches the platform's unload shape (MAXLONG spelling, load-only TYPE/DMTLOGSIZE omitted, unknown sections such as DM_EVT_IN/OUT dropped on load), golden captured on 12.2.2 |
| `pytests/test_tpadmcall.py` (runs on fuxedo and Oracle) | Offline tpadmcall against the text TUXCONFIG: the book's create-from-scratch flow (T_DOMAIN SET NEW materializes the machine record; a plain SET updates it, STATE=NEW on it fails), GET/SET/INV semantics, TA_FILTER projections, and offline-state reporting, every change verified through tmunloadcf. Platform pins from the live 12.2.2 run: offline GETNEXT answers TPEMIB (no cursor without a bulletin board; fuxedo serves the file and allows the walk), GETNEXT rejects TA_FILTER, offline T_SERVER SET of TA_MIN is refused while TA_GRACE updates, and invalidating a group with member servers answers TPEMIB (fuxedo matches this last one; its earlier erase-left-dangling behavior is gone) |
| `pytests/test_tmboot.py` | tmboot per-server status lines: `CMDTUX_CAT:1685` initialization failure in place of the process-id line, `CMDTUX_CAT:821` duplicate-server INFO on re-boot (codes pinned on 12.2.2 and 22.1); the nothing-runnable fallback names a real unmet DEPENDSON only when one exists (no more empty "depends on  which" warnings for dependency-free servers held back by the admin-slot rule) |
| `install-tests/tpcall`, `tpacall`, `tpforward`, `tpinit`, `tpadvertise` | End-to-end call semantics on a booted domain |
| `install-tests/restart` | Server respawn races, shutdown semantics |
| `install-tests/race` | Concurrency races: parallel boots of different entries both land, same-entry double-boot reports exactly one "Duplicate server" and one instance, advertise/unadvertise under load yields only success or TPENOENT for the flipping service while a stable one stays callable, and a kill -9 racing a tmboot of a RESTART=Y entry converges on a single instance (the suite runs in the RHEL matrix too, where the original restart flake showed up) |
| `pytests/test_tmshutdown.py` (runs on fuxedo and Oracle) | MAXSERVERS bounds the instance table (pinned on 12.2.2, `test_maxservers_bounds_the_instance_table_tail_clipped`): the BBL takes one of the MAXSERVERS slots, instances past the table are dropped with the tail of the configuration first, tmboot reports each dropped instance as a per-server failure (a bare "Failed." row there, the 1685 row here) and exits 1, and the saved configuration still carries every entry; fuxedo adds a load-time warning. Also the tmshutdown output contract on 12.2.2: per-server result rows on stderr plus the "N process(es) stopped." count line (the BBL counts too, and Oracle separates the result word with a tab where fuxedo uses spaces); `-k TERM` stops an idle server gracefully (SIGTERM result word, tpsvrdone runs), `-k KILL` ends a busy server with no preceding TERM, and a busy server that catches the `-k TERM` signal breaks its loop but keeps running - the result word and count line print either way, exit code 0 throughout. The C servers are built with explicit `-s svc:func` for every runtime-advertised service: the platform resolves tpadvertise against the buildserver dispatch table (LIBTUX_CAT:1461 otherwise), fuxedo tolerates the undeclared table |
| `pytests/test_stuck_shutdown.py` (runs on fuxedo and Oracle) | Servers that never return from a service, pinned on 12.2.2: plain tmshutdown queues the request and waits unbounded (a 300s service kept it waiting 302s, no signals); `tmshutdown -w <d>` prints "timeout" then "SIGTERM ... SIGKILL" and exits 1 whenever the escalation fires (the second wait runs its full delay, then a short settle) - a loop that catches SIGTERM unwinds in the escalation window with tpsvrdone still running, SIG_IGN rides the escalation to SIGKILL; the spare-thread pattern (tpsvrthrdone breaks the loop on the torn-down idle context) stops via plain tmshutdown in seconds; the MIB T_SERVER setstate INACTIVE waits TA_MIBTIMEOUT (default 20s) - idle servers answer TAUPDATED/INACTIVE, a wedged server answers TA_ERROR=-10 with TA_STATE=ACTIVE and keeps running with the request pending, and the bulletin board slot comes back clean (psr shows "( SHUTDOWN )" while pending, no stale current service after death, bootable again). Threaded builds are no exception, pinned with the BBL under strace: a -t binary with MAXDISPATCHTHREADS=1 running a service that never returns (the signal-handler-until-SIGTERM pattern) gets no signal from plain tmshutdown or the MIB setstate on 12.2.2 - the -10/pending answer is the platform's own, and only an explicit escalation (-w, -k) delivers SIGTERM |
| `pytests/test_mib_filters.py` (runs on fuxedo and Oracle) | Runtime and offline MIB filter keys: T_SERVER/T_QUEUE/T_SERVICE/T_SVCGRP/T_GROUP/T_MSG/T_CLIENT filters round-trip (pinned on a booted 12.2.2 domain), T_SERVERCTXT answers zero rows for single-context servers with T_SERVER carrying TA_CURRSERVICE only under MIB_LOCAL, and T_SVCGRP GET honors the TA_SERVICENAME filter: a service advertised by two servers in two groups narrows to exactly those rows, every returned row carries the requested name, and an unadvertised name answers zero rows without error (the unfiltered answer there once listed the BBL as a second provider, sending CACHEMGM_NOTIFY into a restart loop) |
| `pytests/test_restart_loop.py` (fuxedo-only) | Admin stop of a server trapped in a crash-restart loop (watchdog-killed instances, RESTART=Y): the BBL does not restart a non-ACTIVE entry, so the pending .stop ends the new instance and the entry settles INACTIVE within the timeout; a later tmboot starts it again. A registration gate that kept such entries stopping was tried and reverted: it left slow-booting instances non-ACTIVE and invisible to state-based admin tooling. Oracle leg pending (needs the crasher built against an Oracle install) |
| `install-tests/blocktime` | Blocking timeout behavior; TPNOBLOCK on `tpcall` is send-side only (a queued call still waits out its reply, pinned on 12.2.2/22.1) |
| `install-tests/eventbr` | Event broker: subscriptions, .SysServer* events, wildcard expressions, service delivery |
| `install-tests/qm`, `tests/impl/qm`, `qmadmin` | Persistent queues, qmadmin CLI; duplicate qcreate fails (Q_CAT:1437 + Q_CAT:1216), qspacecreate requires a device (Q_CAT:1428 + Q_CAT:1295), the QMCONFIG device echoes on stdout and a missing device answers Q_CAT:1101 on stderr plus usage on stdout, TPQPRIORITY outside 1-100 refused with QMEINVAL on the direct and transactional enqueue paths, pinned on 12.2.2/22.1 |
| `pytests/test_queue_names.py` | Request-queue naming as status tooling sees it through the MIB: every server instance has its own five-digit-zero-padded `<group>.<srvid>` queue and a group's TMS servers share one `<group>_TMS` queue (the name is stored, not a psr display alias), pinned on a booted 12.2.2 domain |
| `pytests/test_qconditions.py` | Queue ordering/waiting/expiry selectors and the /Q MIB (pinned on 12.2.2/22.1: T_SERVER GET carries per-server TA_NUMENQUEUE/TA_NUMDEQUEUE counters, the status tooling sums them into "# Calls"), plus depth: message expiry to the failure queue on the home-queue scan (REL and past-ABS, with none/future survivors), correlation-id duplicates in enqueue order and TMCORRIDLEN-1 truncation on store and selector, and the poison-message path (a TPFAIL from the TMQFORWARD target rides retries into the error queue) |
| `pytests/test_gwtdomain.py` | Two-domain GWTDOMAIN links: link-drop failure injection (the remote gateway dies mid-call, the in-flight call fails at the gateway blocktime rather than hanging, and the link recovers after the gateway reboots), plus cross-domain transactions (commit/abort, in-doubt recovery via DMTLOG), /Q across domains, and queue failures reaching the caller as TPEDIAGNOSTIC + `ctl.diagnostic` (the QME code) rather than a bare TPESVCFAIL |
| `install-tests/tmadmin` | psr/psc administration output; session modes: boot mode (no board: banner on stderr, gated command set, boot-from-session attaches and ungates) and read-only mode (cannot-become-administrator notice, mutations refused, tables still answer); the stream split matches the platform - command output and errors on stdout; only the boot notice, the installation-supplied udataobj/banner.txt, and usage/fatal errors go to stderr; `pytests/test_tmadmin.py` pins changetrace on top: quoted arguments are unquoted by the command lexer ("10" is ten), a targeted change answers `Trace configuration of server <id> in group <grp> changed` per server, a machine-wide change answers the machine line, a second positional spec answers TMADMIN_CAT:114 on stderr, the `chtr` alias answers the same shapes, and failures carry the platform's catalog codes on stderr (TMADMIN_CAT:1198 non-numeric -i with TMADMIN_CAT:112, TMADMIN_CAT:164 unknown group, TMADMIN_CAT:145 syntax error with the usage line), all pinned on 12.2.2 |

Deliberate divergences, where Oracle has no behavior a user could depend on: fuxedo keeps `printevents` available in `tmadmin -r` as the monitoring entry point (Oracle answers "No such command" there, so no Oracle script can rely on it), and the wording of admin notices is fuxedo's own rather than Oracle's catalog text.
| `install-tests/limits` | tpadvertise name rules pinned on a booted 12.2.2 domain: success returns 1, leading '.' refused with TPEINVAL, punctuation/spaces/long names advertise fine well past the 128-byte API struct size (255 on both, fuxedo refuses 256+ with TPEINVAL; TPSVCINFO.name truncates to 127 chars while full-name matching dispatches) |
| customer container (Level1_AppBase pytests) | T_SVCGRP GET honors TA_SERVICENAME (unfiltered answers sent CACHEMGM_NOTIFY into a BBL restart loop, every notify ending in TPETIME; the replorg group pins the fix). The crashhandler group needs DER-format tpimport (tracked in private notes; the customer can regenerate dumps with Fprint32/Fextread32). vol_lic hangs when VOL_STAT's wedged stop exceeds the test's unbounded license poll - the pinned wedged-server contract, not a new defect || customer container (Level1_AppBase pytests) | The customer's own pytest suite runs against the container domain: the tptimer group (16 tests) pins the boot-time service-table scan - a "" dynamic-advertise marker entry precedes TPTIMER_RUN_ONCE in the TPTIMERFW table, and the platform's scan skips the marker while fuxedo used to stop at it, stranding the service (every tptimer test failed with TPENOENT). Skipping empty names and resolving a NULL routine by service name fixed the group; remaining failures in the suite (crashhandler, replorg CACHEMGM_NOTIFY timeout, vol_lic wedge) reproduce as wedged/slow customer servers under the flaky DB container and are tracked separately |

## Platform ports

| Job | Covers |
|---|---|
| RHEL 8/9/10 (UBI matrix) | Full suite per release |
| Solaris 11.4 x86 | |
| AIX 7.2 ppc64 | |
| Solaris 10 SPARC | |

## Adding to this page

Every new compat test must add a row here in the same commit, and a
changelog entry under `## [Unreleased]` (`tools/changelog-check.sh`
enforces the latter in CI).
