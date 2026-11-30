#!/usr/bin/env bash
# Build native shims into <repo>/build-shim/ -> pack_stack.py -> sign.sh -> optional adb install & triage.
# Usage:
#   bash src/cycle.sh [tag] [seconds] [--build-only]
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=witness_env.sh
source "$HERE/witness_env.sh"

BUILD_ONLY=0
TAG="w221"
SECS="12"
for arg in "$@"; do
  case "$arg" in
    --build-only) BUILD_ONLY=1 ;;
    *)
      if [ "$TAG" = "w221" ] && ! [[ "$arg" =~ ^[0-9]+$ ]]; then
        TAG="$arg"
      elif [[ "$arg" =~ ^[0-9]+$ ]]; then
        SECS="$arg"
      fi
      ;;
  esac
done
[ "${CYCLE_BUILD_ONLY:-0}" = "1" ] && BUILD_ONLY=1

PY="$(detect_python)" || { echo "cycle: python3/python not found" >&2; exit 2; }
NDK_BIN="$(detect_ndk_bin)" || { echo "cycle: Android NDK not found (set ANDROID_NDK)" >&2; exit 2; }
CC="$NDK_BIN/aarch64-linux-android21-clang"
[ -x "$CC" ] || [ -x "$CC.cmd" ] || { echo "cycle: missing $CC" >&2; exit 2; }
[ -x "$CC.cmd" ] && [ ! -x "$CC" ] && CC="$CC.cmd"
STRIP=""
for s in "$NDK_BIN/llvm-strip.exe" "$NDK_BIN/llvm-strip"; do
  [ -x "$s" ] && { STRIP="$s"; break; }
done

mkdir -p "$BUILD_SHIM_DIR" "$OUT_DIR"
CFLAGS_COMMON=(-shared -fPIC -O2 -Wall -Wno-unused-function -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384)

echo "=== compile shims -> $BUILD_SHIM_DIR ==="
"$CC" "${CFLAGS_COMMON[@]}" -Wl,-soname,libcutils.so   -o "$BUILD_SHIM_DIR/libcutils.so"   "$SRC_DIR/cutils_stub.c"
"$CC" "${CFLAGS_COMMON[@]}" -Wl,-soname,libnvsi.so     -o "$BUILD_SHIM_DIR/libnvsi.so"     "$SRC_DIR/nvsi_stub.c" -lm
"$CC" "${CFLAGS_COMMON[@]}" -Wl,-soname,libhardware.so -o "$BUILD_SHIM_DIR/libhardware.so" "$SRC_DIR/hw_stub.c"
"$CC" "${CFLAGS_COMMON[@]}" -Wl,-soname,libEGX.so      -o "$BUILD_SHIM_DIR/libEGX.so"      "$SRC_DIR/egl_mesa_shim.c" -llog -ldl -landroid
"$CC" "${CFLAGS_COMMON[@]}" -Wl,-soname,libGLESvX.so   -o "$BUILD_SHIM_DIR/libGLESvX.so"   "$SRC_DIR/libGLESvX.c" -llog -ldl

if [ -n "$STRIP" ]; then
  "$STRIP" --strip-unneeded "$BUILD_SHIM_DIR/libEGX.so" "$BUILD_SHIM_DIR/libGLESvX.so" \
    "$BUILD_SHIM_DIR/libcutils.so" "$BUILD_SHIM_DIR/libnvsi.so" "$BUILD_SHIM_DIR/libhardware.so"
fi

SRC_APK="$(detect_witness_apk)" || { echo "cycle: base Witness APK not found (set WITNESS_APK)" >&2; exit 2; }
RAW_APK="$OUT_DIR/$TAG.apk"
SIGNED_APK="$OUT_DIR/$TAG-signed.apk"

PACK_ARGS=("$SRC_APK" "$RAW_APK")
[ "${CYCLE_ALLOW_PARTIAL:-0}" = "1" ] && PACK_ARGS+=(--allow-partial)
[ "${CYCLE_PATCH_DEX:-0}" = "1" ] && PACK_ARGS+=(--patch-dex)

echo "=== pack -> $RAW_APK ==="
"$PY" "$SRC_DIR/pack_stack.py" "${PACK_ARGS[@]}"

echo "=== sign -> $SIGNED_APK ==="
bash "$SRC_DIR/tools/sign.sh" "$RAW_APK" "$SIGNED_APK"
rm -f "$RAW_APK"

if [ "$BUILD_ONLY" -eq 1 ]; then
  echo "cycle: build-only complete -> $SIGNED_APK"
  exit 0
fi

ADB_BIN="$(detect_adb)" || { echo "cycle: adb not found (pass --build-only or set ADB)" >&2; exit 2; }
"$ADB_BIN" install -r -d --bypass-low-target-sdk-block "$(host_path "$SIGNED_APK")" | tail -1
"$ADB_BIN" shell am force-stop "$PKG" || true
"$ADB_BIN" logcat -c
"$ADB_BIN" shell am start -n "$PKG/$PKG.TheWitnessNativeActivity" >/dev/null 2>&1
sleep "$SECS"
LOG_OUT="$OUT_DIR/$TAG.log"
"$ADB_BIN" logcat -d > "$LOG_OUT"
bash "$SRC_DIR/triage.sh" "$LOG_OUT"
