#!/usr/bin/env python3
"""Build a minimal shim-only test APK: patched DT_NEEDED (libEGL.so -> libEGX.so) + stubs.

usage: build_shim_apk.py [SRC.apk] [OUT.apk]
Reads libnvsi.so / libEGX.so from BUILD_SHIM_DIR (<repo>/build-shim/) or cwd.
"""
from __future__ import annotations

import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import witness_env  # noqa: E402

WITNESS = "lib/arm64-v8a/libwitness_android64F.so"
NVSI = "lib/arm64-v8a/libnvsi.so"
SHIM_NAME = "libEGX.so"
SHIM_ENTRY = "lib/arm64-v8a/" + SHIM_NAME


def main() -> int:
    root = witness_env.repo_root()
    shim_dir = witness_env.build_shim_dir(root)
    src = Path(sys.argv[1]) if len(sys.argv) > 1 else witness_env.find_witness_apk(root)
    out = Path(sys.argv[2]) if len(sys.argv) > 2 else (witness_env.out_dir(root) / "shim-unsigned.apk")
    if not src or not src.is_file():
        raise SystemExit("base APK not found; pass SRC.apk or set WITNESS_APK")

    nvsi_path = (shim_dir / "libnvsi.so") if (shim_dir / "libnvsi.so").is_file() else Path("libnvsi.so")
    egx_path = (shim_dir / SHIM_NAME) if (shim_dir / SHIM_NAME).is_file() else Path(SHIM_NAME)

    out.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(src, "r") as zin, zipfile.ZipFile(out, "w") as zout:
        orig = zin.read(WITNESS)
        assert orig.count(b"libEGL.so\x00") == 1, orig.count(b"libEGL.so\x00")
        patched = orig.replace(b"libEGL.so\x00", b"libEGX.so\x00", 1)
        assert len(patched) == len(orig)

        swaps = {WITNESS: patched, NVSI: nvsi_path.read_bytes()}
        adds = {SHIM_ENTRY: egx_path.read_bytes()}
        for info in zin.infolist():
            if info.filename.startswith("META-INF/"):
                continue
            data = swaps.get(info.filename)
            if data is None:
                data = zin.read(info.filename)
            zi = zipfile.ZipInfo(info.filename, info.date_time)
            zi.compress_type = zipfile.ZIP_STORED if info.filename.endswith(".so") else info.compress_type
            zi.external_attr = info.external_attr
            zout.writestr(zi, data)
            if info.filename == WITNESS:
                for name, d in adds.items():
                    azi = zipfile.ZipInfo(name, info.date_time)
                    azi.compress_type = zipfile.ZIP_STORED
                    azi.external_attr = info.external_attr
                    zout.writestr(azi, d)
        print(f"wrote {out} ({out.stat().st_size:,} bytes, {len(zin.infolist()) + len(adds)} entries)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
