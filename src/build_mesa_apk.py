#!/usr/bin/env python3
"""Build an experimental Mesa 26.3 Freedreno-in-APK test build (non-Kopper track).

- renames Mesa's libEGL/libGLESv2 to libEGX/libGLESvX (Android reserves the real names)
- patches libwitness_android64F.so DT_NEEDED (.dynstr only) to point at those names
- ships the gallium driver + drm + zlib + libc++_shared + libhardware + libnvsi

usage: python3 build_mesa_apk.py [SRC.apk] [OUT.apk]
"""
from __future__ import annotations

import os
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import witness_env  # noqa: E402


def patch_soname(blob: bytes, old: bytes, new: bytes) -> bytes:
    assert len(old) == len(new)
    pat = old + b"\x00"
    assert blob.count(pat) >= 1, (old, blob.count(pat))
    return blob.replace(pat, new + b"\x00")


def main() -> int:
    root = witness_env.repo_root()
    shim_dir = witness_env.build_shim_dir(root)
    src = Path(sys.argv[1]) if len(sys.argv) > 1 else witness_env.find_witness_apk(root)
    out = Path(sys.argv[2]) if len(sys.argv) > 2 else (witness_env.out_dir(root) / "mesa263-unsigned.apk")
    if not src or not src.is_file():
        raise SystemExit("base APK not found; pass SRC.apk or set WITNESS_APK")

    lib_dir = "lib/arm64-v8a/"
    witness = lib_dir + "libwitness_android64F.so"
    libcxx = witness_env.find_ndk_libcxx() or (witness_env.prebuilt_dir(root) / "ndk/libc++_shared.so")
    hw = (shim_dir / "libhardware.so") if (shim_dir / "libhardware.so").is_file() else (root / "libhardware.so")
    nvsi = (shim_dir / "libnvsi.so") if (shim_dir / "libnvsi.so").is_file() else (root / "libnvsi.so")

    renames = [
        (root / "build-mesa/src/egl/libEGL.so", "libEGX.so", b"libEGL.so", b"libEGX.so"),
        (root / "build-mesa/src/mesa/glapi/es2api/libGLESv2.so", "libGLESvX.so", b"libGLESv2.so", b"libGLESvX.so"),
    ]
    ship = [
        (root / "build-mesa/src/gallium/targets/dri/libgallium_dri.so", "libgallium_dri.so"),
        (root / "build-drm/libdrm.so", "libdrm.so"),
        (root / "build-drm/freedreno/libdrm_freedreno.so", "libdrm_freedreno.so"),
        (root / "build-zlib/libz.so", "libz.so"),
        (Path(os.environ.get("LIBCXX_PATH") or libcxx), "libc++_shared.so"),
        (hw, "libhardware.so"),
        (nvsi, "libnvsi.so"),
    ]

    extras: dict[str, bytes] = {}
    for spath, name, old, new in renames:
        blob = patch_soname(spath.read_bytes(), old, new)
        extras[lib_dir + name] = blob
        print(f"  {name} <- {spath.name} ({len(blob):,} bytes, soname {new.decode()})")
    for spath, name in ship:
        extras[lib_dir + name] = spath.read_bytes()
        print(f"  {name} ({spath.stat().st_size:,} bytes)")

    out.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(src, "r") as zin, zipfile.ZipFile(out, "w") as zout:
        orig = zin.read(witness)
        patched = orig
        for old, new in ((b"libEGL.so", b"libEGX.so"), (b"libGLESv3.so", b"libGLESvX.so")):
            pat = old + b"\x00"
            assert patched.count(pat) >= 1, (old, patched.count(pat))
            patched = patched.replace(pat, new + b"\x00", 1)
        assert len(patched) == len(orig)

        written: set[str] = set()
        for info in zin.infolist():
            fn = info.filename
            if fn.startswith("META-INF/") or fn in written or fn in extras:
                continue
            written.add(fn)
            zi = zipfile.ZipInfo(fn, info.date_time)
            zi.external_attr = info.external_attr
            if fn == witness:
                zi.compress_type = zipfile.ZIP_STORED
                zout.writestr(zi, patched)
                for name, blob in extras.items():
                    written.add(name)
                    ezi = zipfile.ZipInfo(name, info.date_time)
                    ezi.compress_type = zipfile.ZIP_STORED
                    ezi.external_attr = info.external_attr
                    zout.writestr(ezi, blob)
            else:
                zi.compress_type = zipfile.ZIP_STORED if fn.endswith(".so") else info.compress_type
                zout.writestr(zi, zin.read(fn))

    print(f"wrote {out} ({out.stat().st_size:,} bytes)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
