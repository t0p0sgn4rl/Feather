#!/usr/bin/env bash
# Create a Gecko source tree at the exact Feather baseline and apply the
# Feather patch and overlay.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
GECKO_DIR="${GECKO_DIR:-$ROOT/gecko}"
BASE_COMMIT="4f6c8bb9a859667fd209b81d795a962dbf656807"
UPSTREAM="https://github.com/mozilla-firefox/firefox.git"
PATCH="$ROOT/patches/0001-gecko-163.0a1-qnx-port.patch"
OVERLAY="$ROOT/overlay"

for path in "$PATCH" "$OVERLAY"; do
  if [ ! -e "$path" ]; then
    echo "error: missing $path" >&2
    exit 1
  fi
done

if [ -e "$GECKO_DIR" ] && [ -n "$(ls -A "$GECKO_DIR" 2>/dev/null)" ]; then
  echo "error: $GECKO_DIR already exists and is not empty" >&2
  echo "Set GECKO_DIR to a new path or remove the existing tree yourself." >&2
  exit 1
fi

echo "[setup] Creating $GECKO_DIR"
mkdir -p "$GECKO_DIR"
cd "$GECKO_DIR"
git init -q
git remote add origin "$UPSTREAM"

# Fetch only the pinned commit. GitHub supports fetching a reachable SHA.
if ! git fetch --depth 1 origin "$BASE_COMMIT"; then
  echo "[setup] Direct SHA fetch failed; retrying with a filtered fetch" >&2
  git fetch --filter=blob:none origin "$BASE_COMMIT"
fi
git checkout -q --detach FETCH_HEAD

echo "[setup] Applying $PATCH"
git apply --whitespace=nowarn "$PATCH"

echo "[setup] Copying overlay"
cp -a "$OVERLAY/." "$GECKO_DIR/"

cat <<EOF
[setup] Ready: $GECKO_DIR
[setup] Baseline: $BASE_COMMIT
[setup] Next:
  TOOLCHAIN_ROOT=/path/to/toolchain ./build/build-gecko.sh
EOF
