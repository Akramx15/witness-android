#!/usr/bin/env bash
# Autonomous binary-patch experiment loop using exit_ignore.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=witness_env.sh
source "$HERE/witness_env.sh"

ADB_BIN="$(detect_adb)" || { echo "loop: adb not found (set ADB)" >&2; exit 2; }
MESA="${MESA_DIR:-$PREBUILT_DIR/mesa}"
OUT_MD="${LOOP_OUT:-$OUT_DIR/loop_results.md}"
mkdir -p "$OUT_DIR"
say() { printf '%s\n' "$*" >> "$OUT_MD"; }

VARIANTS=(
  "exit_ignore|-|-"
  "exit_ignore_devmesh|0x4248c0|20008052c0035fd6"
  "exit_ignore_mesh|0x44acb4|20008052c0035fd6"
)

[ -f "$OUT_MD" ] || echo "# loop $(date -u +%FT%TZ)" > "$OUT_MD"
"$ADB_BIN" shell "mkdir -p /sdcard/Android/data/$PKG/files && echo 1 > /sdcard/Android/data/$PKG/files/exit_ignore"
i=0
for v in "${VARIANTS[@]}"; do
  i=$((i + 1))
  IFS='|' read -r name addr bytes <<< "$v"
  tag="l$i-$name"
  say ""; say "## $tag"
  if [ "$addr" = "-" ]; then
    unset PATCH_VADDR PATCH_BYTES
  else
    export PATCH_VADDR="$addr" PATCH_BYTES="$bytes"
  fi
  MESA_DIR="$MESA" timeout 420 bash "$SRC_DIR/cycle.sh" "$tag" 120 >/dev/null 2>&1 || true
  L="$OUT_DIR/$tag.log"
  alive=$("$ADB_BIN" shell "pidof $PKG" | tr -d '\r' || true)
  exits=$(grep -ac "EXIT(" "$L" 2>/dev/null || echo 0)
  supp=$(grep -ac "suppressed" "$L" 2>/dev/null || echo 0)
  sigs=$(grep -ac "=== SIGNAL" "$L" 2>/dev/null || echo 0)
  PNG="$OUT_DIR/$tag.png"
  "$ADB_BIN" exec-out screencap -p > "$PNG" 2>/dev/null || true
  px=""
  if command -v ffmpeg >/dev/null 2>&1 && [ -s "$PNG" ]; then
    px=$(ffmpeg -v error -i "$PNG" -vf scale=1:1 -f rawvideo -pix_fmt rgb24 - 2>/dev/null | od -An -tu1 | tr -s ' ' | sed 's/^ //' || true)
  fi
  say "- alive_at_120s: ${alive:-none} | exit calls: $exits (suppressed $supp) | SIGNAL: $sigs | avg rgb: $px"
  grep -aE "exit#0[1-4] |=== SIGNAL|PC=" "$L" 2>/dev/null | head -6 | sed 's/^/  /' >> "$OUT_MD" || true
  if [ -n "$alive" ] && [ "$sigs" = "0" ]; then say "- **verdict: alive at 120s**"; fi
done
say ""; say "loop finished $(date -u +%FT%TZ)"
