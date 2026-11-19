#!/usr/bin/env bash
cd "$(dirname "$0")"
ADB="/c/Users/A/AppData/Local/Android/Sdk/platform-tools/adb.exe"
PKG=com.nvidia.thekla.witness
OUT=det_results.md
[ -f "$OUT" ] || echo "# determinism test $(date -u +%FT%TZ)" > "$OUT"
for i in 1 2 3; do
  "$ADB" shell am force-stop $PKG >/dev/null 2>&1
  "$ADB" logcat -c
  "$ADB" shell am start -n $PKG/com.nvidia.thekla.witness.TheWitnessNativeActivity >/dev/null 2>&1
  sleep 70
  alive=$("$ADB" shell "pidof $PKG" | tr -d '\r')
  "$ADB" logcat -d > "/tmp/det_$i.log" 2>/dev/null
  draws=$(grep -ac "glDrawArrays" "/tmp/det_$i.log")
  last=$(grep -aoE "#[0-9]{5,}" "/tmp/det_$i.log" | tail -1)
  ex=$(grep -ac "EXIT(" "/tmp/det_$i.log")
  printf '%s\n' "- run$i: alive=${alive:-none} draws=$draws last=$last exit=$ex" >> "$OUT"
done
