#!/usr/bin/env bash
# autonomous experiment loop. Each variant = optional binary patch + the exit_ignore
# flag that turns the engine's fatal exit(-1) into a return so the next failure shows.
cd "$(dirname "$0")"
ADB="/c/Users/A/AppData/Local/Android/Sdk/platform-tools/adb.exe"
MESA="C:/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0/mesa257/"
OUT=loop_results.md
say() { printf '%s\n' "$*" >> "$OUT"; }

VARIANTS=(
  "exit_ignore|-|-"
  "exit_ignore_devmesh|0x4248c0|20008052c0035fd6"
  "exit_ignore_mesh|0x44acb4|20008052c0035fd6"
)

[ -f "$OUT" ] || echo "# loop $(date -u +%FT%TZ)" > "$OUT"
"$ADB" shell "mkdir -p /sdcard/Android/data/com.nvidia.thekla.witness/files && echo 1 > /sdcard/Android/data/com.nvidia.thekla.witness/files/exit_ignore"
i=0
for v in "${VARIANTS[@]}"; do
  i=$((i+1)); IFS='|' read -r name addr bytes <<< "$v"; tag="l$i-$name"
  say ""; say "## $tag"
  if [ "$addr" = "-" ]; then unset PATCH_VADDR PATCH_BYTES; else export PATCH_VADDR="$addr" PATCH_BYTES="$bytes"; fi
  MESA_DIR="$MESA" timeout 420 bash cycle.sh "$tag" 120 >/dev/null 2>&1
  L="/tmp/$tag.log"
  alive=$("$ADB" shell "pidof com.nvidia.thekla.witness" | tr -d '\r')
  exits=$(grep -ac "EXIT(" "$L" 2>/dev/null); supp=$(grep -ac "suppressed" "$L" 2>/dev/null)
  sigs=$(grep -ac "=== SIGNAL" "$L" 2>/dev/null)
  "$ADB" exec-out screencap -p > "/c/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/$tag.png" 2>/dev/null
  px=$(ffmpeg -v error -i "/c/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/$tag.png" -vf scale=1:1 -f rawvideo -pix_fmt rgb24 - 2>/dev/null | od -An -tu1 | tr -s ' ' | sed 's/^ //')
  say "- alive_at_120s: ${alive:-none} | exit calls: $exits (suppressed $supp) | SIGNAL: $sigs | avg rgb: $px"
  grep -aE "exit#0[1-4] |=== SIGNAL|PC=" "$L" 2>/dev/null | head -6 | sed 's/^/  /' >> "$OUT"
  if [ -n "$alive" ] && [ "$sigs" = "0" ]; then say "- **verdict: alive at 120s**"; fi
done
say ""; say "loop finished $(date -u +%FT%TZ)"
