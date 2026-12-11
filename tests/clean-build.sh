#!/usr/bin/env bash
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd -P)
unit=0
install_tests=0
python_tests=0
jolt_java=0
keep=0

while (($#)); do
  case "$1" in
    --unit) unit=1 ;;
    --install-tests) install_tests=1 ;;
    --python) python_tests=1 ;;
    --all) unit=1; install_tests=1; python_tests=1 ;;
    --jolt-java) jolt_java=1 ;;
    --keep) keep=1 ;;
    -h|--help)
      echo "usage: $0 [--unit] [--install-tests] [--python] [--all] [--jolt-java] [--keep]"
      echo "default: --all; TUXEDO_PYTHON and JOBS may be set in the environment"
      exit 0
      ;;
    *) echo "unknown option: $1" >&2; exit 2 ;;
  esac
  shift
done
if ((unit == 0 && install_tests == 0 && python_tests == 0)); then
  unit=1
  install_tests=1
  python_tests=1
fi

TUXEDO_PYTHON=${TUXEDO_PYTHON:-$ROOT/../tuxedo-python}
if ((python_tests)) && [[ ! -f $TUXEDO_PYTHON/setup.py ]]; then
  echo "tuxedo-python sources not found at $TUXEDO_PYTHON" >&2
  exit 1
fi

mkdir -p "$ROOT/tmp"
WORK=$(mktemp -d "$ROOT/tmp/clean-build.XXXXXX")
cleanup() {
  status=$?
  if ((keep || status != 0)); then
    echo "clean build kept at $WORK"
  else
    rm -rf -- "$WORK"
  fi
  return "$status"
}
trap cleanup EXIT

SOURCE=$WORK/source
BUILD=$WORK/build
INSTALL=$WORK/install
mkdir -p "$SOURCE" "$BUILD" "$WORK/tmp"

cd "$ROOT"
if [[ -n $(git ls-files --others --exclude-standard) ]]; then
  echo "untracked files outside source directories are excluded from the snapshot"
fi
{
  while IFS= read -r -d '' file; do
    if [[ -f $file ]]; then
      printf '%s\0' "$file"
    fi
  done < <(git ls-files -z)
  git ls-files --others --exclude-standard -z -- \
    src include tests pytests install-tests docs m4 samples jolt \
    configure.ac Makefile.am autogen.sh
} | tar --null --files-from=- -cf - | tar -xf - -C "$SOURCE"

CLEAN_ENV=(env
  -u LD_PRELOAD -u LD_LIBRARY_PATH -u LIBRARY_PATH
  -u CPATH -u C_INCLUDE_PATH -u CPLUS_INCLUDE_PATH
  -u PYTHONPATH -u PKG_CONFIG_PATH -u LDFLAGS -u LIBS
  -u CFLAGS -u CXXFLAGS -u TUXDIR
  "TMPDIR=$WORK/tmp")
JOBS=${JOBS:-$(nproc)}

echo "clean source:  $SOURCE"
echo "clean build:   $BUILD"
echo "clean install: $INSTALL"
(cd "$SOURCE" && "${CLEAN_ENV[@]}" ./autogen.sh)
configure_args=(--prefix="$INSTALL")
if ((jolt_java)); then configure_args+=(--enable-jolt-java); fi
(cd "$BUILD" && "${CLEAN_ENV[@]}" "$SOURCE/configure" "${configure_args[@]}")
"${CLEAN_ENV[@]}" make -C "$BUILD" -j"$JOBS"
if ((unit)); then
  "${CLEAN_ENV[@]}" make -C "$BUILD" check
fi
"${CLEAN_ENV[@]}" make -C "$BUILD" install
if ((jolt_java)); then
  test -f "$INSTALL/udataobj/jolt/jolt.jar"
else
  test ! -e "$INSTALL/udataobj/jolt/jolt.jar"
fi
if ((install_tests)); then
  "${CLEAN_ENV[@]}" make -C "$BUILD" installcheck
fi
if ((python_tests)); then
  "${CLEAN_ENV[@]}" make -C "$SOURCE/pytests" check \
    TUXDIR="$INSTALL" TUXEDO_PYTHON="$TUXEDO_PYTHON"
fi
