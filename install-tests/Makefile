default:
	$(MAKE) clean
	$(MAKE) check
	$(MAKE) clean

check:
	mkdir -p tmp
	$(MAKE) -C race
	$(MAKE) -C unit
	$(MAKE) -C view 
	$(MAKE) -C build
	$(MAKE) -C server
	$(MAKE) -C tmshutdown
	$(MAKE) -C bootorder
	$(MAKE) -C tpinit
	$(MAKE) -C tpcall
	$(MAKE) -C tpacall
	$(MAKE) -C tpadvertise
	$(MAKE) -C clopt
	$(MAKE) -C tpforward
	$(MAKE) -C mssq
	$(MAKE) -C blocktime
	$(MAKE) -C eventbr
	$(MAKE) -C conv
	$(MAKE) -C txnull
	$(MAKE) -C qmtx
	$(MAKE) -C restart
	$(MAKE) -C appdir
	$(MAKE) -C qsample
	$(MAKE) -C bbl
	$(MAKE) -C flags
	$(MAKE) -C xafail
	$(MAKE) -C callinfo
	$(MAKE) -C tstack
	$(MAKE) -C routing
	$(MAKE) -C thrinit
	$(MAKE) -C qcorrupt
	$(MAKE) -C urcode
	$(MAKE) -C tmadmin
	$(MAKE) -C limits
	$(MAKE) -C tools

# The subset that also passes against real Oracle Tuxedo installations
# (run by CI with TUXDIR pointing at an Oracle home). build and qmtx
# build a TMS via buildtms, which fails to link Oracle's prebuilt TMS.o
# on modern toolchains; txnull links against fuxedo's own library;
# restart and qsample exercise fuxedo-specific pieces (/Q layout,
# restart bookkeeping). conv runs fuxedo-only for now: the ubb carries
# CONV=Y (pinned on 22.1: without it tpconnect answers TPENOENT), the
# modes pass standalone on 22.1, but running all six modes in sequence
# wedges the no-recv tpreturn path there - see the version-differences
# note. Verified against Oracle 12.2.2.
ORACLE_DIRS = unit view server tmshutdown tpinit tpcall tpacall \
              tpadvertise clopt tpforward mssq blocktime bbl eventbr flags \
              callinfo routing thrinit appdir tmadmin limits

# 22.1 narrows to the compile-and-API suites: its tmipcrm refuses to
# run without an attached bulletin board, which wedges the boot-oriented
# directories' cleanup steps, and tmboot returns before the bulletin
# board accepts clients; see the oracle-version-differences note.
ORACLE_221_DIRS = unit view

# spill files and other temp artifacts stay out of the system /tmp:
# the suites point TMPDIR at a scratch dir (Tuxedo honors it per-process)
export TMPDIR := $(abspath tmp)

check-compat:
	mkdir -p tmp
	@for d in $(ORACLE_DIRS); do \
		timeout 300 $(MAKE) -C $$d || exit 1; \
	done

check-compat-221:
	mkdir -p tmp
	@for d in $(ORACLE_221_DIRS); do \
		timeout 300 $(MAKE) -C $$d || exit 1; \
	done

clean:
	mkdir -p tmp
	$(MAKE) -C race clean
	$(MAKE) -C unit clean
	$(MAKE) -C view clean
	$(MAKE) -C build clean
	$(MAKE) -C server clean
	$(MAKE) -C tmshutdown clean
	$(MAKE) -C bootorder clean
	$(MAKE) -C tpinit clean
	$(MAKE) -C tpcall clean
	$(MAKE) -C tpacall clean
	$(MAKE) -C tpadvertise clean
	$(MAKE) -C clopt clean
	$(MAKE) -C tpforward clean
	$(MAKE) -C mssq clean
	$(MAKE) -C blocktime clean
	$(MAKE) -C eventbr clean
	$(MAKE) -C conv clean
	$(MAKE) -C txnull clean
	$(MAKE) -C qmtx clean
	$(MAKE) -C restart clean
	$(MAKE) -C appdir clean
	$(MAKE) -C qsample clean
	$(MAKE) -C bbl clean
	$(MAKE) -C flags clean
	$(MAKE) -C xafail clean
	$(MAKE) -C callinfo clean
	$(MAKE) -C tstack clean
	$(MAKE) -C routing clean
	$(MAKE) -C thrinit clean
	$(MAKE) -C qcorrupt clean
	$(MAKE) -C limits clean



# GNU ld keeps as-needed DSOs referenced only via dlopen; empty elsewhere
FUX_NOASNEEDED ?= -Wl,--no-as-needed
