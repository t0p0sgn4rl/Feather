# Build and packaging

## 1. Scope

Feather is cross-compiled for QNX/BlackBerry 10 from a Linux x86_64 host. The
procedure below reflects the build that produced the K.9.2.4 snapshot.

It is **not** a self-contained build. The BlackBerry Native SDK, the C++20
BlackBerry toolchain image, and the Rust QNX toolchain are external proprietary
or third-party dependencies and are not distributed in this repository. A third
party cannot reproduce the build without obtaining equivalent toolchains.

## 2. Prerequisites

- Linux x86_64 host.
- Docker.
- Git, Python 3, and standard build utilities on the host.
- BB10 Native SDK 10.3.1 environment, including
  `blackberry-nativepackager`, the QNX 6.6 target sysroot, and `armle-v7`
  libraries. The known packaging image was `bbndk:accupara-2017`.
- A BB10 C++20 cross-toolchain image with:
  - Clang/LLVM 19 and `bb10-clang` / `bb10-clang++`;
  - the BB10 sysroot and compatibility headers;
  - a QNX-compatible `libc++`;
  - host tools such as `cbindgen`.
  The known build image was `bb10-cxx20-c2:local`.
- Rust 1.100.0 with the `armv7-unknown-nto-qnx660eabi` target support used by
  this port.
- The Rust source vendoring tree required for `core`/`alloc` and the crates in
  `third_party/rust`.

The original build used these container mounts:

| Host path | Container path | Purpose |
|-----------|----------------|---------|
| Gecko source | `/firefox` | Source tree |
| Build root | `/c2build` | Object tree at `/c2build/obj-qnx` |
| Toolchain root | `/sm` | Rust, host tools, vendored crates |

The object tree embeds `/c2build` paths. Use the same container layout, or
perform a fresh configure with consistent paths.

## 3. Prepare the source tree

```sh
./build/setup-gecko.sh
```

This clones the exact upstream commit, applies
`patches/0001-gecko-163.0a1-qnx-port.patch`, and copies `overlay/` into the
tree. The result is placed in `./gecko` by default.

Requirements:

- network access to `github.com`;
- roughly 2 GB of disk for a filtered clone and checkout;
- Git support for fetching a specific commit by SHA.

If fetching by SHA fails, clone normally and check out
`4f6c8bb9a859667fd209b81d795a962dbf656807`.

## 4. Configure

The production K.9.2.4 configuration used:

```text
--enable-project=browser
--enable-default-toolkit=cairo-qnx
--target=armv7-unknown-nto-qnx660eabi
--host=x86_64-pc-linux-gnu
--enable-optimize=-O2
--disable-debug-symbols
--disable-tests
--disable-sandbox
--disable-crashreporter
--disable-updater
--disable-webrtc
--disable-accessibility
--disable-webspeech
--disable-synth-speechd
--disable-parental-controls
--disable-jxl
--disable-ctypes
--without-wasm-sandboxed-libraries
--disable-jemalloc
--disable-nodejs
--with-libclang-path=<host-tools>/lib
```

OpenMAX was **not** enabled. Do not add `--enable-openmax` to a production
build. The experimental source remains in the tree behind its default-off
preference.

The compiler environment must use:

```text
CC=bb10-clang
CXX=bb10-clang++
AR=llvm-ar
RANLIB=llvm-ranlib
STRIP=llvm-strip
RUSTC=<toolchain>/rustc
CARGO=<toolchain>/cargo
CBINDGEN=<toolchain>/cbindgen
```

Target flags include:

```text
--target=armv7-none-eabi
-marm
-mcpu=cortex-a9
-mfpu=vfpv3-d16
-mfloat-abi=softfp
-mno-unaligned-access
```

No NEON.

## 5. Build

```sh
TOOLCHAIN_ROOT=/path/to/toolchain \
BUILD_ROOT=$PWD/out \
./build/build-gecko.sh
```

The script performs the same sequence used by the original build:

```text
gmake pre-export
gmake export
gmake security/target
gmake mozglue/misc/target-objects
gmake toolkit/library/build/target
gmake media/ffvpx/libavutil/target
gmake media/ffvpx/libavcodec/target
gmake js/xpconnect/shell/target
gmake toolkit/library/build/misc
```

It then compiles and links `mobile/qnx/QNXBrowserMain.cpp` against
`libxul.so`, `libnss3.so`, and the pure-virtual support archive, and stages the
browser chrome into `dist/bin/qnx-browser`.

Expected outputs under `out/obj-qnx/dist/bin/`:

```text
gecko-qnx-browser
libxul.so
libnss3.so
libgkcodecs.so
liblgpllibs.so
libmozavcodec.so
libmozavutil.so
qnx-browser/
```

The launcher's RPATH is `$ORIGIN`, so the shared libraries must remain beside
the executable in the package.

## 6. Verify the ELF outputs

```sh
./build/check-elf.sh out/obj-qnx/dist/bin
```

The check confirms:

- ELF32 ARM EABI5;
- the expected ARM EABI flag word;
- the expected shared-library dependencies;
- the absence of unexpected absolute interpreter assumptions.

This is a static check. It is not a QNX runtime test.

## 7. Package

```sh
NDK_IMAGE=bbndk:accupara-2017 \
GECKO_SRC=$PWD/gecko \
OBJ_DIR=$PWD/out/obj-qnx \
./build/package-bar.sh
```

The script stages the descriptor, icons, browser chrome, executable, and shared
libraries inside the build container, because `dist/bin` contains symlinks into
the source and object trees. It then runs `blackberry-nativepackager` in
development mode. It prints the archive test result, manifest, and SHA-256
hashes.

The source descriptor identity is `com.damianol.gecko.browser`. Development-mode
packaging rewrites the effective manifest identity to a temporary
`testRel`/`testDev__...` identity. The K.9.2.4 package also used a temporary
`testRel` identity. This is expected for an unsigned development package.

A signed release package requires BlackBerry signing credentials and a release
configuration. Those credentials are not in this repository. Do not invent a
release identity or claim that a development package is a release.

## 8. Known build limitations

- The exact SDK and C++20 toolchain images are not published here, so the build
  is not reproducible from this repository alone.
- The build depends on the external Rust source and vendor tree.
- The generated object tree is large and path-sensitive.
- The patch retains development instrumentation in the headless test widget
  (frame statistics and an opt-in RGBA dump). That widget is not part of the
  Cairo/QNX browser binary. It is kept because it belongs to the published
  production snapshot; remove it in a dedicated change if the headless harness
  is restored.
- A successful compile does not validate runtime behavior on the Q10.
- The packaged BAR was archive-checked but was not installed on a physical Q10
  as part of K.9.2.4.
- No release signing or stable release identity is configured.
