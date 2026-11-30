#!/usr/bin/env bash
# Shared cross-platform environment discovery for witness-android shell scripts.
# Supports Windows Git-Bash (MINGW/MSYS) and Fedora/Linux without hardcoded paths.

_WE_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="${WITNESS_REPO_ROOT:-$(cd "$_WE_DIR/.." && pwd)}"
SRC_DIR="$REPO_ROOT/src"
PREBUILT_DIR="${WITNESS_PREBUILT_DIR:-$REPO_ROOT/prebuilt}"
BUILD_SHIM_DIR="${BUILD_SHIM_DIR:-$REPO_ROOT/build-shim}"
OUT_DIR="${OUT_DIR:-$REPO_ROOT/out}"
PKG="${WITNESS_PKG:-com.nvidia.thekla.witness}"

is_msys() {
  case "$(uname -s 2>/dev/null || echo unknown)" in
    MINGW*|MSYS*|CYGWIN*) return 0 ;;
    *) return 1 ;;
  esac
}

host_path() {
  if is_msys && command -v cygpath >/dev/null 2>&1; then
    cygpath -m "$1"
  else
    printf '%s' "$1"
  fi
}

unix_path() {
  if is_msys && command -v cygpath >/dev/null 2>&1; then
    cygpath -u "$1"
  else
    printf '%s' "$1"
  fi
}

detect_python() {
  if [ -n "${PYTHON_BIN:-}" ] && command -v "$PYTHON_BIN" >/dev/null 2>&1; then
    printf '%s' "$PYTHON_BIN"
    return 0
  fi
  for p in python3 python; do
    if command -v "$p" >/dev/null 2>&1; then
      printf '%s' "$p"
      return 0
    fi
  done
  return 1
}

detect_java() {
  if command -v java >/dev/null 2>&1; then
    command -v java
    return 0
  fi
  if [ -n "${JAVA_HOME:-}" ] && [ -x "$(unix_path "$JAVA_HOME")/bin/java" ]; then
    printf '%s/bin/java' "$(unix_path "$JAVA_HOME")"
    return 0
  fi
  for base in "/c/Program Files/Eclipse Adoptium" "/usr/lib/jvm"; do
    if [ -d "$base" ]; then
      for d in "$base"/*; do
        [ -x "$d/bin/java" ] && { printf '%s/bin/java' "$d"; return 0; }
        [ -x "$d/bin/java.exe" ] && { printf '%s/bin/java.exe' "$d"; return 0; }
      done
    fi
  done
  return 1
}

detect_keytool() {
  if command -v keytool >/dev/null 2>&1; then
    command -v keytool
    return 0
  fi
  local j
  if j="$(detect_java 2>/dev/null)"; then
    local d
    d="$(dirname "$j")"
    [ -x "$d/keytool.exe" ] && { printf '%s/keytool.exe' "$d"; return 0; }
    [ -x "$d/keytool" ] && { printf '%s/keytool' "$d"; return 0; }
  fi
  return 1
}

detect_sdk() {
  for var in ANDROID_SDK ANDROID_SDK_ROOT ANDROID_HOME; do
    local val="${!var:-}"
    if [ -n "$val" ]; then
      val="$(unix_path "$val")"
      [ -d "$val" ] && { printf '%s' "$val"; return 0; }
    fi
  done
  for cand in \
    "$HOME/AppData/Local/Android/Sdk" \
    "$HOME/Android/Sdk" \
    "$HOME/Android" \
    "/opt/android-sdk" \
    "/usr/local/android-sdk"; do
    [ -d "$cand" ] && { printf '%s' "$cand"; return 0; }
  done
  return 1
}

detect_build_tools() {
  if [ -n "${BUILD_TOOLS:-}" ]; then
    local b
    b="$(unix_path "$BUILD_TOOLS")"
    [ -d "$b" ] && { printf '%s' "$b"; return 0; }
  fi
  local sdk
  if sdk="$(detect_sdk 2>/dev/null)"; then
    local latest
    latest="$(ls -d "$sdk"/build-tools/*/ 2>/dev/null | sed 's#/$##' | sort -V | tail -1 || true)"
    [ -n "$latest" ] && [ -d "$latest" ] && { printf '%s' "$latest"; return 0; }
  fi
  return 1
}

detect_adb() {
  if [ -n "${ADB:-}" ]; then
    local a
    a="$(unix_path "$ADB")"
    [ -x "$a" ] && { printf '%s' "$a"; return 0; }
  fi
  if command -v adb >/dev/null 2>&1; then
    command -v adb
    return 0
  fi
  local sdk
  if sdk="$(detect_sdk 2>/dev/null)"; then
    for name in adb.exe adb; do
      [ -x "$sdk/platform-tools/$name" ] && { printf '%s/platform-tools/%s' "$sdk" "$name"; return 0; }
    done
  fi
  return 1
}

detect_ndk_bin() {
  local ndk=""
  for var in ANDROID_NDK ANDROID_NDK_HOME ANDROID_NDK_ROOT NDK_HOME; do
    local val="${!var:-}"
    if [ -n "$val" ]; then
      val="$(unix_path "$val")"
      if [ -x "$val/aarch64-linux-android21-clang" ] || [ -x "$val/aarch64-linux-android21-clang.cmd" ]; then
        printf '%s' "$val"
        return 0
      fi
      if [ -d "$val/toolchains/llvm/prebuilt" ]; then
        ndk="$val"
        break
      fi
    fi
  done
  if [ -z "$ndk" ]; then
    local sdk
    sdk="$(detect_sdk 2>/dev/null || true)"
    for base in "${sdk:+$sdk/ndk}" "$HOME/Android/Sdk/ndk" "$HOME/AppData/Local/Android/Sdk/ndk" "$HOME/.cache/bs1451-tools"; do
      [ -d "$base" ] || continue
      local cand
      cand="$(ls -d "$base"/*ndk*/ "$base"/*/ 2>/dev/null | sed 's#/$##' | while read -r d; do [ -d "$d/toolchains/llvm/prebuilt" ] && echo "$d"; done | sort -V | tail -1 || true)"
      [ -n "$cand" ] && { ndk="$cand"; break; }
    done
  fi
  [ -n "$ndk" ] || return 1
  local host_tags="linux-x86_64 linux-aarch64 darwin-arm64 darwin-x86_64"
  if is_msys; then
    host_tags="windows-x86_64 linux-x86_64"
  fi
  for tag in $host_tags; do
    if [ -d "$ndk/toolchains/llvm/prebuilt/$tag/bin" ]; then
      printf '%s/toolchains/llvm/prebuilt/%s/bin' "$ndk" "$tag"
      return 0
    fi
  done
  return 1
}

detect_witness_apk() {
  if [ -n "${WITNESS_APK:-}" ]; then
    local a
    a="$(unix_path "$WITNESS_APK")"
    [ -f "$a" ] && { printf '%s' "$a"; return 0; }
  fi
  for cand in \
    "$PREBUILT_DIR/stock/The Witness.apk" \
    "$PREBUILT_DIR/stock/the-witness-v62-full-www.androidp1.com.apk" \
    "$HOME/Downloads/the witness from archive/The Witness.apk" \
    "$HOME/Downloads/Compressed/the-witness-v62-full-www.androidp1.com.apk" \
    "$REPO_ROOT/stock/The Witness.apk"; do
    [ -f "$cand" ] && { printf '%s' "$cand"; return 0; }
  done
  return 1
}

detect_frida() {
  if [ -n "${FRIDA:-}" ] && command -v "$(unix_path "$FRIDA")" >/dev/null 2>&1; then
    printf '%s' "$(unix_path "$FRIDA")"
    return 0
  fi
  if command -v frida >/dev/null 2>&1; then
    command -v frida
    return 0
  fi
  for cand in \
    "$HOME/.local/share/pipx/venvs/frida-tools/bin/frida" \
    "$HOME/.local/bin/frida" \
    "$HOME/AppData/Local/Programs/Python/Python314/Scripts/frida.exe" \
    "$HOME/AppData/Local/Programs/Python/Python312/Scripts/frida.exe" \
    "$HOME/AppData/Local/Programs/Python/Python311/Scripts/frida.exe"; do
    [ -x "$cand" ] && { printf '%s' "$cand"; return 0; }
  done
  return 1
}
