#!/bin/sh
# Fake compiler for the build-tool command-line guard: records every
# invocation (one line per call, each argv in angle brackets) to
# $SPY_LOG and materializes the -o target so the build tool sees a
# successful compile+link. Selected through CC/CXX like any compiler.
log=$SPY_LOG
if [ -z "$log" ]; then
  echo "SPY_LOG is not set" >&2
  exit 2
fi
out=
prev=
for a in "$@"; do
  if [ "$prev" = "-o" ]; then
    out=$a
  fi
  prev=$a
done
printf 'spy' >> "$log"
for a in "$@"; do
  printf ' <%s>' "$a" >> "$log"
  # the generated server stub passes through the driver; keep a copy
  # so the suite can pin its shape, not just the command line
  case "$a" in
    fuxedo-*.c|BS-*.c) cp "$a" "$log.stub" 2>/dev/null ;;
  esac
done
printf '\n' >> "$log"
if [ -n "$out" ]; then
  : > "$out"
  chmod +x "$out" 2>/dev/null
fi
exit 0
