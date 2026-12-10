default:
	make clean
	make check
	make clean

check:
	mkdir -p tmp
	make -C unit
	make -C view 
	make -C build
	make -C server
	make -C tmshutdown
	make -C bootorder
	make -C tpinit
	make -C tpcall
	make -C tpacall
	make -C tpadvertise
	make -C clopt
	make -C tpforward
	make -C mssq
	make -C blocktime
	make -C eventbr
	make -C conv
	make -C txnull
	make -C qmtx
	make -C restart
	make -C appdir
	make -C qsample
	make -C bbl
	make -C flags
	make -C xafail
	make -C callinfo
	make -C tstack
	make -C routing
	make -C thrinit
	make -C qcorrupt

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
              callinfo routing thrinit appdir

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
	make -C unit clean
	make -C view clean
	make -C build clean
	make -C server clean
	make -C tmshutdown clean
	make -C bootorder clean
	make -C tpinit clean
	make -C tpcall clean
	make -C tpacall clean
	make -C tpadvertise clean
	make -C clopt clean
	make -C tpforward clean
	make -C mssq clean
	make -C blocktime clean
	make -C eventbr clean
	make -C conv clean
	make -C txnull clean
	make -C qmtx clean
	make -C restart clean
	make -C appdir clean
	make -C qsample clean
	make -C bbl clean
	make -C flags clean
	make -C xafail clean
	make -C callinfo clean
	make -C tstack clean
	make -C routing clean
	make -C thrinit clean
	make -C qcorrupt clean


