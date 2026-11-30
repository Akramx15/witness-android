#!/usr/bin/env bash
# Env-variant loop: one APK, variants applied via files/loop_env.txt + relaunch.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=witness_env.sh
source "$HERE/witness_env.sh"

ADB_BIN="$(detect_adb)" || { echo "loop2: adb not found (set ADB)" >&2; exit 2; }
ENVF="/sdcard/Android/data/$PKG/files/loop_env.txt"
OUT_MD="${LOOP_ENV_OUT:-$OUT_DIR/loop_env_results.md}"
mkdir -p "$OUT_DIR"
say() { printf '%s\n' "$*" >> "$OUT_MD"; }

if [ "${REBUILD_ENVSHIM:-0}" = "1" ] && [ ! -f "$OUT_DIR/.envshim_done" ]; then
  bash "$SRC_DIR/cycle.sh" w221-envshim 8 >/dev/null 2>&1 && touch "$OUT_DIR/.envshim_done"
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

[ -f "$OUT_MD" ] || echo "# env loop $(date -u +%FT%TZ)" > "$OUT_MD"
for v in "${VARIANTS[@]}"; do
  name="${v%%|*}"
  body="${v#*|}"
  printf '%s\n' "$body" > "$OUT_DIR/env_$name.txt"
  "$ADB_BIN" push "$(host_path "$OUT_DIR/env_$name.txt")" "$ENVF" >/dev/null 2>&1
  "$ADB_BIN" shell am force-stop "$PKG" >/dev/null 2>&1 || true
  "$ADB_BIN" logcat -c
  "$ADB_BIN" shell am start -n "$PKG/$PKG.TheWitnessNativeActivity" >/dev/null 2>&1
  sleep "${2:-95}"
  alive=$("$ADB_BIN" shell "pidof $PKG" | tr -d '\r' || true)
  LOG_F="$OUT_DIR/env_$name.log"
  PNG_F="$OUT_DIR/env_$name.png"
  "$ADB_BIN" logcat -d > "$LOG_F" 2>/dev/null || true
  draws=$(grep -ac "glDrawArrays" "$LOG_F" || echo 0)
  exits=$(grep -ac "EXIT(" "$LOG_F" || echo 0)
  sigs=$(grep -ac "=== SIGNAL" "$LOG_F" || echo 0)
  "$ADB_BIN" exec-out screencap -p > "$PNG_F" 2>/dev/null || true
  ymax=""
  if command -v ffmpeg >/dev/null 2>&1 && [ -s "$PNG_F" ]; then
    ymax=$(ffmpeg -v error -i "$PNG_F" -vf "signalstats,metadata=print:file=-" -f null - 2>/dev/null | grep YMAX | head -1 | cut -d= -f2 || true)
  fi
  say ""
  say "## $name"
  say "- env: $(echo "$body" | tr '\n' ' ')"
  say "- alive=${alive:-none} draws=$draws exit=$exits signal=$sigs YMAX=${ymax:-?}"
  if [ "${ymax:-0}" -gt 40 ] 2>/dev/null; then say "- **IMAGE ON SCREEN**"; fi
done
say ""
say "loop2 finished $(date -u +%FT%TZ)"
