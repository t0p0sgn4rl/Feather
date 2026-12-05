# Status

## Current snapshot

Source snapshot: K.9.2.4, 2026-12-04.

| Item | State |
|------|-------|
| Gecko baseline | 163.0a1, commit `4f6c8bb9a859667fd209b81d795a962dbf656807` |
| Source configuration | Complete for the QNX ARMv7 browser build |
| Native launcher | Built |
| `libxul.so` and runtime libraries | Built |
| Browser chrome and resources | Present, staged by the build |
| BAR package | Generated and archive-checked |
| OpenMAX | Not enabled |
| Physical Q10 install | Not performed |
| Q10 runtime validation | Not performed |
| Signed release identity | Not configured |
| Licensing review | Incomplete for some project-specific material |

## What is verified

The K.9.2.4 result verified:

- The production source tree configured and compiled with the BB10 ARMv7
  toolchain.
- The native browser launcher built and linked.
- A BAR archive was generated and passed an offline archive integrity check.
- OpenMAX was not enabled in the production build.

The diagnostic instrumentation known at the time was separated from the
production source. The production source retains the rendering and lifecycle
mechanisms: buffer ownership, lease validation, lifecycle generations, fallback
handling, and safe destruction.

## What is not verified

- The BAR was not installed on the physical Q10.
- No runtime rendering, input, networking, lifecycle, audio, or media test was
  performed against this exact K.9.2.4 BAR.
- The package is not a signed release.
- The build was not reproduced from a clean checkout on a second machine.
- Performance claims from earlier milestones are historical. They are not
  validated results for this source snapshot.

Do not describe this snapshot as a released or device-validated browser.

## Known limitations

### Packaging identity

The BAR is produced in development mode. The effective manifest identity is a
temporary `testRel`/`testDev__...` identity. The stable package ID in the source
descriptor is `com.damianol.gecko.browser`, but that alone does not create a
release package.

### Device validation

No physical Q10 validation is part of this snapshot. Installation, lifecycle,
rendering, input, and networking behavior remain open.

### Licensing

Gecko-derived files remain under MPL 2.0. The project-specific browser UI,
packaging metadata, build scripts, and supplied logo need an explicit ownership
and license decision before broader redistribution. See
[NOTICE.md](../NOTICE.md).

### Build reproducibility

The build needs proprietary BlackBerry/QNX SDK pieces and a custom C++20
toolchain image. The repository documents the procedure but cannot include
those components.

### Experimental paths

- Direct SWGL-to-Screen rendering is opt-in and disabled by default.
- OpenMAX integration is present but not proven for inline HTML5 video and is
  disabled by preference.
- The headless development harness is not published.

## Preserved invariants

- Gecko 163.0a1.
- ARMv7, softfp, VFPv3-D16, no NEON.
- Single-process Gecko.
- Native QNX Screen and BPS integration.
- WebRender with SWGL.
- Direct SWGL disabled by default.
- Screen swap interval 1.
- Modern QNX User-Agent.
- `media.omx.enabled=false`.
- Existing safe rendering and lifecycle behavior.

## Historical context

Feather grew through a long sequence of porting and device milestones:

- NSS, SpiderMonkey, xpcshell, and Gecko networking on the Q10.
- Headless Gecko, Stylo, FreeType, and WebRender SWGL.
- Native QNX Screen/BPS backend and input.
- Feather packaging, browser UI, Places, downloads, lifecycle, and invocation.
- Direct SWGL-to-Screen proof, lifecycle hardening, and User-Agent modernization.
- Profiling and tooling-integrity work.

Development reports, raw profiling data, screenshots, and device evidence are
kept outside this public repository. They are historical evidence, not part of
the production source.
