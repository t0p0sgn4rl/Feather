#!/usr/bin/env bash
# Configure, build, and stage Feather for QNX/BlackBerry 10 ARMv7.
#
# This script mirrors the K.9.2.4 production build procedure. It expects the
# external BlackBerry/QNX toolchain described in docs/BUILD.md.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
GECKO_SRC="${GECKO_SRC:-$ROOT/gecko}"
BUILD_ROOT="${BUILD_ROOT:-$ROOT/out}"
TOOLCHAIN_ROOT="${TOOLCHAIN_ROOT:-}"
IMAGE="${IMAGE:-bb10-cxx20-c2:local}"
JOBS="${JOBS:-$(nproc)}"

if [ -z "$TOOLCHAIN_ROOT" ]; then
  echo "error: set TOOLCHAIN_ROOT to the directory mounted at /sm" >&2
  exit 1
fi
if [ ! -f "$GECKO_SRC/configure.py" ]; then
  echo "error: $GECKO_SRC is not a Gecko source tree" >&2
  echo "Run ./build/setup-gecko.sh first." >&2
  exit 1
fi
if [ ! -d "$TOOLCHAIN_ROOT/tools" ]; then
  echo "error: $TOOLCHAIN_ROOT/tools is missing" >&2
  exit 1
fi

OBJ_HOST="$BUILD_ROOT/obj-qnx"
OBJ_IN_CONTAINER="/c2build/obj-qnx"
mkdir -p "$OBJ_HOST"

prepare_vendor() {
  local vendor="$TOOLCHAIN_ROOT/tools/rust-vendor-qnx"
  local rust_vendor="$TOOLCHAIN_ROOT/rust-src-1.100.0/rust-src/lib/rustlib/src/rust/library/vendor"
  if [ ! -d "$GECKO_SRC/third_party/rust" ] || [ ! -d "$rust_vendor" ]; then
    echo "error: missing Gecko Rust vendor tree or Rust source vendor tree" >&2
    exit 1
  fi
  echo "[vendor] Preparing $vendor"
  mkdir -p "$vendor"
  find "$vendor" -mindepth 1 -maxdepth 1 -delete
  python3 - "$GECKO_SRC/third_party/rust" "/firefox/third_party/rust" \
    "$rust_vendor" "/sm/rust-src-1.100.0/rust-src/lib/rustlib/src/rust/library/vendor" \
    "$vendor" <<'PY'
import os
import re
import sys

ff_host, ff_container, std_host, std_container, out_dir = sys.argv[1:]
seen = set()

def pkg_key(path):
    toml = os.path.join(path, "Cargo.toml")
    if not os.path.isfile(toml):
        return None
    text = open(toml, "r", encoding="utf-8", errors="ignore").read()
    name = re.search(r'^name\s*=\s*"([^"]+)"', text, re.M)
    version = re.search(r'^version\s*=\s*"([^"]+)"', text, re.M)
    if name and version:
        return (name.group(1), version.group(1))
    return None

for host_base, container_base in ((ff_host, ff_container), (std_host, std_container)):
    for entry in sorted(os.listdir(host_base)):
        src = os.path.join(host_base, entry)
        if not os.path.isdir(src):
            continue
        key = pkg_key(src)
        if key and key in seen:
            continue
        if key:
            seen.add(key)
        dst = os.path.join(out_dir, entry)
        suffix = 1
        while os.path.lexists(dst):
            dst = os.path.join(out_dir, f"{entry}-std{suffix}")
            suffix += 1
        os.symlink(os.path.join(container_base, entry), dst)

print(f"[vendor] Linked {len(seen)} unique crates")
PY
}

run_in_docker() {
  docker run --rm --user "$(id -u):$(id -g)" \
    -v "$TOOLCHAIN_ROOT:/sm" \
    -v "$GECKO_SRC:/firefox" \
    -v "$BUILD_ROOT:/c2build" \
    -w "$OBJ_IN_CONTAINER" \
    -e HOME=/sm/tools \
    -e MOZBUILD_STATE_PATH=/sm/tools/.mozbuild \
    -e PATH=/sm/tools/bin:/sm/rust-1.100.0/bin:/opt/bb10-cxx20/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
    -e CC=/opt/bb10-cxx20/bin/bb10-clang \
    -e CXX=/opt/bb10-cxx20/bin/bb10-clang++ \
    -e HOST_CC=/usr/bin/clang \
    -e HOST_CXX=/usr/bin/clang++ \
    -e AR=/usr/bin/llvm-ar \
    -e HOST_AR=/usr/lib/llvm-19/bin/llvm-ar \
    -e RANLIB=/usr/lib/llvm-19/bin/llvm-ranlib \
    -e STRIP=/usr/lib/llvm-19/bin/llvm-strip \
    -e RUSTC=/sm/rust-1.100.0/bin/rustc \
    -e CARGO=/sm/rust-1.100.0/bin/cargo \
    -e CBINDGEN=/sm/tools/bin/cbindgen \
    -e OBJ_DIR="$OBJ_IN_CONTAINER" \
    -e MACH_BUILD_PYTHON_NATIVE_PACKAGE_SOURCE=none \
    "$IMAGE" sh -euc "$1"
}

prepare_vendor

if [ ! -f "$OBJ_HOST/config.status" ]; then
  echo "[configure] Configuring QNX ARMv7 browser build"
  run_in_docker '
    python3 /firefox/configure.py \
      --enable-project=browser \
      --enable-default-toolkit=cairo-qnx \
      --target=armv7-unknown-nto-qnx660eabi \
      --host=x86_64-pc-linux-gnu \
      --enable-optimize=-O2 \
      --disable-debug-symbols \
      --disable-tests \
      --disable-sandbox \
      --disable-crashreporter \
      --disable-updater \
      --disable-webrtc \
      --disable-accessibility \
      --disable-webspeech \
      --disable-synth-speechd \
      --disable-parental-controls \
      --disable-jxl \
      --disable-ctypes \
      --without-wasm-sandboxed-libraries \
      --disable-jemalloc \
      --disable-nodejs \
      --with-libclang-path=/sm/tools/lib
  '
fi

echo "[build] Building Gecko targets"
run_in_docker "
  gmake -j'"$JOBS"' pre-export
  gmake -j'"$JOBS"' export
  if [ -f '${OBJ_IN_CONTAINER}/.cargo/config.toml' ]; then
    sed -i 's|/firefox/third_party/rust|/sm/tools/rust-vendor-qnx|' '${OBJ_IN_CONTAINER}/.cargo/config.toml'
  fi
  gmake -j'"$JOBS"' security/target
  gmake -j'"$JOBS"' mozglue/misc/target-objects
  gmake -j'"$JOBS"' toolkit/library/build/target
  gmake -j'"$JOBS"' media/ffvpx/libavutil/target media/ffvpx/libavcodec/target
  gmake -j'"$JOBS"' js/xpconnect/shell/target
  gmake -j'"$JOBS"' toolkit/library/build/misc
  cp -f '${OBJ_IN_CONTAINER}/toolkit/library/build/dependentlibs.list' '${OBJ_IN_CONTAINER}/dist/bin/dependentlibs.list'
"

echo "[launcher] Compiling QNXBrowserMain.cpp and linking gecko-qnx-browser"
run_in_docker '
  OBJ_DIR=/c2build/obj-qnx
  mkdir -p "${OBJ_DIR}/mobile/qnx"

  /opt/bb10-cxx20/bin/bb10-clang++ \
    -o "${OBJ_DIR}/mobile/qnx/QNXBrowserMain.o" \
    -c \
    -I"${OBJ_DIR}/dist/stl_wrappers" \
    -fvisibility=hidden -fvisibility-inlines-hidden \
    -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2 \
    -fstack-protector-strong -fstrict-flex-arrays=1 \
    -DNDEBUG=1 -DTRIMMED=1 -DMOZ_HAS_MOZGLUE \
    -I/firefox/mobile/qnx \
    -I/firefox/ipc/chromium/src \
    -I/firefox/third_party/abseil-cpp \
    -I/firefox/toolkit/xre \
    -I/firefox/xpcom/build \
    -I"${OBJ_DIR}/dist/include" \
    -I"${OBJ_DIR}/dist/include/nspr" \
    -I"${OBJ_DIR}/dist/include/nss" \
    -DMOZILLA_CLIENT \
    -include "${OBJ_DIR}/mozilla-config.h" \
    -fno-rtti -pthread -fno-sized-deallocation -fno-aligned-new \
    -fno-math-errno -fno-exceptions -fdiagnostics-absolute-paths \
    -fPIC -O2 -fno-omit-frame-pointer -funwind-tables \
    -fno-strict-aliasing -ffp-contract=off \
    /firefox/mobile/qnx/QNXBrowserMain.cpp

  python3 - "${OBJ_DIR}" "${OBJ_DIR}/mobile/qnx/QNXBrowserMain.o" \
    "${OBJ_DIR}/mobile/qnx/qnx_browser.list" <<'"'"'PY'"'"'
import os
import sys

obj_dir, launcher_obj, dst_list = sys.argv[1:]
src_list = os.path.join(obj_dir, "js/xpconnect/shell/xpcshell.list")
lines = []
for raw in open(src_list, "r"):
    item = raw.strip()
    if not item:
        continue
    if item == "xpcshell.o":
        lines.append(launcher_obj)
    elif item.startswith("../../../"):
        lines.append(os.path.join(obj_dir, item[len("../../../"):]))
    else:
        lines.append(item)
with open(dst_list, "w") as handle:
    handle.write("\n".join(lines) + "\n")
PY

  /opt/bb10-cxx20/bin/bb10-clang++ \
    -o "${OBJ_DIR}/dist/bin/gecko-qnx-browser" \
    -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=2 \
    -fstack-protector-strong -fstrict-flex-arrays=1 \
    -fno-rtti -pthread -fno-sized-deallocation -fno-aligned-new \
    -fno-math-errno -fno-exceptions -fdiagnostics-absolute-paths \
    -fPIC -O2 -fno-omit-frame-pointer -funwind-tables \
    -Wl,@"${OBJ_DIR}/mobile/qnx/qnx_browser.list" \
    -Wl,--build-id=uuid -Wl,-z,noexecstack -Wl,-z,text \
    -Wl,-z,relro -Wl,-z,now -Wl,-z,nocopyreloc \
    -fstack-protector-strong -rdynamic \
    -Wl,-rpath,\$ORIGIN \
    -Wl,-rpath-link,"${OBJ_DIR}/dist/bin" \
    "${OBJ_DIR}/build/pure_virtual/libpure_virtual.a" \
    "${OBJ_DIR}/dist/bin/libnss3.so" \
    "${OBJ_DIR}/dist/bin/libxul.so"

  rm -rf "${OBJ_DIR}/dist/bin/qnx-browser"
  cp -a /firefox/mobile/qnx/browser "${OBJ_DIR}/dist/bin/qnx-browser"
  chmod 755 "${OBJ_DIR}/dist/bin/gecko-qnx-browser"
  ls -lh "${OBJ_DIR}/dist/bin/gecko-qnx-browser" "${OBJ_DIR}/dist/bin/libxul.so"
'

echo "[build] Done"
echo "  $OBJ_HOST/dist/bin/gecko-qnx-browser"
echo "  $OBJ_HOST/dist/bin/libxul.so"
echo "  $OBJ_HOST/dist/bin/qnx-browser/"
