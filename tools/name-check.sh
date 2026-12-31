#!/bin/sh
# Customer-name discipline: names from private/customer-names.txt must
# not appear in new content. Default scope: staged and unstaged changes
# plus untracked files. With --staged only the index is scanned (pre-
# commit hook use). A commit-message file may be passed as the last
# argument (commit-msg hook use). History predating the rule is
# grandfathered on purpose, so only changed lines are checked. Without
# the blocklist (e.g. a clone without private/) the check is a no-op.
set -u
cd "$(dirname "$0")/.." || exit 1

scope=all
[ "${1:-}" = "--staged" ] && scope=staged

list=private/customer-names.txt
if [ ! -f "$list" ]; then
  echo "name-check: no $list, skipping" >&2
  exit 0
fi

names=$(sed -e 's/#.*//' -e 's/[[:space:]]//g' -e '/^$/d' "$list")
[ -z "$names" ] && exit 0

pats=$(printf '%s\n' "$names" | paste -sd'|' -)
hits=0

# changed tracked content, new files included
stages="--cached"
[ "$scope" = all ] && stages="--cached "
for staged in $stages; do
  [ "$staged" = "--cached" ] || staged=""
  out=$(git diff $staged -U0 | grep -E '^[+][^+]' | grep -E "$pats" || true)
  if [ -n "$out" ]; then
    printf 'name-check: customer name in changed lines (%s):\n%s\n' \
      "${staged:-unstaged}" "$out" >&2
    hits=$((hits + 1))
  fi
done

# untracked files
if [ "$scope" = all ]; then
  untr=$(git ls-files --others --exclude-standard)
  if [ -n "$untr" ]; then
    out=$(grep -E -n "$pats" $untr 2>/dev/null || true)
    if [ -n "$out" ]; then
      printf 'name-check: customer name in untracked files:\n%s\n' "$out" >&2
      hits=$((hits + 1))
    fi
  fi
fi

# commit message file: last argument, when it is a file (hook use)
for last; do :; done
if [ $# -ge 1 ] && [ "${last:-}" != "--staged" ] && [ -f "${last:-}" ]; then
  out=$(grep -E -n "$pats" "$last" || true)
  if [ -n "$out" ]; then
    printf 'name-check: customer name in commit message:\n%s\n' "$out" >&2
    hits=$((hits + 1))
  fi
fi

[ "$hits" -gt 0 ] && exit 1
exit 0
