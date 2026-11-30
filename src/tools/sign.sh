#!/usr/bin/env bash
# usage: sign.sh IN.apk OUT.apk
# zipalign (-p -f 4) then apksigner sign with a local dev keystore, then verify.
# Portable across Windows Git-Bash and Linux.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=../witness_env.sh
source "$HERE/../witness_env.sh"

[ $# -eq 2 ] || { echo "usage: sign.sh IN.apk OUT.apk" >&2; exit 2; }
IN="$1"
OUT="$2"
[ -f "$IN" ] || { echo "sign: missing input: $IN" >&2; exit 2; }

BT="$(detect_build_tools 2>/dev/null || true)"

# Locate zipalign
ZIPALIGN_BIN="${ZIPALIGN:-}"
if [ -z "$ZIPALIGN_BIN" ]; then
  if command -v zipalign >/dev/null 2>&1; then
    ZIPALIGN_BIN="$(command -v zipalign)"
  elif [ -n "$BT" ]; then
    for cand in "$BT/zipalign.exe" "$BT/zipalign"; do
      [ -x "$cand" ] && { ZIPALIGN_BIN="$cand"; break; }
    done
  fi
fi
[ -n "$ZIPALIGN_BIN" ] || { echo "sign: zipalign not found (set BUILD_TOOLS, ANDROID_SDK, or ZIPALIGN)" >&2; exit 2; }

# Locate apksigner (native wrapper or apksigner.jar via java)
APKSIGNER_CMD=()
if [ -n "${APKSIGNER:-}" ]; then
  case "$APKSIGNER" in
    *.jar)
      JAVA_BIN="$(detect_java)" || { echo "sign: java not found for apksigner.jar" >&2; exit 2; }
      APKSIGNER_CMD=("$JAVA_BIN" -jar "$(host_path "$APKSIGNER")")
      ;;
    *) APKSIGNER_CMD=("$APKSIGNER") ;;
  esac
elif command -v apksigner >/dev/null 2>&1; then
  APKSIGNER_CMD=("$(command -v apksigner)")
elif [ -n "$BT" ]; then
  for cand in "$BT/apksigner.bat" "$BT/apksigner.exe" "$BT/apksigner"; do
    if [ -f "$cand" ]; then
      APKSIGNER_CMD=("$cand")
      break
    fi
  done
  if [ ${#APKSIGNER_CMD[@]} -eq 0 ] && [ -f "$BT/lib/apksigner.jar" ]; then
    JAVA_BIN="$(detect_java)" || { echo "sign: java not found for apksigner.jar" >&2; exit 2; }
    APKSIGNER_CMD=("$JAVA_BIN" -jar "$(host_path "$BT/lib/apksigner.jar")")
  fi
fi
[ ${#APKSIGNER_CMD[@]} -gt 0 ] || { echo "sign: apksigner not found (set BUILD_TOOLS, ANDROID_SDK, or APKSIGNER)" >&2; exit 2; }

# Locate keystore (prefer existing tools/keys copy if present, otherwise auto-generate in out/)
KS="${WITNESS_KEYSTORE:-}"
if [ -z "$KS" ]; then
  if [ -f "$REPO_ROOT/tools/keys/witnesstest.keystore" ]; then
    KS="$REPO_ROOT/tools/keys/witnesstest.keystore"
  else
    KS="$OUT_DIR/witnesstest.keystore"
  fi
fi
PASS="${WITNESS_KEYSTORE_PASS:-android}"
ALIAS="${WITNESS_KEYSTORE_ALIAS:-witnesstest}"

if [ ! -f "$KS" ]; then
  KEYTOOL_BIN="$(detect_keytool)" || { echo "sign: keytool not found (install JDK or set JAVA_HOME)" >&2; exit 2; }
  mkdir -p "$(dirname "$KS")"
  echo "sign: generating local dev keystore at $KS"
  "$KEYTOOL_BIN" -genkeypair -keystore "$(host_path "$KS")" \
    -storepass "$PASS" -keypass "$PASS" \
    -alias "$ALIAS" -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=Witness Test, O=Local, C=US"
fi

mkdir -p "$(dirname "$OUT")"
ALIGNED="$OUT.aligned"
trap 'rm -f "$ALIGNED"' EXIT

# Determine whether native Win32 paths are required by the invoked binary
_parg() {
  case "$1" in
    *.exe|*.bat|*.cmd) host_path "$2" ;;
    *) printf '%s' "$2" ;;
  esac
}
ZIPALIGN_IS_WIN="$ZIPALIGN_BIN"
SIGNER_IS_WIN="${APKSIGNER_CMD[0]}"

"$ZIPALIGN_BIN" -p -f 4 "$(_parg "$ZIPALIGN_IS_WIN" "$IN")" "$(_parg "$ZIPALIGN_IS_WIN" "$ALIGNED")"
"${APKSIGNER_CMD[@]}" sign --ks "$(host_path "$KS")" --ks-key-alias "$ALIAS" \
  --ks-pass "pass:$PASS" --key-pass "pass:$PASS" \
  --out "$(_parg "$SIGNER_IS_WIN" "$OUT")" "$(_parg "$SIGNER_IS_WIN" "$ALIGNED")"

echo "--- zipalign -c -p 4"
"$ZIPALIGN_BIN" -c -p 4 "$(_parg "$ZIPALIGN_IS_WIN" "$OUT")" && echo "OK"
echo "--- apksigner verify --print-certs"
"${APKSIGNER_CMD[@]}" verify --verbose --print-certs "$(_parg "$SIGNER_IS_WIN" "$OUT")"

if [ -n "$BT" ]; then
  for aapt in "$BT/aapt2.exe" "$BT/aapt2"; do
    if [ -x "$aapt" ]; then
      echo "--- aapt2 dump badging"
      "$aapt" dump badging "$(_parg "$aapt" "$OUT")" | head -3
      break
    fi
  done
fi
