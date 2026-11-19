#!/usr/bin/env bash
# launch under the gate, attach, release, collect. requires screen awake + unlocked.
cd "$(dirname "$0")"
FRIDA=/c/Users/A/AppData/Local/Programs/Python/Python314/Scripts/frida.exe
PKG=com.nvidia.thekla.witness
ACT=$PKG/$PKG.TheWitnessNativeActivity

adb shell input keyevent KEYCODE_WAKEUP >/dev/null 2>&1
adb shell wm dismiss-keyguard >/dev/null 2>&1
adb shell "touch /sdcard/Android/data/$PKG/files/GATE"
adb shell am force-stop $PKG
adb shell am start -W -n $ACT 2>&1 | tail -3
sleep 2
adb shell 'dumpsys window | grep mCurrentFocus'
PID=$(adb shell pidof $PKG | tr -d '\r')
echo "pid=$PID"
[ -z "$PID" ] && { echo "no process"; exit 1; }

rm -f frida_console.txt
"$FRIDA" -U -p "$PID" -l asset_probe3.js -q -o frida_console.txt >/dev/null 2>&1 &
FPID=$!
sleep 9
echo "--- release gate"
adb shell "rm -f /sdcard/Android/data/$PKG/files/GATE"
sleep 45
adb shell 'dumpsys window | grep mCurrentFocus'
kill "$FPID" 2>/dev/null
wait "$FPID" 2>/dev/null
echo "--- frida console tail"
tail -25 frida_console.txt 2>/dev/null
echo "--- device agent log"
adb shell "wc -l /sdcard/Android/data/$PKG/files/frida_assets.log 2>/dev/null"
