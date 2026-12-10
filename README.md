# snom D375 / D385 / D785 HAL audio and amxr drop-in libraries

ABI-compatible replacements for the stock phone libraries:

| Stock library | Replacement | Backend |
|---|---|---|
| `/lib/libhalaudio.so` | `libhalaudio.so` | the APM ALSA PCM (`/dev/snd/pcmC*D0p` / `c`) |
| `/lib/libamxr.so` | `libamxr.so` | in-process port/connection graph |

They export the same `halAudio*` / `amxr*` symbols and the same SONAMEs, so
`media_daemon` and other stock binaries load them without recompilation. They
do **not** open `/dev/halaudio` or `/dev/amxr`; they use the standard ALSA
PCM interface instead. That is the point: on Linux 6.18 the vendor char
drivers do not exist, but the APM codec is a normal ALSA card.

## Model support

The stock `libhalaudio.so` and `libamxr.so` are the same files on every
Broadcom BCM11107 phone. The replacements therefore work unchanged on all of
them:

| Model | Stock libs | Status |
|---|---|---|
| D375 (10.1.64.x) | `libhalaudio.so`, `libamxr.so` | tested (QEMU 6.18, APM audio) |
| D385 (10.1.169.x / 10.1.226.x) | same BCM11107 ABI | supported |
| D785 (10.1.226.x) | byte-identical to the D375 | tested (QEMU 6.18, APM audio) |
| D815 (10.1.226.x) | none; `media_daemon` uses `libasound` directly | not needed |

`tests/model-matrix.sh <rootfs>...` compares the exported symbol sets and
SONAMEs against the stock libraries of the tree you give it. On the D815 it
reports that no halaudio/amxr library exists, which is expected.

A model with a different SoC (the D815 is a DSP Group DVF99, ARM926) has no
`/dev/halaudio` in its stock firmware either. If a D375/D785 binary is run
there in a chroot, the library still works as long as the kernel exposes an
ALSA PCM: the code finds the first usable PCM and tries 16 kHz mono, 16 kHz
stereo, 8 kHz, 48 kHz and 44.1 kHz before giving up.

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
tests/check-glibc.sh libhalaudio.so libamxr.so
```

`check-glibc.sh` rejects any symbol version newer than the phone's glibc 2.19.
The current build needs only `GLIBC_2.4`.

## Install on the phone

Back up and replace the stock libraries in the rootfs:

```sh
cp /lib/libhalaudio.so /lib/libhalaudio.so.stock
cp /lib/libamxr.so     /lib/libamxr.so.stock
install -m 755 libhalaudio.so libamxr.so /lib/
```

The loader resolves `NEEDED libhalaudio.so` / `libamxr.so` by name, so no
symlink or versioned name is needed. On the D785 use the same files; its stock
libraries have the same ABI and the same checksums as the D375 ones.

## Card discovery

At first use the library reads `/proc/asound/cards` and prefers a card whose
name contains `snom` (the `snom-apm` card registered by the 6.18
`snom-audio` driver). If there is no such card it walks card 0–7. This keeps
the same binaries working on:

- the D375/D385/D785 APM card, whatever index it gets;
- a phone or chroot that only exposes a generic ALSA PCM.

## On-target test

`tests/halplay.c` writes a 16 kHz 440 Hz tone through the library:

```sh
X=$HOME/.cache/snom-musl/arm-linux-musleabi-cross/bin/arm-linux-musleabi \
  tests/build-halplay.sh
# copy ./halplay to the phone and run it
```

Result on 6.18.67 + `snom-audio`, with the D375 and the D785 device trees:
`halAudioWrite rc=3200` and exit code 0.

## Releases

Pushing to `master` runs `.github/workflows/build-release.yml`. It builds and
tests the libraries on the host, cross-builds the ARM shared objects, checks
the glibc symbol versions, and publishes a GitHub release tagged `dev-N`
where `N` is one higher than the previous `dev-*` tag. The first release is
`dev-1`; a follow-up push produces `dev-2`, and so on.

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
