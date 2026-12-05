# Architecture

## 1. Model

Feather is a Gecko port delivered as a delta:

```text
upstream Gecko 163.0a1 (exact commit)
  + patches/0001-gecko-163.0a1-qnx-port.patch
  + overlay/ (new files)
  = buildable Feather source tree
```

This keeps the upstream engine revision identifiable and avoids publishing the
full Firefox source history. The patch changes upstream files; the overlay adds
new files. Files in the overlay are copied to the same relative paths in the
Gecko tree.

## 2. Process and runtime model

Feather runs Gecko in a single process. Content processes, the GPU process, the
RDD process, and the network process are disabled. The launcher forces:

```text
MOZ_FORCE_DISABLE_E10S=1
MOZ_REMOTE_SETTINGS_DISABLED=1
```

The browser preferences also disable remote tabs, Fission, process prelaunch,
and the content sandbox.

QNX provides the application and windowing environment through:

- **Screen**: native windows, buffers, input events, and presentation.
- **BPS**: application lifecycle, navigator, virtual keyboard, and invocation.

## 3. Native backend

### 3.1 `QnxAppShell`

`widget/qnx/QnxAppShell.{h,cpp}` implements the native application shell.

- Creates and owns the Screen context.
- Initializes BPS and registers for Screen, navigator, and virtual keyboard
  events.
- Runs the native event loop and dispatches events to `nsWindow`.
- Tracks the primary window and registered windows.
- Handles suspend/resume and application shutdown.
- Sanitizes external `VIEW`/`OPEN` invocations. Only HTTP, HTTPS, and approved
  local file invocations are accepted.
- Queues invocation URIs received before the browser is ready.
- Initializes and shuts down the Gecko HAL.
- Installs a signal self-pipe so `SIGTERM` requests an orderly Gecko shutdown
  instead of an abrupt process kill.

### 3.2 `nsWindow`

`widget/qnx/nsWindow.{h,cpp}` is the `nsIWidget` implementation.

- Creates the top-level QNX Screen window or popup.
- Enforces fullscreen bounds for the top-level window.
- Owns the `QnxScreenSurface` and the SWGL presentation path.
- Converts Screen input into Gecko events through `QnxInput`.
- Handles visibility, resize, suspend/resume, destruction, and lifecycle
  generations.
- Selects the direct-SWGL path only for eligible primary windows.

### 3.3 `QnxScreenSurface`

`widget/qnx/QnxScreenSurface.{h,cpp}` owns the Screen window and its CPU-writable
buffers.

The stable presentation path is a staging copy:

```text
SWGL BGRA/BGRX framebuffer
  -> QnxScreenSurface::PresentBGRA()
  -> screen_post_window()
```

The experimental direct path acquires a Screen render buffer, verifies its
format and stride, draws SWGL output directly into it, and posts it. It is
controlled by:

```text
MOZ_QNX_DIRECT_SWGL=1
```

It is disabled by default. The implementation retains:

- Primary-window eligibility and fallback for secondary windows.
- Buffer slots keyed by Screen handle and generation.
- Lease tokens and lifecycle generations.
- Frame-in-flight tracking.
- Sticky fallback after a direct-path failure.
- Suspension and destruction waits for in-flight frames.
- Buffer age queries for partial redraw.

### 3.4 Input

`widget/qnx/QnxInput.{h,cpp}` translates Screen keyboard, touch, pointer, and
jog events into Gecko events. It synthesizes mouse and wheel events for touch
and pointer input and handles multi-touch state.

`widget/qnx/QnxAppShell` also manages the BlackBerry virtual keyboard and text
input context through BPS.

### 3.5 Graphics information

`widget/qnx/QnxGfxInfo.{h,cpp}` supplies the graphics information Gecko expects
on a platform without the desktop GPU probing paths.

`widget/headless/HeadlessGfxInfo.{h,cpp}` and `qnx_components.conf` provide the
matching headless build support used by the QNX configuration.

## 4. Rendering path

Feather uses Gecko WebRender with the SWGL software backend.

```text
Gecko layout/paint
  -> WebRender scene
  -> SWGL software rasterization
  -> RenderCompositorSWGL
  -> QnxScreenSurface
  -> QNX Screen
```

The patch adapts `gfx/webrender_bindings/RenderCompositorSWGL` and related
WebRender code for QNX presentation. The stable configuration is:

```text
MOZ_QNX_DIRECT_SWGL=0
SCREEN_PROPERTY_SWAP_INTERVAL=1
```

Partial redraw uses Screen buffer age. The direct path requests a full render
when the next backbuffer age is not the expected value.

## 5. Browser application

### 5.1 Launcher

`mobile/qnx/QNXBrowserMain.cpp` is a standalone executable linked against
`libxul.so` and `libnss3.so`.

It:

- Sets the single-process and remote-settings environment.
- Validates command-line URLs.
- Selects the browser or headless application directory.
- Initializes the Gecko bootstrap and profile.
- Runs the Gecko application event loop.

### 5.2 Browser chrome

`mobile/qnx/browser/` contains the browser UI:

- `chrome/content/browser.xhtml`, `browser.css`, `browser.js`
- `defaults/preferences/qnx-browser.js`
- `application.ini`, `chrome.manifest`
- start page and logo assets

The UI provides tabs, address/search input, back/forward/reload/stop, a security
indicator, bookmarks and history through Places, downloads to
`/accounts/1000/shared/downloads`, find-in-page, session restore, error banners,
toasts, and dark/light themes. The layout targets the Q10's square 720 × 720
display and physical keyboard.

The preference file establishes the mobile viewport, 2× HiDPI scale, touch
pointer capabilities, QNX fonts, single-process configuration, telemetry
shutdown, and the modern QNX User-Agent.

### 5.3 Packaging

`mobile/qnx/packaging/` contains:

- `bar-descriptor.xml`
- application icons
- the original supplied Feather logo

The package source identity is `com.damianol.gecko.browser`. Development-mode
packaging produces a temporary effective identity; a signed release identity is
not configured in this repository.

## 6. Platform patches

The patch series touches these areas:

- **Build system**: QNX target detection, compiler and linker flags, Rust
  target configuration, bindgen, pkg-config, ICU, Skia, Cairo, and gyp.
- **NSPR**: QNX thread, process, file, memory, and system information support;
  removal of the incompatible local `socketpair` stub.
- **NSS**: QNX core configuration, freebl, softoken, and build integration.
- **SpiderMonkey**: ARMv7 JIT, W^X and instruction-cache handling, stack
  limits, signal handling, and shell support.
- **Rust**: `libc` QNX target definitions, `cc`, `memmap2`, `mtu`, `num_cpus`,
  and `quinn-udp` support.
- **IPC**: Chromium base process/thread support, shared memory, and the
  libevent QNX configuration.
- **Graphics and fonts**: FreeType2, Skia, WebRender SWGL, and font-list
  integration.
- **Media**: libcubeb QNX audio backend and the experimental OpenMAX decoder
  integration.
- **Memory and runtime**: QNX memory-mapped files, allocator behavior, runtime
  fixups, process uptime, and local file handling.
- **Widgets**: headless and QNX widget registration, theme and look-and-feel
  support, and widget build integration.

## 7. Deliberately excluded

The public repository does not include:

- the full Gecko source tree or its Git history;
- the headless test application (`mobile/qnx/app/`, `QNXBrowserHeadless`);
- milestone reports, profiling logs, screenshots, device evidence, or raw
  benchmark data;
- generated object trees, `dist/` output, BAR packages, or symbols;
- proprietary SDK images, signing keys, debug tokens, or device credentials.

The headless harness existed for development and is not part of the production
browser. It can be restored from the original development tree if a future task
needs it.
