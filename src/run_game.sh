#!/usr/bin/env bash
# Launch The Witness with OOM protection, then report stage/renders/screencap stats.
# usage: bash src/run_game.sh [seconds]
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
# shellcheck source=witness_env.sh
source "$HERE/witness_env.sh"

ADB_BIN="$(detect_adb)" || { echo "run_game: adb not found (set ADB)" >&2; exit 2; }
SECS=${1:-90}
mkdir -p "$OUT_DIR"

"$ADB_BIN" shell am force-stop "$PKG" >/dev/null 2>&1 || true
"$ADB_BIN" logcat -c
"$ADB_BIN" shell am start -n "$PKG/$PKG.TheWitnessNativeActivity" >/dev/null 2>&1

P=""
for _ in $(seq 1 60); do
  P=$("$ADB_BIN" shell "pidof $PKG" | tr -d '\r' || true)
  [ -n "$P" ] && break
  sleep 0.25
done
[ -n "$P" ] || { echo "app never started"; exit 1; }

# Prevent LMK swap-thrash kills during heavy warmup/streaming
for _ in 1 2 3; do
  "$ADB_BIN" shell "su -c 'echo -1000 > /proc/$P/oom_score_adj'" >/dev/null 2>&1 || true
  sleep 0.2
done
echo "pid=$P oom_score_adj=$("$ADB_BIN" shell "cat /proc/$P/oom_score_adj" | tr -d '\r' || echo '?')"

sleep "$SECS"
alive=$("$ADB_BIN" shell "pidof $PKG" | tr -d '\r' || true)
LOG_OUT="$OUT_DIR/run_game.log"
PNG_OUT="$OUT_DIR/run_game.png"
"$ADB_BIN" logcat -d > "$LOG_OUT" 2>/dev/null || true
echo "alive_after_${SECS}s=${alive:-none}"
echo "draw_batches=$(grep -aoE '#[0-9]{5,}' "$LOG_OUT" | tail -1 || true)"
echo "textures_created=$(grep -ac glCreateTextures "$LOG_OUT" || true)"
"$ADB_BIN" exec-out screencap -p > "$PNG_OUT" 2>/dev/null || true
if command -v ffmpeg >/dev/null 2>&1 && [ -s "$PNG_OUT" ]; then
  ffmpeg -v error -i "$PNG_OUT" -vf "signalstats,metadata=print:file=-" -f null - 2>/dev/null | grep -E "YMAX|YAVG" || true
fi
