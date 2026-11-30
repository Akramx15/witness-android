#!/usr/bin/env bash
# Attach Frida while the engine sits in the launch gate, then release and collect.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=witness_env.sh
source "$HERE/witness_env.sh"

ADB_BIN="$(detect_adb)" || { echo "gate_run: adb not found" >&2; exit 2; }
FRIDA_BIN="$(detect_frida)" || { echo "gate_run: frida not found (set FRIDA)" >&2; exit 2; }
cd "$HERE/probe"
mkdir -p "$OUT_DIR"

PID=$("$ADB_BIN" shell pidof "$PKG" | tr -d '\r' || true)
echo "pid=$PID"
[ -n "$PID" ] || { echo "app not running"; exit 1; }
"$ADB_BIN" shell "su -c 'cat /proc/$PID/cmdline; echo; cat /proc/$PID/status | grep -E \"State|Threads\"'"
OUT_LOG="$OUT_DIR/frida_console.txt"
rm -f "$OUT_LOG"
"$FRIDA_BIN" -U -p "$PID" -l asset_probe3.js -q -o "$(host_path "$OUT_LOG")" >/dev/null 2>&1 &
FPID=$!
sleep 8
echo "--- releasing gate"
"$ADB_BIN" shell "rm -f /sdcard/Android/data/$PKG/files/GATE"
sleep 40
kill "$FPID" 2>/dev/null || true
wait "$FPID" 2>/dev/null || true
echo "--- console (tail)"
tail -30 "$OUT_LOG" 2>/dev/null || true
