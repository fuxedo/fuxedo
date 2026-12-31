AC_INIT([Fuxedo], [1.0.22], [aivars.kalvans@gmail.com])
AC_CONFIG_MACRO_DIRS([m4])
AC_CONFIG_HEADERS([src/config.h])
AC_CANONICAL_HOST

# AIX: the Makefile exports ARFLAGS=-X64 cr for libtool's archives
# (the -maix64 objects need a 64-bit-mode ar), and a configure re-run
# launched from a make recipe inherits that export. libtool's
# archiver-interface probe compiles a 32-bit conftest which a 64-bit
# ar refuses, so the variable must be dropped before anything expands
# the libtool probes. Unconditional: a user-set ARFLAGS at configure
# time would skew the same probe on any platform.
unset ARFLAGS

# AIX: libtool derives the shared-library export list by running $NM
# over the objects, and the native nm refuses 64-bit XCOFF unless run
# with -X64, while libtool's own configure-time probes stay 32-bit.
# Hand it an nm that tries 64-bit mode first and falls back. (uname
# rather than host_os: this runs before AC_CANONICAL_HOST's body.)
# Same for ar, and worse: AM_PROG_AR's interface probe compiles its
# conftest with $CFLAGS, so with a user-supplied -maix64 the object is
# 64-bit while plain ar defaults to 32-bit mode (OBJECT_MODE unset).
# The wrapper serves both shapes; the flag must be in place before
# AC_CHECK_TOOL(AR), which honors a preset AR.
AS_CASE([`uname -s 2>/dev/null`], [AIX], [
  fux_real_nm=`command -v nm`
  NM="$ac_pwd/nm-fuxedo"
  cat > "$NM" <<FUX_NM_EOF
#! /bin/sh
$fux_real_nm -X64 "\$@" 2>/dev/null && exit 0
exec $fux_real_nm "\$@"
FUX_NM_EOF
  chmod +x "$NM"
  export NM
  fux_real_ar=`command -v ar`
  AR="$ac_pwd/ar-fuxedo"
  cat > "$AR" <<FUX_AR_EOF
#! /bin/sh
$fux_real_ar -X64 "\$@" 2>/dev/null && exit 0
exec $fux_real_ar "\$@"
FUX_AR_EOF
  chmod +x "$AR"
  export AR
])

# Oracle Tuxedo generation to emulate: 12.1 (default) or 22.1. Fixed per
# build; see src/compat.h and the compat-mode design note.
AC_ARG_WITH([tuxedo-compat],
  AS_HELP_STRING([--with-tuxedo-compat=VER],
    [Oracle Tuxedo behavior to emulate: 12.1 or 22.1 @<:@default=12.1@:>@]),
  [tuxedo_compat="$withval"],
  [tuxedo_compat=12.1])
case "$tuxedo_compat" in
  12.1) tuxedo_compat_num=121 ;;
  22.1) tuxedo_compat_num=221 ;;
  *) AC_MSG_ERROR([--with-tuxedo-compat must be 12.1 or 22.1]) ;;
esac
AC_DEFINE_UNQUOTED([FUXEDO_TUX_COMPAT], [$tuxedo_compat_num],
  [Oracle Tuxedo generation emulated by this build: 121 or 221])
# the compat tests branch on this at compile time; give it to them as a
# flag too so they do not depend on config.h reaching the TU through an
# unrelated header (a silently skipped include once flipped them all to
# the tolerant branches)
FUXEDO_TUX_COMPAT_NUM=$tuxedo_compat_num
AC_SUBST([FUXEDO_TUX_COMPAT_NUM])

AM_INIT_AUTOMAKE([-Wall subdir-objects foreign nostdinc])
# the version follows the git tag in a checkout; the AC_INIT value is
# only the fallback for builds without git metadata
AC_CHECK_PROG([GIT], [git], [git])
AS_IF([test -n "$GIT"], [
  # -c safe.directory=*: container checkouts are owned by the runner
  # user while configure runs as root, and plain git describe dies on
  # the resulting "dubious ownership" probe, silently pinning the
  # stale AC_INIT fallback into version.h
  fux_git_version=`$GIT -c safe.directory=* describe --tags --always --dirty 2>/dev/null`
  AS_IF([test -n "$fux_git_version"], [
    PACKAGE_VERSION=$fux_git_version
    PACKAGE_STRING="$PACKAGE_NAME $fux_git_version"
    VERSION=$fux_git_version
  ])
])
AM_SILENT_RULES([yes])

AC_PROG_CXX

AC_ARG_ENABLE([jolt-java],
  AS_HELP_STRING([--enable-jolt-java], [build the Java client jar @<:@default=no@:>@]),
  [], [enable_jolt_java=no])
AS_IF([test "x$enable_jolt_java" = xyes], [
  AC_PATH_PROG([JAVA], [java])
  AC_PATH_PROG([JAVAC], [javac])
  AC_PATH_PROG([JAR], [jar])
  AS_IF([test -z "$JAVA" || test -z "$JAVAC" || test -z "$JAR"],
    [AC_MSG_ERROR([--enable-jolt-java requires java, javac, and jar])])
])
AM_CONDITIONAL([BUILD_JOLT_JAVA], [test "x$enable_jolt_java" = xyes])

AC_ARG_ENABLE([code-coverage],
  AS_HELP_STRING([--enable-code-coverage],
  [Whether to enable code coverage support]),,
  enable_code_coverage=no)
AM_CONDITIONAL([CODE_COVERAGE_ENABLED], [test "x$enable_code_coverage" = xyes])

m4_ifdef([AM_PROG_AR], [AM_PROG_AR])
LT_INIT([shared disable-static])
AC_LANG([C++])
AC_PROG_LN_S
AX_CXX_COMPILE_STDCXX_17(ext, mandatory)

# Optional USDT probes (build-time only, Linux only). sys/sdt.h from
# systemtap-sdt-dev provides STAP_PROBE; without it the FUX_PROBE
# macros compile to nothing. Other platforms ship a same-named header
# for their own tracer (Solaris DTrace) without STAP_PROBE, so the
# check stays behind the Linux gate.

# Keep frame pointers so uprobe-based tracers can walk stacks; the ATMI
# boundary is IPC-bound, the register cost is not measurable here.
FUX_CXXFLAGS="$FUX_CXXFLAGS -fno-omit-frame-pointer"

AC_ARG_VAR([OPENSSL_STATIC_LIBDIR],
  [directory with the static OpenSSL archives when the system has none])
# TLS for domain/workstation links. Static OpenSSL is preferred: the
# archives link into libfuxedo with hidden symbols (see src/fuxedo.map)
# because database client libraries ship their own OpenSSL with the
# same symbol names, and a shared dependency interposes and crashes in
# mixed processes. Platforms without static archives (Solaris, macOS)
# fall back to the shared libraries.
AC_PATH_TOOL([PKG_CONFIG], [pkg-config])
AS_IF([test "x$PKG_CONFIG" = xno], [PKG_CONFIG=])
openssl_libdir=
OPENSSL_LIBS=
OPENSSL_CFLAGS=
# no PKG_CHECK_MODULES: the vendored pkg.m4 hard-errors when pkg-config
# is absent, before any guard can skip it
AS_IF([test -n "$PKG_CONFIG" && $PKG_CONFIG --exists libssl libcrypto 2>/dev/null], [
  OPENSSL_CFLAGS=`$PKG_CONFIG --cflags libssl libcrypto 2>/dev/null`
  OPENSSL_LIBS=`$PKG_CONFIG --libs libssl libcrypto 2>/dev/null`
  FUX_CXXFLAGS="$FUX_CXXFLAGS $OPENSSL_CFLAGS"
  # configure's own link probes (static OpenSSL test below) compile
  # against CPPFLAGS, not AM_CXXFLAGS; a multi-version system picks the
  # wrong headers otherwise
  CPPFLAGS="$CPPFLAGS $OPENSSL_CFLAGS"
  openssl_libdir=`$PKG_CONFIG --variable=libdir libcrypto 2>/dev/null`
])
AS_IF([test -z "$OPENSSL_LIBS"], [
  AC_CHECK_HEADERS([openssl/ssl.h openssl/err.h], [],
    [AC_MSG_ERROR([OpenSSL headers not found; install the OpenSSL development package])])
  AC_CHECK_LIB([crypto], [EVP_sha256], [],
    [AC_MSG_ERROR([libcrypto not found; install the OpenSSL development package])])
  AC_CHECK_LIB([ssl], [SSL_CTX_new], [],
    [AC_MSG_ERROR([libssl not found; install the OpenSSL development package])])
  OPENSSL_LIBS="-lssl -lcrypto"
])
# RHEL-family openssl-devel ships no static archives; point
# OPENSSL_STATIC_LIBDIR at a self-built OpenSSL there
openssl_archives=
for name in ssl crypto; do
  found=
  for d in $OPENSSL_STATIC_LIBDIR $openssl_libdir; do
    AS_IF([test -f "$d/lib$name.a"], [found=$d/lib$name.a; break])
  done
  test -n "$found" && openssl_archives="$openssl_archives $found"
done
OPENSSL_STATIC_LIBS="$openssl_archives"
# the private dependencies of the static libcrypto (entropy, compression,
# loader, threads): embed the archive when one is found, keep the shared
# library otherwise; only OpenSSL itself is a symbol-clash risk
openssl_priv=
AS_IF([test -n "$PKG_CONFIG"],
  [openssl_priv=`$PKG_CONFIG --static --libs libcrypto 2>/dev/null | sed -e 's/-lssl//g' -e 's/-lcrypto//g'`])
for tok in $openssl_priv; do
  case $tok in
    -l:*.a)
      f=`echo "$tok" | sed 's/^-l://'`
      found=
      for d in $OPENSSL_STATIC_LIBDIR $openssl_libdir /usr/lib64 /usr/lib /usr/lib/*-linux-gnu /usr/local/lib; do
        AS_IF([test -f "$d/$f"], [found=$d/$f; break])
      done
      AS_IF([test -n "$found"],
        [OPENSSL_STATIC_LIBS="$OPENSSL_STATIC_LIBS $found"],
        [# the split -static metadata over-promises archives the distro
         # never shipped; the link probe below arbitrates
         AC_MSG_NOTICE([$f not found; skipping])])
      ;;
    -lpthread|-pthread|-ldl|-lm)
      OPENSSL_STATIC_LIBS="$OPENSSL_STATIC_LIBS $tok"
      ;;
    -l*)
      name=`echo "$tok" | sed 's/^-l//'`
      found=
      for d in $OPENSSL_STATIC_LIBDIR $openssl_libdir /usr/lib64 /usr/lib /usr/lib/*-linux-gnu /usr/local/lib; do
        AS_IF([test -f "$d/lib$name.a"], [found=$d/lib$name.a; break])
      done
      AS_IF([test -n "$found"],
        [OPENSSL_STATIC_LIBS="$OPENSSL_STATIC_LIBS $found"],
        [OPENSSL_STATIC_LIBS="$OPENSSL_STATIC_LIBS $tok"])
      ;;
  esac
done
save_LIBS=$LIBS
LIBS="$OPENSSL_STATIC_LIBS $LIBS"
AC_MSG_CHECKING([whether static OpenSSL links])
AC_LINK_IFELSE([AC_LANG_PROGRAM([[#include <openssl/ssl.h>]],
  [[SSL_CTX *ctx = SSL_CTX_new(TLS_method()); SSL_CTX_free(ctx);]])],
  [AC_MSG_RESULT([yes])],
  [AC_MSG_RESULT([no])
   OPENSSL_STATIC_LIBS=])
LIBS=$save_LIBS
AS_IF([test -z "$OPENSSL_STATIC_LIBS"],
  [AC_MSG_NOTICE([falling back to shared OpenSSL: libfuxedo gains a libssl/libcrypto dependency; prefer static archives where database client libraries ship their own OpenSSL])])
OPENSSL_STATIC_LIBS=${OPENSSL_STATIC_LIBS:-$OPENSSL_LIBS}
AC_SUBST([OPENSSL_STATIC_LIBS])
AC_SUBST([OPENSSL_LIBS])

# filesystem layer: std::filesystem on gcc 8+, the TS implementation
# when it links (with or without -lstdc++fs), otherwise src/fs.h falls
# back to its POSIX shim. FUX_FS_CONFIGURED keeps fs.h from second-
# guessing the probe when both checks fail but the TS headers exist
AC_DEFINE([FUX_FS_CONFIGURED], [1], [filesystem backend chosen by configure])
AC_CACHE_CHECK([for a usable std::filesystem], [fux_cv_std_filesystem],
  [AC_LINK_IFELSE([AC_LANG_PROGRAM(
     [[#include <filesystem>]],
     [[std::filesystem::path p("/"); return std::filesystem::exists(p) ? 0 : 1;]])],
     [fux_cv_std_filesystem=yes], [fux_cv_std_filesystem=no])])
AS_IF([test "x$fux_cv_std_filesystem" = xyes], [
  AC_DEFINE([HAVE_CXX_FILESYSTEM], [1], [std::filesystem is usable])
], [
  AC_CACHE_CHECK([for a linkable std::experimental::filesystem],
    [fux_cv_ts_filesystem],
    [AC_LINK_IFELSE([AC_LANG_PROGRAM(
       [[#include <experimental/filesystem>]],
       [[std::experimental::filesystem::path p("/");
         return std::experimental::filesystem::exists(p) ? 0 : 1;]])],
       [fux_cv_ts_filesystem=yes],
       [fux_save_LIBS=$LIBS
        LIBS="-lstdc++fs $LIBS"
        AC_LINK_IFELSE([AC_LANG_PROGRAM(
           [[#include <experimental/filesystem>]],
           [[std::experimental::filesystem::path p("/");
             return std::experimental::filesystem::exists(p) ? 0 : 1;]])],
           [fux_cv_ts_filesystem="yes (with -lstdc++fs)"],
           [fux_cv_ts_filesystem=no])
        LIBS=$fux_save_LIBS])])
  AS_CASE([$fux_cv_ts_filesystem],
    [yes*], [
      AC_DEFINE([HAVE_CXX_FILESYSTEM_TS], [1],
        [std::experimental::filesystem is usable])
      AS_CASE([$fux_cv_ts_filesystem], [*lstdc++fs*],
        [LIBS="$LIBS -lstdc++fs"])
    ])
])


AC_SUBST([FUX_CXXFLAGS])
AC_SUBST([AM_LDFLAGS])


# The C++ runtime is embedded where archives exist: consumers of
# libfuxedo link like against a C library and target systems need no
# matching libstdc++. Platforms without the archives depend on the
# shared runtime instead; buildserver/buildclient append the recorded
# consumer link libraries from udataobj/buildlibs
STATIC_CXX_LIBS=
static_cxx_libs=
static_cxx_ok=yes
FUX_BUILD_LIBS=
# the TS filesystem archive stays visible for consumers: the export map
# hides what libfuxedo embeds, and consumer objects that include fs.h
# directly (the install test suites) carry their own references
AS_CASE([$fux_cv_ts_filesystem], [*lstdc++fs*],
  [FUX_BUILD_LIBS="$FUX_BUILD_LIBS -lstdc++fs"])
# AIX: -print-file-name=libstdc++.a answers with the default stub
# archive whose shared member lacks the thread symbols the -pthread
# build needs; embedding it pins that member into libfuxedo and the
# unresolved thread references degrade to zero-address calls. Depend
# on the shared runtime (the -pthread link selects the threaded
# variant) instead.
AS_CASE([$host_os], [aix*], [static_cxx_ok=no])
# Linux: never embed the C++ runtime. The embedded libgcc_eh drags a
# private unwinder copy into libfuxedo whose frame personalities crash
# the moment a foreign unwinder (a Python extension, a clang-built
# binary, another gcc) initiates an exception crossing libfuxedo
# frames - observed as _Unwind_SetGR aborts killing python servers at
# their first failed ATMI call. The shared runtime keeps one unwinder
# in the process; C clients pick libstdc++ up from the libtool
# postdeps like every other C++ library consumer.
AS_CASE([$host_os], [linux*], [static_cxx_ok=no])
for lib in libstdc++.a libgcc_eh.a libgcc.a; do
  # CXXFLAGS carries the arch selection (-m64); without it
  # -print-file-name answers with the default multilib member
  path=`$CXX $CXXFLAGS -print-file-name=$lib`
  AS_IF([test "$path" = "$lib" || test ! -f "$path"], [static_cxx_ok=no])
  test "x$static_cxx_ok" = xyes && static_cxx_libs="$static_cxx_libs $path"
done
AS_IF([test "x$static_cxx_ok" = xyes], [
  STATIC_CXX_LIBS="$static_cxx_libs"
  AS_CASE([$host_os], [linux*],
    [STATIC_CXX_LIBS="$STATIC_CXX_LIBS -Wl,--exclude-libs,ALL"])
], [
  AC_MSG_NOTICE([static C++ runtime archives not found for $CXX; libfuxedo will depend on the shared libstdc++])
  # AIX is excluded: an explicit -lstdc++ binds the non-threaded
  # variant and exception catches stop unwinding; the C++ driver links
  # the runtime itself
  AS_CASE([$host_os], [aix*], [:],
    [FUX_BUILD_LIBS="$FUX_BUILD_LIBS -lstdc++"])
])

# consumer programs are C++ links too; bake the runtime search path so
# they exec without LD_LIBRARY_PATH (libtool does it for the in-tree
# binaries on every platform; AIX records blibpath the same way)
AS_CASE([$host_os], [solaris*], [
  cxx_so=`$CXX $CXXFLAGS -print-file-name=libstdc++.so`
  AS_IF([test -f "$cxx_so"], [
    FUX_BUILD_LIBS="$FUX_BUILD_LIBS -Wl,-R`dirname $cxx_so`"
  ])
])
AC_SUBST([STATIC_CXX_LIBS])
AC_SUBST([FUX_BUILD_LIBS])

AC_CHECK_HEADERS([sys/filio.h])
AC_CHECK_FUNCS([flock newlocale open_memstream])
AC_SEARCH_LIBS([dlopen], [dl])
AC_SEARCH_LIBS([socket], [socket])
AC_SEARCH_LIBS([getaddrinfo], [nsl])
AC_SEARCH_LIBS([clock_gettime], [rt])

host_linux=no
AS_CASE([$host_os], [linux*], [host_linux=yes])
AM_CONDITIONAL([HOST_LINUX], [test "x$host_linux" = xyes])
AS_IF([test "x$host_linux" = xyes], [AC_CHECK_HEADERS([sys/sdt.h])])

host_aix=no
AS_CASE([$host_os], [aix*], [host_aix=yes])
AM_CONDITIONAL([HOST_AIX], [test "x$host_aix" = xyes])

# AIX toolbox gcc compiles std::mutex and friends out of the threading
# headers unless _THREAD_SAFE arrives via -pthread; the flag must reach
# every translation unit and every final link. The toolchain targets
# 32-bit by default (powerpc, not powerpc64) while the ATMI pins assume
# LP64 longs, so force the 64-bit ABI
# -pthread is needed at compile time (_THREAD_SAFE threading headers;
# without it std::thread is not even declared) and at link time, where
# it selects the threaded libstdc++ variant: the default stub archive
# lacks the thread symbols and -lpthread alone leaves them unresolved
# (ar is mode-widened by the wrapper above, ahead of every probe)
AS_CASE([$host_os], [aix*],
  [FUX_CXXFLAGS="$FUX_CXXFLAGS -pthread -maix64 -pipe"
   CFLAGS="$CFLAGS -maix64"
   LIBS="$LIBS -pthread -maix64"
   # ULOG process names: libperfstat answers the kernel-side name; the
   # psinfo-only scan loses to binary time fields that momentarily read
   # as text ("OTHER" beat "BBL" on the toolbox guest). Appended: the
   # archive references it, so on one-pass AIX ld it must follow the
   # objects, not lead them
   AC_CHECK_LIB([perfstat], [perfstat_process],
     [LIBS="$LIBS -lperfstat"
      AC_DEFINE([HAVE_PERFSTAT], [1], [libperfstat process names])])
   # consumer links pick these up from udataobj/buildlibs: OpenSSL is
   # linked shared into libfuxedo and the loader wants the dependents
   # on the executable link line
   FUX_BUILD_LIBS="$FUX_BUILD_LIBS -lssl -lcrypto -lm"
   AS_CASE([$ac_cv_lib_perfstat_perfstat_process],
     [yes*], [FUX_BUILD_LIBS="$FUX_BUILD_LIBS -lperfstat"])
   # the toolbox gcc -O2 runtime drops the unwind registration that C++
   # catch frames need in this link shape: every throw whose handler
   # lives in -O2 code terminates instead of unwinding
   # (probed: -O0 test objects against an -O2 archive catch fine, so
   # the loss is in the -O2 objects themselves; -fPIC -DPIC for all C++
   # objects still terminates, e.g. qmadmin on a std::runtime_error
   # thrown across objects, so stripping the optimizer is the fix)
   CXXFLAGS=$(echo "$CXXFLAGS" | sed -e 's/-Ofast//g' -e 's/-O@<:@0-9s@:>@*//g')
   # shared tools: the final link must be driven by g++ (own tools
   # link via $(CXX), buildclient/buildserver pass CC=g++) so
   # collect2 emits the -binitfini ctor table; a non-C++ driver left
   # the iostream ctors in libfuxedo.so unrun and code jumped through
   # zeroed slots
   # runtime: gcc keeps the threaded libstdc++ in a private pthread
   # dir reachable only through -print-file-name; linking the archive
   # itself (a thin container of libstdc++.so.6) makes libtool
   # hardcode that dir into every program's baked -blibpath, so the
   # loader binds the threaded .so.6 instead of gcc's plain one whose
   # missing std::thread exports fail at exec
   fux_pthr_stdcxx=`$CXX -pthread -print-file-name=libstdc++.a 2>/dev/null`
   fux_plain_stdcxx=`$CXX -print-file-name=libstdc++.a 2>/dev/null`
   AS_IF([test -f "$fux_pthr_stdcxx" && test "$fux_pthr_stdcxx" != "$fux_plain_stdcxx"], [
     LIBS="$LIBS $fux_pthr_stdcxx"])])
# libtool appends its own dynamic -lstdc++/-lgcc_s after our static
# archives and reorders any flag meant to stop it; strip the two from
# its postdeps instead so the embedded runtime stays the only one.
# Only embedded-runtime builds strip: shared-runtime builds (Linux)
# want the postdeps to pull libstdc++ in for C consumers.
AC_CONFIG_COMMANDS([libtool-postdeps], [
  # static AIX tools link through libtool and need its -lstdc++ postdeps;
  # shared-runtime builds need them too; only an embedded-runtime
  # non-AIX build strips
  AS_IF([test "x$static_cxx_ok" = xyes], [
    AS_CASE([$host_os], [aix*], [:], [
      # AIX sed has no -i: edit via a temp file
      sed -e '/BEGIN LIBTOOL TAG CONFIG: CXX/,/END LIBTOOL TAG CONFIG: CXX/{
        /^postdeps=/s/ *-lstdc++//g
        /^postdeps=/s/ *-lgcc_s//g
      }' libtool > libtool.tmp && mv libtool.tmp libtool
    ])
  ])
])

AC_CONFIG_FILES([Makefile udataobj/buildlibs])
AC_OUTPUT
