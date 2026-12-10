#!/bin/sh
# Check that the replacement libraries match the stock libraries of each model.
#
#   tests/model-matrix.sh /path/to/rootfs ...
#
# A rootfs may be a stock rootfs tree or a phone's /.  Models that do not use
# halaudio/amxr (for example the D815, which talks to ALSA directly) are
# reported as such and are not an error.
set -e
cd "$(dirname "$0")/.."

symbols()
{
	nm -D --defined-only "$1" 2>/dev/null |
		awk '{print $3}' |
		grep -E '^(halAudio|amxr)' |
		sort
}

check_one()
{
	root=$1
	name=$(basename "$root")
	status=0

	for pair in libhalaudio.so:halAudio libamxr.so:amxr; do
		lib=${pair%%:*}
		prefix=${pair#*:}
		stock=$root/lib/$lib

		[ -f "$stock" ] || {
			echo "$name: no $lib (uses native ALSA)"
			continue
		}

		have=$(symbols "$stock")
		want=$(symbols "$lib")
		if [ "$have" != "$want" ]; then
			echo "$name: $lib symbol set differs" >&2
			echo "  stock: $(echo "$have" | tr '\n' ' ')" >&2
			echo "  ours:  $(echo "$want" | tr '\n' ' ')" >&2
			status=1
			continue
		fi

		ss=$(readelf -d "$stock" | sed -n 's/.*SONAME.*\[\(.*\)\]/\1/p')
		os=$(readelf -d "$lib" | sed -n 's/.*SONAME.*\[\(.*\)\]/\1/p')
		if [ "$ss" != "$os" ]; then
			echo "$name: $lib SONAME $os, stock $ss" >&2
			status=1
			continue
		fi

		echo "$name: $lib matches ($(echo "$have" | wc -l | tr -d ' ') $prefix symbols)"
	done

	return $status
}

[ $# -gt 0 ] || {
	echo "usage: $0 /path/to/rootfs ..." >&2
	exit 2
}

rc=0
for root in "$@"; do
	check_one "$root" || rc=1
done
exit $rc
