#!/usr/bin/env bash
# Build, test and (by default) install the China RVSM plugin.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
SDK="${XP_SDK:-$ROOT/../sdk/SDK}"
XP_ROOT="${XP_ROOT:-$HOME/Library/Application Support/Steam/steamapps/common/X-Plane 12}"
BUILD="${BUILD_DIR:-$ROOT/build}"
CXX="${CXX:-/usr/bin/clang++}"
INSTALL="${INSTALL:-1}"

if [[ ! -d "$SDK/CHeaders/XPLM" ]]; then
  echo "X-Plane SDK not found at $SDK (set XP_SDK)" >&2
  exit 1
fi

mkdir -p "$BUILD"
OUT="$BUILD/mac.xpl"

echo "== compiling plugin =="
"$CXX" -std=c++17 -O2 -bundle -fPIC -pthread \
  -DAPL=1 -DXPLM200=1 -DXPLM210=1 -DXPLM300=1 -DXPLM301=1 -DXPLM303=1 -DXPLM400=1 \
  -mmacosx-version-min=12.0 -arch arm64 -arch x86_64 \
  -I "$SDK/CHeaders/XPLM" -I "$ROOT/src" \
  -F "$XP_ROOT/Resources/plugins" -framework XPLM -framework OpenGL \
  -framework CoreFoundation \
  "$ROOT/src/plugin.cpp" "$ROOT/src/airspace.cpp" \
  -o "$OUT"

codesign --force --sign - "$OUT" >/dev/null 2>&1 || true
echo "built $OUT"

if [[ "${TEST:-1}" == "1" ]]; then
  echo "== running logic tests =="
  "$CXX" -std=c++17 -O2 -I "$ROOT/src" \
    "$ROOT/tests/test_logic.cpp" "$ROOT/src/airspace.cpp" \
    -o "$BUILD/test_logic"
  "$BUILD/test_logic" | tail -3

  "$CXX" -std=c++17 -O2 "$ROOT/tests/test_assets.cpp" -o "$BUILD/test_assets"
  "$BUILD/test_assets"
fi

if [[ "$INSTALL" == "1" ]]; then
  DEST="$XP_ROOT/Resources/plugins/ChinaRVSM"
  echo "== installing to $DEST =="
  mkdir -p "$DEST"
  cp "$OUT" "$DEST/mac.xpl"
  rm -rf "$DEST/data"
  echo "installed"
else
  echo "INSTALL=0, skipped installation"
fi
