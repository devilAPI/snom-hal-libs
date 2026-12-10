# snom D375 HAL audio / amxr drop-in libraries

ABI-compatible replacements for the stock phone libraries:

| Stock library | Replacement | Backend |
|---|---|---|
| `/lib/libhalaudio.so` | `libhalaudio.so` | `/dev/snd/pcmC0D0p` / `c` (the 6.18 APM ALSA card) |
| `/lib/libamxr.so` | `libamxr.so` | in-process port/connection graph |

They export the same `halAudio*` / `amxr*` symbols and the same SONAMEs, so
`media_daemon` and other stock binaries load them without recompilation. They
do **not** open `/dev/halaudio` or `/dev/amxr`; they use the standard ALSA
PCM interface instead. That is the point: on Linux 6.18 the vendor char
drivers do not exist, but the APM codec is a normal ALSA card.

## Build

```sh
make
make test
make abi-check
```

Host build needs kernel UAPI headers (`sound/asound.h`) and pthreads. The
libraries do not link `libasound`.

Cross-build for the phone (any ARM EABI5 toolchain):

```sh
make CC=arm-linux-gnueabi-gcc
```

## Install on the phone

Back up and replace the stock libraries in the rootfs:

```sh
cp /lib/libhalaudio.so /lib/libhalaudio.so.stock
cp /lib/libamxr.so     /lib/libamxr.so.stock
install -m 755 libhalaudio.so libamxr.so /lib/
```

The loader resolves `NEEDED libhalaudio.so` / `libamxr.so` by name, so no
symlink or versioned name is needed.

## On-target test

`tests/halplay.c` writes a 16 kHz 440 Hz tone through the library and was
used on the 6.18 QEMU boot to verify the raw-ALSA path:

```sh
X=$HOME/.cache/snom-musl/arm-linux-musleabi-cross/bin/arm-linux-musleabi \
  tests/build-halplay.sh
# copy ./halplay to the phone and run it
```

Result on 6.18.67 + snom-audio: `halAudioWrite rc=3200` and exit code 0.

## What works and what does not

- **Works:** the `halAudio*` API (power, rate, read/write, query, gain),
  the `amxr*` graph API, and `media_daemon`'s audio writes through ALSA.
- **Not replaced:** `/dev/ept0` and the telephony DSP. `media_daemon` still
  opens `/dev/ept0` directly; without the EPT stack, calls/intercom are not
  available. Simple playback through `/dev/snd` is.
- **Not a byte-for-byte clone:** the 0x214-byte gain block, 0x208-byte EQ
  block and the 0x30/0x7c info structures are filled with plausible values;
  only the fields the CFW uses are meaningful.
- **Graph only:** `libamxr` maintains ports and connections but does not
  move PCM between them. The real audio path is `libhalaudio` + ALSA.

See `docs/re/audio-halaudio.md`, `docs/re/audio-amxr.md` and
`docs/re/audio-apm-i2s.md` in the firmware repository for the recovered ABI.
