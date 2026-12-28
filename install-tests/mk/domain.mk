# Shared scaffolding for the install-tests domains: toolchain
# environment and the ubbconfig template expansion that every test
# repeats. Include as ../mk/domain.mk from a test directory.
#
# A test with extra @PLACEHOLDERS@ in its ubbconfig.in extends the
# pipeline before the include, e.g.:
#   UBB_EXTRA_SED = | sed 's|@THREADLINE@|$(THREADLINE)|'

# make's built-in CC default is cc, which Studio-less platforms
# (Solaris) do not have; gcc is the portable choice when the harness
# did not pick a compiler. exported so the build tools spawned by the
# suites see it too
ifeq ($(origin CC),default)
export CC := gcc
endif

# clean must work in a bare shell too (the top-level clean runs without
# TUXDIR; without this the guard left every generated artifact in place,
# including stale binaries that shadow rebuilds)
ifeq ($(filter clean,$(MAKECMDGOALS)),)
ifndef TUXDIR
$(error TUXDIR is not set)
endif
endif

export PATH := $(TUXDIR)/bin:$(PATH)
export LD_LIBRARY_PATH := $(TUXDIR)/lib:$(LD_LIBRARY_PATH)
export TUXCONFIG := $(CURDIR)/tuxconfig

# long-blocking clients and boots run under a deadline; GNU timeout(1)
# is missing on some platforms, so fall back to the local script there
ifeq ($(shell command -v timeout 2>/dev/null),)
export TIMEOUT := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/timeout.sh)
else
export TIMEOUT := timeout
endif

# pgrep(1) is missing on AIX; suites that kill or count booted servers
# use it, so put the local stand-in on PATH there
ifeq ($(shell command -v pgrep 2>/dev/null),)
export PATH := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))bin):$(PATH)
endif

# some suites use grep -q; /usr/bin/grep on Solaris 10 predates POSIX.
# when the system grep lacks it, park the forwarding stand-in on PATH
ifeq ($(shell printf 'x\n' | grep -q x 2>/dev/null && echo yes),)
export PATH := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))bin):$(PATH)
endif

# --no-as-needed is a GNU ld option; probe once so standalone suite runs
# get the same answer as the top-level check (empty on AIX and Solaris)
export FUX_NOASNEEDED := $(shell printf 'int main(){return 0;}' | $(CC) -xc - -Wl,--no-as-needed -o /dev/null >/dev/null 2>&1 && echo -Wl,--no-as-needed)

# generated server stubs call nanosleep, which lives in librt where it
# is not folded into libc (Solaris); AIX has no librt at all
export FUX_RT_LIB := $(shell printf 'int main(){return 0;}' | $(CC) -xc - -lrt -o /dev/null >/dev/null 2>&1 && echo -lrt)

# gcc on AIX defaults to 32-bit objects while an AIX libfuxedo build is
# 64-bit, and a 32-bit object silently binds nothing from the 64-bit
# archive member. buildserver/buildclient read their settings from the
# CC/CFLAGS/LFLAGS env, so give every suite the C++ driver and the arch
# flag on both C and C++ paths
ifeq ($(shell uname -s),AIX)
export CC = g++
export CFLAGS += -g -pthread -maix64
export CXXFLAGS += -g -pthread -maix64
endif
unexport LD_PRELOAD
unexport LIBRARY_PATH
unexport CPATH
unexport C_INCLUDE_PATH
unexport CPLUS_INCLUDE_PATH

ubbconfig: ubbconfig.in
	cat $< \
	  | sed s:@TUXDIR@:$(TUXDIR):g \
	  | sed s:@UNAME@:`uname -n`:g \
	  | sed s:@CURDIR@:$(CURDIR):g $(UBB_EXTRA_SED) > $@

tuxconfig: ubbconfig
	# interrupted runs leave orphan domain processes and their bulletin
	# board behind; reap both (the dead board is removed as stale by
	# tmloadcf once nobody holds it)
	-for p in `pgrep -x BBL 2>/dev/null`; do kill -9 $$p 2>/dev/null; done
	-tmipcrm -y
	tmloadcf -y $<

# this file is included above the test's own targets; an empty
# .DEFAULT_GOAL makes the next target the test parses its default
.DEFAULT_GOAL :=
