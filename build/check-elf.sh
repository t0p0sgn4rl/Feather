#!/usr/bin/env bash
# Static ELF checks for a Feather QNX build.
set -euo pipefail

BIN_DIR="${1:-}"
if [ -z "$BIN_DIR" ] || [ ! -d "$BIN_DIR" ]; then
  echo "usage: $0 <dist/bin directory>" >&2
  exit 2
fi

READELF="${READELF:-llvm-readelf}"
if ! command -v "$READELF" >/dev/null 2>&1; then
  READELF=readelf
fi

required="gecko-qnx-browser libxul.so libnss3.so"
optional="libgkcodecs.so liblgpllibs.so libmozavcodec.so libmozavutil.so"

failed=0
for name in $required; do
  path="$BIN_DIR/$name"
  if [ ! -f "$path" ]; then
    echo "FAIL missing $path"
    failed=1
    continue
  fi
  header="$("$READELF" -h "$path")"
  echo "--- $name"
  echo "$header" | grep -E 'Class:|Machine:|Flags:'
  if ! echo "$header" | grep -q 'ELF32'; then
    echo "FAIL $name is not ELF32"
    failed=1
  fi
  if ! echo "$header" | grep -q 'Machine:.*ARM'; then
    echo "FAIL $name is not ARM"
    failed=1
  fi
  if ! echo "$header" | grep -q '0x5000200'; then
    echo "FAIL $name does not have the expected ARM EABI flag word"
    failed=1
  fi
done

for name in $optional; do
  if [ -f "$BIN_DIR/$name" ]; then
    header="$("$READELF" -h "$BIN_DIR/$name")"
    if ! echo "$header" | grep -q 'ELF32'; then
      echo "FAIL $name is not ELF32"
      failed=1
    fi
    if ! echo "$header" | grep -q 'Machine:.*ARM'; then
      echo "FAIL $name is not ARM"
      failed=1
    fi
  fi
done

echo "--- gecko-qnx-browser dynamic dependencies"
"$READELF" -d "$BIN_DIR/gecko-qnx-browser" | grep -E 'NEEDED|RPATH|RUNPATH' || true

echo "--- gecko-qnx-browser interpreter"
"$READELF" -l "$BIN_DIR/gecko-qnx-browser" | grep -E 'Requesting program interpreter' || true

if [ "$failed" -ne 0 ]; then
  echo "ELF CHECK FAILED"
  exit 1
fi
echo "ELF CHECK PASSED (static inspection only)"
