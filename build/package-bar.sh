#!/usr/bin/env bash
# Stage and package a development BAR for Feather.
#
# The build output (dist/bin) contains symlinks into the container source and
# object trees. Staging therefore runs inside the build container with the same
# mounts used by build-gecko.sh, so those symlinks resolve.
#
# A signed release package requires BlackBerry signing credentials and a release
# configuration. This script produces an unsigned development package.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
GECKO_SRC="${GECKO_SRC:-$ROOT/gecko}"
OBJ_DIR="${OBJ_DIR:-$ROOT/out/obj-qnx}"
BUILD_ROOT="$(cd "$(dirname "$OBJ_DIR")" && pwd)"
STAGE_DIR="${STAGE_DIR:-$ROOT/out/bar-stage}"
OUT_DIR="${OUT_DIR:-$ROOT/out}"
IMAGE="${IMAGE:-${NDK_IMAGE:-bbndk:accupara-2017}}"
BUILD_ID="${BUILD_ID:-925}"
VERSION="1.0.0"
BAR_NAME="feather-$VERSION.$BUILD_ID.bar"

if [ ! -f "$OBJ_DIR/dist/bin/gecko-qnx-browser" ]; then
  echo "error: $OBJ_DIR/dist/bin/gecko-qnx-browser not found; build first" >&2
  exit 1
fi
if [ ! -f "$GECKO_SRC/configure.py" ]; then
  echo "error: $GECKO_SRC is not a Gecko source tree" >&2
  exit 1
fi

rm -rf "$STAGE_DIR"
mkdir -p "$STAGE_DIR/gre" "$OUT_DIR"

echo "[package] Staging GRE and browser files inside $IMAGE"
docker run --rm --user "$(id -u):$(id -g)" \
  -v "$GECKO_SRC:/firefox:ro" \
  -v "$BUILD_ROOT:/c2build" \
  -v "$ROOT/overlay/mobile/qnx/packaging:/desc:ro" \
  -v "$STAGE_DIR:/stage" \
  -w /stage \
  -e HOME=/tmp \
  "$IMAGE" sh -euc '
    DIST=/c2build/obj-qnx/dist/bin
    cp /desc/icon.png /desc/icon-86.png /desc/bar-descriptor.xml /stage/
    for item in \
      gecko-qnx-browser libxul.so libnss3.so libgkcodecs.so liblgpllibs.so \
      libmozavcodec.so libmozavutil.so \
      greprefs.js chrome.manifest dependentlibs.list default.locale actors \
      chrome components contentaccessible defaults dictionaries gmp-clearkey \
      gmp-fake gmp-fakeopenh264 hyphenation localization modules moz-src res \
      qnx-browser; do
      if [ -e "$DIST/$item" ]; then
        cp -aL "$DIST/$item" "/stage/gre/$item"
      fi
    done
    chmod 755 /stage/gre/gecko-qnx-browser
    find /stage/gre -maxdepth 1 -name "*.so" -exec chmod 755 {} +
  '

echo "[package] Running blackberry-nativepackager in development mode"
docker run --rm --user "$(id -u):$(id -g)" \
  -v "$STAGE_DIR:/stage" \
  -v "$OUT_DIR:/out" \
  -w /stage \
  -e HOME=/tmp \
  "$IMAGE" \
  blackberry-nativepackager -package "/out/$BAR_NAME" \
    bar-descriptor.xml -configuration Device-Release -devMode \
    -buildId "$BUILD_ID"

BAR="$OUT_DIR/$BAR_NAME"

echo "[package] Archive integrity"
unzip -t "$BAR"

echo "[package] Effective manifest"
unzip -p "$BAR" META-INF/MANIFEST.MF | sed -n '1,20p'

echo "[package] Hashes"
sha256sum "$BAR" "$STAGE_DIR/gre/gecko-qnx-browser" "$STAGE_DIR/gre/libxul.so" \
  | tee "$BAR.sha256"

cat <<EOF
[package] Done: $BAR
[package] Development mode produces a temporary testRel/testDev effective identity.
[package] This is not a signed release and has not been device-validated.
EOF
