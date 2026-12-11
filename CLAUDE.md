# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

Native Android port of the Mario Kart DS decompilation (`decomp/`, European version `AMCP` only). Not an emulator: the
game's C is compiled for ARM and the DS hardware is replaced by a native platform layer (`port/platform/`). No game
data is in the repo; the app reads the user's ROM (`*.nds`, `*.sav` are gitignored and must never be committed).

## Build

Requirements: Android SDK 35, NDK `28.2.13676358`, CMake `3.22.1`, JDK 17; for arm64 also `gcc-aarch64-linux-gnu`
**GCC 13** (newer versions crash on `-mabi=ilp32`), Python 3, Ninja.

```shell
./gradlew assembleRelease          # both flavors
./gradlew assemblePhoneRelease     # phone app (arm64-v8a + armeabi-v7a)
./gradlew assembleQuestRelease     # Meta Quest / OpenXR app (arm64 only, -DQUEST=ON)
```
APKs: `app/build/outputs/apk/{phone,quest}/release/`. CI (`.github/workflows/android.yml`) builds every push; on
`main`, if `docs/releases/v<versionName>.md` exists (versionName from `app/build.gradle`), it publishes that release.
Bump `versionCode`/`versionName` in `app/build.gradle` together with a new release-notes file.

### Headless Linux test build (no tests exist; this is the debugging harness)
```shell
CC=clang CFLAGS=-m32 cmake -S port -B build/host -G Ninja
ninja -C build/host
build/host/mkds rom.nds --frames 1800 --dump-every 100 --out frames --press 330:A:4
```
Writes both screens as PNGs. Other flags in `port/host/main.c` (`--save`, `--realtime`, `--lang`, `--wide`, `--wav`,
`--bglog`, …). CMake options: `-DHOST_GL=ON` (render with GLES via EGL/Mesa), `-DHOST_IPC=ON` (also build the
two-process variant `mkds_server` + `mkds_ipc`).

Quick syntax check of all decomp sources with the NDK clang: `tools/syntax_check.sh <outdir> [file-list]`.

Online relay server (Python 3 only): `python3 tools/relay_server.py` (UDP 23536).

## Architecture

### Decomp → port pipeline
- `decomp/` is a matching decompilation (its own build: `decomp/INSTALL.md`, `decomp/CONTRIBUTING.md`). The port's
  changes are made **directly in decomp sources**, guarded by `#ifdef/#ifndef PLATFORM_PORT` (CodeWarrior asm and
  functions the platform layer provides natively are inside `#ifndef PLATFORM_PORT`).
- At CMake configure time `tools/portify.py` copies the compiled decomp sources into `<build>/gen/`, writes
  `gen/sources.txt`, and tags overlay units with `#pragma clang section` so an overlay's .data/.bss can be reset
  when reloaded. Editing any decomp `.c` re-runs it.
- **portify fails the build** on a plain write (`=`, `|=`, `&=`, `^=`) to side-effect registers (`reg_G3_*`,
  `reg_G3X_GXFIFO`, `reg_GX_VRAMCNT_*`, `reg_OS_IF`): write them as `PORT_IO_WRITE(reg_X, v)`.
- `port/exclude.txt` lists decomp files/folders not compiled because the platform layer replaces them (MSL, startup,
  OS threads/interrupts, DMA, PXI, card, …). If you reimplement a decomp module natively, add it there.
- `port/compat/port_prefix.h` is force-included in every decomp TU: defines `PLATFORM_PORT`, maps CodeWarrior
  intrinsics, redirects `sprintf`/wide-char functions to `port_*` versions (16-bit `wchar_t`, in-place formatting),
  and declares port hooks (`port_option`, `g_port_aspect`, `PORT_DRAW_ID`).
- Game code compile flags matter (see `port/CMakeLists.txt`): `-Dconst=` (game patches "constant" data),
  `-fno-strict-aliasing -fwrapv -fcommon -fshort-wchar -fno-zero-initialized-in-bss`; plain `char` is unsigned in game
  code, signed in `libs/`. Warnings are off (`-w`) for decomp code; the platform layer builds with `-Wall`.

### 32-bit pointers and the guest split
The game assumes 32-bit pointers. `port/CMakeLists.txt` chooses:
- **32-bit (armeabi-v7a, i386 host build)**: one image — `game` static lib + whole platform layer in `libmkds.so`.
- **64-bit AArch64 (`GUEST_SPLIT`)**: game + DS platform layer are built by `tools/build_guest.py` with GCC
  `-mabi=ilp32` into `guest.elf`, linked at `GUEST_BASE` (`port/guest/guest.ld`) and embedded via `.incbin`.
  On Android it runs in a **separate process** (`libmkdsgame.so`, an executable shipped as a lib) because the app
  process's low 4 GiB is occupied; the app (`libmkds.so`, `PORT_IPC`) keeps renderers, audio and JNI.
  - `port/guest/guest_abi.h`: guest↔host interface. `HOST_IMPORTS(X)` lists host functions (`hapi_*`) the guest
    calls through an import table — adding a host service means adding it here, implementing it in
    `platform/hostside/hostapi_impl.c`, and listing guest-side files in `PLATFORM_GUEST` in `build_guest.py` if new.
  - `port/platform/ipc/` (`ipc.h`, `client.c`, `server.c`): shared-memory block between app and game process
    (input/commands one way; triple-buffered frame snapshots, audio ring, status the other).
  - `port/guest/` has its own minimal libc headers/impl for the guest image.

### Platform layer (`port/platform/`)
- Game side (runs with the game): `os.c`, `mi.c`, `card.c` (filesystem from ROM), `overlay.c`, `hw.c`, `gx3d.c`
  (geometry engine reimplementation), `frame.c` (frame snapshots), `sound.c` (ARM7 sound driver reimplementation),
  `wireless.c`/`wm7.c` (ARM7 wireless over UDP), `wfc.c` (Nintendo WFC via Wiimmfi), `libc.c`, `asm_replacements.c`.
- Render side (from frame snapshots, in the app process): `gpu2d.c` (software 2D, widened for widescreen), `tex.c`,
  `soft3d.c`, `gl/` (GLES3 3D renderer and presentation).
- `hostside/`: host services (`hostapi_impl.c`, `memory.c`), `online.c/.h` (relay / direct P2P for online play),
  `bridge.c` (guest-split only).
- `android/`: `jni.c`, `render.c`, `audio.c` (AAudio), `crash.c`, `xr.c` (OpenXR, Quest only).
- `port/host/`: the headless Linux front end (`main.c`, `render.c`).

### Android app (`app/`)
Java, package `com.mkds.port`, no AndroidX. `app/src/main` is shared; `app/src/quest` adds the VR activities.
`Native.java` is the JNI boundary to `port/platform/android/jni.c`. Flavors `phone` and `quest` install side by side.
All builds (debug too) are signed with the committed public key `app/keystore/release.jks` on purpose, so updates
install over each other and keep saves; `MKDS_KEYSTORE*` env vars override it.

## Conventions
- Code comments and docs are written as plain, full-sentence explanations of *why*; README is the user-facing feature
  documentation — update it when changing user-visible behavior or options.
- Changes to game behavior belong in the decomp sources under `PLATFORM_PORT` guards, not by patching `gen/`.
