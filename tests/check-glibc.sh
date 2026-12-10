#!/bin/sh
# Fail if a shared object needs a glibc symbol version newer than the one on
# the phones (glibc 2.19 for D375/D385/D785 and D815).
set -e
cd "$(dirname "$0")/.."

MAX_MAJOR=2
MAX_MINOR=19
bad=0
max_seen=0

for f in "$@"; do
	[ -f "$f" ] || { echo "missing $f" >&2; exit 1; }
	for v in $(readelf --version-info "$f" |
		sed -n 's/.*Name: GLIBC_\([0-9][0-9.]*\).*/\1/p' | sort -u); do
		major=${v%%.*}
		minor=${v#*.}
		minor=${minor%%.*}
		if [ "$major" -gt "$MAX_MAJOR" ] ||
		   { [ "$major" -eq "$MAX_MAJOR" ] && [ "$minor" -gt "$MAX_MINOR" ]; }; then
			echo "$f requires GLIBC_$v (phone has $MAX_MAJOR.$MAX_MINOR)" >&2
			bad=1
		fi
		if [ "$major" -eq "$MAX_MAJOR" ] && [ "$minor" -gt "$max_seen" ]; then
			max_seen=$minor
		fi
	done
	echo "$f: max GLIBC_$MAX_MAJOR.$max_seen"
done

[ "$bad" = 0 ] || exit 1
echo "glibc symbol versions are phone-compatible"
