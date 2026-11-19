#!/usr/bin/env bash
# Launch The Witness with the memory protection it needs, then report how far it got.
# usage: bash run_game.sh [seconds]
cd "$(dirname "$0")"
ADB="/c/Users/A/AppData/Local/Android/Sdk/platform-tools/adb.exe"
PKG=com.nvidia.thekla.witness
SECS=${1:-90}

"$ADB" shell am force-stop $PKG >/dev/null 2>&1
"$ADB" logcat -c
"$ADB" shell am start -n $PKG/com.nvidia.thekla.witness.TheWitnessNativeActivity >/dev/null 2>&1

P=""
for i in $(seq 1 60); do
  P=$("$ADB" shell "pidof $PKG" | tr -d '\r')
  [ -n "$P" ] && break
  sleep 0.25
done
[ -z "$P" ] && { echo "app never started"; exit 1; }

# LMK otherwise kills it at ~1.3 GB RSS even with free RAM (swap thrashing)
for i in 1 2 3; do
  "$ADB" shell "su -c 'echo -1000 > /proc/$P/oom_score_adj'" >/dev/null 2>&1
  sleep 0.2
done
echo "pid=$P oom_score_adj=$("$ADB" shell "cat /proc/$P/oom_score_adj" | tr -d '\r')"

sleep "$SECS"
alive=$("$ADB" shell "pidof $PKG" | tr -d '\r')
"$ADB" logcat -d > /tmp/run_game.log 2>/dev/null
echo "alive_after_${SECS}s=${alive:-none}"
echo "draw_batches=$(grep -aoE '#[0-9]{5,}' /tmp/run_game.log | tail -1)"
echo "textures_created=$(grep -ac glCreateTextures /tmp/run_game.log)"
"$ADB" exec-out screencap -p > /tmp/run_game.png 2>/dev/null
ffmpeg -v error -i /tmp/run_game.png -vf "signalstats,metadata=print:file=-" -f null - 2>/dev/null | grep -E "YMAX|YAVG"
