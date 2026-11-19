#!/usr/bin/env bash
# env-variant loop: one APK, variants applied through files/loop_env.txt + relaunch.
cd "$(dirname "$0")"
ADB="/c/Users/A/AppData/Local/Android/Sdk/platform-tools/adb.exe"
SC="/c/Users/A/AppData/Local/hermes/profiles/re/cache/scratch"
PKG=com.nvidia.thekla.witness
ENVF=/sdcard/Android/data/$PKG/files/loop_env.txt
OUT=loop_env_results.md
say() { printf '%s\n' "$*" >> "$OUT"; }

# install the shim that reads loop_env.txt, once
if [ ! -f "$SC/../scratch/witness-p0/.envshim_done" ]; then
  MESA_DIR="C:/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0/mesa257/" bash cycle.sh w154 8 >/dev/null 2>&1 && touch .envshim_done
fi

VARIANTS=(
  "baseline|"
  "gralloc_linear|FD_GRALLOC_FORCE_LINEAR=1"
  "zink_norp|ZINK_DEBUG=norp"
  "linear_plus_norp|FD_GRALLOC_FORCE_LINEAR=1
ZINK_DEBUG=norp"
  "kopper_off|LIBGL_KOPPER_DISABLE=true"
  "ubwc_hint|FD_DEV_FEATURES=enable_tp_ubwc_flag_hint=1"
)

[ -f "$OUT" ] || echo "# env loop $(date -u +%FT%TZ)" > "$OUT"
for v in "${VARIANTS[@]}"; do
  name="${v%%|*}"; body="${v#*|}"
  printf '%s\n' "$body" > "/tmp/env_$name.txt"
  "$ADB" push "/tmp/env_$name.txt" "$ENVF" >/dev/null 2>&1
  "$ADB" shell am force-stop $PKG >/dev/null 2>&1
  "$ADB" logcat -c
  "$ADB" shell am start -n $PKG/com.nvidia.thekla.witness.TheWitnessNativeActivity >/dev/null 2>&1
  sleep 95
  alive=$("$ADB" shell "pidof $PKG" | tr -d '\r')
  "$ADB" logcat -d > "/tmp/env_$name.log" 2>/dev/null
  draws=$(grep -ac "glDrawArrays" "/tmp/env_$name.log")
  exits=$(grep -ac "EXIT(" "/tmp/env_$name.log")
  sigs=$(grep -ac "=== SIGNAL" "/tmp/env_$name.log")
  "$ADB" exec-out screencap -p > "$SC/env_$name.png" 2>/dev/null
  ymax=$(ffmpeg -v error -i "$SC/env_$name.png" -vf "signalstats,metadata=print:file=-" -f null - 2>/dev/null | grep YMAX | head -1 | cut -d= -f2)
  say ""
  say "## $name"
  say "- env: $(echo "$body" | tr '\n' ' ')"
  say "- alive=${alive:-none} draws=$draws exit=$exits signal=$sigs YMAX=${ymax:-?}"
  if [ "${ymax:-0}" -gt 40 ] 2>/dev/null; then say "- **IMAGE ON SCREEN**"; fi
done
say ""
say "loop2 finished $(date -u +%FT%TZ)"
