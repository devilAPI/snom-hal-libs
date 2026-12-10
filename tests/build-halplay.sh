#!/bin/sh
# Build the static on-target test used to verify libhalaudio against the 6.18
# APM ALSA card. Set X to your arm-linux-musleabi cross prefix, e.g.
#   X=$HOME/.cache/snom-musl/arm-linux-musleabi-cross/bin/arm-linux-musleabi
set -e
cd "$(dirname "$0")/.."
X=${X:-arm-linux-musleabi}
${X}-gcc -O2 -static -no-pie -Iinclude -o halplay \
	tests/halplay.c src/halaudio.c -lm -pthread
echo "built ./halplay"
