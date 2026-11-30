#!/usr/bin/env python3
"""Record a build/benchmark run into plans/build_ledger.jsonl and CHANGELOG.md.

Parses src/triage.sh output or raw logcat logs to capture FPS, spike count,
stage reached, unique asset failures, crash/exit hits, commit hash, tag,
env flags, and APK sha256.

usage:
  python3 scripts/record_build.py --tag w222 --apk out/w222-signed.apk --log out/w222.log \
    --env WITNESS_DISP_PCT=60 --env WITNESS_RES_PCT=67 --notes "Phase 2 audio test"
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "src"))
import witness_env  # noqa: E402


def git_info(root: Path) -> dict[str, object]:
    def _run(args: list[str]) -> str:
        try:
            return subprocess.check_output(["git", "-C", str(root), *args], text=True, stderr=subprocess.DEVNULL).strip()
        except Exception:
            return ""

    return {
        "commit": _run(["rev-parse", "--short=12", "HEAD"]) or "unknown",
        "branch": _run(["rev-parse", "--abbrev-ref", "HEAD"]) or "unknown",
        "dirty": bool(_run(["status", "--porcelain"])),
        "exact_tag": _run(["describe", "--tags", "--exact-match"]),
    }


def parse_log_metrics(log_path: Path) -> dict[str, object]:
    text = log_path.read_text(encoding="utf-8", errors="ignore")
    lines = text.splitlines()

    stages = [
        l.strip() for l in lines
        if re.search(r"Init [A-Za-z ]+:|Load Entities (Begin|End)|Loaded [0-9]+ entities|Warm up|game_loop|Present", l)
    ]
    draws = re.findall(r"#([0-9]{4,})", text)
    fps_samples = [
        (int(m.group(1)), float(m.group(2)), float(m.group(3)), float(m.group(4)), int(m.group(5)), int(m.group(6)))
        for m in re.finditer(
            r"eglSwapBuffers #(\d+) \(([0-9.]+) FPS,\s*([0-9.]+) ms/frame,\s*max=([0-9.]+)ms,\s*>33ms=(\d+),\s*>80ms=(\d+)\)",
            text,
        )
    ]
    spikes = len(re.findall(r"SPIKE #\d+:", text))
    asset_errs = sorted(set(re.findall(r"(?:failed to load: '[^']+'|Unknown material '[^']+')", text)))
    crashes = [
        l.strip() for l in lines
        if re.search(r"Fatal signal|SIGSEGV|SIGABRT|EXIT\(|libwitness_android64F\.so\+0x", l)
    ]
    rss_lines = [l.strip() for l in lines if re.search(r"RSS|Pss|oom_score|OutOfMemory", l, re.IGNORECASE)]

    avg_fps = round(sum(s[1] for s in fps_samples) / len(fps_samples), 2) if fps_samples else None
    min_fps = round(min(s[1] for s in fps_samples), 2) if fps_samples else None
    max_fps = round(max(s[1] for s in fps_samples), 2) if fps_samples else None
    max_frame_ms = round(max(s[3] for s in fps_samples), 2) if fps_samples else None

    return {
        "log_file": str(log_path),
        "log_lines": len(lines),
        "last_stage": stages[-1] if stages else "none",
        "last_draw_counter": f"#{draws[-1]}" if draws else "none",
        "fps_windows": len(fps_samples),
        "avg_fps": avg_fps,
        "min_fps": min_fps,
        "max_fps": max_fps,
        "max_frame_ms": max_frame_ms,
        "spikes_gt80ms": spikes,
        "unique_asset_failures": len(asset_errs),
        "crash_or_exit_count": len(crashes),
        "last_crash_or_exit": crashes[-1] if crashes else None,
        "last_memory_line": rss_lines[-1] if rss_lines else None,
    }


def append_changelog(changelog_path: Path, entry: dict[str, object]) -> None:
    marker = "<!-- RECORDED_BUILDS_START -->"
    if changelog_path.is_file():
        content = changelog_path.read_text(encoding="utf-8")
    else:
        content = f"# Changelog — The Witness Android\n\n## Recorded Builds\n\n{marker}\n"

    m = entry.get("metrics") or {}
    fps_s = f"{m['avg_fps']} FPS (min {m['min_fps']}, max {m['max_fps']})" if m.get("avg_fps") is not None else "n/a"
    git = entry["git"]
    env_str = ", ".join(f"`{k}={v}`" for k, v in (entry.get("env") or {}).items()) or "default"
    apk = entry.get("apk") or {}
    apk_str = f"`{Path(apk['path']).name}` ({apk['size']:,} B, sha256 `{apk['sha256'][:12]}`)" if apk else "none"
    git_tag = entry.get("git_tag") or git.get("exact_tag") or "—"
    block = (
        f"### `{entry['tag']}` ({entry['timestamp_utc'][:10]})\n"
        f"- **Git:** `{git['commit']}` (`{git['branch']}`, tag `{git_tag}`, dirty={git['dirty']})\n"
        f"- **APK:** {apk_str}\n"
        f"- **Env:** {env_str}\n"
        f"- **Metrics:** {fps_s} | spikes>80ms={m.get('spikes_gt80ms', 'n/a')} | "
        f"asset_failures={m.get('unique_asset_failures', 'n/a')} | crashes/exits={m.get('crash_or_exit_count', 'n/a')}\n"
        f"- **Notes:** {entry.get('notes') or '—'}\n\n"
    )
    if marker in content:
        content = content.replace(marker, marker + "\n\n" + block.rstrip(), 1)
    else:
        content = content.rstrip() + f"\n\n## Recorded Builds\n\n{marker}\n\n{block}"
    changelog_path.write_text(content, encoding="utf-8", newline="\n")


def main() -> int:
    ap = argparse.ArgumentParser(description="Record build/test metrics to build_ledger.jsonl and CHANGELOG.md")
    ap.add_argument("--tag", required=True, help="Build tag, e.g. w222")
    ap.add_argument("--apk", type=Path, default=None, help="Signed APK path")
    ap.add_argument("--log", type=Path, default=None, help="Logcat/triage input file")
    ap.add_argument("--env", action="append", default=[], help="Env override KEY=VAL (repeatable)")
    ap.add_argument("--env-file", type=Path, default=None, help="Optional loop_env.txt to record")
    ap.add_argument("--notes", default="", help="Short summary of changes/observations")
    ap.add_argument("--git-tag", default="", help="Optional git tag name associated with this build")
    ap.add_argument("--create-tag", action="store_true", help="Create annotated git tag at HEAD for --git-tag/--tag")
    ap.add_argument("--ledger", type=Path, default=ROOT / "plans/build_ledger.jsonl")
    ap.add_argument("--changelog", type=Path, default=ROOT / "CHANGELOG.md")
    ap.add_argument("--dry-run", action="store_true", help="Print JSON record without writing files")
    args = ap.parse_args()

    env_map: dict[str, str] = {}
    if args.env_file and args.env_file.is_file():
        for line in args.env_file.read_text(encoding="utf-8", errors="ignore").splitlines():
            s = line.strip()
            if s and not s.startswith("#") and "=" in s:
                k, v = s.split("=", 1)
                env_map[k.strip()] = v.strip()
    for item in args.env:
        if "=" in item:
            k, v = item.split("=", 1)
            env_map[k.strip()] = v.strip()

    apk_info = None
    if args.apk and args.apk.is_file():
        apk_info = {
            "path": str(args.apk),
            "size": args.apk.stat().st_size,
            "sha256": witness_env.sha256_file(args.apk),
        }

    metrics = parse_log_metrics(args.log) if (args.log and args.log.is_file()) else None
    ginfo = git_info(ROOT)
    tag_name = args.git_tag or args.tag
    if args.create_tag and not args.dry_run:
        subprocess.check_call(["git", "-C", str(ROOT), "tag", "-a", tag_name, "-m", args.notes or f"Build {args.tag}"])
        ginfo["exact_tag"] = tag_name

    record = {
        "timestamp_utc": dt.datetime.now(dt.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "tag": args.tag,
        "git_tag": tag_name if args.create_tag or args.git_tag else ginfo.get("exact_tag") or "",
        "git": ginfo,
        "apk": apk_info,
        "env": env_map,
        "metrics": metrics,
        "notes": args.notes,
    }

    if args.dry_run:
        print(json.dumps(record, indent=2, ensure_ascii=False))
        return 0

    args.ledger.parent.mkdir(parents=True, exist_ok=True)
    with open(args.ledger, "a", encoding="utf-8", newline="\n") as f:
        f.write(json.dumps(record, ensure_ascii=False) + "\n")
    append_changelog(args.changelog, record)
    print(f"recorded {args.tag} -> {args.ledger} and {args.changelog}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
