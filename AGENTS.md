# AGENTS.md — Feather

This file is the operating guide for AI coding agents working on Feather. Read
it before changing source, build configuration, or packaging.

## 1. What this repository is

Feather is a source delta, not a full Gecko checkout:

- `patches/0001-gecko-163.0a1-qnx-port.patch` modifies upstream Gecko.
- `overlay/` contains new files at their final Gecko source paths.
- `build/setup-gecko.sh` materializes a buildable Gecko tree.

Never commit a complete Gecko tree, a build directory, a BAR package, device
logs, or generated Rust/Cargo output.

## 2. Baseline

- Upstream: `mozilla-firefox/firefox`
- Commit: `4f6c8bb9a859667fd209b81d795a962dbf656807`
- Gecko version: 163.0a1
- Package source identity: `com.damianol.gecko.browser`

The patch baseline is exact. Do not silently move to a newer Gecko revision.
A Gecko update is a separate, measured porting task.

## 3. Target and ABI

Primary device: BlackBerry Q10 SQN100-3.

- Qualcomm MSM8960, dual-core Krait, ARMv7.
- 720 × 720 display.
- 2 GB RAM.
- 32-bit ARM EABI5, softfp.
- VFPv3-D16.
- No NEON. Do not add `-mfpu=neon`, NEON intrinsics, or NEON assumptions.
- QNX Neutrino 8.0.0 as reported by the device, with QNX 6.6-era ABI and
  userland behavior.

The known-good compiler flags include:

```text
-marm -mcpu=cortex-a9 -mfpu=vfpv3-d16 -mfloat-abi=softfp -mno-unaligned-access
```

Do not change compiler, sysroot, libc++, NDK, Rust version, or floating-point
flags without a dedicated compatibility investigation.

## 4. Runtime invariants

Preserve these unless the task explicitly changes them:

- Single-process Gecko: `e10s=false`, `MOZ_FORCE_DISABLE_E10S=1`.
- Native QNX Screen and BPS integration.
- WebRender using SWGL.
- Direct SWGL-to-Screen path is opt-in and disabled by default:
  `MOZ_QNX_DIRECT_SWGL=0`.
- Screen swap interval is 1.
- Modern QNX User-Agent:
  `Mozilla/5.0 (Mobile; QNX; rv:163.0) Gecko/163.0 Firefox/163.0`
- `media.omx.enabled=false`.

Do not infer successful direct rendering from an environment variable. Direct
mode requires primary-window eligibility, pointer/stride identity, valid lease
ownership, and zero outstanding leases at teardown.

## 5. Code map

| Area | Files |
|------|-------|
| BPS application event loop, lifecycle, invoke, VKB | `widget/qnx/QnxAppShell.*` |
| QNX Screen window and widget integration | `widget/qnx/nsWindow.*` |
| Screen buffers, presentation, direct leases | `widget/qnx/QnxScreenSurface.*` |
| Input translation | `widget/qnx/QnxInput.*` |
| Graphics information | `widget/qnx/QnxGfxInfo.*` |
| Screen helper and direct-SWGL declarations | `widget/qnx/QnxScreenHelper.*`, `widget/qnx/QnxDirectSwgl.h` |
| Browser executable | `mobile/qnx/QNXBrowserMain.cpp` |
| Browser chrome and preferences | `mobile/qnx/browser/` |
| BAR descriptor and icons | `mobile/qnx/packaging/` |
| Platform patches | `patches/0001-gecko-163.0a1-qnx-port.patch` |
| Build and packaging | `build/` |

The QNX backend is registered through `widget/qnx/moz.build` and
`widget/qnx/components.conf`, with build switches in `widget/moz.build`.

## 6. Rendering and lifecycle rules

The stable path is:

```text
Gecko WebRender + SWGL
  -> RenderCompositorSWGL
  -> QnxScreenSurface
  -> screen_post_window()
```

Keep the staging path working. It is the default and the fallback for secondary
windows and ineligible configurations.

The direct path maps SWGL output into a leased QNX Screen buffer. Preserve:

- Primary-window-only eligibility.
- Secondary-window fallback.
- Lease tokens and lifecycle generations.
- DrawTarget validation before drawing.
- Screen post failure handling and sticky fallback.
- Dynamic render-buffer count handling.
- Suspend/resume handling.
- Teardown accounting with no outstanding leases.

A window lifecycle change must not post a stale frame or leave a buffer leased.
Do not remove safeguards merely because they look redundant.

## 7. Build and verification

Read [docs/BUILD.md](docs/BUILD.md). The build is not self-contained.

Minimum verification for a source change:

1. Apply the patch and overlay to the exact Gecko baseline.
2. Configure with the documented QNX target and flags.
3. Compile the affected target, then `toolkit/library/build/target`.
4. Rebuild the launcher if its sources or link inputs changed.
5. Run `build/check-elf.sh` on the outputs.
6. Package and run the offline archive check if the task requests a BAR.

Do not claim a full clean build unless one was actually performed. Do not claim
device validation unless the exact BAR was installed and exercised on the
physical Q10.

## 8. Packaging rules

- Use `build/package-bar.sh`; do not invent a Cascades packaging path.
- The descriptor's stable identity is `com.damianol.gecko.browser`.
- Development-mode packaging produces a temporary effective identity
  (`testRel` / `testDev__...`). This is not a release identity.
- A signed release requires BlackBerry signing credentials that are not in this
  repository. Do not fabricate one.
- Never commit a generated BAR.
- Never publish debug tokens, keystores, passwords, device identifiers, or
  private keys.

## 9. Evidence and honesty

Use precise wording:

- **compiled**: a compiler completed successfully.
- **packaged**: a BAR exists and passed offline archive and manifest checks.
- **installed**: BB10's installer confirmed the exact package and version.
- **Q10-tested**: the exact build ran on the identified physical device.

Host tests are not QNX validation. Archive inspection is not device validation.
A missing device is a reason to stop at "packaged", not a reason to guess.

Performance numbers from earlier development milestones are historical unless
they are reproducible from this source and have raw evidence. Do not present
unverified profile data as a current result.

## 10. Media status

Keep `media.omx.enabled=false` by default.

The repository retains the experimental OpenMAX integration source, but it was
not proven to deliver inline HTML5 video on the Q10. Software VP8/VP9 playback
is the working fallback. Do not describe a standalone OpenMAX probe or an
external media-player handoff as working in-page hardware decode.

## 11. Licensing

- Gecko-derived files remain under MPL 2.0.
- Preserve existing license headers.
- Do not add a new project-wide license or copyright claim without the project
  author's explicit decision.
- See [NOTICE.md](NOTICE.md) before publishing new assets or code of uncertain
  origin.

## 12. Repository safety

- Never modify or delete the original development repository or its history.
- Work in a separate checkout.
- Do not publish raw development reports, profiling logs, screenshots, device
  evidence, or temporary build artifacts.
- Do not force-push or rewrite published history.
- If an artifact cannot be published safely, exclude it and document why.
