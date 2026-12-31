ACLOCAL_AMFLAGS = -I m4

if CODE_COVERAGE_ENABLED 
gcov_flags = -fprofile-arcs -ftest-coverage
gcov_ldflags = -fprofile-arcs -ftest-coverage -lgcov
endif

# AIX toolbox gcc corrupts libstdc++ includes made from a system-header
# context (-isystem pulls a C header and the next C++ header lands in
# extern "C"), so the vendored headers go in as plain -I there
if HOST_AIX
clara_system = -I $(top_srcdir)/third_party/clara
catch_system = -I $(top_srcdir)/third_party/catch
fux_rpath =
# -bexpall keeps globals visible for dlopen'd resource managers
fux_aix_ldflags = -Wl,-bexpall
else
clara_system = -isystem $(top_srcdir)/third_party/clara
catch_system = -isystem $(top_srcdir)/third_party/catch
fux_rpath = -Wl,-rpath,'$$ORIGIN/../lib'
fux_aix_ldflags =
endif

# the unit tests share one Catch2 main; on AIX the implementation is
# compiled into each test translation unit instead (a second object
# makes the binder duplicate libstdc++ archive members, and the
# duplicate typeinfo leaves catch(const std::exception&) unmatched)
if HOST_AIX
catchmain_source =
catchmain_cppflags = -include $(top_srcdir)/tests/tests-main.cpp
else
catchmain_source = tests/tests-main.cpp
catchmain_cppflags =
endif

AM_CXXFLAGS = -g -Wall -Wextra -Werror $(gcov_flags) $(FUX_CXXFLAGS) \
              -I$(top_srcdir)/include \
              $(catch_system) \
              $(clara_system) \
              -I$(top_srcdir)/tests \
              -I$(top_srcdir)/src -I$(top_builddir)/src

# AIX ld knows no -rpath; build-tree runs use libtool paths and an
# installed tree is located with LIBPATH like every other AIX tool
AM_LDFLAGS = $(gcov_ldflags) $(fux_rpath) $(fux_aix_ldflags)

include_HEADERS = include/atmi.h include/xatmi.h \
                  include/Usysflds.h \
                  include/Usignal.h \
                  include/evt_mib.h \
                  include/fml.h include/sqlca.h include/sqlcode.h \
                  include/fml1632.h \
                  include/fml32.h \
                  include/userlog.h \
                  include/atmidefs.h \
                  include/tmenv.h \
                  include/Uunix.h \
                  include/xa.h \
                  include/tx.h \
                  include/tpadm.h

lib_LTLIBRARIES = src/libfuxedo.la

noinst_HEADERS = src/compat.h src/tpmem.h src/fbfr16.h src/errors.h src/impexp.h src/joltwire.h src/jsl.h

fuxedo_sources = \
	src/BBL.cpp \
	src/JSL.cpp \
	src/GWADM.cpp \
	src/GWWS.cpp \
	src/GWTDOMAIN.cpp \
	src/TMQFORWARD.cpp \
	src/TMQUEUE.cpp \
	src/TMS.cpp \
	src/TMSYSEVT.cpp \
	src/TMUSREVT.cpp \
	src/WSL.cpp \
	src/base64.cpp \
	src/buildclient.cpp \
	src/buildserver.cpp \
	src/buildtms.cpp \
	src/callinfo.cpp \
	src/cfg.cpp \
	src/client.cpp \
	src/crdl.cpp \
	src/crlog.cpp \
	src/dmadmin.cpp \
	src/dmcfg.cpp \
	src/dmlink.cpp \
	src/errors.cpp \
	src/dmloadcf.cpp \
	src/dmunloadcf.cpp \
	src/events.cpp \
	src/evsrv.cpp \
	src/expr.cpp \
	src/fml16.cpp \
	src/impexp.cpp \
	src/envelope.cpp \
	src/fml32.cpp \
	src/fux.cpp \
	src/fv16.cpp \
	src/fv32.cpp \
	src/getopt.cpp \
	src/http.cpp \
	src/ipc.cpp \
	src/joltwire.cpp \
	src/json.cpp \
	src/jsonfml.cpp \
	src/mem.cpp \
	src/mib.cpp \
	src/misc.cpp \
	src/mkfldhdr.cpp \
	src/nonexa.cpp \
	src/qm.cpp \
	src/qmadmin.cpp \
	\
	src/routing.cpp \
	src/saltcfg.cpp \
	src/server.cpp \
	src/wsloadcf.cpp \
	src/wsunloadcf.cpp \
	src/tlog.cpp \
	src/tmadmin.cpp \
	src/tmboot.cpp \
	src/tmipcrm.cpp \
	src/tmloadcf.cpp \
	src/tmq.cpp \
	src/tmshutdown.cpp \
	src/tmunloadcf.cpp \
	src/tpadmcall.cpp \
	src/trace.cpp \
	\
	src/tx.cpp \
	src/ubb2mib.cpp \
	src/ud16.cpp \
	src/ud32.cpp \
	src/userlog.cpp \
	src/view32.cpp \
	src/viewc32.cpp \
	src/viewdis32.cpp \
	src/ws.cpp \
	src/xatmi.cpp \
	src/xml.cpp

src_libfuxedo_la_SOURCES = $(fuxedo_sources)

if HOST_LINUX
fuxedo_export_map = -Wl,--version-script=$(top_srcdir)/src/fuxedo.map
endif

src_libfuxedo_la_LDFLAGS = -lpthread $(fuxedo_export_map)
src_libfuxedo_la_LIBADD = $(OPENSSL_STATIC_LIBS) $(STATIC_CXX_LIBS) $(LIBS)
src_libfuxedo_la_DEPENDENCIES = src/fuxedo.map

# the tools embed the C++ runtime too: a deployed fuxedo needs no
# libstdc++ on the target system (per-target LDADDs below append it)


# the unit tests exercise library internals; they link the same code
# without the export map
noinst_LTLIBRARIES = src/libfuxedo_internal.la
src_libfuxedo_internal_la_SOURCES = $(fuxedo_sources)
src_libfuxedo_internal_la_LDFLAGS = -lpthread
src_libfuxedo_internal_la_LIBADD = $(OPENSSL_STATIC_LIBS) $(STATIC_CXX_LIBS) $(LIBS)


GIT_VERSION = $(shell git -c safe.directory=* describe --tags --always --dirty 2>/dev/null || echo $(VERSION))

$(top_builddir)/src/version.h: Makefile
	printf '#define FUX_VERSION "%s"\n' '$(GIT_VERSION)' > $(top_builddir)/src/version.h
# BUILT_SOURCES ordering does not cover parallel object builds
src/tmadmin.lo: $(top_builddir)/src/version.h

# every program is a thin toolwrapper around libfuxedo; link them all
# with the C++ driver so libstdc++ is always on the link line (the
# Solaris C linker does not satisfy C++ symbols from the shared lib)
LINK = $(CXXLINK)

bin_PROGRAMS = src/mkfldhdr32 src/mkfldhdr src/viewc32 src/viewc src/viewdis32 src/ud32 src/ud \
               src/wud32 \
               src/crdl src/crlog src/dmloadcf src/dmunloadcf src/dmadmin \
               src/fux \
               src/tmipcrm \
               src/tmadmin \
               src/qmadmin \
               src/tmloadcf src/tmunloadcf src/wsloadcf src/wsunloadcf \
               src/buildserver src/buildclient src/buildtms \
               src/tmboot src/tmshutdown \
               src/BBL src/TMS src/TMS_QM src/TMQUEUE src/TMQFORWARD src/GWADM \
               src/GWTDOMAIN src/WSL src/JSL src/GWWS src/TMUSREVT src/TMSYSEVT

src_qmadmin_SOURCES = src/toolwrapper.c
src_qmadmin_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_qmadmin_main
src_qmadmin_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_qmadmin_DEPENDENCIES = src/libfuxedo.la

src_buildtms_SOURCES = src/toolwrapper.c
src_buildtms_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_buildtms_main
src_buildtms_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_buildtms_DEPENDENCIES = src/libfuxedo.la
src_buildserver_SOURCES = src/toolwrapper.c
src_buildserver_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_buildserver_main
src_buildserver_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_buildserver_DEPENDENCIES = src/libfuxedo.la
src_buildclient_SOURCES = src/toolwrapper.c
src_buildclient_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_buildclient_main
src_buildclient_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_buildclient_DEPENDENCIES = src/libfuxedo.la

src_tmboot_SOURCES = src/toolwrapper.c
src_tmboot_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_tmboot_main
src_tmboot_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_tmboot_DEPENDENCIES = src/libfuxedo.la

src_TMS_SOURCES = src/toolwrapper.c
src_TMS_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_TMS_main
src_TMS_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_TMS_DEPENDENCIES = src/libfuxedo.la

src_TMS_QM_SOURCES = src/toolwrapper.c
src_TMS_QM_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_TMS_QM_main
src_TMS_QM_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_TMS_QM_DEPENDENCIES = src/libfuxedo.la

src_BBL_SOURCES = src/toolwrapper.c
src_BBL_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_BBL_main
src_BBL_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_BBL_DEPENDENCIES = src/libfuxedo.la

src_dmloadcf_SOURCES = src/toolwrapper.c
src_dmloadcf_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_dmloadcf_main
src_dmloadcf_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_dmloadcf_DEPENDENCIES = src/libfuxedo.la

src_dmunloadcf_SOURCES = src/toolwrapper.c
src_dmunloadcf_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_dmunloadcf_main
src_dmunloadcf_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_dmunloadcf_DEPENDENCIES = src/libfuxedo.la

src_dmadmin_SOURCES = src/toolwrapper.c
src_dmadmin_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_dmadmin_main
src_dmadmin_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_dmadmin_DEPENDENCIES = src/libfuxedo.la

src_TMQUEUE_SOURCES = src/toolwrapper.c
src_TMQUEUE_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_TMQUEUE_main
src_TMQUEUE_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_TMQUEUE_DEPENDENCIES = src/libfuxedo.la

src_TMUSREVT_SOURCES = src/toolwrapper.c
src_TMUSREVT_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_TMUSREVT_main
src_TMUSREVT_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_TMUSREVT_DEPENDENCIES = src/libfuxedo.la

src_TMSYSEVT_SOURCES = src/toolwrapper.c
src_TMSYSEVT_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_TMSYSEVT_main
src_TMSYSEVT_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_TMSYSEVT_DEPENDENCIES = src/libfuxedo.la

src_TMQFORWARD_SOURCES = src/toolwrapper.c
src_TMQFORWARD_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_TMQFORWARD_main
src_TMQFORWARD_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_TMQFORWARD_DEPENDENCIES = src/libfuxedo.la

src_GWADM_SOURCES = src/toolwrapper.c
src_GWADM_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_GWADM_main
src_GWADM_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_GWADM_DEPENDENCIES = src/libfuxedo.la

src_GWTDOMAIN_SOURCES = src/toolwrapper.c
src_GWTDOMAIN_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_GWTDOMAIN_main
src_GWTDOMAIN_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_GWTDOMAIN_DEPENDENCIES = src/libfuxedo.la

src_wsloadcf_SOURCES = src/toolwrapper.c
src_wsloadcf_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_wsloadcf_main
src_wsloadcf_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_wsloadcf_DEPENDENCIES = src/libfuxedo.la

src_wsunloadcf_SOURCES = src/toolwrapper.c
src_wsunloadcf_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_wsunloadcf_main
src_wsunloadcf_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_wsunloadcf_DEPENDENCIES = src/libfuxedo.la

src_WSL_SOURCES = src/toolwrapper.c
src_WSL_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_WSL_main
src_WSL_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_WSL_DEPENDENCIES = src/libfuxedo.la

src_JSL_SOURCES = src/toolwrapper.c
src_JSL_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_JSL_main
src_JSL_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_JSL_DEPENDENCIES = src/libfuxedo.la

src_GWWS_SOURCES = src/toolwrapper.c
src_GWWS_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_GWWS_main
src_GWWS_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_GWWS_DEPENDENCIES = src/libfuxedo.la

src_tmadmin_SOURCES = src/toolwrapper.c
src_tmadmin_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_tmadmin_main
src_tmadmin_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_tmadmin_DEPENDENCIES = src/libfuxedo.la

src_tmshutdown_SOURCES = src/toolwrapper.c
src_tmshutdown_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_tmshutdown_main
src_tmshutdown_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_tmshutdown_DEPENDENCIES = src/libfuxedo.la

src_mkfldhdr32_SOURCES = src/toolwrapper.c
src_mkfldhdr32_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_mkfldhdr32_main
src_mkfldhdr_SOURCES = src/toolwrapper.c
src_mkfldhdr_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_mkfldhdr_main
src_viewc_SOURCES = src/toolwrapper.c
src_viewc_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_viewc_main
src_mkfldhdr32_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_mkfldhdr32_DEPENDENCIES = src/libfuxedo.la

src_viewc32_SOURCES = src/toolwrapper.c
src_viewc32_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_viewc32_main
src_viewc32_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_viewc32_DEPENDENCIES = src/libfuxedo.la
src_viewc_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_viewc_DEPENDENCIES = src/libfuxedo.la
src_mkfldhdr_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_mkfldhdr_DEPENDENCIES = src/libfuxedo.la

src_viewdis32_SOURCES = src/toolwrapper.c
src_viewdis32_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_viewdis32_main
src_viewdis32_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_viewdis32_DEPENDENCIES = src/libfuxedo.la

src_ud32_SOURCES = src/toolwrapper.c
src_ud32_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_ud32_main
src_ud_SOURCES = src/toolwrapper.c
src_ud_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_ud_main
src_ud_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_ud_DEPENDENCIES = src/libfuxedo.la
src_ud32_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_ud32_DEPENDENCIES = src/libfuxedo.la

src_wud32_SOURCES = src/toolwrapper.c
src_wud32_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_wud32_main
src_wud32_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_wud32_DEPENDENCIES = src/libfuxedo.la

src_crdl_SOURCES = src/toolwrapper.c
src_crdl_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_crdl_main
src_crdl_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_crdl_DEPENDENCIES = src/libfuxedo.la

src_crlog_SOURCES = src/toolwrapper.c
src_crlog_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_crlog_main
src_crlog_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_crlog_DEPENDENCIES = src/libfuxedo.la

src_tmloadcf_SOURCES = src/toolwrapper.c
src_tmloadcf_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_tmloadcf_main
src_tmloadcf_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_tmloadcf_DEPENDENCIES = src/libfuxedo.la

src_tmunloadcf_SOURCES = src/toolwrapper.c
src_tmunloadcf_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_tmunloadcf_main
src_tmunloadcf_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_tmunloadcf_DEPENDENCIES = src/libfuxedo.la

src_fux_SOURCES = src/toolwrapper.c
src_fux_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_fux_main
src_fux_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_fux_DEPENDENCIES = src/libfuxedo.la

src_tmipcrm_SOURCES = src/toolwrapper.c
src_tmipcrm_CPPFLAGS = $(AM_CPPFLAGS) -DTOOL_ENTRY=_tmipcrm_main
src_tmipcrm_LDADD = src/libfuxedo.la $(OPENSSL_STATIC_LIBS) $(LIBS)
src_tmipcrm_DEPENDENCIES = src/libfuxedo.la

JOLT_DIST_FILES = \
	jolt/src/main/java/bea/jolt/ApplicationException.java \
	jolt/src/main/java/bea/jolt/Definition.java \
	jolt/src/main/java/bea/jolt/DefinitionException.java \
	jolt/src/main/java/bea/jolt/EventException.java \
	jolt/src/main/java/bea/jolt/JoltCodec.java \
	jolt/src/main/java/bea/jolt/JoltDefAttrs.java \
	jolt/src/main/java/bea/jolt/JoltDefinition.java \
	jolt/src/main/java/bea/jolt/JoltException.java \
	jolt/src/main/java/bea/jolt/JoltMessage.java \
	jolt/src/main/java/bea/jolt/JoltParam.java \
	jolt/src/main/java/bea/jolt/JoltRemoteService.java \
	jolt/src/main/java/bea/jolt/JoltReply.java \
	jolt/src/main/java/bea/jolt/JoltRepository.java \
	jolt/src/main/java/bea/jolt/JoltRequest.java \
	jolt/src/main/java/bea/jolt/JoltSession.java \
	jolt/src/main/java/bea/jolt/JoltSessionAttributes.java \
	jolt/src/main/java/bea/jolt/JoltTransaction.java \
	jolt/src/main/java/bea/jolt/JoltView32.java \
	jolt/src/main/java/bea/jolt/Message.java \
	jolt/src/main/java/bea/jolt/MessageException.java \
	jolt/src/main/java/bea/jolt/Request.java \
	jolt/src/main/java/bea/jolt/ServiceException.java \
	jolt/src/main/java/bea/jolt/Session.java \
	jolt/src/main/java/bea/jolt/SessionException.java \
	jolt/src/main/java/bea/jolt/SessionState.java \
	jolt/src/main/java/bea/jolt/TofuTrustManager.java \
	jolt/src/main/java/bea/jolt/Transaction.java \
	jolt/src/main/java/bea/jolt/TransactionException.java \
	jolt/src/main/java/bea/jolt/Transport.java \
	jolt/src/main/java/bea/jolt/WslTransport.java \
	jolt/src/test/java/bea/jolt/FakeTransportTest.java \
	jolt/src/test/java/examples/BankAppClient.java \
	jolt/src/test/java/examples/ExampleSuite.java \
	jolt/src/test/java/examples/ToUpperClient.java \
	jolt/Makefile jolt/tests/integration.py jolt/tests/example_server.c

if BUILD_JOLT_JAVA
JOLT_JAR = jolt/build/jolt.jar

all-local: $(JOLT_JAR)

jolt-force:

$(JOLT_JAR): jolt-force
	$(MAKE) -C $(top_srcdir)/jolt BUILD=$(abs_top_builddir)/jolt/build \
		JAVAC="$(JAVAC)" JAR="$(JAR)" all

check-local:
	$(MAKE) -C $(top_srcdir)/jolt BUILD=$(abs_top_builddir)/jolt/build \
		JAVA="$(JAVA)" JAVAC="$(JAVAC)" JAR="$(JAR)" test

joltdir = $(prefix)/udataobj/jolt
nodist_jolt_DATA = $(JOLT_JAR)
endif

udataobjdir = $(prefix)/udataobj
fuxlocaledir = $(prefix)/locale/C
fuxlocale_DATA = locale/C/README
udataobj_DATA = RM include/tpadm udataobj/Usysfl32 udataobj/Usysflds udataobj/evt_mib udataobj/banner.txt
nodist_udataobj_DATA = udataobj/buildlibs

fux.env: $(srcdir)/fux.env.in
	sed 's,[@]prefix[@],$(prefix),g' $(srcdir)/fux.env.in > $@

fuxenvdir = $(prefix)
nodist_fuxenv_DATA = fux.env
CLEANFILES = fux.env src/version.h

TESTS = tests/impl/routing tests/compat/xatmi tests/compat/fml32 tests/compat/expr tests/compat/view32 tests/compat/hardening tests/compat/flags tests/compat/xmlfml tests/impl/mib tests/impl/dmlink tests/impl/ipcq tests/compat/base64 tests/impl/userlog tests/impl/trx tests/impl/qm tests/impl/cfg tests/impl/tlog tests/impl/qmtx tests/impl/qmadmin tests/compat/fml16 tests/compat/fuzz tests/compat/errno tests/compat/tx tests/compat/view16 tests/compat/impexp tests/impl/endian tests/impl/json tests/impl/jsonfml tests/impl/http tests/impl/saltcfg
check_PROGRAMS = $(TESTS)

AM_TESTS_ENVIRONMENT = FUXEDO_SRCDIR=$(abs_top_srcdir) \
                       FLDTBLDIR32=$(abs_top_srcdir)/src:$(abs_top_srcdir)/tests FIELDTBLS32=dummy,fields \
                       FLDTBLDIR=$(abs_top_srcdir)/src:$(abs_top_srcdir)/tests FIELDTBLS=dummy,fields,fields16 \
                       VIEWDIR32=$(abs_top_builddir)/tests/compat VIEWFILES32=view32test.V \
                       VIEWDIR=$(abs_top_builddir)/tests/compat VIEWFILES=view16test.V

BUILT_SOURCES = tests/compat/view32test.h tests/compat/view32test.V $(top_builddir)/src/version.h \
                tests/compat/view16test.h tests/compat/view16test.V
CLEANFILES = tests/compat/view32test.h tests/compat/view32test.V \
             tests/compat/view16test.h tests/compat/view16test.V

tests/compat/view32test.h tests/compat/view32test.V: $(top_srcdir)/tests/compat/view32test.v $(top_builddir)/src/viewc32$(EXEEXT)
	cd tests/compat && FLDTBLDIR32=$(abs_top_srcdir)/tests FIELDTBLS32=fields $(abs_top_builddir)/src/viewc32 $(abs_top_srcdir)/tests/compat/view32test.v

tests/compat/view16test.h tests/compat/view16test.V: $(top_srcdir)/tests/compat/view16test.v $(top_builddir)/src/viewc$(EXEEXT)
	cd tests/compat && FLDTBLDIR=$(abs_top_srcdir)/tests FIELDTBLS=fields16 $(abs_top_builddir)/src/viewc $(abs_top_srcdir)/tests/compat/view16test.v

# BUILT_SOURCES ordering does not cover parallel object builds
tests/compat/fml32-fml32.$(OBJEXT): tests/compat/view32test.h
tests/compat/view32-view32.$(OBJEXT): tests/compat/view32test.h
tests/compat/view16-view16.$(OBJEXT): tests/compat/view16test.h
tests_compat_impexp-impexp.$(OBJEXT): tests/compat/view32test.h \
                                      tests/compat/view16test.h

tests_impl_userlog_SOURCES = tests/impl/userlog.cpp $(catchmain_source)
tests_impl_userlog_CPPFLAGS = $(catchmain_cppflags)
tests_impl_userlog_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_userlog_DEPENDENCIES = src/libfuxedo_internal.la

tests_compat_base64_SOURCES = tests/compat/base64.cpp $(catchmain_source)
tests_compat_base64_CPPFLAGS = $(catchmain_cppflags)
tests_compat_base64_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_base64_DEPENDENCIES = src/libfuxedo_internal.la

tests_impl_endian_SOURCES = tests/endian.cpp $(catchmain_source)
tests_impl_endian_CPPFLAGS = $(catchmain_cppflags)
tests_impl_endian_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_json_SOURCES = tests/impl/json.cpp $(catchmain_source)
tests_impl_json_CPPFLAGS = $(catchmain_cppflags)
tests_impl_json_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_json_DEPENDENCIES = src/libfuxedo_internal.la
tests_impl_jsonfml_SOURCES = tests/impl/jsonfml.cpp $(catchmain_source)
tests_impl_jsonfml_CPPFLAGS = $(catchmain_cppflags)
tests_impl_jsonfml_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_jsonfml_DEPENDENCIES = src/libfuxedo_internal.la
tests_impl_http_SOURCES = tests/impl/http.cpp $(catchmain_source)
tests_impl_http_CPPFLAGS = $(catchmain_cppflags)
tests_impl_http_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_http_DEPENDENCIES = src/libfuxedo_internal.la
tests_impl_saltcfg_SOURCES = tests/impl/saltcfg.cpp $(catchmain_source)
tests_impl_saltcfg_CPPFLAGS = $(catchmain_cppflags)
tests_impl_saltcfg_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_saltcfg_DEPENDENCIES = src/libfuxedo_internal.la
tests_impl_ipcq_SOURCES = tests/impl/ipcq.cpp $(catchmain_source)
tests_impl_ipcq_CPPFLAGS = $(catchmain_cppflags)
tests_impl_ipcq_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_ipcq_DEPENDENCIES = src/libfuxedo_internal.la

tests_compat_xatmi_SOURCES = tests/compat/xatmi.cpp $(catchmain_source)
tests_compat_xatmi_CPPFLAGS = $(catchmain_cppflags)
tests_compat_xatmi_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_xatmi_DEPENDENCIES = src/libfuxedo_internal.la

tests_compat_fml32_SOURCES = tests/compat/fml32.cpp $(catchmain_source)
tests_compat_fml32_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_fml32_DEPENDENCIES = src/libfuxedo_internal.la
tests_compat_fml32_CPPFLAGS = -I$(top_builddir)/tests/compat \
  -DFUXEDO_TUX_COMPAT=$(FUXEDO_TUX_COMPAT_NUM) $(catchmain_cppflags)

tests_compat_expr_CPPFLAGS = -DFUXEDO_TUX_COMPAT=$(FUXEDO_TUX_COMPAT_NUM) $(catchmain_cppflags)
tests_compat_expr_SOURCES = tests/compat/expr.cpp $(catchmain_source)
tests_compat_expr_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_expr_DEPENDENCIES = src/libfuxedo_internal.la

tests_compat_hardening_SOURCES = tests/compat/hardening.cpp $(catchmain_source)
tests_compat_hardening_CPPFLAGS = $(catchmain_cppflags)
tests_compat_hardening_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_hardening_DEPENDENCIES = src/libfuxedo_internal.la

tests_compat_flags_SOURCES = tests/compat/flags.cpp $(catchmain_source)
tests_compat_flags_CPPFLAGS = $(catchmain_cppflags)
tests_compat_flags_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_flags_DEPENDENCIES = src/libfuxedo_internal.la

tests_compat_view32_SOURCES = tests/compat/view32.cpp $(catchmain_source)
tests_compat_view32_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_view32_DEPENDENCIES = src/libfuxedo_internal.la
tests_compat_view32_CPPFLAGS = -I$(top_builddir)/tests/compat $(catchmain_cppflags)

tests_compat_xmlfml_SOURCES = tests/compat/xmlfml.cpp $(catchmain_source)
tests_compat_xmlfml_CPPFLAGS = $(catchmain_cppflags)
tests_compat_xmlfml_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_xmlfml_DEPENDENCIES = src/libfuxedo_internal.la

tests_compat_impexp_SOURCES = tests/compat/impexp.cpp $(catchmain_source)
tests_compat_impexp_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_impexp_DEPENDENCIES = src/libfuxedo_internal.la
tests_compat_impexp_CPPFLAGS = -I$(top_builddir)/tests/compat \
                        -I$(top_srcdir)/tests/compat \
                        -I$(top_builddir)/src \
                        -I$(top_srcdir)/src \
                        -I$(top_srcdir)/third_party/GSL/include \
                        -I$(top_srcdir)/third_party/clara \
                        -I$(top_srcdir)/third_party/catch \
                        -I$(top_builddir)/include -I$(top_srcdir)/include

tests_compat_fml16_SOURCES = tests/compat/fml16.cpp $(catchmain_source)
tests_compat_fml16_CPPFLAGS = $(catchmain_cppflags)
tests_compat_fml16_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_fml16_DEPENDENCIES = src/libfuxedo_internal.la

tests_compat_fuzz_SOURCES = tests/compat/fuzz.cpp $(catchmain_source)
tests_compat_fuzz_CPPFLAGS = $(catchmain_cppflags)
tests_compat_fuzz_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_fuzz_DEPENDENCIES = src/libfuxedo_internal.la

tests_compat_errno_SOURCES = tests/compat/errno.cpp $(catchmain_source)
tests_compat_errno_CPPFLAGS = $(catchmain_cppflags)
tests_compat_errno_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_errno_DEPENDENCIES = src/libfuxedo_internal.la

tests_compat_tx_SOURCES = tests/compat/tx.cpp $(catchmain_source)
tests_compat_tx_CPPFLAGS = $(catchmain_cppflags)
tests_compat_tx_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_tx_DEPENDENCIES = src/libfuxedo_internal.la

tests_compat_view16_SOURCES = tests/compat/view16.cpp $(catchmain_source)
tests_compat_view16_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_compat_view16_DEPENDENCIES = src/libfuxedo_internal.la
tests_compat_view16_CPPFLAGS = -I$(top_builddir)/tests/compat $(catchmain_cppflags)

tests_impl_mib_SOURCES = tests/impl/mib.cpp $(catchmain_source)
tests_impl_mib_CPPFLAGS = $(catchmain_cppflags)
tests_impl_dmlink_SOURCES = tests/impl/dmlink.cpp $(catchmain_source)
tests_impl_dmlink_CPPFLAGS = $(catchmain_cppflags)
tests_impl_dmlink_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_dmlink_DEPENDENCIES = src/libfuxedo_internal.la
tests_impl_mib_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_mib_DEPENDENCIES = src/libfuxedo_internal.la

tests_impl_trx_SOURCES = tests/impl/trx.cpp $(catchmain_source)
tests_impl_trx_CPPFLAGS = $(catchmain_cppflags)
tests_impl_trx_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_trx_DEPENDENCIES = src/libfuxedo_internal.la

tests_impl_qm_SOURCES = tests/impl/qm.cpp $(catchmain_source)
tests_impl_qm_CPPFLAGS = $(catchmain_cppflags)

tests_impl_qmadmin_SOURCES = tests/impl/qmadmin.cpp $(catchmain_source)
tests_impl_qmadmin_CPPFLAGS = $(catchmain_cppflags)
tests_impl_qmadmin_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_qmadmin_DEPENDENCIES = src/libfuxedo_internal.la

tests_impl_routing_SOURCES = tests/impl/routing.cpp $(catchmain_source)
tests_impl_routing_CPPFLAGS = $(catchmain_cppflags)
tests_impl_routing_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_routing_DEPENDENCIES = src/libfuxedo_internal.la

tests_impl_cfg_SOURCES = tests/impl/cfg.cpp $(catchmain_source)
tests_impl_cfg_CPPFLAGS = $(catchmain_cppflags)
tests_impl_cfg_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_cfg_DEPENDENCIES = src/libfuxedo_internal.la

tests_impl_tlog_SOURCES = tests/impl/tlog.cpp $(catchmain_source)
tests_impl_tlog_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_tlog_DEPENDENCIES = src/libfuxedo_internal.la
tests_impl_tlog_CPPFLAGS = -I$(top_srcdir)/src $(catchmain_cppflags)

tests_impl_qmtx_SOURCES = tests/impl/qmtx.cpp $(catchmain_source)
tests_impl_qmtx_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_qmtx_DEPENDENCIES = src/libfuxedo_internal.la
tests_impl_qmtx_CPPFLAGS = -I$(top_srcdir)/src $(catchmain_cppflags)
tests_impl_qm_LDADD = src/libfuxedo_internal.la $(OPENSSL_LIBS) $(LIBS)
tests_impl_qm_DEPENDENCIES = src/libfuxedo_internal.la

clang-format:
	clang-format -style=Google -i \
                            $(top_srcdir)/include/*.h \
                            $(top_srcdir)/src/*.cpp \
                            $(top_srcdir)/src/*.h \
                            $(top_srcdir)/tests/*.cpp \
                            $(top_srcdir)/install-tests/*/*.c

installcheck-local:
	TUXDIR=$(prefix) CXX="$(CXX)" CXXFLAGS="$(CXXFLAGS) $(AM_CXXFLAGS) $(AM_LDFLAGS)" $(MAKE) -C $(srcdir)/install-tests
if BUILD_JOLT_JAVA
	$(MAKE) -C $(top_srcdir)/jolt BUILD=$(abs_top_builddir)/jolt/build \
		JAVA="$(JAVA)" JAVAC="$(JAVAC)" JAR="$(JAR)" integration TUXDIR=$(prefix)
endif

check-clean:
	$(srcdir)/tests/clean-build.sh

# Build and run the API reference examples, then regenerate the pages.
# Needs an install first: make install DESTDIR=$$PWD/tmp/dest
check-api:
	$(MAKE) -C docs/api/examples check TUXDIR=$(or $(FUXEDO_TUXDIR),$(CURDIR)/tmp/dest/usr/local)
	python3 $(srcdir)/docs/api/gen.py

dist-hook:
	@d=$$(cd $(distdir) && pwd); \
	if test -d $(srcdir)/.git; then \
	  (cd $(srcdir) && git ls-files third_party install-tests pytests tests include/tpadm) | while read f; do \
	    mkdir -p $$d/$$(dirname $$f); \
	    cp $(srcdir)/$$f $$d/$$f; \
	  done; \
	else \
	  cp -R $(srcdir)/third_party $(srcdir)/install-tests $(srcdir)/pytests $(srcdir)/tests $$d/; \
	fi; \
	(cd $(srcdir) && find src -name '*.h' | while read h; do \
	  mkdir -p $$d/$$(dirname $$h); \
	  cp $$h $$d/$$h; \
	done)

EXTRA_DIST = src/fuxedo.map src/toolwrapper.c tests/clean-build.sh pytests/check_runtime.py \
	fux.env.in udataobj/buildlibs.in udataobj/Usysfl32 udataobj/Usysflds udataobj/evt_mib udataobj/banner.txt RM \
	docs/api/gen.py docs/api/api.css docs/api/index.html docs/jolt/index.html \
	locale/C/README \
	docs/api/examples/Makefile docs/api/examples/run.sh \
	docs/api/examples/ubbconfig.in docs/api/examples/apisvr.c \
	docs/api/examples/advsvr.c docs/api/examples/tpcall.c \
	docs/api/examples/acall.c docs/api/examples/cancel.c \
	docs/api/examples/buffers.c docs/api/examples/session.c \
	docs/api/examples/fmldemo.c docs/api/examples/txdemo.c \
	docs/api/examples/enqueue.c docs/api/examples/dequeue.c \
	docs/api/examples/demo \
	tests/compat/view16test.v tests/compat/view32test.v

EXTRA_DIST += tests/compat/testdata/tpexport/fml32-types-all.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-types-all.str.121.hex \
	tests/compat/testdata/tpexport/fml32-occurrences.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-occurrences.str.121.hex \
	tests/compat/testdata/tpexport/fml32-bounds.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-bounds.str.121.hex \
	tests/compat/testdata/tpexport/fml32-t-char.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-t-char.str.121.hex \
	tests/compat/testdata/tpexport/fml32-t-short.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-t-short.str.121.hex \
	tests/compat/testdata/tpexport/fml32-t-long.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-t-long.str.121.hex \
	tests/compat/testdata/tpexport/fml32-t-float.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-t-float.str.121.hex \
	tests/compat/testdata/tpexport/fml32-t-double.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-t-double.str.121.hex \
	tests/compat/testdata/tpexport/fml32-t-string.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-t-string.str.121.hex \
	tests/compat/testdata/tpexport/fml32-t-carray.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-t-carray.str.121.hex \
	tests/compat/testdata/tpexport/fml32-t-nested.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-t-nested.str.121.hex \
tests/compat/testdata/tpexport/fml32-empty.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-empty.str.121.hex \
	tests/compat/testdata/tpexport/fml32-high-fieldno.bin.121.hex \
	tests/compat/testdata/tpexport/fml32-high-fieldno.str.121.hex \
	tests/compat/testdata/tpexport/string-ascii.bin.121.hex \
	tests/compat/testdata/tpexport/string-ascii.str.121.hex \
	tests/compat/testdata/tpexport/string-unicode.bin.121.hex \
	tests/compat/testdata/tpexport/string-unicode.str.121.hex \
	tests/compat/testdata/tpexport/string-empty.bin.121.hex \
	tests/compat/testdata/tpexport/string-empty.str.121.hex \
	tests/compat/testdata/tpexport/carray-odd.bin.121.hex \
	tests/compat/testdata/tpexport/carray-odd.str.121.hex \
tests/compat/testdata/tpexport/carray-bytes.bin.121.hex \
	tests/compat/testdata/tpexport/carray-bytes.str.121.hex \
	tests/compat/testdata/tpexport/fml16-types.bin.121.hex \
	tests/compat/testdata/tpexport/fml16-types.str.121.hex \
	tests/compat/testdata/tpexport/view32-simple.bin.121.hex \
	tests/compat/testdata/tpexport/view32-simple.str.121.hex \
	tests/compat/testdata/tpexport/view32-pad.bin.121.hex \
	tests/compat/testdata/tpexport/view32-pad.str.121.hex \
	tests/compat/testdata/tpexport/view16-simple.bin.121.hex \
	tests/compat/testdata/tpexport/view16-simple.str.121.hex \
	tests/compat/testdata/tpexport/x_octet-bytes.bin.121.hex \
	tests/compat/testdata/tpexport/x_octet-bytes.str.121.hex \
	tests/compat/testdata/tpexport/xml-doc.bin.121.hex \
	tests/compat/testdata/tpexport/xml-doc.str.121.hex \
	tests/compat/testdata/tpexport/carray-big.bin.121.hex \
	tests/compat/testdata/tpexport/carray-big.str.121.hex \
	tests/compat/testdata/tpexport/string-big.bin.121.hex \
	tests/compat/testdata/tpexport/string-big.str.121.hex

EXTRA_DIST += $(JOLT_DIST_FILES)


# Relocatable binary bundle in the shape of the platform's minimal SDK
# installs: untar anywhere, export TUXDIR=<untarred dir> (or source
# $TUXDIR/fux.env). The baked prefix only feeds the fux.env fallback
# and the libtool rpath; the loader path from fux.env wins.
BUNDLE = fuxedo-$(GIT_VERSION)-$(host)

bundle: all
	rm -rf $(BUNDLE) $(BUNDLE)-root $(BUNDLE).tgz
	$(MAKE) $(AM_MAKEFLAGS) install-strip DESTDIR=$(abs_top_builddir)/$(BUNDLE)-root prefix=/$(BUNDLE)
	mv $(BUNDLE)-root/$(BUNDLE) $(BUNDLE)
	rm -rf $(BUNDLE)-root
	rm -f $(BUNDLE)/lib/*.la
	cp COPYING README.md $(BUNDLE)/
	tar czf $(BUNDLE).tgz $(BUNDLE)
	rm -rf $(BUNDLE)

clean-local:
	rm -rf $(BUNDLE) $(BUNDLE)-root $(BUNDLE).tgz
	$(MAKE) -C $(top_srcdir)/jolt BUILD=$(abs_top_builddir)/jolt/build clean

.PHONY: bundle check-clean jolt-force

install-exec-hook:
	(cd $(DESTDIR)${libdir}; $(LN_S) -f libfuxedo.so libtmib.so)
	(cd $(DESTDIR)${libdir}; $(LN_S) -f libfuxedo.so libtux.so)
	(cd $(DESTDIR)${libdir}; $(LN_S) -f libfuxedo.so libbuft.so)
	(cd $(DESTDIR)${libdir}; $(LN_S) -f libfuxedo.so libfml.so)
	(cd $(DESTDIR)${libdir}; $(LN_S) -f libfuxedo.so libfml32.so)
	(cd $(DESTDIR)${libdir}; $(LN_S) -f libfuxedo.so libengine.so)
	(cd $(DESTDIR)${libdir}; $(LN_S) -f libfuxedo.so libwsc.so)
	(cd $(DESTDIR)${libdir}; $(LN_S) -f libfuxedo.so libqm.so)

uninstall-hook:
	(cd $(DESTDIR)${libdir}; rm -f libtmib.so)
	(cd $(DESTDIR)${libdir}; rm -f libtux.so)
	(cd $(DESTDIR)${libdir}; rm -f libbuft.so)
	(cd $(DESTDIR)${libdir}; rm -f libfml.so)
	(cd $(DESTDIR)${libdir}; rm -f libfml32.so)
	(cd $(DESTDIR)${libdir}; rm -f libengine.so)
	(cd $(DESTDIR)${libdir}; rm -f libwsc.so)
	(cd $(DESTDIR)${libdir}; rm -f libqm.so)
