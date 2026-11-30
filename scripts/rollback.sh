#!/usr/bin/env bash
# Safe experiment branching, tagging, git rollback, and device runtime reset helper.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$HERE/.." && pwd)"
# shellcheck source=../src/witness_env.sh
source "$REPO_ROOT/src/witness_env.sh"

usage() {
  cat <<'EOF'
usage: bash scripts/rollback.sh <command> [args]

Commands:
  status                    Show current branch, HEAD commit, tags, and dirty files
  list                      List known build/rollback tags and recent 15 commits
  new-exp <name>            Create experiment branch exp/<name> from current HEAD
  tag-good <tag> [msg]      Create annotated tag <tag> on clean HEAD
  to-tag <tag>              Create safety recovery branch rollback/<tag> at <tag>
  revert <commit>           Safely run `git revert --no-edit <commit>` on clean tree
  device-env reset          Clear loop_env.txt, GATE, exit_ignore, and stray data-android/
  device-env push <file>    Push a local env file to device loop_env.txt
  bisect-help               Print `git bisect` regression hunting commands
EOF
}

require_clean() {
  if [ -n "$(git -C "$REPO_ROOT" status --porcelain)" ]; then
    echo "rollback: working tree has uncommitted changes; commit or stash first." >&2
    git -C "$REPO_ROOT" status --short >&2
    exit 1
  fi
}

cmd="${1:-help}"
shift || true

case "$cmd" in
  status)
    git -C "$REPO_ROOT" status --short --branch
    echo "--- tags ---"
    git -C "$REPO_ROOT" tag -l --sort=-creatordate | head -10
    ;;
  list)
    echo "=== Git Tags ==="
    git -C "$REPO_ROOT" tag -n1 --sort=-creatordate
    echo "=== Recent Commits ==="
    git -C "$REPO_ROOT" log -n 15 --oneline --decorate
    ;;
  new-exp)
    name="${1:?usage: rollback.sh new-exp <name>}"
    branch="exp/${name#exp/}"
    git -C "$REPO_ROOT" checkout -b "$branch"
    echo "Created and switched to $branch. Run experiments, then record with scripts/record_build.py."
    ;;
  tag-good)
    tag="${1:?usage: rollback.sh tag-good <tag> [msg]}"
    msg="${2:-Verified good Witness build $tag}"
    require_clean
    git -C "$REPO_ROOT" tag -a "$tag" -m "$msg"
    echo "Tagged HEAD as $tag ($msg)"
    ;;
  to-tag)
    tag="${1:?usage: rollback.sh to-tag <tag>}"
    require_clean
    git -C "$REPO_ROOT" rev-parse -q --verify "refs/tags/$tag" >/dev/null || {
      echo "rollback: unknown tag '$tag'" >&2; exit 2
    }
    branch="rollback/${tag}-$(date +%Y%m%d-%H%M%S)"
    git -C "$REPO_ROOT" checkout -b "$branch" "$tag"
    echo "Switched to recovery branch $branch at tag $tag."
    ;;
  revert)
    commit="${1:?usage: rollback.sh revert <commit>}"
    require_clean
    git -C "$REPO_ROOT" revert --no-edit "$commit"
    echo "Reverted $commit cleanly."
    ;;
  device-env)
    sub="${1:?usage: rollback.sh device-env <reset|push FILE>}"
    ADB_BIN="$(detect_adb)" || { echo "rollback: adb not found" >&2; exit 2; }
    FILES_DIR="/sdcard/Android/data/$PKG/files"
    case "$sub" in
      reset)
        "$ADB_BIN" shell am force-stop "$PKG" || true
        "$ADB_BIN" shell "rm -f $FILES_DIR/loop_env.txt $FILES_DIR/GATE $FILES_DIR/exit_ignore && rm -rf $FILES_DIR/data-android"
        echo "Device runtime state cleared (loop_env.txt, GATE, exit_ignore, data-android/ removed)."
        ;;
      push)
        envf="${2:?usage: rollback.sh device-env push <file>}"
        [ -f "$envf" ] || { echo "rollback: missing file $envf" >&2; exit 2; }
        "$ADB_BIN" shell "mkdir -p $FILES_DIR"
        "$ADB_BIN" push "$(host_path "$envf")" "$FILES_DIR/loop_env.txt"
        echo "Pushed $envf -> $FILES_DIR/loop_env.txt"
        ;;
      *)
        usage >&2; exit 2 ;;
    esac
    ;;
  bisect-help)
    cat <<'EOF'
Git bisect workflow for visual/FPS regressions:
  git bisect start
  git bisect bad HEAD
  git bisect good v1.0-w221-consolidated
  # At each step:
  bash src/cycle.sh bisect-test 45
  # Check triage / FPS, then:
  git bisect good   # or: git bisect bad
  git bisect reset
EOF
    ;;
  help|-h|--help)
    usage
    ;;
  *)
    usage >&2
    exit 2
    ;;
esac
