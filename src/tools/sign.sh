#!/usr/bin/env bash
# usage: sign.sh IN.apk OUT.apk
# zipalign (-p, 4 bytes) then apksigner sign with a local test key, then verify.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SDK="${ANDROID_SDK:-C:/Users/A/AppData/Local/Android/Sdk}"
BT="${BUILD_TOOLS:-$(ls -d "$SDK"/build-tools/*/ 2>/dev/null | sed 's#/$##' | sort -V | tail -1)}"
KS="$HERE/keys/witnesstest.keystore"
PASS=android

[ $# -eq 2 ] || { echo "usage: sign.sh IN.apk OUT.apk" >&2; exit 2; }
IN="$1"; OUT="$2"
[ -f "$IN" ] || { echo "sign: missing input: $IN" >&2; exit 2; }

# native tools take C:/ paths, not /c/ (MSYS path conversion is off here)
w() { cygpath -m "$1"; }
command -v java >/dev/null || export PATH="C:/Program Files/Eclipse Adoptium/jdk-21.0.10.7-hotspot/bin:$PATH"
command -v keytool >/dev/null || { echo "sign: keytool not found" >&2; exit 2; }
for t in zipalign.exe apksigner.bat aapt2.exe; do
  [ -f "$BT/$t" ] || { echo "sign: missing $BT/$t" >&2; exit 2; }
done

mkdir -p "$HERE/keys"
if [ ! -f "$KS" ]; then
  keytool -genkeypair -keystore "$(w "$KS")" -storepass "$PASS" -keypass "$PASS" \
    -alias witnesstest -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=Witness Test, O=Local, C=US"
fi

ALIGNED="$OUT.aligned"
trap 'rm -f "$ALIGNED"' EXIT
"$BT/zipalign.exe" -p -f 4 "$(w "$IN")" "$(w "$ALIGNED")"
"$BT/apksigner.bat" sign --ks "$(w "$KS")" --ks-key-alias witnesstest \
  --ks-pass pass:"$PASS" --key-pass pass:"$PASS" --out "$(w "$OUT")" "$(w "$ALIGNED")"

echo "--- zipalign -c -p 4"
"$BT/zipalign.exe" -c -p 4 "$(w "$OUT")" && echo "OK"
echo "--- apksigner verify --print-certs"
"$BT/apksigner.bat" verify --verbose --print-certs "$(w "$OUT")"
echo "--- aapt2 dump badging"
"$BT/aapt2.exe" dump badging "$(w "$OUT")" | head -3
