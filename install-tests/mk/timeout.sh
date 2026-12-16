#!/bin/ksh
# run a command under a deadline on platforms without GNU timeout(1):
# kill it when the limit passes, otherwise propagate its exit status
limit=$1
shift
"$@" &
pid=$!
( sleep "$limit"; kill -9 "$pid" 2>/dev/null ) &
watchdog=$!
wait "$pid" 2>/dev/null
rc=$?
kill "$watchdog" 2>/dev/null
exit "$rc"
