#!/bin/sh
# Changelog discipline: new entries belong under ## [Unreleased].
# The only header allowed on top without it is a release being
# prepared, i.e. its version is newer than the newest git tag. Once a
# section's version has a tag, the section is released and closed.
set -u
cd "$(dirname "$0")/.." || exit 1

top=$(sed -n 's/^## \[\([^]]*\)\].*/\1/p' CHANGELOG.md | head -1)
if [ -z "$top" ]; then
  echo "CHANGELOG.md: no '## [section]' header found" >&2
  exit 1
fi
[ "$top" = "Unreleased" ] && exit 0

latest=$(git describe --tags --abbrev=0 2>/dev/null)
[ -z "$latest" ] && exit 0

if [ "$top" = "$latest" ] || [ "$(printf '%s\n%s\n' "$latest" "$top" | sort -V | head -1)" = "$top" ]; then
  echo "CHANGELOG.md: top section [$top] matches released tag $latest;" >&2
  echo "add new entries under a fresh '## [Unreleased]' section" >&2
  exit 1
fi
exit 0
