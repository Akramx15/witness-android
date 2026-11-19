#!/usr/bin/env bash
# launch under the gate, attach, wait for READY, release, collect.
cd "$(dirname "$0")"
FRIDA=/c/Users/A/AppData/Local/Programs/Python/Python314/Scripts/frida.exe
PKG=com.nvidia.thekla.witness
ACT=$PKG/$PKG.TheWitnessNativeActivity

adb shell input keyevent KEYCODE_WAKEUP >/dev/null 2>&1
adb shell wm dismiss-keyguard >/dev/null 2>&1
adb shell "touch /sdcard/Android/data/$PKG/files/GATE"
adb shell "rm -f /sdcard/Android/data/$PKG/files/frida_assets.log"
adb shell am force-stop $PKG
adb shell am start -n $ACT >/dev/null 2>&1
sleep 3
PID=$(adb shell pidof $PKG | tr -d '\r')
echo "pid=$PID"
[ -z "$PID" ] && { echo "no process"; exit 1; }

rm -f frida_out.txt
"$FRIDA" -U -p "$PID" -l asset_probe3.js -q > frida_out.txt 2>&1 &
FPID=$!
for i in $(seq 1 30); do
  sleep 1
  grep -q READY frida_out.txt 2>/dev/null && break
done
echo "--- frida head"
head -12 frida_out.txt
echo "--- release gate"
adb shell "rm -f /sdcard/Android/data/$PKG/files/GATE"
sleep 45
kill "$FPID" 2>/dev/null
wait "$FPID" 2>/dev/null
echo "--- device agent log"
adb shell "wc -l /sdcard/Android/data/$PKG/files/frida_assets.log 2>/dev/null"
