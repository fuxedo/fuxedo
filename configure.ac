AC_INIT([Fuxedo], [0.9.1], [aivars.kalvans@gmail.com])
AC_CONFIG_MACRO_DIRS([m4])
AC_CONFIG_HEADERS([src/config.h])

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

AM_INIT_AUTOMAKE([-Wall subdir-objects foreign nostdinc])
# the version follows the git tag in a checkout; the AC_INIT value is
# only the fallback for builds without git metadata
AC_CHECK_PROG([GIT], [git], [git])
AS_IF([test -n "$GIT"], [
  fux_git_version=`$GIT describe --tags --always --dirty 2>/dev/null`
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
AX_CXX_HAVE_FILESYSTEM

# Optional USDT probes (build-time only). sys/sdt.h comes from
# systemtap-sdt-dev; without it the FUX_PROBE macros compile to nothing.
AC_CHECK_HEADERS([sys/sdt.h])

# Keep frame pointers so uprobe-based tracers can walk stacks; the ATMI
# boundary is IPC-bound, the register cost is not measurable here.
AM_CXXFLAGS="$AM_CXXFLAGS -fno-omit-frame-pointer"

AC_ARG_VAR([OPENSSL_STATIC_LIBDIR],
  [directory with the static OpenSSL archives when the system has none])
# TLS for domain/workstation links. OpenSSL is linked statically into
# libfuxedo and its symbols stay hidden (see src/fuxedo.map): database
# client libraries ship their own OpenSSL with the same symbol names,
# and a shared dependency interposes and crashes in mixed processes.
PKG_CHECK_MODULES([OPENSSL], [libssl libcrypto], [
  AM_CXXFLAGS="$AM_CXXFLAGS $OPENSSL_CFLAGS"
  openssl_libdir=`$PKG_CONFIG --variable=libdir libcrypto`
], [
  AC_MSG_ERROR([OpenSSL not found; install the OpenSSL development package])
])
# RHEL-family openssl-devel ships no static archives; point
# OPENSSL_STATIC_LIBDIR at a self-built OpenSSL there
openssl_archives=
for name in ssl crypto; do
  found=
  for d in $OPENSSL_STATIC_LIBDIR $openssl_libdir; do
    AS_IF([test -f "$d/lib$name.a"], [found=$d/lib$name.a; break])
  done
  AS_IF([test -z "$found"],
    [AC_MSG_ERROR([lib$name.a not found; install the static OpenSSL archives (libssl-dev) or set OPENSSL_STATIC_LIBDIR])])
  openssl_archives="$openssl_archives $found"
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
      for d in $OPENSSL_STATIC_LIBDIR $openssl_libdir /usr/lib /usr/lib/*-linux-gnu /usr/local/lib; do
        AS_IF([test -f "$d/$f"], [found=$d/$f; break])
      done
      AS_IF([test -n "$found"],
        [OPENSSL_STATIC_LIBS="$OPENSSL_STATIC_LIBS $found"],
        [AC_MSG_ERROR([$f not found; install its -dev/-static package or set OPENSSL_STATIC_LIBDIR])])
      ;;
    -lpthread|-pthread|-ldl|-lm)
      OPENSSL_STATIC_LIBS="$OPENSSL_STATIC_LIBS $tok"
      ;;
    -l*)
      name=`echo "$tok" | sed 's/^-l//'`
      found=
      for d in $OPENSSL_STATIC_LIBDIR $openssl_libdir /usr/lib/*-linux-gnu; do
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
   AC_MSG_ERROR([static OpenSSL does not link; see config.log])])
LIBS=$save_LIBS
AC_SUBST([OPENSSL_STATIC_LIBS])

# g++-8.3 compiles the code but core dumps at runtime unless linked with -lstdc++fs
AC_CACHE_CHECK(
  [if -lstdc++fs is needed for filesystem],
  ax_cv_cxx_have_libfilesystem,
  [dnl
    ac_save_CXX="$CXX"
    CXX="$CXX -lstdc++fs"
    AC_LINK_IFELSE([AC_LANG_PROGRAM(
      [
        [#ifdef HAVE_CXX_FILESYSTEM]
        [#include <filesystem>]
        [using std::filesystem::path;]
        [#else]
        [#include <experimental/filesystem>]
        [using std::experimental::filesystem::path;]
        [#endif]
      ],
      []
      )],
      [LIBS="-lstdc++fs $LIBS"]
      [ax_cv_cxx_have_libfilesystem=yes],
      [ax_cv_cxx_have_libfilesystem=no]
    )
    CXX="$ac_save_CXX"
  ])
 
AC_SUBST([AM_CXXFLAGS])
AC_SUBST([AM_LDFLAGS])


# The C++ runtime is always embedded: consumers of libfuxedo link like
# against a C library and target systems need no matching libstdc++.
STATIC_CXX_LIBS=
static_cxx_ok=yes
for lib in libstdc++.a libgcc_eh.a libgcc.a; do
  path=`$CXX -print-file-name=$lib`
  AS_IF([test "$path" = "$lib" || test ! -f "$path"], [static_cxx_ok=no])
  static_cxx_libs="$static_cxx_libs $path"
done
AS_IF([test "x$static_cxx_ok" = xno],
  [AC_MSG_ERROR([static C++ runtime archives not found for $CXX; install the libstdc++ static package (libstdc++-devel/libstdc++-static)])])
STATIC_CXX_LIBS="$static_cxx_libs -Wl,--exclude-libs,ALL"
AC_SUBST([STATIC_CXX_LIBS])

host_linux=no
AS_CASE([$host_os], [linux*], [host_linux=yes])
AM_CONDITIONAL([HOST_LINUX], [test "x$host_linux" = xyes])
# libtool appends its own dynamic -lstdc++/-lgcc_s after our static
# archives and reorders any flag meant to stop it; strip the two from
# its postdeps instead so the embedded runtime stays the only one
AC_CONFIG_COMMANDS([libtool-postdeps], [
  sed -i -e '/BEGIN LIBTOOL TAG CONFIG: CXX/,/END LIBTOOL TAG CONFIG: CXX/{
    /^postdeps=/s/ *-lstdc++//g
    /^postdeps=/s/ *-lgcc_s//g
  }' libtool
])

AC_CONFIG_FILES([Makefile])
AC_OUTPUT
