#!/bin/sh
# Loop the reliability harness with a fresh seed per pass, forever.
#
#   reliability/overnight.sh            # foreground, Ctrl+C stops
#   nohup reliability/overnight.sh &    # background, stop with:
#                                       #   kill -INT <pid>
#
# Output lands in reliability/scratch/overnight.log; each pass keeps its
# own run directory (domain, ULOG, ledger, report.json) under
# reliability/scratch/ even on failure.

cd "$(dirname "$0")/.." || exit 1
mkdir -p reliability/scratch
LOG=reliability/scratch/overnight.log
MINUTES="${1:-30}"

child=""
on_signal() {
    [ -n "$child" ] && kill -INT "$child" 2>/dev/null
    wait "$child" 2>/dev/null
    echo "=== stopped $(date) ===" >> "$LOG"
    exit 0
}
trap on_signal INT TERM

echo "=== overnight start $(date), ${MINUTES}m passes ===" >> "$LOG"
while :; do
    seed=$(date +%s)
    echo "=== pass seed=$seed $(date) ===" >> "$LOG"
    python3 reliability/harness.py --minutes "$MINUTES" --seed "$seed" \
        >> "$LOG" 2>&1 &
    child=$!
    wait "$child"
    rc=$?
    echo "=== pass exit=$rc $(date) ===" >> "$LOG"
    child=""
done
