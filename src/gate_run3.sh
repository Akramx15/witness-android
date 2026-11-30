#!/usr/bin/env bash
# Launch under the gate, attach, wait for READY, release, collect.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=witness_env.sh
source "$HERE/witness_env.sh"

ADB_BIN="$(detect_adb)" || { echo "gate_run3: adb not found" >&2; exit 2; }
FRIDA_BIN="$(detect_frida)" || { echo "gate_run3: frida not found (set FRIDA)" >&2; exit 2; }
cd "$HERE/probe"
mkdir -p "$OUT_DIR"

ACT="$PKG/$PKG.TheWitnessNativeActivity"
"$ADB_BIN" shell input keyevent KEYCODE_WAKEUP >/dev/null 2>&1 || true
"$ADB_BIN" shell wm dismiss-keyguard >/dev/null 2>&1 || true
"$ADB_BIN" shell "touch /sdcard/Android/data/$PKG/files/GATE"
"$ADB_BIN" shell "rm -f /sdcard/Android/data/$PKG/files/frida_assets.log"
"$ADB_BIN" shell am force-stop "$PKG" || true
"$ADB_BIN" shell am start -n "$ACT" >/dev/null 2>&1
sleep 3
PID=$("$ADB_BIN" shell pidof "$PKG" | tr -d '\r' || true)
echo "pid=$PID"
[ -n "$PID" ] || { echo "no process"; exit 1; }

OUT_LOG="$OUT_DIR/frida_out.txt"
rm -f "$OUT_LOG"
"$FRIDA_BIN" -U -p "$PID" -l asset_probe3.js -q > "$OUT_LOG" 2>&1 &
FPID=$!
for _ in $(seq 1 30); do
  sleep 1
  grep -q READY "$OUT_LOG" 2>/dev/null && break
done
echo "--- frida head"
head -12 "$OUT_LOG" || true
echo "--- release gate"
"$ADB_BIN" shell "rm -f /sdcard/Android/data/$PKG/files/GATE"
sleep 45
kill "$FPID" 2>/dev/null || true
wait "$FPID" 2>/dev/null || true
echo "--- device agent log"
"$ADB_BIN" shell "wc -l /sdcard/Android/data/$PKG/files/frida_assets.log 2>/dev/null" || true
