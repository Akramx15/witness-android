#!/usr/bin/env bash
# Build the libnvsi.so stub for aarch64 Android 21 into <repo>/build-shim/.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=witness_env.sh
source "$HERE/witness_env.sh"

NDK_BIN="$(detect_ndk_bin)" || { echo "build_nvsi: Android NDK not found (set ANDROID_NDK)" >&2; exit 2; }
CC="$NDK_BIN/aarch64-linux-android21-clang"
[ -x "$CC" ] || [ -x "$CC.cmd" ] || { echo "build_nvsi: missing $CC" >&2; exit 2; }
[ -x "$CC.cmd" ] && [ ! -x "$CC" ] && CC="$CC.cmd"

mkdir -p "$BUILD_SHIM_DIR"
"$CC" -shared -fPIC -O2 -Wl,-soname,libnvsi.so -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 \
  -o "$BUILD_SHIM_DIR/libnvsi.so" "$SRC_DIR/nvsi_stub.c" -lm
echo "wrote $BUILD_SHIM_DIR/libnvsi.so"
