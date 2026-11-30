#!/usr/bin/env bash
# E1 run: launch parked on the gate, attach specified probe script, release, collect.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=witness_env.sh
source "$HERE/witness_env.sh"

ADB_BIN="$(detect_adb)" || { echo "gate_run5: adb not found" >&2; exit 2; }
FRIDA_BIN="$(detect_frida)" || { echo "gate_run5: frida not found (set FRIDA)" >&2; exit 2; }
cd "$HERE/probe"
mkdir -p "$OUT_DIR"

ACT="$PKG/$PKG.TheWitnessNativeActivity"
SCRIPT=${1:-asset_probe4.js}
TAG=${2:-4}

"$ADB_BIN" shell input keyevent KEYCODE_WAKEUP >/dev/null 2>&1 || true
"$ADB_BIN" shell wm dismiss-keyguard >/dev/null 2>&1 || true
"$ADB_BIN" shell "rm -f /sdcard/Android/data/$PKG/files/frida_assets$TAG.log"
"$ADB_BIN" shell "touch /sdcard/Android/data/$PKG/files/GATE"
"$ADB_BIN" shell am force-stop "$PKG" || true
"$ADB_BIN" shell am start -n "$ACT" >/dev/null 2>&1
sleep 4
PID=$("$ADB_BIN" shell pidof "$PKG" | tr -d '\r' || true)
echo "pid=$PID"
[ -n "$PID" ] || { echo "no process"; exit 1; }

OUT_LOG="$OUT_DIR/frida_out$TAG.txt"
rm -f "$OUT_LOG"
"$FRIDA_BIN" -U -p "$PID" -l "$SCRIPT" -q > "$OUT_LOG" 2>&1 &
FPID=$!
for _ in $(seq 1 25); do sleep 1; grep -q READY "$OUT_LOG" 2>/dev/null && break; done
echo "--- frida"; grep -E "READY|MISS|Failed" "$OUT_LOG" | head -12 || true
if ! grep -q READY "$OUT_LOG"; then
  echo "attach failed, leaving gate"
  "$ADB_BIN" shell "rm -f /sdcard/Android/data/$PKG/files/GATE"
  kill "$FPID" 2>/dev/null || true
  exit 1
fi
echo "--- release"; "$ADB_BIN" shell "rm -f /sdcard/Android/data/$PKG/files/GATE"
sleep 55
kill "$FPID" 2>/dev/null || true; wait "$FPID" 2>/dev/null || true
echo "--- collected"
"$ADB_BIN" shell "wc -l /sdcard/Android/data/$PKG/files/frida_assets$TAG.log 2>/dev/null" || true
