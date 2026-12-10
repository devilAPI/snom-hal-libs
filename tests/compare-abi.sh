#!/bin/sh
# Check that the replacement libraries export the stock symbol sets.
set -e
cd "$(dirname "$0")/.."

hal_expected="halAudioAllocateClient halAudioAlterGain halAudioEnableInterface halAudioFreeClient halAudioGetCodecInfo halAudioGetEquParms halAudioGetFreq halAudioGetGainInfo halAudioGetHardwareInfo halAudioGetInterfaceInfo halAudioGetPower halAudioLockCodec halAudioQueryCodecByName halAudioQueryInterfaceByName halAudioRead halAudioSetEquParms halAudioSetFreq halAudioSetGain halAudioSetPower halAudioSetSuperUser halAudioUnlockCodec halAudioWrite"

amxr_expected="amxrAllocateClient amxrConnect amxrDisconnect amxrFreeClient amxrGetCnxListByDst amxrGetCnxListBySrc amxrGetCnxLoss amxrGetInfo amxrGetPortInfo amxrQueryPortByName amxrSetCnxLoss"

have=$(nm -D --defined-only libhalaudio.so | awk '{print $3}' | grep '^halAudio' | sort)
for s in $hal_expected; do
	echo "$have" | grep -qx "$s" || { echo "missing libhalaudio symbol: $s" >&2; exit 1; }
done

have=$(nm -D --defined-only libamxr.so | awk '{print $3}' | grep '^amxr' | sort)
for s in $amxr_expected; do
	echo "$have" | grep -qx "$s" || { echo "missing libamxr symbol: $s" >&2; exit 1; }
done

soname_h=$(readelf -d libhalaudio.so | sed -n 's/.*SONAME.*\[\(.*\)\]/\1/p')
soname_a=$(readelf -d libamxr.so | sed -n 's/.*SONAME.*\[\(.*\)\]/\1/p')
[ "$soname_h" = "libhalaudio.so" ] || { echo "bad libhalaudio SONAME: $soname_h" >&2; exit 1; }
[ "$soname_a" = "libamxr.so" ] || { echo "bad libamxr SONAME: $soname_a" >&2; exit 1; }

echo "ABI symbol/SONAME checks passed"
