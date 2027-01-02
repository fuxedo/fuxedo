# Changelog

All notable changes to Fuxedo are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

### Added
- pytests/test_admin_stop.py pins two stop contracts: the .TMIB
  T_SERVER INACTIVE reply lands only after the target process is gone
  (so an immediate `tmboot -s` of the same server starts it instead
  of answering "Duplicate server"), and a .stop received by a
  dispatch thread of a multithreaded server still brings the whole
  server down, repeatedly, whichever thread wins the race
- pytests/test_admin_context.py gains the implicit-join leg: a
  process that never calls tpinit administers servers through the
  bindings because their context probe now sees "no context" and
  their own join carries the administrator client name

### Fixed
- the pre-boot .stop drain requeued non-admin messages back into the
  queue it was draining, so a restarted server with any pending
  request span in the receive loop at boot and never registered (the
  crash-restart suite hung; messages are held aside now and requeued
  once the queue is empty)
- tpgetctxt failed no thread that never joined: the unconditional
  success told language-binding context probes a context existed, so
  they skipped their own tpinit with the administrator client name
  and the lazy empty-name join met the .TMIB admin gate - customer
  server stops answered "SET requires an administrator client"; the
  call now returns TPEPROTO until the thread joins (a server process
  and a connected workstation client keep their context)
- the .TMIB T_SERVER INACTIVE wait ended on the bulletin-board state
  flag, which the server flips at the top of its exit path: teardown
  can run for seconds afterwards, and a stop reply landing in that
  window met a still-alive pid on the next boot and answered
  "Duplicate server" (pinned on 12.2.2: the reply is late enough for
  an immediate re-boot to succeed); the wait now ends on the process
  death, and tmshutdown's polite wait takes the same gate
- tmshutdown's unbounded polite wait no longer trusts the .stop
  reply alone: a server that exits without answering (reply lost mid-
  teardown) releases the wait through the death watch instead of
  holding the shutdown forever
- a .stop won by a dispatch thread of a multithreaded server now
  wakes the main thread from its queue wait with the handover signal:
  the stop flag is checked at the dispatch loop head, so a parked
  main thread never saw it and the process outlived its shutdown
  (pinned on a customer server with MINDISPATCHTHREADS=2). The
  no-op SIGALRM handler the wake relies on now installs for every
  server, not only SECONDARYRQ ones: a multithreaded server without
  a secondary queue took the signal's default action and died in
  its join without tpsvrdone (install-tests mtserver row)
- pytests/test_admin_stop.py's multithreaded leg now also pins the
  orderly exit: the stopped server must run its tpsvrdone before the
  next boot, observed through a marker file the server writes

### Added
- tools/name-check.sh scans staged changes, untracked files, and the
  commit message against the private customer-name blocklist, and the
  pre-commit/commit-msg hooks now run it, so new content stays
  name-free by construction (history predating the rule is unchanged)
- customer service names genericized in code comments and the compat
  scorecard wording; the historical changelog entries stay as the
  deliberate record
- pytests/test_admin_context.py pins that the .TMIB admin gate reads
  the calling tpinit context's cltname, not the pid's first accesser
  slot: a process holding both a monitoring identity and "tpsysadm"
  (the shape of the customer's tooling) gets the admin SET through
  from the tpsysadm context and a permission violation (TA_ERROR=-5
  plus the administrator status) from the other, whichever joined
  first; the companion test pins the C tpadmcall side - runtime SETs
  stay refused with TPEPROTO even from the admitted context, the
  usrname takes no part in the gate, and reads stay open; the files
  fail on the old pid-scan lookup, where the customer saw "SET
  requires an administrator client" on queue-server stops and a
  phantom "Duplicate server" on the next boot
- pytests/test_buffers.py gains an Ffprint32 canonical-text
  before/after equality over an export/import cycle, multi-occurrences
  included: dict-equality round trips cannot see a field-order change,
  and a customer's whole-buffer text comparison can
- fuxtest.is_221() probes the emulated generation through the 22.x
  loader's SECURITY refusal (CMDTUX_CAT:8422), so tests can scope
  generation-specific behavior without build-time flags

### Fixed
- the CF* family the FmlWrapper-style bindings drive exclusively:
  CFget32 with a NULL buffer and NULL length is the presence-check
  form (1 present, -1/FNOTPRES absent; fuxedo copied into the NULL
  buffer and segfaulted), and an unknown conversion type answers
  FTYPERR, not FEBADOP. Both re-probed on Oracle 12.2.2 and pinned in
  tests/compat/hardening.cpp alongside the FML16 block
- the FML16 layer answers the classic presence/delete contracts the
  32-bit layer already pinned: Fget with a NULL value and NULL length
  is a presence check (1 when the field occurrence exists, -1/FNOTPRES
  otherwise; it used to answer FNOSPACE), and Fchg with a NULL value
  deletes the occurrence (1 on success, -1/FNOTPRES when absent; it
  used to answer FEINVAL and delete nothing). A customer's
  FinalizeOfeFee broke exactly there: its presence probe returned -1
  on fuxedo while the field was present, so it posted a marker field
  the platform never posts; pinned against Oracle 12.2.2 in
  tests/compat/hardening.cpp's new FML16 block
- runtime MIB SETs (.TMIB T_SERVER, T_APPQMSG delete) decide admin by
  the caller's own accesser slot: the request carries the caller's
  tpinit context (msgmem.caller_slot through svcinfo cltid), and the
  check falls back to the pid scan only for slot-less originators
- the 22.x tpadvertise restriction skips empty dispatch-table names:
  the python bindings declare their trampoline as {""}, which is a
  marker, not a declaration, so marker-only tables are unrestricted
  the same way an empty table is; python servers boot under a 22.x
  build again (the failure surfaced as CMDTUX_CAT:1685 init failures
  because an exception crossing libfuxedo frames aborted the process)
- Linux links libfuxedo against the shared C++ runtime: the embedded
  libstdc++/libgcc_eh carried a private unwinder copy whose frame
  personalities crashed (_Unwind_SetGR) whenever a foreign unwinder
  (a Python extension, another gcc) initiated an exception crossing
  libfuxedo frames; the static runtime stays on the embedded-runtime
  platforms, and the libtool postdeps strip now only runs for them
- tmunloadcf emits the SECURITY level it loaded, so an
  unload/reload round trip answers the 22.x loader's SECURITY
  requirement instead of dying with CMDTUX_CAT:8422
- pytests/test_qconditions.py writes poisonsvr.py before the domain
  boot: 12.x tmboot tolerated the missing file (exit 0 with a 1685
  row) but 22.x exits 1, which failed the domain for every test
- pytests/test_scripted_app.py detects the long-wire generation
  behaviorally (12.x wraps 2147483648 to -2147483648, 22.x
  zero-extends) so the FIELD_LONG expectation holds on both fuxedo
  builds and both Oracle generations
- pytests/test_tmloadcf.py and test_tools.py carry SECURITY NONE /
  skip 12.x-shaped assertions under the 22.x loader and tmipcrm pins

## [1.0.24] - 2026-12-31

### Changed
- docs/compat scorecard gains an Admin API (.TMIB, tpadmcall) row and
  the below-the-API section now leads the admin-plane paragraph with
  the management API evidence: offline tpadmcall provisioning, the
  .TMIB runtime contracts, and the production card-processing estate
  administering its domains through the unchanged calls
- pytests/test_mib_filters.py gains test_svcgrp_servicename_filter, a
  direct pin (on fuxedo and Oracle 12.2.2) that T_SVCGRP GET honors
  the TA_SERVICENAME filter - the fix came from the container (an
  unfiltered answer listed the BBL as a second provider of a callback
  service and CACHEMGM_NOTIFY looped restarting server 0 group 0), and
  only the customer's pytest caught it
- tpimport pin corrections from the live format work: a NULL
  target allocates on both generations (12.2 allocates too, probed
  unattached; the old fuxedo-only TPEINVAL pin was wrong), and a
  caller-supplied target is never grown for FML32 (12.2 fails; it
  overwrites past the end instead) while STRING and CARRAY targets
  grow as before. The duplicate-fields test no longer holds a dangling
  getenv pointer across setenv
- tpexport/tpimport speak the platform's portable wire format and
  nothing else: the private pre-DER reader, the DER sniffer, and every
  other inter-fuxedo-version compatibility path are gone (no
  compatibility between fuxedo versions is carried; the container's
  pre-DER database rows are the customer's to regenerate). Every
  tpalloc'd type either exports the platform way or fails the
  platform's way (pinned byte-exact and error-exact against 12.2.2
  goldens, tests/compat/impexp), and the 22.x TPEX_XDR64LONG variant
  keeps FLD_LONG at 64 bits in the FML32/FML16/VIEW images (the 22.x
  view image layout stays unrecorded until the CI golden pass): FML32 images are big-endian records
  sorted by field id with nested FML32 as self-delimiting images;
  FML16 joins with magic ffffd8f1 and 4-byte value words (len+4 record
  words); VIEW16/VIEW32 images carry the type, a second PrintableString
  with the view name, and big-endian member words (short sign-extended,
  char zero-extended, long narrowed, string/carray as a length word
  plus the declared-size bytes; counted C/L members have no recorded
  wire format and fail TPESYSTEM); STRING keeps its length word (empty
  strings carry no data bytes); XML joins with its type tag and the
  raw bytes but wants an explicit length (ilen 0 is TPESYSTEM, pinned);
  CARRAY and X_OCTET are raw bytes under the PKCS#7-data OID, X_OCTET
  wants an explicit length too and its anonymous image imports back as
  CARRAY; X_COMMON is not tpalloc-able at all (TPEOS, pinned). The
  export pads to a multiple of 8 - the earlier "trailer plus 4 when
  the payload holds STRING/DOUBLE" reading was the mod-4 cases of
  that single rule. TPEX_STRING stays base64 over the DER; malformed
  base64 answers TPEPROTO on 12.x and TPESYSTEM on 22.x. A NULL import
  target allocates (pinned live on both generations), a caller-supplied
  FML32/FML16 target is never grown where STRING/CARRAY/XML grow.
  This unblocks the customer's database-stored serialized messages on
  fuxedo, and makes GWTDOMAIN/WSL buffer transfer platform-readable;
  fuxedo's own /Q and IPC persistence keep their full-64-bit-long
  private format via the internal tpexport_raw/import_raw pair
- the impexp round-trip comparator understands the 22.x long contract
  (zero-extended 32-bit images; negatives compare modulo 2^32) so the
  22.1-emulation build of the suite passes without goldens, and the
  qmadmin pytest re-injects a stored persistence image instead of a wire
  export (the public tpexport has been DER since the wire work; the /Q
  payload stays the private persistence format)
- the DER encoder writes length words past 64K properly: the old
  2-byte form silently truncated anything larger (the workstation
  stress test caught it with a 2 MB payload); goldens for 70000-byte
  STRING/CARRAY payloads now pin the 3-byte form
- GWTDOMAIN and WSL link frames are one FML32 envelope now: every
  frame parameter (service, corrid, rval, rcode, errdetail, flags,
  transaction op/xid, login identity, advertised services) is an
  envelope field and the user buffer rides as its exported platform
  image in a carray field, so the whole protocol speaks the single
  serializer tpimport/tpexport dogfoods, big-endian by construction,
  64-bit longs on, frames inspectable with ud32/Fprint32. The
  hand-rolled per-frame encoders (fux::wire over the link payloads)
  are gone; the link header keeps only magic/type/length transport
  framing
- a BBL restart (MAXGEN/RESTART respawn) re-execs the server with its
  full command line, CLOPT application arguments included - the
  respawn used to hand the server a bare "-A", which is how the
  customer container's REPLORG/NETSW/MEDIA_WAREHOUSE came to parse
  their database connect string out of "-A" and die in their wallet
  lookup; pinned by the install-tests/restart marker-argument argv pin
  (fuxedo and Oracle 12.2.2, whose restart argv also carries -u/-U/-m
  and -R <previous pid>, a shape fuxedo does not emulate yet)
- T_SVCGRP GET honors the TA_SERVICENAME filter key (pinned on a
  booted 12.2.2 domain: only the matching service's rows come back,
  TA_SVCRNAM carries the routine name): the key was accepted and
  silently ignored, so every advertisement row was returned. The
  customer's CACHEMGM_NOTIFY walks T_SVCGRP to count providers of a
  callback service; with the unfiltered answer it saw the BBL as a
  second provider and looped forever trying to restart server 0 group
  0, hanging every NOTIFY with TPETIME (replorg test_resub). fuxedo
  now also fills TA_SVCRNAM from the stored routine instead of "?"
- the -A boot-time service table scan no longer stops at the first
  empty service name: real buildsystem tables carry a "" marker entry
  (dynamic-advertise placeholder) before later static names, and
  breaking there stranded every following service - the customer's
  TPTIMERFW declares TPTIMER_RUN_ONCE exactly that way, and the whole
  tptimer pytest group failed with TPENOENT until the scan skipped the
  marker and kept going. An entry with no function pointer resolves
  the routine by service name from the program's dynamic symbols, and
  an unresolvable entry is skipped with a ULOG line instead of failing
  the boot
- a request-queue receive error no longer escapes a server dispatch
  thread: anything but EINTR (which already means "retry") was rethrown
  out of the receive loop, and only EIDRM was caught - any other errno
  terminated the whole server process via std::terminate (customer
  cores: SIGABRT in __cxa_rethrow out of dispatch() during a
  stop-cycle queue removal, CACHEMGM_TIME and NETSW_BIN_FIND). The
  primary and SECONDARYRQ listeners now log the error and leave the
  thread; the death sweep restarts the server when the error persists
- shutdown contract extended: pinned on 12.2.2 with the BBL under
  strace, a threaded-build server (built with the threads option) with
  MAXDISPATCHTHREADS=1 whose service never returns gets no signal from
  plain tmshutdown or the MIB T_SERVER setstate INACTIVE - the
  TA_ERROR=-10, request-pending answer is the platform's own for that
  shape, and only an explicit escalation (-w, -k) delivers SIGTERM.
  fuxedo already answers the same way; docs/compat.md and
  private/notes/shutdown-contract.md carry the pin
- reverted the shutdown_pending registration gate (a stopping entry
  no longer blocks a registering instance from becoming ACTIVE): the
  container runs showed the gate leaves a slow-booting instance
  non-ACTIVE and unreachable for state-based admin tooling (a
  SUSpended server is skipped by tooling on both platforms), while
  the crash-loop settle it targeted already converges ungated - the
  BBL does not restart a non-ACTIVE entry, so the pending .stop ends
  the new instance and the entry settles. The restart-loop coverage
  stays in pytests/test_restart_loop.py (it passes ungated)
- tmboot's "nothing runnable" fallback no longer prints the
  unmet-dependency warning with an empty dependency name for servers
  that have no DEPENDSON at all (the warning names the real blocker
  only when a dependency is genuinely unmet); seen on the customer's
  container boot as "ORA_XA_001.MDE_MGMT depends on  which is not
  started"
- install-tests/race/client.c builds as C on compilers without C23
  nullptr (the RHEL matrix gcc rejects it); the local gcc accepted the
  header's gnu2x default, so the slip only showed in CI
- tmunloadcf emits the platform's layout: RESOURCES keys padded with
  tabs so every value starts at column 16, string values and entity
  names quoted, and MACHINES/GROUPS/SERVERS/SERVICES/ROUTING entries
  split onto tab-indented continuation lines. The text still round-trips
  through tmloadcf unchanged (unload -> load -> unload is textually
  identical) and the parser accepts the platform's own multi-line
  entries, so unload output produced by either side loads on both
- tpadmcall MIB semantic failures (bad class, unknown group, SET on a
  missing object, and the like) answer TPEMIB on the direct API, pinned
  on 12.2.2; they surfaced as TPESYSTEM before. The .TMIB service path
  is unchanged: TPESVCFAIL with the detail in TA_STATUS
- T_GROUP invalidation with member servers is refused like the platform
  (TPEMIB, pinned on 12.2.2); previously fuxedo erased the group and
  left its servers dangling, which its own save then rejected with
  TPESYSTEM
- pytests/test_tpadmcall.py runs unmodified on fuxedo and Oracle
  12.2.2 (offline tpadmcall against the text configuration, verified
  through tmunloadcf). The live Oracle pins it documents: offline MIB
  has no cursor so GETNEXT answers TPEMIB until a bulletin board
  exists, GETNEXT rejects TA_FILTER (TPEMIB), TA_STATE=NEW on the
  implicitly created machine fails (a plain SET updates it), offline
  T_SERVER SET of TA_MIN is refused (TPEMIB) while TA_GRACE updates,
  and invalidating a group that still has servers answers TPEMIB.
  fuxtest.main honours a module-level REINIT_BETWEEN_TESTS flag: the
  platform pins TUXCONFIG at client-init, so suites that point it at a
  fresh file per test must restart the session between tests
- pytests/test_tmadmin.py transaction resolution no longer assumes its
  transaction occupies GTT slot 0: TMQFORWARD holds its own idle
  transaction (begin plus blocking dequeue) in the same group, so the
  scripts resolve every active index
- pytests/test_psr_current.py now runs unmodified on fuxedo and Oracle
  12.2.2 (the fuxedo-only gate is gone; the tmadmin helper is local)
- pytests/test_online_updates.py stays fuxedo-gated for now, but a live
  Oracle run documented the platform deltas that block ungating in the
  module docstring and private/notes/shutdown-contract.md: pre-boot
  TLOG creation with a bigger device, asynchronous visibility flips,
  adv not restoring an unadvertised service, and the shutdown/reboot
  exit-code pair
- tests/impl/qm: wider real-time margins in the expiry and rollback
  retry scans (1s timers vs 2s sleeps left no room for a loaded CI
  runner; sleeps now allow 2s of slack) after tests/impl/qm failed
  once on the clean-build job and passed 3/3 on a local pristine build
  of the same commit
- MAXSERVERS overflow matches the platform (pinned on 12.2.2): a
  configuration that expands past the servers table no longer aborts
  the load with a bare exception; the excess instances drop, the saved
  configuration keeps every entry, tmboot reports each dropped
  instance as a per-server failure ("exec NAME -CLOPT :" + the 1685
  row) and exits 1, and tmloadcf warns about the overflow (the
  platform stays silent at load). MAXSERVICES overflows clip the same
  way. MAXQUEUES defaults to MAXSERVERS+MAXACCESSERS+16 so a full
  server set plus clients fits the queue table
- shutdown semantics pinned on Oracle 12.2.2. The server runtime
  installs a SIGTERM handler that initiates an orderly shutdown
  (in-flight services run to completion, then tpsvrdone), so
  `tmshutdown -w`/`-k` and external kill unwind gracefully; an
  application that installs its own SIGTERM handler overrides it. The
  MIB T_SERVER setstate INACTIVE queues the shutdown request and waits
  TA_MIBTIMEOUT (default 20s, was 30s); on timeout it answers
  TA_ERROR=-10 with TA_STATE=ACTIVE and leaves the server running -
  the request stays pending and completes when the service returns.
  `tmshutdown -w` prints "timeout" then "SIGTERM ... SIGKILL" and
  exits 1 whenever the escalation had to fire. `-k TERM`/`-k KILL`
  print ":  SIGTERM"/":  SIGKILL" (previously the bare "-k" spelling)
  and keep the exit code 0 even when the server survives the signal;
  every acted-on server counts into the "N process(es) stopped." line
  that was missing before. A server with a queued shutdown
  shows "( SHUTDOWN )" in psr, and its bulletin board slot comes back
  clean (no stale current service, bootable again) once the process
  dies
- the .TMIB runtime SETs (T_SERVER state changes, T_APPQMSG deletes)
  now require the administrator client name on top of the owner uid
  check, matching the platform: a same-uid client without the
  "tpsysadm" cltname gets TAEPERM
- internal deduplication, no behavior change: the TPQCTL-to-message
  selector block of the direct and staged queue enqueue paths is one
  helper now (src/qm.cpp); tmadmin dispatches from a command table the
  way qmadmin already did, with the read-only and boot-mode gates as
  table flags; buildclient/buildserver share the compile driver (RM
  lookup, C-source `-x c` pinning, buildlibs) through src/buildtool.h;
  the gateway wire export helpers live once in the link layer
  (fux::link::export_buffer/dummy_export); tmboot/tmshutdown share
  group-filter resolution and the admin/TMS server classification
  through src/bootctl.h; dmloadcf/wsloadcf share their input and
  target-file plumbing through src/loadcf.h. pytests boot their
  scratch domains through one fuxtest.load_boot helper, and the C++
  impl tests get their scratch directories from one fuxtest::scratch_dir
  fixture
- the transaction log device is a single file now: a meta header, a
  small directory of named logs, and fixed 512-byte page slots behind
  it, preallocated as entries are created, flock-serialized appends.
  The unnamed entry is the machine TLOG (crdl-sized); a domain access
  point's DMTLOGNAME entry lives inside the one DMTLOGDEV file,
  allocated at gateway boot - the platform's single-raw-device model.
  File-based cleanup (unlink/rm) works on devices now. A legacy folder
  device fails to open with a clear message

### Added
- pytests/test_gwtdomain.py: link-drop failure injection - killing the
  remote gateway mid-call fails the in-flight call at the gateway
  blocktime instead of hanging it, and the link recovers once the
  gateway is back (the harness gains a SLEEPER service and a
  per-domain blocktime knob)
- install-tests/race: the concurrency/race suite (runs everywhere
  installcheck does, including the RHEL matrix): parallel boots of
  different entries in one domain both succeed, two boots racing the
  same entry leave exactly one instance with a single "Duplicate
  server" report, advertise/unadvertise under load answers only
  success or TPENOENT while a stable service stays up, and a RESTART=Y
  server killed while a boot of the same entry runs converges on one
  instance
- pytests/test_qconditions.py: queue depth cases - message expiry
  (relative and absolute in the past move to the failure queue on the
  home-queue scan, explicit none/future survive), correlation-id depth
  (duplicate ids dequeue in enqueue order; the id truncates to
  TMCORRIDLEN-1 on both store and selector), and the poison-message
  path (TMQFORWARD target returns TPFAIL, the message burns its
  retries and lands in the error queue)
- pytests/test_stuck_shutdown.py: four cases for servers that never
  return from a service - the -w escalation unwinding a loop that
  catches SIGTERM, the spare-thread pattern (tpsvrthrdone breaks the
  loop) stopping via plain tmshutdown, the MIB setstate contract
  (graceful INACTIVE for idle servers, TAESYSTEM/ACTIVE with the server
  left running on timeout), and -k TERM caught by a busy server leaving
  it running
- pytests/test_tmshutdown.py: the tmshutdown output contract - the
  default per-server "shutdown succeeded" rows with the "N process(es)
  stopped." count line, -k TERM taking an idle server down gracefully,
  -k KILL on a busy server without a preceding TERM. Both this and
  test_stuck_shutdown.py now run unmodified on Oracle 12.2.2: no
  fuxedo-only gate, platform-shape-agnostic assertions, and C servers
  built with explicit -s svc:func entries (the platform resolves
  tpadvertise against the buildserver dispatch table, LIBTUX_CAT:1461
  otherwise)
- the evt_mib field table is shipped in udataobj so clients that list
  it in FIELDTBLS32 (admin tooling does) resolve the TA_EVENT_* event
  payload fields by name
- a minimal $TUXDIR/locale/C (README only): fuxedo messages are built
  in English, and the directory exists so admin tooling that probes for
  the platform's locale fallback finds it instead of printing a
  not-found warning

### Fixed
- the request-queue names status tooling reads through the MIB now
  match the platform: a group's TMS servers share one queue stored as
  <group>_TMS (previously the bulletin board kept a private "2.TM"
  spelling and only psr rewrote it, so MIB replies showed the wrong
  name), and every server instance keeps its own
  five-digit-zero-padded <group>.<srvid> queue. Pinned on 12.2.2 in
  pytests/test_queue_names.py
- the domain configuration unload matches the platform: dmunloadcf
  is textually idempotent through dmloadcf, spells the unlimited
  MAXRETRY as MAXLONG on load and emit, omits the load-only TYPE and
  DMTLOGSIZE parameters, and reads-and-drops sections it does not
  model (DM_EVT_IN, DM_EVT_OUT) so the platform's own unload always
  loads back (pinned on 12.2.2 in pytests/test_tmloadcf.py); garbage
  before any section still answers with the platform's syntax-error
  shape (offending line, caret, CMDGW_CAT:1545 trailer), only unknown
  *DM_* sections are skipped
- groups carry TMSCOUNT end to end now: tmunloadcf emits the
  effective count plus MRM=N for every group, and the unloaded text
  loads back through tmloadcf. The platform default is uniformly 3,
  with or without a TMSNAME, for the unload value and for the number
  of TMS servers booted (pinned on 12.2.2 in
  pytests/test_tmloadcf.py)
- tmadmin changetrace: the command lexer unquotes arguments now
  ("-i \"10\"" is ten, matching the platform), a targeted change
  answers `Trace configuration of server <id> in group <grp> changed`
  per server, a machine-wide change answers the machine line, and
  failures carry the platform's catalog codes on stderr
  (TMADMIN_CAT:1198 for a non-numeric -i, TMADMIN_CAT:114 for a
  duplicate argument, TMADMIN_CAT:164 for an unknown group,
  TMADMIN_CAT:145 plus the usage line for a syntax error), and the
  `chtr` alias answers the same shapes; pinned on 12.2.2 in
  pytests/test_tmadmin.py
- T_SERVER MIB GET carries per-server TA_NUMENQUEUE/TA_NUMDEQUEUE
  counters, attributed to the TMQUEUE/TMQFORWARD process performing
  the /Q call (the status tooling sums them into "# Calls"; pinned on
  12.2.2 in pytests/test_qconditions.py)
- install-tests/build clean now removes every spy-capture artifact
  (the generated-stub copies `spy-*.log.stub` survived a suite run and
  dirtied the tree)
- a duplicated dead `TPQEXPTIME_NONE` branch in the staged enqueue path
  (a copy-paste artifact of the direct path); the staged path also
  validates `TPQPRIORITY` range now, like the direct path and the
  platform's tpenqueue
- TM_MIB runtime views used by third-party status tooling: T_SERVER GET
  now always carries TA_GRPNO (the filtered views ask for it and the
  platform returns it, pinned on a booted 12.2.2 domain), and
  T_SERVERCTXT GET answers success with zero rows instead of
  "Unsupported TA_CLASS" - only multithreaded servers appear in that
  class, one row per active dispatch context with TA_CURRSERVICE
  showing the in-flight service, so an all-single-context domain reads
  zero rows; T_SERVER GET now reports TA_CURRSERVICE only with
  MIB_LOCAL, matching the platform's field gating

## [1.0.23] - 2026-12-28

### Added
- an installation-supplied banner: $TUXDIR/udataobj/banner.txt (shipped
  with a default fuxedo/MIT-licence text) is printed to stderr by
  tmadmin and qmadmin, the platform's banner stream, and a missing file
  prints nothing. A site can drop in a replacement banner without
  rebuilding; pinned by pytests/test_tmadmin.py
- docs/compat.md and the README now list the verified platform ports
  alongside RHEL: Solaris 11.4 x86, AIX 7.2 ppc64, and Solaris 10
  SPARC, with RHEL carrying the only per-row description (full suite
  per release)
- docs/compat.md: the public inventory of Oracle Tuxedo compatibility
  coverage, grouped by area with one row per suite and what it pins;
  linked from the README, and new compat tests must extend it in the
  same commit
- Property tests over random FML16/FML32 buffer histories
  (tests/compat/fuzz): every add/change/delete/concat is checked
  against a reference model, snapshots round-trip through
  tpexport/tpimport byte-exact with FLD_LONG narrowed per the runtime
  generation (12.x sign-extends, 22.x zero-extends), plus a boundary
  table per type. Runs identically against fuxedo and the 12.2.2/22.1
  libraries.
- The tperrno/tpurcode preservation matrix (tests/compat/errno)
  pinned against 12.2.2 and 22.1: which client calls clobber a
  latched failure (tpfree, tprealloc, tptypes, a successful
  tpexport) and which leave it alone (tpalloc, the FML calls), the
  malformed-import TPESYSTEM, and tpterm's success value
- Event MIB support for system events: new evt_mib.h defines the event
  buffer fields (TA_EVENT_NAME, TA_EVENT_SEVERITY, TA_EVENT_LMID,
  TA_EVENT_TIME, TA_EVENT_USEC, TA_EVENT_DESCRIPTION), the BBL posts
  the .SysServer* catalog (.SysServerDied, .SysServerState,
  .SysServerRestarting, .SysServerMaxgen, .SysServerCleaning) with the
  failing server's T_SERVER record, and event expressions match as
  regular expressions so wildcard subscriptions like \.SysServer.*
  work. Event subscriptions accept a delivery class in either the
  tpsubscribe flags or evctl->flags (the platform accepts only one
  spelling per release; fuxedo takes the union so both compile) and
  TPEVSERVICE delivery invokes the named service through a tpcall.
- CI uploads ULOGs and domain configs as artifacts when a job fails, and
  the pytests keep their scratch trees on failure (FUXTEST_KEEP=1), so a
  failed run leaves a post-mortem instead of nothing

### Fixed
- qmadmin matches the platform's startup shape (pinned on 12.2.2 and
  22.1): the device echoes as QMCONFIG=<device> on stdout before the
  first prompt, and a missing device answers Q_CAT:1101 on stderr plus
  the usage line on stdout with no banner
- tmadmin matches the platform's stream split: all command output and
  errors (invalid commands, read-only refusals, chgserver/suspend/adv
  errors, crdl/crlog and transaction messages) now go to stdout; only
  the boot-mode notice, usage errors, and session-fatal attach errors
  stay on stderr: scripts parse stdout for command results, so
  stderr-only output hid failures from them
- admin tool behavior closes gaps pinned on 12.2.2 shapes: the
  tmadmin boot-mode notice moved to stderr (down-domain detection greps
  stderr), runtime T_SERVER answers TA_BASESRVID/TA_MIN/TA_CLOPT, its
  SET takes the documented long TA_STATE forms (ACTIVE/INACTIVE/
  DEACTIVATED, replying with TA_STATE), qcreate rejects a duplicate
  queue with Q_CAT:1437 + Q_CAT:1216, and qspacecreate requires a
  device (Q_CAT:1428 + Q_CAT:1295 when none exists)
- tpcall() no longer forwards TPNOBLOCK into its internal reply wait:
  the flag governs request queueing only, and a queued call still
  blocks for its reply, so MIB calls made with
  TPNOTRAN|TPNOCHANGE|TPSIGRSTRT|TPNOBLOCK get their answer instead of
  a spurious TPEBLOCK whenever the service is slower than a scheduling
  slice; same change on the workstation tpcall path. pinned by
  install-tests/blocktime on 12.2.2/22.1 semantics
- the bulletin board lock semaphore no longer leaks one array per
  killed or recycled domain: it is keyed like the board (derived from
  IPCKEY) instead of IPC_PRIVATE, and board creation validates and
  replaces a leftover at that key, so a domain reusing a key cleans up
  after a killed predecessor. On a shared machine enough killed
  domains exhausted the kernel SEMMNI pool and boots began failing
  with "Semaphore creation failed: No space left on device"
- tests/compat/fuzz models the export's 32-bit narrowing of longs
  value-wise, not by copying the first four bytes of the native
  representation (the high half on 64-bit big-endian): on AIX every
  positive long mismatched the reference model after an
  export/import round-trip, and the boundary suite failed the same way
- GWTDOMAIN logs the peer's rval and rcode when a forwarded call fails
  on either side, so a future cross-domain flake names its real error
  in the ULOG instead of surfacing as a bare TPESVCFAIL
- GWTDOMAIN now forwards a remote service failure exactly like a
  same-domain one: the application return code (tpurcode) and the reply
  buffer cross the link, so a /Q failure reaches the caller as
  TPEDIAGNOSTIC with ctl.diagnostic set to the QME code instead of a
  bare TPESVCFAIL that hid which queue operation failed; pinned by
  pytests/test_gwtdomain.py
- pytests/test_gwtdomain.py sets BLOCKTIME=60 on its
  DM_LOCAL_DOMAINS entries (the platform default is 6) so a slow CI
  runner cannot turn a slow forward into a reply-timeout failure
- tests/compat/fuzz builds on platforms where plain char is unsigned
  (AIX): a bare -1 in the boundary-value table narrows in braced init
  under -Werror; written as (char)-1
- Solaris 11 x86 portability and test-harness fixes, verified by a full
  green make check and installcheck on the VM: install-tests/mk/domain.mk
  appends to LD_LIBRARY_PATH instead of replacing it (installs with
  external library dependencies keep working) and defaults CC to gcc
  when the harness picked none (Studio-less platforms have no cc
  driver), the spy suite's scrubbed env carries LD_LIBRARY_PATH and its
  normalizer folds the Solaris -lstdc++/runpath link-driver additions,
  and make dist ships everything the build and test trees reference
  (third_party, install-tests, pytests, tests, include/tpadm, the src
  headers, fux.env.in, udataobj/buildlibs.in, the field tables, RM)
  via a dist-hook, validated by a clean-tree configure/build/check
  from the tarball
- Portability for the older Solaris toolchain (gcc 7.3, verified on
  Solaris 11.4 x86): the fuxfs POSIX shim's path gains the implicit
  string conversion std::filesystem::path provides, so stream
  constructors taking a path compile again; Ustrerror copies with an
  explicit length instead of strncpy(dst, msg, sizeof-1), which gcc
  <= 7.3 miscompiles into overlapping stores that zero over the copied
  bytes, leaving the buffer empty at runtime
- make dist ships the view test fixtures (tests/compat/view16test.v,
  view32test.v)
- tmloadcf, dmloadcf and tmboot speak the platform's catalog shapes
  on their failure paths, pinned against 12.2.2 and 22.1, so
  load-error and boot-output parsers see the codes they key on:
  tmloadcf syntax errors gain the CMDTUX_CAT:866 trailer after the
  caret block, dmloadcf the CMDGW_CAT:1545 trailer, semantic refusals
  carry CMDTUX_CAT:883 (active node), 868 (non-master) and 8422
  (SECURITY missing in 22.x mode), and declining the overwrite prompt
  is quiet; tmboot prints CMDTUX_CAT:1685 for a server that fails to
  initialize (in place of the process-id line) and CMDTUX_CAT:821
  INFO for a duplicate server. Boot and shutdown status now uses the
  platform's streams and layout: tmboot and tmshutdown write their
  status to stderr, with the "Booting ... processes" section headers
  and the "N processes started." summary counted over servers that
  actually started
- tmadmin grows the platform's session modes, pinned against 12.2.2:
  attaching with no live bulletin board prints "No bulletin board
  exists. Entering boot mode." and only the boot command set answers
  (boot/shutdown, TLOG and device administration); a successful boot
  inside the session prints "Attaching to active bulletin board." and
  ungates it. Read-only mode no longer executes boot/shutdown (they
  are refused like the other mutations) and crdl/dsdl/indl stay allowed
  because they never touch the bulletin board; printevents stays
  available there as the monitoring entry point the event suite and
  admin tooling rely on. The cannot-become-administrator notice prints
  only against a live board
- pytests/test_udstream.py's generated echo server used a Python
  conditional in tpsvrinit (return 0 if ... else -1), so buildserver
  rejected the C source and the whole pytest job failed at compile
  time; a plain C conditional now
- qmadmin reports Oracle-shaped queue manager diagnostics pinned against
  qmadmin(1) on 12.2.2 instead of its invented QMEBADQUEUE/QMEOS
  tokens: Q_CAT:1241 when qopen cannot open a queue space, Q_CAT:1473
  when qspacecreate finds the ipckey already in use, Q_CAT:1574 for an
  invalid or unknown queue name from qset/qcreate/qchange, and
  Q_CAT:1428 (+Q_CAT:1295) when queue space creation fails; admin
  tooling that parses qmadmin output keys its exceptions off these
  codes
- install-tests/appdir's server returned tpadvertise()'s result from
  tpsvrinit() (1 on success), so it signaled init failure and, with
  RESTART=Y, boot-looped while the client blocked; same pattern in
  pytests/test_udstream.py. Both map the advertise result to the
  tpsvrinit convention now, and the appdir client runs under the suite
  timeout so a dead server fails instead of hanging
- tmadmin's crdl (and the defaults parser) accept quoted numeric
  values: the platform's lexer strips quotes before conversion, so
  crdl -b "500" -z "/tmp/TLOG" works there; fuxedo extracted the
  number straight from the stream, choked on the quote, failed the
  stream, and never reached the -z option ("-z device is required")
- tmloadcf reads the ubbconfig from standard input when no file is
  named: it reopened /dev/stdin, which fails on pipes and surfaced
  as a raw "iostream error" for any piped input
- tmloadcf and dmloadcf print parser failures in the platform's
  shape, pinned on 12.2.2: a blank line, the offending line, a caret
  at the failure column, "syntax error", exit 1. garbage lines, bare
  tokens before any section, and unknown section headers all answer
  this way now; previously garbage parsed leniently into an empty
  configuration or printed a one-word error
- tpadvertise() returns 1 on success like the platform (fuxedo
  returned 0), and refuses service names beginning with '.' with
  TPEINVAL (pinned on 12.2.2, LIBTUX_CAT:1420), except names the
  platform's own admin services under ".TM" and names the server
  declares in its buildserver dispatch table - the blanket rule killed
  the BBL (.TMIB), the event servers (.TMEVT, advertised dynamically
  from an empty dispatch table, caught by CI's eventbr), and would
  have hit GWTDOMAIN's .TM at boot
- the service table accepts long service names like the platform:
  12.2.2 on a booted domain advertises names well past the 128-byte
  XATMI_SERVICE_NAME_LENGTH API struct size (255 verified on both, 300
  accepted by the platform), so the bulletin board service, routine,
  and message name fields grow to 256 and longer names are refused
  with TPEINVAL (the platform accepts even longer; the tail is
  unpinned and the limits suite checks the bound only under fuxedo).
  Dispatching a long-named service, TPSVCINFO.name silently truncates
  to XATMI_SERVICE_NAME_LENGTH-1 characters + NUL while tpcall
  matches the full advertised name (pinned on 12.2.2: a 255-char name
  called by its full text delivers 127 chars); fuxedo's dispatch path
  previously threw length_error out of the bulletin-board copy. the
  limits suite pins the truncation with a live client call on both
  platforms
  other punctuation, spaces, and long names advertise fine up to 127
  characters, the XATMI_SERVICE_NAME_LENGTH buffer minus its NUL;
  128 is refused with TPEINVAL
- install-tests/tmadmin diffs the booted-state psr/psc output
  against golden snapshots that match Oracle 12.2.2 byte for byte
- tx_open()/tx_close()/tx_info() outside any application context
  match the platform (pinned on 12.2.2): tx_info answers
  TX_PROTOCOL_ERROR without touching configuration, tx_open answers
  TX_FAIL, tx_close answers TX_OK; previously the trio threw
  std::runtime_error across the ABI when TUXCONFIG was unset.
  tx_open() also refuses to lazily attach: with a loadable
  configuration but no tpinit() the platform still answers TX_FAIL
  (verified on 12.2.2 with and without TUXCONFIG), where fuxedo
  returned TX_OK through the implicit client attach
- tests/compat/tx pins the no-context tx trio on fuxedo and the
  12.2.2/22.1 libraries
- tpcall() validates its arguments before the session check like the
  platform (pinned on 12.2.2/22.1): a null olen answers TPEINVAL even
  without tpinit(); a well-formed call without a session keeps failing
  with the context error (TPESYSTEM without a bulletin board, TPENOENT
  when a configuration is loaded)
- tpimport() of a malformed binary image answers TPESYSTEM like the
  platform (the unknown-type lookup underneath reported TPENOENT)
- tpterm() returns 1 on success like the platform (fuxedo returned 0)
- Fldid()/Fname() for 16-bit fields resolve through
  FLDTBLDIR/FIELDTBLS like the platform does: previously they routed
  through the 32-bit table cache, so a process exporting both
  FIELDTBLS32 and FIELDTBLS could not look up 16-bit-only names
  (caught by the fuzz suite)
- buildserver/buildclient (and so buildtms) no longer append the
  $LFLAGS environment variable to the link line: the platform build
  tools ignore it entirely (pinned against 12.2.2 and 22.1 with a spy
  driver) and read user link flags solely from the resource manager
  entry, emitted once; an RM link line plus an exported LFLAGS used to
  emit the same objects and libraries twice, breaking link wrappers
- buildserver drops empty service names from comma lists: a trailing
  comma in -s NAME, used to generate a nameless stub declaration and
  dispatch entry, while the platform silently ignores the empty token
  (12.2.2 stub pinned in the spy suite)
- The server lifecycle closes its lost-publish races: the BBL
  watchdog and accesser sweep, tmshutdown's stale-entry and
  post-mortem clears, and the tmadmin bbclean sweep hold the
  bulletin-board lock across the liveness check and pid clear; the
  respawn path re-checks the entry state under the lock so a shutdown
  or DEA racing the restart decision wins; tmboot and tpadmcall
  failure paths clear only the pid that actually died. A racing
  publish could otherwise be overwritten and the server spawned
  twice, leaking a live duplicate (the restart suite caught this
  under container timing)
- TLS identities build against OpenSSL 4 (the const X509_NAME view
  returned by X509_get_subject_name no longer accepts the entry add):
  the self-signed cert now assembles a standalone X509_NAME and sets it
  as subject and issuer, which links on every OpenSSL from 1.0.2 up.

## [1.0.22] - 2026-12-19

### Changed
- buildserver/buildclient carry no platform ifdefs. They link with the
  CC/CFLAGS/LFLAGS env like the platform build tools and append the
  per-platform consumer libraries configure records in
  udataobj/buildlibs (shared C++ runtime, open references of a shared
  libfuxedo). AIX setups source fux.env or export CC=g++ themselves;
  .c inputs are pinned to C automatically when the driver is a C++
  compiler.
- AIX builds libfuxedo as a shared library like every other platform.
  The final links are g++-driven so collect2 emits the -binitfini ctor
  table (a non-C++ driver left iostream ctors unrun in the .so), an
  ar-fuxedo wrapper widens the archiver to -X64 ahead of every
  configure probe, and the threaded toolbox libstdc++ archive is
  linked explicitly so libtool bakes its directory into every
  program's blibpath (the plain libstdc++.so.6 lacks std::thread
  exports and fails at exec otherwise). Toolchain gcc -O2 still
  breaks cross-object exception catches, so C++ keeps the optimizer
  stripped on AIX.

### Added
- Solaris 10 on SPARC (sun4u) builds 64-bit (sparcv9) with a
  source-built gcc 7.5 and OpenSSL 1.1.1, and the full unit suite
  passes 26/26. configure probes newlocale/open_memstream and links
  -lrt/-lsocket/-lnsl, the static C++ runtime probe honors the -m64
  multilib selection, and strnlen callers route through fux::strnlen
  (the OS has none). Buffers stay dereferenceable on
  alignment-trapping hardware: Ftypcvt32 loads through memcpy, and
  embedded VIEW32 descriptors reserve up to 4 pad bytes so the
  descriptor and its view data land 8-aligned; the pad is keyed to
  the field offset so raw copies (Fcpy32/Fextread/endian swap) stay
  consistent, and only the data pointer is rewritten on relink.
  The double-to-long overflow pin accepts the SPARC saturation value.
- SALT-style web services: wsloadcf and wsunloadcf build a SALTCONFIG
  from a SALTDEPLOY XML file, and GWWS serves advertised services as
  REST/JSON endpoints over HTTP/1.1 as well as calls out to REST
  services advertised into the application.
- A reliability harness (reliability/) runs a transactional workload
  under a seeded process killer and checks the ledger afterwards;
  overnight.sh repeats it for long soaks.
- Solaris 11.4 x86-64 builds and passes the full suite with the system
  toolchain: a POSIX filesystem shim with three-way backend detection,
  fcntl queue-folder locks, OpenSSL 1.0.2 API shims with a clear TLS
  gate, and link TLS against a source-built OpenSSL 1.1.
- AIX 7.2 toolchain support: -pthread for the toolbox gcc threading
  headers, the 64-bit ABI via -maix64, a getopt.h probe, HOST_AIX
  build conditionals (clara as a plain -I; no -rpath).
- tmadmin supports default settings, echo/verbose modes, TLOG device lifecycle
  commands, and aborttrans/committrans with real transaction outcomes.
- FML32 supports embedded VIEW32 fields with flat storage, conversion,
  iteration, comparison, copying, and member-level printing.
- FML16 supports iteration, projection, joins, updates, indexing, string
  helpers, and boolean expressions. VIEW16 adds structure conversion, NULL
  handling, options, and expression support with 16-bit count/length layouts.
- mkfldhdr and mkfldhdr32 honor field-table environment defaults and search
  paths, including no-argument fld.tbl generation.
- FML16 and FML32 provide common append, comparison, last-occurrence, checksum,
  and conversion/allocation APIs. FML16 CF calls now perform real type
  conversion through the same engine as FML32.

### Fixed
- tmshutdown removes a stopped server's service advertisements before it
  reports success; they used to linger until the BBL's next watchdog
  pass, so a call routed to the just-shut-down group sat in a dead
  queue until BLOCKTIME instead of failing with TPESYSTEM.
- AIX install-suite builds stay 64-bit when a suite overrides CFLAGS:
  the unit suite appends its includes to the exported flags instead of
  replacing them, and the domain scaffolding exports CXXFLAGS with the
  arch flag alongside CFLAGS (a 32-bit object silently binds nothing
  from the 64-bit archive member on AIX ld).
- AIX make cannot parse the `export VAR` directive and died with
  1254-055 on the generated Makefile, so no top-level target ran; the
  64-bit ar mode now rides inside AR itself (libtool invokes it
  unquoted), which its configure-time probe cannot do via AR_FLAGS
  (that probe compiles a 32-bit conftest).
- GWWS builds on AIX: FIONBIO is a wide constant there and suseconds_t is
  32-bit, so the nonblocking-ioctl and connect-deadline timeval setup need
  explicit casts.
- The fml32 and expr compat tests take FUXEDO_TUX_COMPAT from the build
  rather than from config.h arriving through fs.h include order; a
  silently skipped include had flipped every strict 22.x branch to
  tolerant while CI stayed green.
- fml32: tpimport with a NULL target on 22.x is pinned to the contract
  (the buffer exists, holds the data, and reports at least the content
  length) instead of an assumed size; measured on 22.1, the allocation
  follows an internal growth policy.
- MIB GET and GETNEXT support the documented filter keys for server, client,
  queue, service, service-group, message, and group records. Offline .TMIB
  reads paginate without silently truncating a full reply buffer.
- /Q honors FIFO, LIFO, time, descending numerical priority, and TPQTOP
  ordering. Queue diagnostics, selected-message wait timeouts, TMS_QM
  transaction completion, and multiple staged enqueues now match the platform.
  Queue-space capacity is enforced, and rollback applies retry counts, retry
  delays, ERRORQ, and prepared recovery outcomes.
- FML16 and FML32 reject out-of-range field numbers instead of aliasing them.
  FML16 uses the platform error numbers and rejects allocation sizes that
  overflow its 16-bit buffer header.
- Solaris 11 gcc 7.3: a failed filesystem probe now marks the build
  configured, so the POSIX shim is chosen instead of header-only
  std::experimental::filesystem that cannot link.
- buildserver/buildclient add -lstdc++ when no static C++ runtime archives
  exist (Solaris, AIX) and embed a $TUXDIR/lib runpath so executables find
  libfuxedo where ld.so does not search /usr/local/lib.
- tmshutdown removes the bulletin board before tpterm; the old order used
  the mib singleton after tpterm freed it, which Solaris heap reuse turned
  into reads of recycled stdio buffers.
- userlog resolves the process name with getexecname on Solaris
  (/proc/self/comm is Linux-only, so every ULOG line said "unknown").
- Request queues dispatch FIFO: requests shared a per-service mtype, so a
  server drained queued calls in service-table order instead of arrival
  order; Linux masked it behind wake-up timing, Solaris exposed it every
  run. Service priorities remain API surface without scheduling effect.
- AIX: the toolbox gcc -O2 runtime drops the unwind registration that C++
  catch frames need in the static-tool link shape, so any throw whose
  handler lives in -O2 code terminated instead of unwinding; the AIX
  configure block now strips -O from C++ flags. transactional() no longer
  creates a transaction context, which attaches to the bulletin board,
  just to test for one, so dead-context flag probes stay inside the
  exception boundary. dmlink builds and walks its fd_sets fd by fd
  (the word-reinterpreted byte bitmaps only coincide with fd_set layout
  on little-endian). Full unit suite 26/26 on AIX 7.2 POWER8.
- install-tests recipes are portable: the --no-as-needed probe is exported
  once, $(MAKE) replaces bare make, "! cmd" replaces the ksh93-pattern
  !(cmd), grep -E/-oE uses became plain grep or sed where Solaris grep
  lacks those flags, and blocking clients run under $(TIMEOUT), a probe
  that falls back to mk/timeout.sh where GNU timeout(1) does not exist.
- userlog resolves the process name on AIX from the /proc/<pid>/psinfo
  record: the guest has no /proc/self, object/a.out is not a link on
  every level, and the toolbox headers hide the kernel process-table
  interface, so the record is scanned for the exec path (absolute beats
  relative beats bare name; argument lists and the constant a.out object
  name are rejected). The scan alone lost to binary time fields that
  momentarily read as text (a ticking field resolved the BBL as
  "OTHER"), so the primary source is now libperfstat's perfstat_process
  proc_name, with the scan kept as a fallback. The library is appended
  after the objects (one-pass AIX ld drops it otherwise) and
  buildserver/buildclient add it to the consumer tail they compose, so
  every suite binary links.
- The built-in tpsvrinit/tpsvrdone/tpsvrthrinit/tpsvrthrdone defaults are
  weak, so a server defining its own hooks overrides them and AIX ld
  stops printing a duplicate-symbol warning on every server link.
- AIX install-tests link the way the tools themselves link: gcc defaults
  to 32-bit objects while the AIX libfuxedo build is 64-bit (-maix64), so
  the suites take their arch flag from the CFLAGS env that
  buildserver/buildclient already honor, and the one direct compile joins
  them; both probes live in install-tests/mk/domain.mk so standalone
  suite runs behave like the top-level check. buildserver/buildclient
  links on AIX are driven by the C++ compiler (only the g++ driver passes
  -binitfini with the init table the exception personality needs, and a
  cc-driven link catches nothing), pin each .c source to C with its own
  -x c pair - one spanning region loses symbol definitions on the toolbox
  gcc - and append OpenSSL and libm, which a static libfuxedo references
  directly. The unit suite compiles and links with -maix64 plus the
  OpenSSL archives, and the resource-manager --no-as-needed wrapper is
  GNU-ld-only. AIX C++ compiles use -pipe to skip per-TU temp files, and
  the harness carries a ksh timeout and pgrep stand-in (GNU timeout and
  procps do not ship with AIX), with every blocking recipe on $(TIMEOUT).
- install-tests detect fuxedo by $(TUXDIR)/bin/fux, not by libfuxedo.so:
  shared installs have no libfuxedo.a and the AIX build is static-only,
  so the library probe sent conv, eventbr, and tpforward down the
  platform branch and skipped fuxedo-only coverage.

## [1.0.21] - 2026-12-10

### Added
- Domain, workstation, and Jolt connections enable TCP_NODELAY and
  SO_KEEPALIVE, with TCP_KEEPIDLE and TCP_KEEPINTVL set to 60 seconds on
  native endpoints and the Java client.
- The optional core Java API (--enable-jolt-java) installs as
  udataobj/jolt/jolt.jar. JSL provides its name-based TLS bridge with
  bulk-file service definitions, typed and nested FML32 occurrences, failed
  application replies, and transaction propagation.

### Fixed
- WSL forwards failed service replies with their payload, application code,
  and error detail, and no longer requires a client certificate that its
  client verification callback would accept unconditionally.

## [1.0.20] - 2026-12-10

### Added
- check-clean snapshots the sources into fresh out-of-tree build and install
  directories, with compiler and loader paths scrubbed. Python bindings are
  rebuilt locally and their loaded libraries and tool paths are verified
  against the selected TUXDIR.
- Fextread reads the external FML16 representation through the same field
  parser as ud, with conversion support for every FML16 base type.

### Fixed
- T_SERVER GET and GETNEXT honor TA_STATE for live and offline reads;
  ACT on a stopped application returns zero rows, matching the platform.
- tpenqueue and tpdequeue accept and forward TPNOTRAN, and accept
  TPNOBLOCK, including calls routed through TMQUEUE.
- tmadmin lists resource-manager servers and queues, displays their public
  service and queue names, and omits the extra printserver State column.
  Queue-server advertisements show the queue space and routine separately.
- qmadmin qscan now sets message-selection filters, qlist lists the selected
  messages, and qinfo defaults to the queue selected by qset. qspacelist
  and ipcs report queue-space metadata, with file-layout emulations marked.
- Process liveness treats zero and negative PIDs as dead, fixing a race
  where the BBL clears a stopped PID and forced shutdown checks the caller's
  entire process group instead.
- tmshutdown reports reply failures, waits briefly for the target's final
  state, and does not remove the bulletin board after a failed shutdown.
- The Python demo test preserves the active interpreter in server PATH and
  prints listener and ULOG diagnostics if the HTTP endpoint never opens.
- Python scratch cleanup shuts down any remaining domains before deleting
  their directories, including assertion-failure paths.
- ud uses the ud32 stream parser and replaces its accumulation buffer with
  each reply, so blank-line sends, new buffers, and EOF handling match.
- FML16 system fields resolve through udataobj/Usysflds instead of a
  hard-coded table, matching the field file shipped by the platform.
- Bundled executables locate libfuxedo through ORIGIN/../lib instead of a
  host-specific RPATH, so boot tools and application servers cannot load
  different fuxedo builds from the same bundle.
- CLOPT -s service:function advertises native and Python services with the
  correct service and routine names, including a dynamic PY-only dispatch
  table with no tpsvrinit advertisement.
- Duplicate field numbers resolve to the last definition in the field
  table, matching the book and platform behavior.
- BBL respawn uses fork/execvp, keeping APPDIR-aware restarts working on
  older glibc without posix_spawn chdir actions.
- tmboot replaces inherited PATH and LD_LIBRARY_PATH with the machine
  ENVFILE values so server runtime dependencies are honored; clients keep
  their existing environment precedence. This restores Oracle XA bankapp
  boots when the caller exported only the fuxedo library path.
- tmadmin psc lists dynamic primary and secondary advertisements with the
  dispatch routine name, and psr names secondary queues #S.RQADDR.
- tpadmcall and .TMIB honor TA_FILTER through Fproj32, preserving the
  common MIB reply fields. Offline T_SERVER reads expand every configured
  instance through MAX, for GET and GETNEXT alike.
- Fstrerror, Fstrerror32 and tpstrerror return the platform's catalog
  strings. Internal diagnostic details are logged only when built with
  FUXEDO_DETAILED_ERRORS.
- tmboot and the BBL respawn no longer fail every server when APPDIR
  is a colon-separated search list (the platform idiom:
  APPDIR="$HOME/domain:$ROOT/bin:$ROOT/lib"): exec still searches
  every component, and the process working directory is the FIRST
  component, not the literal colon string. A Python-server suite that
  boots from such an APPDIR saw every exec fail with no ULOG line
  before this.
- qmadmin tokenization keeps quoted empty arguments (qspacecreate
  ... "" 'y' 16): the empty string is a real argument, so the
  positional answers no longer shift and the "Blocking factor" prompt
  cannot swallow the next script line.
- qspacecreate leaves the freshly created space open, like the
  platform, so a qcreate right after qspacecreate works without an
  explicit qopen.
- A stale bulletin board from a killed domain or an older build no
  longer bricks the next boot with a bare "shmget failed: Invalid
  argument": an unattached board with the same key is removed and
  recreated, and a board that blocks (still attached, smaller than
  this build's layout, or owned by another uid) produces an error
  naming the key, the sizes, the owner, and the ipcrm command.

## [1.0.19] - 2026-12-09

### Added
- Per-advertisement request counters in the bulletin board, bumped in
  shared memory on every dispatch: printservice "# Done" and MIB
  T_SVCGRP TA_NUMREQ report real per-(service, server) counts instead
  of zeros. printservice now reads the bulletin board directly, prints
  the server's program name, a live "# Queued" from the queue, and a
  Status column in the platform's AVAIL/SUS vocabulary (the MIB keeps
  ACT/INA/SUS/PAR, pinned from the 12.2.2 MIB reference).
- bbstats reports the cumulative domain counters: requests dispatched,
  transactions begun, committed and aborted (the counters already fed
  T_MACHINE).
- *SERVICES entries are first-class configuration: tmloadcf validates
  the section (duplicate names and unknown ROUTING are rejected), the
  attributes (SVCTIMEOUT, LOAD, PRIO, AUTOTRAN, TRANTIME, BLOCKTIME,
  BUFTYPE, ROUTING) are carried into the bulletin board at boot, and
  MIB T_SERVICE lists every configured service whether or not a server
  advertises it - the platform's semantics, pinned on 12.2.2
  (IDLESRVC: present in T_SERVICE with state ACT, absent from T_SVCGRP
  and psc). tmunloadcf emits the section.
- SVCTIMEOUT is enforced: the BBL watchdog kills a server whose call
  runs past the limit and answers the waiting caller TPESVCERR with
  tperrordetail TPED_SVCTIMEOUT, the platform's behavior pinned in
  tmp/detprobe; a RESOURCES-level SVCTIMEOUT sets the domain default.
- printserver carries the platform's wider columns: RqDone, Load Done
  (sum of service LOAD units), 2ndQueue Name, and Current Service;
  printqueue and T_QUEUE TA_NQUEUED/TA_WKQUEUED (plus the totals) read
  the live kernel queue depth instead of zeros.

### Fixed
- Server processes no longer appear in tmadmin pclt or MIB T_CLIENT:
  they run on internal client slots, and the platform keeps them out of
  the client listing (pinned on 12.2.2, where a two-RM domain's pclt
  shows only the admin session).
- The tmadmin print family follows the platform layouts pinned on
  12.2.2: printqueue column widths and right-justified counters,
  printclient as the LMID/User/Client/Time/Status/Bgn-Cmmt-Abrt table
  (tmadmin lists its own session, like the platform; Time is real,
  Status and the per-client tallies are not tracked per client),
  printgroup as the per-group parameter block, printroute with the
  Type column (SERVICE) and nothing at all when no routes exist,
  printnet and printinterface silent in a single-machine domain.
- tmadmin psc matches the platform table: internal .TM* services
  (.TMIB, .TM, .TMEVT) no longer appear, the gratuitous "# Queued"
  column is gone, and the column widths and spacing follow the
  platform layout pinned on 12.2.2 (Prog 9 silent-truncate, ID 2,
  Machine 7).
- tmadmin psr/pq queue addresses match the platform layout: generated
  request queues are named with five-digit zero-padded group and server
  ids (00001.00010), and the BBL queue is the IPCKEY in decimal, not
  .BBL. Resource-manager (TMS) servers no longer appear in psr and
  their queues no longer appear in pq; the platform treats them as
  internal and lists none, pinned on 12.2.2 against a two-RM domain
  (Oracle XA + TUXEDO/QM).
- The machine ENVFILE no longer overrides variables the process already
  exported: the file provides defaults for booted servers and joining
  clients, the environment wins, like the platform. An ENVFILE that
  sets FIELDTBLS32 (PeopleSoft domains, bankapp) used to clobber a
  caller's tables and broke ud32/.TMIB access from monitoring tools.
- AUTOTRAN transactions drove their two-phase outcome at tpreturn
  without touching the begun/committed/aborted counters, so T_MACHINE
  and T_SERVER transaction statistics undercounted every
  platform-begun transaction; the counters move at the outcome site
  now (begun == committed verified under a bankapp deposit load).

### Fixed
- tmadmin "Transactions active" and MIB TA_CURGTT reported the
  transaction table's high-water length, so the in-flight count never
  came back down; they count live entries now.
- tmadmin printservice/printgroup headers sat one to two characters off
  their own column widths, which cut into left-justified values
  (group names, service routines) for anyone parsing the tables.
- printserver/printservice/printqueue clip values that overflow their
  display column, the way the platform does: most columns show the cut
  with a '+' marker, the Prog Name columns truncate silently
  (pinned on 12.2.2 with server, queue and service names of 12 to 17
  characters).
- ud32 aborts (uncaught exception) on an input field name the loaded
  tables do not know; it now reports the unknown name on stderr and
  stops, like the platform's syntax-error message.

## [1.0.18] - 2026-12-07

### Fixed
- tpadmcall allows the reply buffer to be the request buffer, like
  the platform; third-party admin tools pass the same FML32 buffer for
  in and out (found via JTux's OTPTuxConfigSelf).
- tmshutdown -w escalation no longer clears a server's pid slot when
  the process survives SIGKILL (the "shutdown failed (?)" path): a
  cleared slot would hide a live server from the next boot's duplicate
  check and allow a second instance of the same server.

### Added
- The string-specialized FML32 convenience family Fadds32 and Fchgs32
  (Ffinds32/Fgets32 already existed). Runtime-pinned on 12.2.2
  (tmp/fsprobe): they convert like the CF* calls with FLD_STRING
  (string into long/carray targets works), and Fchgs32 upserts - a
  change when the occurrence exists, an add otherwise, with
  empty-string gaps. Fchgs32 surfaced as a missing symbol while
  building the original tuxmodule Python bindings
  (henschkowski/tuxmodule) against fuxedo - that module now imports,
  tpinit's and tpcall's, growth replies included.
- T_CLIENT as a live TMIB class: one row per attached client (PID,
  CLTNAME, USRNAME, LMID, STATE, a fuxedo-format CLIENTID), with
  TA_PID/TA_CLTNAME/TA_USRNAME equality filters and TA_FLAGS=MIB_SELF
  matching the caller's own row - from a service request through
  .TMIB the caller is the requester, like the platform. Verified
  against 12.2.2: the class answers ACTIVE rows with cltname "ud" for
  ud32, servers do not appear as clients, and a plain client's direct
  tpadmcall is refused TPEPERM where the .TMIB service path is open
  (fuxedo keeps the direct path open, recorded as a divergence).
- ud/ud32/wud32 now join with the client name "ud" like the platform
  (pinned on 12.2.2: the T_CLIENT row for the tool shows cltname
  "ud"); -C still overrides.
- The Domains configuration classes in the TMIB: T_DM_LOCAL, T_DM_REMOTE
  and T_DM_TDOMAIN answer GET/GETNEXT as read views over BDMCONFIG
  (found by driving the CPAN Tuxedo::Admin module, which queries them
  through ud32). Everything answers in one reply; TA_MORE=0 ends
  cursor loops.
- TA_FLAGS=MIB_SELF is honored on live T_SERVER GETs: the reply carries
  only the calling process's own server record (tpadmcall(3c)
  semantics; third-party tools like JTux read their own configuration
  this way). On a single-machine domain MIB_LOCAL asks for the local
  view, which is the only view there is.

## [1.0.17] - 2026-12-07

### Added
- tperrordetail() and tpstrerrordetail() with the TPED_* detail codes.
  String table and edge behavior match the platform exactly (probed on
  12.2.2 and 22.1.1): codes 1..19 return the platform wording, other
  codes an empty string, a nonzero flags argument NULL;
  tperrordetail(0) reads the per-thread detail, any other argument
  returns -1; the detail resets together with tperrno on the buffer
  family's success paths. The caller-side TPED_SVCTIMEOUT detail will
  arrive together with SVCTIMEOUT enforcement.
- Fgetsa32: the field value as an allocated FLD_STRING conversion the
  caller frees. The platform crashes when handed a non-NULL len
  argument (12.2.2 and 22.1.1); fuxedo sets *len instead.
- Fnum32 (field occurrence count) and Fsprint32 (printable form into a
  caller-sized buffer, unbounded like the platform; a NULL destination
  returns FEINVAL where the platform crashes).
- wud32: the workstation form of ud32. Same input format and flags,
  but the client always talks to a WSL listener over WSNADDR (TLS,
  trust-on-first-use pins) and refuses to run without one instead of
  falling back to the local bulletin board.

### Changed
- Servers now run with APPDIR as their working directory, like the
  platform: tmboot's spawn and BBL's restart both chdir before exec,
  so relative paths in services (and the stdout/stderr capture files)
  resolve in APPDIR. Found by a Rust FFI demo server that reads a
  data file relative to its working directory.
- UBB *SERVERS: MAX now defaults to MIN, like the platform (probed via
  tmunloadcf on 12.2.2: MIN=2 alone yields MAX=2). Previously MIN=2
  without an explicit MAX silently booted a single instance. MAX < MIN
  is rejected at tmloadcf.
- Falloc32(F, 0) fails with FEINVAL, matching the platform (probed on
  12.2.2); F may be 0.
- buildclient/buildserver place CFLAGS before the input files and the
  user -l libraries before the Fuxedo libraries, the platform's link
  order: -x language overrides in CFLAGS now reach the sources (the
  .bcl-as-C++ build style), and static wrapper libraries resolve their
  ATMI references against libfuxedo.
- A routed tpdequeue no longer forwards TPQWAIT/TPQTIME_* to TMQUEUE:
  the caller's retry loop owns the wait (one attempt per second, the
  documented design), so a dequeue waiting on an empty queue sees a
  message the moment another process enqueues it. Previously the
  single-threaded TMQUEUE blocked in its own wait while the satisfying
  enqueue sat behind the request in the same queue, and the wait
  always expired TPETIME.

## [1.0.16] - 2026-12-06

### Added
- tmadmin grows the print* family: printgroup (pg, live group state -
  ACTIVE when any server of the group is up), printclient (pclt,
  connected clients from the bulletin board), printroute (prt),
  printrm (groups with OPENINFO/TMSNAME), printnet and printinterface
  (empty listings on single-machine domains, matching the platform's
  SHM shape).
- GWTDOMAIN honors MAXRETRY and RETRY_INTERVAL from DMCONFIG's local
  domain: RETRY_INTERVAL (default 60s, like the platform) replaces the
  hardcoded 30s reconnect pause, MAXRETRY bounds consecutive connect
  attempts before the remote stays down until dmadmin connect (0 turns
  automatic retry off; the platform's default, unlimited, stays the
  default). dmloadcf rejects RETRY_INTERVAL combined with MAXRETRY=0,
  like the platform.
- Runtime MIB SETs through the .TMIB service (T_SERVER state changes,
  T_APPQMSG delete-by-id) now require an administrator client, like
  the platform: the requester's uid (carried in cltid) must match the
  bulletin board owner or be root; others fail with TPESVCFAIL and
  TA_ERROR=TAEPERM. GETs stay open.
- WSL tells WS clients the domain's SCANUNIT at login, so
  tpsblktime/tpgblktime over a workstation link enforce the same
  millisecond-unit rule as native clients (older WSLs simply omit it
  and the seconds defaults apply).
- T_GROUP GET on a running application reports live state (ACTIVE /
  INACTIVE derived from the group's servers) instead of the static
  configuration default.

### Fixed
- WS tpgblktime(0) answers the TPBLK_ALL value like the native path
  instead of always 0.

## [1.0.15] - 2026-12-05

### Added
- tpscmt(3c): sets the TP_CMT_LOGGED/TP_CMT_COMPLETE commit-return
  characteristic and answers with the previous mode, pinned against
  Oracle 12.2.2 (exactly one flag bit, TPEINVAL otherwise, works inside
  and outside a transaction).
- The 16-bit FML I/O family: Fprint/Ffprint write the name/value text
  form (field names resolved through the field tables only, like the
  platform), Fwrite/Fread dump and restore the binary buffer image.
- Command line compatibility sweep against the Oracle 12.2 reference
  and the shipped binaries' own usage output:
  - tmboot: -q (quiet), -c (print the IPC sizing report and exit), -T
    grpname (boot only the group's TMS servers), -t and -E accepted.
  - tmshutdown: -n (print the plan without acting), -q (quiet), -T
    grpname (the group's TMS servers only), -r/-c/-m/-E accepted.
  - tmloadcf, buildtms, mkfldhdr, mkfldhdr32, ud, ud32: -E envlabel
    accepted; tmipcrm: -v and -? accepted.
  - buildclient: -w accepted (workstation support is always linked);
    -o now optional, defaulting to a.out like the platform.
  - buildserver: -g rmname as the alternate spelling of -r, -M as the
    threaded build like -t, -E accepted, -o optional.
  - viewc/viewc32: -v prints the files being processed, -r prints the
    field mapping report.
  - ud (16-bit): the full ud32 flag set (-p -d -e -r -b -n -u -U -C
    -S -E); a numeric -s is the platform's pre-first-call sleep, a
    non-numeric one keeps selecting the service.
  - TMQUEUE: -t timeout sets the queue space's default TPQWAIT window
    (stored in the queue space meta, honored by dequeuing clients).
  - TMQFORWARD: the documented flag set -t trantime (tpbegin timeout,
    default 60), -i idletime, -e (exit when the queues drain), -n
    (forward with TPNOTRAN), -f delay (fire-and-forget forwarding with
    a throttle), -d (a failed service with a reply ends the message:
    off the queue, reply to the failure queue), -b accepted. Multiple
    queues in -q each get a forwarding loop.
- /Q: TPQDELIVERYQOS and TPQREPLYQOS are validated (fuxedo queues are
  always persistent, so every valid value is satisfied) and
  TPQEXPTIME_NONE explicitly marks a message as never expiring.

### Fixed
- A leftover bulletin board segment from a different fuxedo build (an
  upgrade with a crashed or unkilled old domain) could be walked
  through the new binary's offsets and crash the attaching process.
  The segment header now carries its layout size at a fixed offset;
  attach points validate it before touching anything past the header,
  stale foreign segments are rebuilt, and a possibly-live foreign
  domain is reported busy instead of guessed at.

### Changed
- TMQFORWARD -i is the platform's idletime in seconds; earlier fuxedo
  releases read it as a forwarding thread count, which misread the
  classic CLOPT="-- -i 2 -q DEPOSIT" shape.
- tpsblktime follows the platform's SCANUNIT rule on both 12.2 and
  22.1 (pinned on live domains): TPBLK_MILLISECOND on set requires
  SCANUNIT in milliseconds and fails with TPEINVAL on a seconds
  domain, the accepted range is 0..32767, a unitless read on a
  millisecond-SCANUNIT domain fails with TPEINVAL, and TPBLK_MICROSECOND
  reads answer like unitless ones. Earlier releases accepted
  millisecond sets everywhere in 12.x compat mode; the API reference
  pages said 22.1 rejects the unit outright - both were wrong, the
  rule follows SCANUNIT, not the release.

## [1.0.14] - 2026-12-04

### Added
- The MIB exposes IPC queue and runtime statistics the way the
  platform's TM_MIB does. A new T_MSG class reports every queue's
  msqid, message count, current and maximum bytes, and last
  send/receive pids, read straight from msgctl and /proc/sysvipc/msg
  with no fuxedo-side accounting. T_MACHINE carries the domain
  counters (requests dispatched, enqueues, dequeues, transactions
  begun/committed/aborted) and the current accesser/client/GTT counts;
  T_DOMAIN reports the defined queue/service/server counts; T_SERVER
  gains the request and reply queue ids, per-server request and
  transaction counters, and the service currently dispatching. The
  counters live in the bulletin board and are maintained at the
  dispatch, transaction, and /Q choke points; tuxmon runs against
  fuxedo unmodified.
- The /Q MIB classes match the platform's APPQ_MIB field names: T_APPQ
  GET reports the per-queue message count as TA_CURMSG, T_APPQMSG GET
  carries the full message id string as TA_APPQMSGID, and T_APPQMSG
  SET with TA_STATE=INV + TA_APPQMSGID deletes a message by id (the
  queue-clearing diagnostic flow).
- tpimport converts FML32/FML16 buffers from a peer of the other byte
  order: the buffer magic doubles as the endianness marker and the
  receiver swaps the header and every field value to host order
  (nested buffers recursively), so a big-endian BBL and a
  little-endian client can exchange FML buffers. Golden big-endian
  wire images anchor the conversion in tests/impl/endian.
- Runtime T_SERVER SET through the .TMIB service while the
  application runs (pinned on 12.2.2): TA_STATE=INA stops a server
  gracefully, DEA kills it (the reply carries no TA_ERROR, a platform
  quirk), ACT boots it again, and TA_RESTART/TA_MAXGEN/TA_GRACE update
  the live entry; unknown keys or values fail with TPESVCFAIL and
  TA_ERROR=TAEINVAL. The C tpadmcall keeps refusing runtime SETs with
  TPEPROTO, like the platform's library. Live T_SERVER GET accepts a
  TA_SERVERNAME filter and replies carry TA_MORE, and a re-booted
  server re-activates advertisements that a MIB stop had hidden.
- tmboot honors DEPENDSON and SEQUENCE (pinned on 12.2.2):
  administrative servers boot first and alone, TMS before application
  servers, SEQUENCE low to high, and dependencies before dependents.
  tmboot -p num boots up to num servers in parallel (0 means 32) and
  tmboot -w boots without waiting for initialization; the two are
  mutually exclusive like the platform. A failed server with
  dependents asks before booting them (the platform's -y does not
  answer that prompt), and -w logs a warning when a dependency is not
  up yet.
- tmshutdown -w delay waits up to delay seconds per server, then
  forces the shutdown with SIGTERM and SIGKILL (pinned on 12.2.2,
  including the timeout and escalation report lines and the non-zero
  exit when force was needed). Shutdown order now follows the
  platform: application servers without SEQUENCE in reverse
  configuration order, SEQUENCE servers high to low, TMS servers, and
  administrative servers last.
- UBBCONFIG SERVERS accepts SEQUENCE (1-9999) and DEPENDSON; both
  survive a tmloadcf/tmunloadcf round trip and are visible as
  TA_SEQUENCE/TA_DEPENDSON through the MIB.
- Field tables accept the ptr, view32, and mbstring type names the
  platform allows, so application tables declaring them load instead
  of failing every Fldid32 with a parse error; buffer operations on
  those types report a clean error rather than undefined behavior.
- tpadm.h defines the TAE* MIB error codes (TAEAPP through TAEUNIQ).

### Fixed
- A workstation call that fails client-side (e.g. a >32-bit long
  hitting the 32-bit wire encoding) no longer poisons the connection:
  the WSL answered with its own local call descriptors, which only
  matched the client's while both sides allocated in lockstep. The
  WSL now maps its descriptors to the client's, so the next call on
  the connection gets its reply (pinned against a live 12.2.2 WSL,
  where the session survives the failed call).
- tmboot -h/--help and tmipcrm -h print usage and exit instead of
  proceeding to boot or remove IPC resources (mkfldhdr, mkfldhdr32
  and fux had the same fall-through).
- tpexport encodes FLD_LONG as 32 bits like the platform's
  machine-independent format (pinned on 12.2.2 and 22.1.1 for FML32
  and FML): 12.x accepts values in [-2^31, 2^32-1] and reads them
  back sign-extended from bit 31 (2147483648 round-trips to
  -2147483648) with wider values failing TPESYSTEM; 22.x truncates
  any value to the low 32 bits and zero-extends on read (-1 becomes
  4294967295). Embedded buffers narrow recursively. Local IPC and /Q
  persistence keep the full 64 bits - only the exported
  representation narrows. TPEX_XDR64LONG (22.x) keeps 64 bits in the
  export; the 22.1 tpimport misreads that form, so fuxedo round-trips
  it correctly as a superset.
- Fget32/Fget length handling matches the platform (pinned on
  12.2.2): a zero *len means "no limit" and returns the actual
  length, a NULL length pointer is accepted for every field type,
  and a FNOSPACE failure leaves the caller's *len untouched. Before,
  zero or NULL lengths failed with FNOSPACE on fixed-size fields.
- MIB state strings are the platform's full words: T_MACHINE and
  T_DOMAIN report ACTIVE while the application runs and INACTIVE
  from the offline file view (they previously reported a hardcoded
  abbreviation even with the domain up), and T_SERVER reports
  SUSPENDED for suspended servers.
- .TMIB answers MIB failures the way the platform does (pinned on
  12.2.2): the call fails TPESVCFAIL and the reply carries TA_ERROR,
  TA_STATUS, and TA_BADFLD (a missing TA_CLASS reports
  TA_ERROR=TAEINVAL). Before, the service returned success with an
  empty reply.
- CFchg32/CFget32 conversions to and from CARRAY follow the platform
  byte for byte (pinned on 12.2.2): a carray target keeps the exact
  length with no string terminator (an 11-byte value with embedded
  NULs survives a round trip as 11 bytes), a number converted to
  carray is its decimal text without a terminator, and a string field
  read as carray strips its terminator. Before, carray round trips
  grew by one or two bytes.
- The bundle ships udataobj/Usysfl32, the system field table
  (SRVCNM and friends), so FIELDTBLS32=Usysfl32 resolves the way
  applications and generated tool wrappers expect.
- Fextread32 follows the platform's error conventions, all pinned on
  12.2.2: end of input answers FEUNIX (errno untouched) so tools can
  tell EOF from failure, an unknown field name answers FBADNAME, and
  malformed input answers FSYNTAX; nested buffers must be terminated
  by blank lines like the platform requires. Before, all three
  surfaced as an unhelpful Ferror -1.
- The extended FML reader no longer blocks on a live pipe after the
  terminating blank line: request/response streaming against a
  long-running echo or ud-style peer works, and consecutive
  Fextread32 or ud reads on one stream pick up exactly where the
  previous buffer ended. The blank line itself is consumed without
  reading ahead, so repeated reads on one reader neither block on an
  idle pipe nor loop on an empty buffer.

## [1.0.13] - 2026-12-04

### Fixed
- Fmkfldid() is an exported function like the platform declares it, so
  binaries compiled against platform 16-bit FML headers resolve at
  load time (same treatment Fldtype/Fldno got earlier).
- Successful FML32 calls no longer clear Ferror32: the platform leaves
  Ferror untouched on success across the family (Fname32, Fldid32,
  Ffind32, CFget32, Foccur32, Fsizeof32, Flen32, pinned on 12.2.2) and
  only failure paths set it. Code that reads Fstrerror32(Ferror32)
  after a failed call while formatting an error message got an empty
  text before, because the formatting calls themselves reset Ferror.

### Changed
- The FML32 buffer layout now uses the platform's field encodings
  behind a leaner header: fields form one array sorted by field id,
  fixed-size values are packed the way the platform packs them (a long
  field takes 12 bytes, not 16) and variable fields pad to 4 bytes.
  The header is 12 bytes (magic, used, allocated) against the
  platform's 24, so buffers are strictly smaller: any content that
  fits without growing on the platform also fits here, and code that
  silently depended on buffers never moving keeps working after
  migration. Finit32 rejects buffers under 24 bytes like the platform.
  Flat files written by Fwrite32 and queued /Q messages from older
  fuxedo builds are not readable by this build; drain queues before
  upgrading.
- The FML16 buffer layout follows the same rule: the platform's record
  encodings (4-byte short/char records, 6-byte float, 10-byte
  long/double, variable records with a totalsize word, everything
  sorted by field id) behind a 6-byte header against the platform's
  12. Finit refuses buffers under 12 bytes like the platform.

## [1.0.12] - 2026-12-03

### Added
- Fldtype() and Fldno() are exported functions like the platform
  declares them, so binaries compiled against platform 16-bit FML
  headers resolve at load time. They were macros only, which broke
  such binaries with undefined-symbol errors.

### Fixed
- FLD_FLOAT to string conversion uses the platform's 7-significant-
  digit scheme (1234.5f prints as "1234.500"), pinned on 12.2.2.
- Fboolev32 pattern matching (%% and !%) now follows the platform:
  extended regular expressions matched against the whole field value,
  byte-based and independent of the process locale. Before, fuxedo
  used basic regular expressions with prefix-match semantics, so
  conditions written for the platform silently evaluated differently.
  Invalid patterns are rejected by Fboolco32 with FSYNTAX instead of
  aborting at evaluation time, and a numeric field on the left of %%
  is a compile-time FSYNTAX like the platform.
- A comparison against a field missing from the buffer is false for
  every operator (==, !=, >, %%, !%), and arithmetic on a missing
  field yields 0 in the boolean evaluator while Ffloatev32 keeps
  treating the field as 0, all pinned on 12.2.2. Before, %% on a
  missing field read an uninitialized pointer, a crash or corruption
  in long-running servers.
- Fboolco32 string constants follow the platform lexer: 12.x decodes
  only \hh hex escapes, every other backslash stays in the string
  verbatim, and tokens after a complete expression are FSYNTAX
  instead of being silently ignored.
- Comparing a huge double field against a string constant no longer
  overflows a 64-byte stack buffer in the boolean evaluator.
- atmi.h now includes fml32.h, so a translation unit that includes only
  atmi.h again sees FLDID32, FBFR32, and the FML32 entry points, the way
  the platform headers have always composed. Code that reached for Tuxedo
  types through atmi.h alone (older bindings and wrappers often do)
  failed to compile against fuxedo despite correct API usage.

## [1.0.11] - 2026-12-01

### Added
- Ftype32() and the 16-bit Ftype() return the type name behind a
  field id ("short" ... "carray", "ptr", "fml32", "view32",
  "mbstring"); reserved and unassigned types fail with FTYPERR, and
  success leaves Ferror alone, both pinned on Oracle 12.2.2.
  F_error32() logs the current Ferror32 text to stderr with an
  optional prefix, silently when Ferror32 is 0. Fmkfldid32 now accepts
  the pointer and embedded-buffer type ids (0-12) and answers BADFLDID
  instead of -1 on bad input, matching the platform. A full symbol
  diff against the platform headers of every API a large application
  tree references shows the API surface is otherwise complete.

## [1.0.10] - 2026-11-30

### Fixed
- buildserver -s accepts the platform's comma-list form
  "SVC1,SVC2:FUNC": every listed name is advertised and dispatches to
  the one function. Before, the whole list was treated as a single
  service name, so none of the services resolved at call time.
- BLOCKTIME and SCANUNIT now follow the platform defaults: BLOCKTIME
  is a multiplier of SCANUNIT, SCANUNIT defaults to 10 seconds and an
  unset BLOCKTIME makes the effective timeout 60 seconds (6 units when
  SCANUNIT is in milliseconds). Before, an unset pair gave an
  effective 15 seconds and BLOCKTIME alone was read as plain seconds.
  Enforcement stays on fuxedo's one-second cadence, so a configured
  deadline fires within a second instead of up to one SCANUNIT late.
- RESOURCES-level TRANTIME is parsed and becomes the transaction
  timeout of every service without its own SERVICES-level TRANTIME,
  matching the documented two-level hierarchy (default stays 30).
- A corrupt /Q message file (torn write, disk damage, tampering) is
  quarantined instead of hurting the queue: readers rename it to a
  dot-prefixed .bad- name, log the reason and move on to the next
  message. Before, a file without the message header was delivered as
  an empty message and a file with an unparseable numeric header
  failed every dequeue with TPESYSTEM, wedging the queue head.
  Message parsing is also strict about the header terminator now, so
  truncated files quarantine instead of delivering empty payloads.
  Covered by the new install-tests/qcorrupt domain.
- A multi-threaded server whose tpsvrthrinit fails in every dispatch
  thread no longer stalls the boot for 30 seconds and exits. It now
  matches the platform: boot reports Started immediately, the process
  stays alive, the main thread takes over dispatch so requests are
  still served, and tmshutdown -y succeeds. Covered by the new
  install-tests/thrinit domain, passing on both stacks.
- A call routed to a group with no server for the service now fails
  with TPESYSTEM when other groups serve the service and TPENOENT only
  when no group serves it, matching the platform. It was TPENOENT in
  both cases. Covered by the new install-tests/routing domain, which
  also pins the rest of the routed-call error matrix on both stacks:
  a buffer type the ROUTING entry does not cover routes anywhere,
  a missing routing field or out-of-range value fails TPESYSTEM, and
  tpcall with a null *odata fails TPEINVAL.

### Added
- tpconvert() is implemented in both directions, pinned on Oracle
  12.2.2: with TPTOSTRING a CLIENTID/TPTRANID/XID becomes the
  space-separated hex string (byte-exact for CLIENTID and TPTRANID;
  the platform's XID form leaks stack residue, fuxedo always emits
  the deterministic shape), without it the string is parsed back with
  strtol base-16 semantics including signed clamping, partial-parse
  failure and ignored extra tokens. The platform segfaults converting
  an XID string back to a struct; fuxedo parses it instead.
- Compat coverage for nested FML32 buffers (FLD_FML32): occurrence
  ordering, flat-copy isolation inside the parent, the
  copy-out/mutate/write-back pattern (tight Fgetalloc32 copies refuse
  growth with FNOSPACE), overwrite-in-place across growing and
  shrinking sub-buffers with parent integrity, and the
  delete-all/re-add pattern. All pinned on Oracle 12.2.2.
- install-tests/routing, install-tests/thrinit, install-tests/qcorrupt
  and a threaded buffer-management stress case in the unit suite pin
  the behaviors above on both stacks where applicable.
- MAXTRANTIME in *RESOURCES is parsed and caps every tpbegin timeout
  (0 or unset means no cap), per the documented semantics.
- SERVICE TRANTIME is parsed from the UBB (was silently fixed at 30):
  AUTOTRAN transactions now honor the configured per-service timeout.
- tpconnect enforces CONV=Y: connecting to a service not configured
  conversational fails with TPEINVAL, pinned on Oracle 12.2.2.
- SERVER THREADSTACKSIZE is honored: every dispatch thread after the
  initial one runs with the configured stack size in bytes (0 or unset
  keeps the OS default), matching the documented semantics. The
  parameter was parsed but ignored before. Pinned on Oracle 12.2.2:
  the platform accepts the parameter but does not apply it on Linux,
  so this is fuxedo-side coverage.
- Double/float to string conversion follows the platform's format
  (pinned on Oracle 12.2.2 across ~40 values): fixed notation with
  precision max(0, 15 - floor(log10|x|)) inside a window around
  1e+-98, scientific %.17e outside it, plain %f for zero. The previous
  uniform %f diverged on any non-trivial double (CFget32 to string,
  string conversions). The Fprint32 family now prints float/double
  with %g, also matching the platform.


## [1.0.9] - 2026-11-29

### Added

- The reported version follows git: configure takes `git describe` for
  PACKAGE_VERSION/VERSION (a generated src/version.h carries it into
  `tmadmin -v`), so banners and bundle names track the tags instead of
  a stale AC_INIT value.

- The bundle ships stripped (`make bundle` uses install-strip): the
  tgz is about 4 MB, the library 10 MB; unstripped binaries stay in
  the build tree for development.
- libfuxedo is self-contained: the C++ runtime and OpenSSL are linked
  in statically and their symbols stay local, so applications link and
  run like against a plain C library - no matching libstdc++ on the
  target system, and no symbol interposition against database client
  libraries that ship their own OpenSSL. The public surface is pinned
  by an export map (the ATMI/FML/TX C API, the server framework hooks,
  and the tool entry points); libfuxedo.a is gone, the shared library
  is the product.
- Every shipped command is now a thin wrapper (about 17 kB) around an
  entry point inside libfuxedo (_buildserver_main, _BBL_main, ...):
  one copy of the code and the runtime instead of one per binary.

## [1.0.8] - 2026-11-28

### Added

- `make bundle` produces a relocatable binary tgz
  (fuxedo-<version>-<host>.tgz) with the minimal-SDK layout
  (bin/lib/include/udataobj plus fux.env and the license): untar
  anywhere, export TUXDIR, or source $TUXDIR/fux.env.
- Hardening coverage for the newer entry points: tpgetcallinfo/
  tpsetcallinfo argument validation (null msg/ibuf/obuf, unattached
  buffers, overwrite semantics, non-FML32 carriers) and FML32
  re-typed-field behavior (Fname32 by field number, cross-type
  presence, CFchg32 conversion into a re-typed field). All cases run
  in the compat suite against Oracle 12.2.2 as well.

### Fixed

- `tpsetcallinfo` with a null info buffer fails with TPESYSTEM like the
  platform (was a silent detach returning 0), and the call info
  attaches to any typed buffer, STRING included, not only FML32
  (pinned on Oracle 12.2.2).

## [1.0.7] - 2026-11-28

### Added

- `tpgetcallinfo`/`tpsetcallinfo`: out-of-band FML32 data attached to a
  message buffer, carried in the request/reply envelope and inherited by
  every call a tagged server dispatch makes (the platform's call path
  monitoring side channel, used by tracing agents). Attachment is per
  buffer instance, `tpfree`/`tprealloc` maintain it, `tpforward` carries
  it, replies bring the reply buffer's attachment back, and the error
  cases match (`*obuf` must be pre-allocated, TPEINVAL when nothing is
  attached, overwrite with any flags). Semantics pinned on Oracle
  12.2.2; install-tests/callinfo passes on both.
- `XAOSW_ANY` in the RM file as a link-time alias to `xaosw` with
  `$LFLAGS`, matching how application build environments extend the RM
  table; servers built `-r XAOSW_ANY` link the application-provided
  switch.
- `Fielded32`/`Fielded` buffer-validity predicates and the
  `_Fget_Ferror_addr32`/`setFerror32` (plus 16-bit) ABI aliases so code
  compiled against platform headers links unchanged.
- `tpgetcallinfo`/`tpsetcallinfo` declared in atmi.h; atmi.h no longer
  pulls in tx.h, and xa.h coexists with the Oracle client xa.h
  (guarded), so Pro*C/XA builds see one definition of each.

### Fixed

- `Fname32` resolves names by field number, ignoring the type bits of
  the field id, so a field stored under a re-typed id (e.g. a double
  under a string-typed number) still names and prints correctly
  (pinned on Oracle 12.2.2).- `tx_open`/`tx_close` no longer call `xa_open`/`xa_close` for a group
  without OPENINFO: an RM-built server (XAOSW_ANY) booting in a plain
  group got TPERMERR from an out-of-bounds openinfo read.
- `TMSCOUNT` accepts the platform range 1..100 (was 2..10).
- `make install` honors a make-line `prefix=` override for the
  `udataobj` (RM, tpadm) and `fux.env` files; they silently kept the
  configure-time prefix.

## [1.0.6] - 2026-11-23

### Fixed

- The `tpdequeue`/`tpenqueue` flags argument now accepts only TPNOTIME;
  the TPQ* selectors belong in `TPQCTL.flags` and are rejected
  client-side with TPEINVAL (pinned on Oracle 22.1: any TPQ* bit in the
  argument fails instantly with zero IPC, on both queue calls). The
  standalone empty-queue dequeue reports TPEDIAGNOSTIC/QMENOMSG like
  the domain path and the platform (was TPENOENT).
- `tprecv` (client and service side) reports a received conversational
  event as -1 with tperrno=TPEEVENT, delivering the data that rode
  with the event (pinned on Oracle 22.1).
- `tpgblktime(0)` and unit-only reads return the TPBLK_ALL value
  instead of 0; the TPBLK_MILLISECOND unit is accepted on reads
  everywhere (22.1 rejects it only on `tpsblktime`, pinned).
- Transaction timeouts interrupt an in-flight call: a reply wait is
  capped by the current transaction's deadline and the reaper ends the
  call with TPETIME at the boundary (pinned on Oracle 12.2.2; a 1 s
  transaction around a 2 s service fails the call, and tpcommit then
  answers TPETIME and rolls back).
- `tmipcrm` exits 1 with a clean message on unreadable, short, or
  concurrently rewritten TUXCONFIG files (was a raw iostream error and
  exit 255).
- The request queue's active-server count (TA_SERVERCNT) follows the
  ACTive state transitions instead of counting configured servers;
  crash-restart no longer double-counts.
- `proc_name` resolves from /proc/self/comm at first use (apps may still
  assign it); the build no longer depends on the glibc-only
  `__progname` extern.
- A service no longer dies when its reply finds the caller gone
  (tpterm with the call in flight, workstation session closed): the
  late reply drops with a userlog instead of throwing through the
  tpreturn path (wslstress finding: the server process terminated on
  EINVAL).
- The workstation listener drops a link's whole session state on
  accept so OS fd reuse cannot inherit a predecessor's client context
  or outstanding calls, and its reply pump drops stale call
  descriptors instead of spinning when a pending call already
  completed with an error.
- The blocking full-queue send cadence is 100 ms by default instead
  of the platform's one second: the API contract ("the send lands or
  times out") is unchanged, but the whole-second latency steps that
  compound hop by hop on a busy system stay at 100 ms.
  FUX_SEND_CADENCE_MS=1000 restores the platform pace for
  strace-level comparisons; the spill decision matrix (NOBLOCK never
  spills, payloads over 500 bytes spill, control messages retry
  IPC_NOWAIT) is pinned unchanged against Oracle.
- install-tests/orarm runs against Oracle Tuxedo too: the machine
  ENVFILE carries the loader path and ORACLE_HOME into the scrubbed
  server environment, qmadmin takes the prompt-fed form, and a second
  tmboot pass covers the BBL-attach race. Verified end to end on 22.1
  against the live database; the 12.2.2 expectations are unchanged.

### Added

- API reference pages for `tpsblktime`/`tpgblktime` with the SCANUNIT
  granularity facts and the 12.x/22.1 unit difference, plus the
  `blktime` example and a `blktime_matrix` in the flags suite pinning
  the set/get contracts on both platforms.
- pytests/test_txtimeout.py: transaction deadline fails an in-flight
  call with TPETIME and a following tpcommit.
- pytests/test_wslstress.py: workstation stress (churn p50/p95,
  MAXWSCLIENTS ceiling behavior, SIGKILL-storm liveness).
- tmadmin: bbparms, bbstats, bbclean (stale entry removal), boot and
  shutdown (delegate to tmboot/tmshutdown), changepriority (accepted,
  reported as having no effect: fuxedo dispatches FIFO).

### Changed

- Test programs and src binaries declare their dependency on
  libfuxedo.la explicitly; `make` no longer keeps stale statically
  linked test binaries after library changes.

## [1.0.5] - 2026-11-22

- `ud`/`ud32` input protocol pinned on Oracle 12.2.2: a blank line sends
  the current buffer (which then holds the reply), a line with `n`
  starts a new buffer, and input pending at EOF is dropped. `ud32` joins
  the application at startup like the platform, so the machine ENVFILE
  is in effect before the first buffer parses.
- The machine ENVFILE now applies to joining clients at tpinit, not only
  to booted servers (pinned on Oracle 12.2.2 with strace).
- Data-dependent routing honors `BUFTYPE="FML"`: 16-bit criteria resolve
  against the 16-bit field tables and read in the buffer's own flavor.
- Failed AUTOTRAN services report their own rval (`TPESVCFAIL`) to the
  caller again; the server-side rollback no longer surfaces as
  `TPEABORT` (only a failed commit drive does).
- `tpinit`/`tpterm` return `-1` when the client cannot attach or
  detach, instead of swallowing the failure behind a success code.
- The cached configuration and bulletin board are dropped at `tpterm`
  and reloaded when `TUXCONFIG` changes, so one process can join
  another application (or the same key after a reload) cleanly.
- `TMQFORWARD` forwards transactionally: dequeue and target service
  commit or abort together, a failed forward aborts so the message is
  redelivered after the queue's retry delay, and messages move to the
  failure queue after the retries limit. Worker threads of a server
  process (TMQFORWARD's forwarders) can begin transactions without a
  per-thread `tx_open`.
- `install-tests/orarm` now runs the two-RM pipeline end to end on a
  live Oracle: an AUTOTRAN service inserts a row and enqueues its id
  in one transaction (Oracle XA + /Q), and `TMQFORWARD` feeds a reader
  service that processes the row with redelivery when the row is not
  visible yet.
- Transaction timeouts are enforced the platform way (verified on
  Oracle 12.2.2): a transaction past its `tpbegin` timeout or service
  `TRANTIME` answers `TPETIME` to calls and `tpcommit` rolls it back.
- `fux.env` installs at the prefix root, the shape of the platform's
  `tux.env`: one source sets `TUXDIR`, `PATH`, and the loader paths
  for shells. A preset `TUXDIR` wins so a DESTDIR tree works too.
- `install-tests/mk/domain.mk` carries the toolchain exports and the
  `ubbconfig` template expansion every domain test repeated; the
  system servers share the `tmsvrargs` initializer through
  `fuxedo_server_args` in `src/servermain.h` instead of copy-pasting
  the positional 14-field struct.

## [1.0.4] - 2026-11-22

### Added

- FML16 and VIEW16: the classic 16-bit fielded-buffer flavor (Fadd,
  Fchg, Fdel, Fget, Fvall, F16to32/F32to16 converters, viewc-compiled
  views) with the exact Oracle-pinned return contract, plus the 16-bit
  tools `mkfldhdr` and `ud`.
- `X_OCTET`, `X_COMMON`, and `VIEW32` as typed-buffer names with the
  platform's size rules (1024-byte minimum for view-backed buffers,
  `TPEINVAL` for zero-sized `CARRAY`/`X_OCTET`/`XML`).
- `tpalloc("VIEW", name, 0)` resolves the view definition's size;
  unknown view names and views larger than the request fail with
  `TPEOS`, pinned on Oracle 12.2.2.
- `buildclient -r rmname` resolves the resource manager's link line
  from the RM file, like the platform's buildclient.
- Cross-domain two-phase commit through GWTDOMAIN with persistent
  remote branches, and client-side transactions over WSL.
- USDT probes (provider `fuxedo`) at the ATMI, transaction, XA, /Q and
  domain-wire boundaries, plus uprobe-friendly builds.
- Event broker: `tpsubscribe`/`tpunsubscribe` with FML filters,
  `tppost`, `tpnotify`, `tpbroadcast`, `TMUSREVT`/`TMSYSEVT`, and an
  Oracle-compatible on-disk subscription database.
- Data-dependent routing across groups, including boot-order
  fallthrough for staged rollouts (`test_rollout`).
- Runtime admin: `adv`/`unadv`/`suspend`/`resume`/`chgserver` with
  audit logging, read-only attach, `printtrans`, `crdl`/`crlog`.
- POSIX-style `getopt(3)` interposition (exported from libfuxedo) and
  full-argv `tpsvrinit`, pinned against Oracle 12.2.2 - classic
  CLOPT parsing (`-A -- -T 100`) works unchanged.
- API reference (docs/api) with tested, compilable examples for the
  XATMI and FML32 surface, return-value semantics, and flag tables.

### Changed

- FML success returns pinned to the platform: the whole family answers
  `1` (16-bit and 32-bit), `tpexport`/`tpimport` answer `1`, and
  `tptypes` returns the buffer's allocated size. `Fnext` keeps its
  1/0/-1 walk protocol.
- `tpalloc` size semantics pinned: per-type defaults (STRING 512,
  FML/FML32/VIEW 1024), `CARRAY`/`X_OCTET`/`XML` require an explicit
  size, view buffers must fit.
- All XA calls use rmid 0 per process, the platform convention.
- `tmshutdown` waits unbounded for the polite shutdown, pinned on
  Oracle 12.2.2 (a 25s `tpsvrdone` freeze kept it waiting 28s).
- The bankapp-for-Oracle-database sample runs end to end: builds with
  `buildserver` + real proc precompilation, boots 26 servers with
  per-group TMS, and its AUTOTRAN database effects persist in Oracle
  through the full two-phase path (verified by a repeatable harness,
  same expectations cross-checked against Oracle Tuxedo 12.2.2).

### Fixed

- AUTOTRAN transactions were never committed: the begin path cleared
  the own-begin flag that the tpreturn commit drive gated on.
- The commit drive read the XID after `tx_end` had wiped the thread
  context, so the prepare phase never found the transaction.
- Transaction-table leak: completed transactions never freed their
  shared-table entry, so the Nth begin aborted the server.
- Duplicate `tpadvertise` of an identical (service, queue, server)
  threw and turned any earlier crash into a permanent restart loop;
  now idempotent like the platform.
- Shared-queue admin deadlock: a `.stop` requeued for another MSSQ
  member used a message type outside every receive window, hanging
  `tmshutdown` forever on a TMS pair.
- TMS recovery scanned for in-doubt transactions with an rmid it never
  opened (`XAER_PROTO` on every boot).
- `Fget`/`Fget32` accept a NULL length pointer for STRING fields
  (pinned on 12.2.2); classic code such as bankapp relies on it.
- `tprealloc` updated the allocation but not the reported size.
- `tpimport` wire sniffing read past its scratch buffer after the
  type-name field widened.
- `tpcall` of an in-transaction service that switched buffer types,
  empty-string replies, and exact `TPSVCINFO.len` semantics pinned and
  covered.

## [1.0.3] - 2026-11-21

- Docs: API reference pages for the remaining XATMI surface.

## [1.0.2] - 2026-11-21

- Cross-domain 2PC probes, staged-rollout demo, more compatibility
  suites.

## [1.0.1] - 2026-11-21

- Repository and docs cleanup.

## [1.0.0] - 2026-11-21

- First stable line. Oracle Tuxedo sample applications build and run
  with fuxedo toolchains; all book examples work.

## [0.9.3] - 2026-11-20

- Documentation set: status, migration, FAQ, quickstart.

## [0.9.2] - 2026-11-19

- Domains (GWTDOMAIN) with dmadmin, encrypted links, DMTLOG.
- /Q folder-based queue spaces with qmadmin parity.
- Event broker groundwork, probes, hardening round.

## [0.9.1] - 2026-11-18

- First public patch release: ATMI core, FML32/VIEW32, transactions
  with a folder TLOG, tmadmin/tmloadcf/tmboot toolchain.

