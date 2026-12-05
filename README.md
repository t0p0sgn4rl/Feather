# Feather

Feather is a port of Mozilla Gecko to BlackBerry 10, built around a native QNX
backend. The primary target is the BlackBerry Q10 (SQN100-3): a 720 × 720
ARMv7 device with a physical keyboard, 2 GB RAM, and QNX Neutrino 8.0.0 with
QNX 6.6-era ABI and userland characteristics.

The project runs a modern Gecko browser engine in a single process, renders
through WebRender with the SWGL software backend, and presents frames through
native QNX Screen. BlackBerry 10 BPS provides the application event loop,
lifecycle events, virtual keyboard integration, and external URL invocation.

This is an independent port. It is not affiliated with or endorsed by
BlackBerry, QNX, or Mozilla.

## Current status

The published source corresponds to the production-oriented K.9.2.4 snapshot
(2026-12-04):

- Gecko 163.0a1 source was configured and compiled with the BB10 ARMv7
  toolchain.
- The native browser launcher was built and linked against `libxul.so`.
- A BAR package was generated and passed an offline archive and manifest
  integrity check.
- OpenMAX was not enabled in this production build.

Important limitations:

- The BAR was **not installed or validated on a physical Q10** as part of this
  snapshot.
- The packaging pipeline uses development mode. The effective manifest
  identity is therefore a temporary `testRel` / `testDev__...` identity, not a
  signed release identity.
- The licensing and ownership review is not complete for every project-specific
  asset. See [NOTICE.md](NOTICE.md).
- The build requires proprietary BlackBerry/QNX SDK components and a custom
  C++20 toolchain image that are not distributed here.

A successful compile and archive check is not a release. See
[docs/STATUS.md](docs/STATUS.md) for the exact claim boundaries.

## What this repository contains

This repository does **not** contain the full Firefox/Gecko source tree or its
history. It contains the Feather-specific delta on top of an exact upstream
Gecko revision:

| Path | Contents |
|------|----------|
| `patches/` | Unified diff for files modified in the Gecko tree |
| `overlay/` | New Feather files, laid out at their final Gecko source paths |
| `build/` | Source setup, build, ELF check, and BAR packaging scripts |
| `docs/` | Architecture, build, and status documentation |
| `licenses/` | Upstream license texts |

The patch baseline is Mozilla Gecko commit
`4f6c8bb9a859667fd209b81d795a962dbf656807`
(`mozilla-firefox/firefox`).

`build/setup-gecko.sh` creates a matching Gecko tree, applies the patch, and
copies the overlay into place.

## Main components

- **QNX widget backend** (`widget/qnx/`): Screen windows and buffers, BPS
  application shell, touch/keyboard/pointer input, graphics information, and
  SWGL presentation.
- **Browser launcher** (`mobile/qnx/QNXBrowserMain.cpp`): standalone executable
  that initializes Gecko and starts the browser UI.
- **Browser UI and resources** (`mobile/qnx/browser/`): XUL chrome, tabs,
  address bar, bookmarks/history via Places, downloads, find-in-page, session
  restore, themes, and Q10-oriented layout.
- **Packaging metadata** (`mobile/qnx/packaging/`): BAR descriptor and icons.
- **Platform patches** (`patches/`): QNX support in Gecko build configuration,
  NSPR, NSS, Rust crates, IPC, fonts, media, memory management, and platform
  integration.

## Quick start

1. Read [docs/BUILD.md](docs/BUILD.md). The build is not self-contained: it
   needs the BB10 Native SDK, a C++20 BB10 toolchain image, and a matching Rust
   toolchain.
2. Create the patched source tree:

   ```sh
   ./build/setup-gecko.sh
   ```

3. Build and stage:

   ```sh
   TOOLCHAIN_ROOT=/path/to/toolchain ./build/build-gecko.sh
   ```

4. Package:

   ```sh
   NDK_IMAGE=bbndk:accupara-2017 ./build/package-bar.sh
   ```

Generated sources and BAR files are intentionally ignored by Git.

## Compatibility invariants

These are part of the working baseline. Do not change them as a side effect of
unrelated work:

- Gecko 163.0a1.
- ARMv7 EABI5, softfp, VFPv3-D16, no NEON.
- Single-process Gecko (`MOZ_FORCE_DISABLE_E10S=1`).
- Native QNX Screen presentation and BPS event handling.
- WebRender with SWGL.
- Direct SWGL-to-Screen path disabled by default (`MOZ_QNX_DIRECT_SWGL=0`).
- Screen swap interval 1.
- Modern QNX User-Agent:
  `Mozilla/5.0 (Mobile; QNX; rv:163.0) Gecko/163.0 Firefox/163.0`
- `media.omx.enabled=false`.

See [AGENTS.md](AGENTS.md) and [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Licensing and trademarks

Gecko-derived files remain under the Mozilla Public License 2.0. The full
license text is in [licenses/MPL-2.0.txt](licenses/MPL-2.0.txt). Project-specific
assets and the limits of the current licensing review are described in
[NOTICE.md](NOTICE.md).

Mozilla, Firefox, Gecko, BlackBerry, QNX, and related names are trademarks of
their respective owners. No trademark rights are granted by this repository.
