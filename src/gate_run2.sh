#!/usr/bin/env bash
# Launch under the gate, attach, release, collect (requires awake & unlocked screen).
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=witness_env.sh
source "$HERE/witness_env.sh"

ADB_BIN="$(detect_adb)" || { echo "gate_run2: adb not found" >&2; exit 2; }
FRIDA_BIN="$(detect_frida)" || { echo "gate_run2: frida not found (set FRIDA)" >&2; exit 2; }
cd "$HERE/probe"
mkdir -p "$OUT_DIR"

ACT="$PKG/$PKG.TheWitnessNativeActivity"
"$ADB_BIN" shell input keyevent KEYCODE_WAKEUP >/dev/null 2>&1 || true
"$ADB_BIN" shell wm dismiss-keyguard >/dev/null 2>&1 || true
"$ADB_BIN" shell "touch /sdcard/Android/data/$PKG/files/GATE"
"$ADB_BIN" shell am force-stop "$PKG" || true
"$ADB_BIN" shell am start -W -n "$ACT" 2>&1 | tail -3
sleep 2
"$ADB_BIN" shell 'dumpsys window | grep mCurrentFocus' || true
PID=$("$ADB_BIN" shell pidof "$PKG" | tr -d '\r' || true)
echo "pid=$PID"
[ -n "$PID" ] || { echo "no process"; exit 1; }

OUT_LOG="$OUT_DIR/frida_console.txt"
rm -f "$OUT_LOG"
"$FRIDA_BIN" -U -p "$PID" -l asset_probe3.js -q -o "$(host_path "$OUT_LOG")" >/dev/null 2>&1 &
FPID=$!
sleep 9
echo "--- release gate"
"$ADB_BIN" shell "rm -f /sdcard/Android/data/$PKG/files/GATE"
sleep 45
"$ADB_BIN" shell 'dumpsys window | grep mCurrentFocus' || true
kill "$FPID" 2>/dev/null || true
wait "$FPID" 2>/dev/null || true
echo "--- frida console tail"
tail -25 "$OUT_LOG" 2>/dev/null || true
echo "--- device agent log"
"$ADB_BIN" shell "wc -l /sdcard/Android/data/$PKG/files/frida_assets.log 2>/dev/null" || true
