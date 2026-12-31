# wait until restartme is back (BBL auto-restart), fail after 180s:
# fuxedo's watchdog respawns in about a second, Oracle's BBL takes a
# sanityscan or two (and a loaded CI box stretches both)
i=0
while [ $i -lt 180 ]; do
  if pgrep -x restartme >/dev/null 2>&1; then
    # give tpsvrinit a moment, then require the service to answer
    sleep 1
    exit 0
  fi
  i=`expr $i + 1`
  sleep 1
done
echo "restartme did not come back" >&2
exit 1
