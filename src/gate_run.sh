#!/usr/bin/env bash
# attach while the engine sits in the launch gate, then release it and collect
cd "$(dirname "$0")"
FRIDA=/c/Users/A/AppData/Local/Programs/Python/Python314/Scripts/frida.exe
PID=$(adb shell pidof com.nvidia.thekla.witness | tr -d '\r')
echo "pid=$PID"
if [ -z "$PID" ]; then echo "app not running"; exit 1; fi
adb shell "su -c 'cat /proc/$PID/cmdline; echo; cat /proc/$PID/status | grep -E \"State|Threads\"'"
rm -f frida_console.txt
"$FRIDA" -U -p "$PID" -l asset_probe3.js -q -o frida_console.txt >/dev/null 2>&1 &
FPID=$!
sleep 8
echo "--- releasing gate"
adb shell 'rm -f /sdcard/Android/data/com.nvidia.thekla.witness/files/GATE'
sleep 40
kill "$FPID" 2>/dev/null
wait "$FPID" 2>/dev/null
echo "--- console (tail)"
tail -30 frida_console.txt 2>/dev/null
