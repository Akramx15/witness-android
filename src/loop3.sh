#!/usr/bin/env bash
# Multi-run determinism check for an already-installed APK.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=witness_env.sh
source "$HERE/witness_env.sh"

ADB_BIN="$(detect_adb)" || { echo "loop3: adb not found (set ADB)" >&2; exit 2; }
OUT_MD="${DET_OUT:-$OUT_DIR/det_results.md}"
mkdir -p "$OUT_DIR"
[ -f "$OUT_MD" ] || echo "# determinism test $(date -u +%FT%TZ)" > "$OUT_MD"
for i in 1 2 3; do
  "$ADB_BIN" shell am force-stop "$PKG" >/dev/null 2>&1 || true
  "$ADB_BIN" logcat -c
  "$ADB_BIN" shell am start -n "$PKG/$PKG.TheWitnessNativeActivity" >/dev/null 2>&1
  sleep "${1:-70}"
  alive=$("$ADB_BIN" shell "pidof $PKG" | tr -d '\r' || true)
  LOG_F="$OUT_DIR/det_$i.log"
  "$ADB_BIN" logcat -d > "$LOG_F" 2>/dev/null || true
  draws=$(grep -ac "glDrawArrays" "$LOG_F" || echo 0)
  last=$(grep -aoE "#[0-9]{5,}" "$LOG_F" | tail -1 || true)
  ex=$(grep -ac "EXIT(" "$LOG_F" || echo 0)
  printf '%s\n' "- run$i: alive=${alive:-none} draws=$draws last=$last exit=$ex" >> "$OUT_MD"
done
