#!/usr/bin/env bash
# attach to the process already parked in the gate, wait for READY, release, collect.
cd "$(dirname "$0")"
FRIDA=/c/Users/A/AppData/Local/Programs/Python/Python314/Scripts/frida.exe
PKG=com.nvidia.thekla.witness
PID=$(adb shell pidof $PKG | tr -d '\r')
echo "pid=$PID"
[ -z "$PID" ] && exit 1
rm -f frida_out.txt
"$FRIDA" -U -p "$PID" -l asset_probe3.js -q > frida_out.txt 2>&1 &
FPID=$!
for i in $(seq 1 25); do sleep 1; grep -q READY frida_out.txt 2>/dev/null && break; done
echo "--- frida head"; head -10 frida_out.txt
echo "--- release gate"; adb shell "rm -f /sdcard/Android/data/$PKG/files/GATE"
sleep 50
kill "$FPID" 2>/dev/null; wait "$FPID" 2>/dev/null
echo "--- agent log on device"
adb shell "wc -l /sdcard/Android/data/$PKG/files/frida_assets.log 2>/dev/null"
