#!/usr/bin/env bash
# E1 run: launch parked on the gate, attach the correct hooks, release, collect.
cd "$(dirname "$0")"
FRIDA=/c/Users/A/AppData/Local/Programs/Python/Python314/Scripts/frida.exe
PKG=com.nvidia.thekla.witness
ACT=$PKG/$PKG.TheWitnessNativeActivity
SCRIPT=${1:-asset_probe4.js}
TAG=${2:-4}

adb shell input keyevent KEYCODE_WAKEUP >/dev/null 2>&1
adb shell wm dismiss-keyguard >/dev/null 2>&1
adb shell "rm -f /sdcard/Android/data/$PKG/files/frida_assets$TAG.log"
adb shell "touch /sdcard/Android/data/$PKG/files/GATE"
adb shell am force-stop $PKG
adb shell am start -n $ACT >/dev/null 2>&1
sleep 4
PID=$(adb shell pidof $PKG | tr -d '\r')
echo "pid=$PID"
[ -z "$PID" ] && { echo "no process"; exit 1; }

rm -f "frida_out$TAG.txt"
"$FRIDA" -U -p "$PID" -l "$SCRIPT" -q > "frida_out$TAG.txt" 2>&1 &
FPID=$!
for i in $(seq 1 25); do sleep 1; grep -q READY "frida_out$TAG.txt" 2>/dev/null && break; done
echo "--- frida"; grep -E "READY|MISS|Failed" "frida_out$TAG.txt" | head -12
if ! grep -q READY "frida_out$TAG.txt"; then
  echo "attach failed, leaving gate"; adb shell "rm -f /sdcard/Android/data/$PKG/files/GATE"; kill $FPID 2>/dev/null; exit 1
fi
echo "--- release"; adb shell "rm -f /sdcard/Android/data/$PKG/files/GATE"
sleep 55
kill "$FPID" 2>/dev/null; wait "$FPID" 2>/dev/null
echo "--- collected"
adb shell "wc -l /sdcard/Android/data/$PKG/files/frida_assets$TAG.log 2>/dev/null"
