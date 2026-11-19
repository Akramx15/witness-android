#!/usr/bin/env bash
# Reduce a full logcat / engine log to the ~35 lines that decide the next step,
# so an agent never has to read thousands of lines into its context.
#
#   bash src/triage.sh /tmp/w230.log
#
# Prints: stage reached, last frame, unique asset failures, GL call histogram,
# crash/EXIT frames, peak RSS, and the full log's path for follow-up greps.
set -uo pipefail
F="${1:?usage: triage.sh <log file>}"; [ -f "$F" ] || { echo "no such file: $F" >&2; exit 2; }
lines=$(wc -l < "$F")
printf '# triage %s — %s lines, %s KB, %s\n' "$(date -u +%FT%TZ)" "$lines" "$(( $(wc -c < "$F") / 1024 ))" "$(basename "$F")"

sec() { printf '\n## %s\n' "$*"; }

sec stage
grep -aE 'Init [A-Za-z ]+:|Load Entities (Begin|End)|Loaded [0-9]+ entities|Warm up|game_loop|Present' "$F" \
  | tail -6 || echo none

sec "last frame / draw counter"
grep -aoE '#[0-9]{4,}' "$F" | tail -1 || echo none

sec "asset failures (unique, top 12)"
grep -aoE "failed to load: '[^']+'|Unknown material '[^']+'" "$F" \
  | sed -E "s/^.*: //" | sort | uniq -c | sort -rn | head -12 || echo none

sec "GL entry points (histogram, top 10)"
grep -aoE '\bgl[A-Z][A-Za-z]{3,}' "$F" | sort | uniq -c | sort -rn | head -10 || echo none

sec "crash / exit"
grep -aE 'Fatal signal|SIGSEGV|SIGABRT|EXIT\(|libwitness_android64F\.so\+0x' "$F" | tail -6 || echo none

sec "memory"
grep -aiE 'RSS|Pss|oom_score|GC freed|OutOfMemory' "$F" | tail -4 || echo none

printf '\nfull log: %s\n' "$F"
