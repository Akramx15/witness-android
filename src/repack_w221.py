#!/usr/bin/env python3
"""Fast incremental APK repacker for w216-w221 builds.

Replaces one or more entries inside an existing Witness APK (stripping old
META-INF/*, preserving ZIP_STORED page alignment on all .so files), runs
zipalign (-p -f 4), and signs with the local dev keystore.

usage:
  python3 repack_w221.py [--base IN.apk] [--out OUT.apk] [--no-sign] zip_path=local_path ...
"""
from __future__ import annotations

import argparse
import subprocess
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import witness_env  # noqa: E402


def default_base_apk(root: Path) -> Path | None:
    out_d = witness_env.out_dir(root)
    for name in ("w221-signed.apk", "w220-signed.apk", "w219-signed.apk", "w215-signed.apk"):
        p = out_d / name
        if p.is_file():
            return p
    for p in (root / "builds/w128-signed.apk", root / "builds/w127-signed.apk"):
        if p.is_file():
            return p
    return witness_env.find_witness_apk(root)


def main() -> int:
    root = witness_env.repo_root()
    default_base = default_base_apk(root)

    ap = argparse.ArgumentParser(description="Incremental portable Witness APK repacker")
    ap.add_argument("--base", type=Path, default=default_base, help="Base APK to clone/update")
    ap.add_argument("--out", type=Path, default=witness_env.out_dir(root) / "w221-signed.apk", help="Signed output APK")
    ap.add_argument("--no-sign", action="store_true", help="Skip zipalign + apksigner")
    ap.add_argument("replacements", nargs="*", help="zip_path=local_path entries to replace/add")
    args = ap.parse_args()

    if not args.base or not args.base.is_file():
        raise SystemExit("repack_w221: --base APK not found (pass --base PATH)")

    reps: dict[str, Path] = {}
    for spec in args.replacements:
        if "=" not in spec:
            raise SystemExit(f"invalid replacement '{spec}', expected zip_path=local_path")
        zpath, lpath = spec.split("=", 1)
        p = Path(lpath).expanduser()
        if not p.is_file():
            raise SystemExit(f"missing local file for {zpath}: {p}")
        reps[zpath] = p

    args.out.parent.mkdir(parents=True, exist_ok=True)
    raw_apk = args.out.with_suffix(".raw.apk")
    aligned_apk = args.out.with_suffix(".aligned.apk")

    try:
        written = set()
        with zipfile.ZipFile(args.base, "r") as zin, zipfile.ZipFile(raw_apk, "w") as zout:
            sample_dt = (2026, 11, 16, 0, 0, 0)
            for info in zin.infolist():
                if info.filename.startswith("META-INF/"):
                    continue
                sample_dt = info.date_time
                ni = zipfile.ZipInfo(info.filename, date_time=info.date_time)
                ni.external_attr = info.external_attr
                ni.compress_type = (
                    zipfile.ZIP_STORED
                    if info.filename.endswith(".so") or info.compress_type == zipfile.ZIP_STORED
                    else zipfile.ZIP_DEFLATED
                )
                data = reps[info.filename].read_bytes() if info.filename in reps else zin.read(info.filename)
                zout.writestr(ni, data)
                written.add(info.filename)

            for zpath, lpath in reps.items():
                if zpath in written:
                    continue
                ni = zipfile.ZipInfo(zpath, date_time=sample_dt)
                ni.external_attr = 0o100644 << 16
                ni.compress_type = zipfile.ZIP_STORED if zpath.endswith(".so") else zipfile.ZIP_DEFLATED
                zout.writestr(ni, lpath.read_bytes())
                written.add(zpath)

        if args.no_sign:
            raw_apk.replace(args.out)
            print(f"wrote unsigned {args.out} ({args.out.stat().st_size:,} B)")
            return 0

        zipalign_cmd = witness_env.find_zipalign()
        apksigner_cmd = witness_env.find_apksigner()
        ks = witness_env.ensure_keystore(root)

        subprocess.check_call([*zipalign_cmd, "-p", "-f", "4", str(raw_apk), str(aligned_apk)])
        subprocess.check_call([
            *apksigner_cmd, "sign",
            "--ks", str(ks),
            "--ks-key-alias", "witnesstest",
            "--ks-pass", "pass:android",
            "--key-pass", "pass:android",
            "--out", str(args.out),
            str(aligned_apk),
        ])
        print(f"wrote signed {args.out} ({args.out.stat().st_size:,} B, {len(written)} entries)")
    finally:
        for tmp in (raw_apk, aligned_apk):
            if tmp.exists():
                tmp.unlink()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
