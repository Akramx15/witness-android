#!/usr/bin/env python3
"""Fetch, extract, patch, and verify prebuilt native dependencies into <repo>/prebuilt/.

Populates (all gitignored under <repo>/prebuilt/):
  prebuilt/mesa/   - Mesa 25.0.7 Kopper/Zink (libgallium_dri.so, libEGL_mesa.so, libglxshim.so, libhardware.so)
  prebuilt/turnip/ - Banners-Turnip v27.0.0-20261115 (libvulkan_freedreno.so)
  prebuilt/fcl/    - FCL namespace bypass (libandroidnsbypass.so, liblinkerhook.so, libvkshim.so)
  prebuilt/ndk/    - NDK libc++_shared.so (required by libandroidnsbypass.so)

Verified upstream sources:
  - Banners-Turnip v27.0.0-20261115:
      https://github.com/The412Banner/Banners-Turnip/releases/download/v27.0.0-20261115/Turnip-v27.0.0-20261115.zip
      (extracted libvulkan_freedreno.so sha256: d724a751cc23bb86e6fa4f5913cdc1d68045c3b62b7fca037301352271f19d77)
  - Banners-Turnip v27.0.0-20261115-8G2-OneUI:
      https://github.com/The412Banner/Banners-Turnip/releases/download/v27.0.0-20261115/Turnip-v27.0.0-20261115-8G2-OneUI.zip
  - Mesa 25.0.7 Kopper/Zink (Swung0x48/mesa 25.0-kopper-android @ 0258c8e57c):
      https://github.com/LXK-98/zalith-voxy/releases/download/prebuilt-libs/kopper-zink-arm64-v8a.tar.gz
      (libgallium_dri.so orig sha256: 77b9ab03f0cc938474af08fb4783ca31e401ff9f6813e4f029dfa1a1cad8b864
       -> w215+ patched sha256:      1827e74807dab22a9b9dee1e8a4f38fdfcafad45dcf96cf87a7e3bb79f3eea77)
  - FCL (FoldCraftLauncher) arm64 libs:
      Extracted from FCL release APK or pulled from installed w221 APK on device.

usage:
  python3 scripts/fetch_prebuilts.py --status
  python3 scripts/fetch_prebuilts.py --from-device
  python3 scripts/fetch_prebuilts.py --from-remote [--turnip-variant standard|oneui] [--fcl-apk PATH]
  python3 scripts/fetch_prebuilts.py --from-local [--allow-mesa23-fallback]
"""
from __future__ import annotations

import argparse
import io
import shutil
import subprocess
import sys
import tarfile
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "src"))
import patch_bindless  # noqa: E402
import witness_env     # noqa: E402

TURNIP_URLS = {
    "standard": "https://github.com/The412Banner/Banners-Turnip/releases/download/v27.0.0-20261115/Turnip-v27.0.0-20261115.zip",
    "oneui": "https://github.com/The412Banner/Banners-Turnip/releases/download/v27.0.0-20261115/Turnip-v27.0.0-20261115-8G2-OneUI.zip",
}
TURNIP_STANDARD_SHA256 = "d724a751cc23bb86e6fa4f5913cdc1d68045c3b62b7fca037301352271f19d77"

MESA257_URL = "https://github.com/LXK-98/zalith-voxy/releases/download/prebuilt-libs/kopper-zink-arm64-v8a.tar.gz"
MESA23_AAR_URL = "https://raw.githubusercontent.com/FCL-Team/FoldCraftLauncher/main/FCL/libs/kopper-zink-release.aar"

KNOWN_SHA256 = {
    "libgallium_dri.so": {
        patch_bindless.ORIG_DRI_SHA256: "Mesa 25.0.7 Kopper/Zink (unpatched .orig)",
        patch_bindless.PATCHED_DRI_SHA256: "Mesa 25.0.7 Kopper/Zink (w215+ 75-hunk patched)",
        "585fbd021a1195465d1f42c2be8d8aa3b770bda4155d4c7dd16a9dac08f3fff0": "Mesa 23.0.4 legacy fallback",
    },
    "libvulkan_freedreno.so": {
        TURNIP_STANDARD_SHA256: "Banners-Turnip v27.0.0-20261115 (standard)",
    },
}

MESA_NAMES = ("libgallium_dri.so", "libEGL_mesa.so", "libglxshim.so", "libhardware.so")
MESA23_EXTRA = ("libglapi.so", "libzink_dri.so")
FCL_NAMES = ("libandroidnsbypass.so", "liblinkerhook.so", "libvkshim.so")


def _download(url: str, dest: Path) -> Path:
    dest.parent.mkdir(parents=True, exist_ok=True)
    print(f"downloading {url} -> {dest}")
    req = urllib.request.Request(url, headers={"User-Agent": "witness-android-fetch/1.0"})
    with urllib.request.urlopen(req, timeout=120) as resp, open(dest, "wb") as out:
        shutil.copyfileobj(resp, out)
    return dest


def _install_so(blob: bytes, dest: Path, label: str) -> None:
    ok, info = witness_env.verify_elf_aarch64(blob)
    if not ok:
        raise SystemExit(f"refusing invalid binary for {dest.name} ({label}): {info}")
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(blob)
    sha = witness_env.sha256_bytes(blob)
    print(f"  installed {dest} ({len(blob):,} B, sha256={sha[:16]}...) <- {label}")


def _extract_turnip_zip(blob: bytes, dest_dir: Path) -> None:
    with zipfile.ZipFile(io.BytesIO(blob), "r") as z:
        candidates = [
            n for n in z.namelist()
            if n.endswith(".so") and ("freedreno" in n.lower() or "vulkan" in n.lower())
        ]
        if not candidates:
            raise SystemExit(f"no Vulkan .so found inside Turnip archive: {z.namelist()}")
        # Prefer arm64 / vulkan.adreno.so / libvulkan_freedreno.so
        candidates.sort(key=lambda n: ("arm64" not in n.lower(), len(n)))
        picked = candidates[0]
        so_bytes = z.read(picked)
        _install_so(so_bytes, dest_dir / "turnip/libvulkan_freedreno.so", picked)


def _extract_mesa257_tar(blob: bytes, dest_dir: Path) -> None:
    with tarfile.open(fileobj=io.BytesIO(blob), mode="r:gz") as tf:
        for member in tf.getmembers():
            if not member.isfile():
                continue
            base = Path(member.name).name
            if base in MESA_NAMES or base == "libcutils.so":
                f = tf.extractfile(member)
                if f:
                    _install_so(f.read(), dest_dir / "mesa" / base, member.name)
    _apply_w221_mesa_patches(dest_dir / "mesa")


def _extract_fcl_archive(path: Path, dest_dir: Path) -> int:
    count = 0
    with zipfile.ZipFile(path, "r") as z:
        for info in z.infolist():
            fn = info.filename
            base = Path(fn).name
            if base in FCL_NAMES and ("arm64-v8a" in fn or "/lib/arm64" in fn or "/" not in fn):
                _install_so(z.read(fn), dest_dir / "fcl" / base, f"{path.name}:{fn}")
                count += 1
    return count


def _apply_w221_mesa_patches(mesa_dir: Path) -> None:
    dri = mesa_dir / "libgallium_dri.so"
    egl = mesa_dir / "libEGL_mesa.so"
    if dri.is_file():
        st = patch_bindless.patch_file(dri, patch_bindless.patch_gallium_dri_bytes, backup_orig=True)
        print(f"  patch libgallium_dri.so: {st}")
    if egl.is_file():
        st = patch_bindless.patch_file(egl, patch_bindless.patch_egl_mesa_bytes, backup_orig=True)
        print(f"  patch libEGL_mesa.so: {st}")


def populate_from_local(root: Path, dest_dir: Path, allow_mesa23: bool = False) -> None:
    # 1. NDK libc++_shared.so
    libcxx = witness_env.find_ndk_libcxx()
    if libcxx and libcxx.is_file():
        _install_so(libcxx.read_bytes(), dest_dir / "ndk/libc++_shared.so", str(libcxx))

    # 2. Local mesa257 / deps-mesa257 directory if present
    for cand in (root / "mesa257", root / "deps-mesa257"):
        if cand.is_dir():
            for name in MESA_NAMES:
                p = cand / name
                if p.is_file():
                    _install_so(p.read_bytes(), dest_dir / "mesa" / name, str(p))
            _apply_w221_mesa_patches(dest_dir / "mesa")
            break

    # 3. Local Banners-Turnip
    for cand in (root / "banners_20261115/libvulkan_freedreno.so", root / "banners/libvulkan_freedreno.so"):
        if cand.is_file():
            _install_so(cand.read_bytes(), dest_dir / "turnip/libvulkan_freedreno.so", str(cand))
            break

    # 4. Local FCL libs
    for cand in (root / "fcl/libs", root / "fcl"):
        if cand.is_dir():
            for fn in FCL_NAMES:
                fp = cand / fn
                if fp.is_file():
                    _install_so(fp.read_bytes(), dest_dir / "fcl" / fn, str(fp))

    # 5. Optional fallback: extract Mesa 23.0.4 from builds/w128-signed.apk or ~/kopper-zink-release.aar
    if allow_mesa23 and not (dest_dir / "mesa/libgallium_dri.so").is_file():
        for apk_cand in (root / "builds/w128-signed.apk", root / "builds/w127-signed.apk"):
            if apk_cand.is_file():
                with zipfile.ZipFile(apk_cand, "r") as z:
                    for name in (*MESA_NAMES, *MESA23_EXTRA):
                        entry = f"lib/arm64-v8a/{name}"
                        if entry in z.namelist():
                            _install_so(z.read(entry), dest_dir / "mesa" / name, f"{apk_cand.name}:{entry}")
                break
        if not (dest_dir / "mesa/libgallium_dri.so").is_file():
            for aar in (Path.home() / "kopper-zink-release.aar", Path.home() / "zalith-kopper.aar"):
                if aar.is_file():
                    with zipfile.ZipFile(aar, "r") as z:
                        for name in (*MESA_NAMES, *MESA23_EXTRA):
                            entry = f"jni/arm64-v8a/{name}"
                            if entry in z.namelist():
                                _install_so(z.read(entry), dest_dir / "mesa" / name, f"{aar.name}:{entry}")
                    break


def populate_from_device(dest_dir: Path) -> None:
    adb = witness_env.find_adb()
    if not adb:
        raise SystemExit("adb not found (set ADB or ANDROID_SDK)")
    pkg = "com.nvidia.thekla.witness"
    res = subprocess.run([adb, "shell", "pm", "path", pkg], capture_output=True, text=True)
    lines = [l.strip().removeprefix("package:") for l in res.stdout.splitlines() if l.strip().startswith("package:")]
    if not lines:
        raise SystemExit(f"{pkg} is not installed on connected device")
    base_apk = lines[0]
    tmp_apk = dest_dir / "_device_pulled.apk"
    dest_dir.mkdir(parents=True, exist_ok=True)
    print(f"pulling {base_apk} from device...")
    subprocess.check_call([adb, "pull", base_apk, str(tmp_apk)])
    try:
        with zipfile.ZipFile(tmp_apk, "r") as z:
            for name in MESA_NAMES:
                entry = f"lib/arm64-v8a/{name}"
                if entry in z.namelist():
                    _install_so(z.read(entry), dest_dir / "mesa" / name, f"device:{entry}")
            for name in FCL_NAMES:
                entry = f"lib/arm64-v8a/{name}"
                if entry in z.namelist():
                    _install_so(z.read(entry), dest_dir / "fcl" / name, f"device:{entry}")
            for entry, sub in (
                ("lib/arm64-v8a/libvulkan_freedreno.so", "turnip/libvulkan_freedreno.so"),
                ("lib/arm64-v8a/libc++_shared.so", "ndk/libc++_shared.so"),
                ("classes.dex", "dex/classes.dex"),
            ):
                if entry in z.namelist():
                    blob = z.read(entry)
                    if sub.endswith(".so"):
                        _install_so(blob, dest_dir / sub, f"device:{entry}")
                    else:
                        (dest_dir / sub).parent.mkdir(parents=True, exist_ok=True)
                        (dest_dir / sub).write_bytes(blob)
                        print(f"  installed {dest_dir / sub} ({len(blob):,} B) <- device:{entry}")
    finally:
        if tmp_apk.exists():
            tmp_apk.unlink()
    _apply_w221_mesa_patches(dest_dir / "mesa")


def print_status(root: Path, dest_dir: Path) -> int:
    print(f"Prebuilt root: {dest_dir}")
    checks = [
        ("mesa", "libgallium_dri.so", "Mesa 25.0.7 Zink/Kopper DRI (17,970,152 B w221)"),
        ("mesa", "libEGL_mesa.so", "Mesa 25.0.7 EGL frontend (597,440 B w221)"),
        ("mesa", "libglxshim.so", "Mesa GLX/GL symbol shim"),
        ("mesa", "libhardware.so", "Mesa Android hardware stub"),
        ("turnip", "libvulkan_freedreno.so", "Banners-Turnip v27.0.0-20261115 (8,382,168 B)"),
        ("fcl", "libandroidnsbypass.so", "FCL linker namespace bypass"),
        ("fcl", "liblinkerhook.so", "FCL sphal/android_dlopen_ext hook"),
        ("fcl", "libvkshim.so", "FCL Vulkan shim"),
        ("ndk", "libc++_shared.so", "NDK arm64 libc++_shared (required by nsbypass)"),
    ]
    missing = 0
    for sub, fname, role in checks:
        p = dest_dir / sub / fname
        if not p.is_file() and fname == "libc++_shared.so":
            ndk_cxx = witness_env.find_ndk_libcxx()
            if ndk_cxx and ndk_cxx.is_file():
                p = ndk_cxx
        if p.is_file():
            ok, einfo = witness_env.verify_elf_aarch64(p)
            sha = witness_env.sha256_file(p)
            tag = KNOWN_SHA256.get(fname, {}).get(sha, "")
            tag_s = f" [{tag}]" if tag else ""
            status = "OK" if ok else f"BAD({einfo})"
            print(f"  [OK] {sub}/{fname:24s} {p.stat().st_size:10,d} B  sha256={sha[:12]}  {status}{tag_s}")
        else:
            missing += 1
            print(f"  [--] {sub}/{fname:24s} MISSING  ({role})")
    stock = witness_env.find_witness_apk(root)
    print(f"Base APK: {stock if stock else 'MISSING (set WITNESS_APK)'}")
    ndk = witness_env.find_ndk()
    print(f"NDK:      {ndk if ndk else 'MISSING (set ANDROID_NDK)'}")
    return 1 if missing else 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Fetch and verify witness-android prebuilts")
    ap.add_argument("--dest", type=Path, default=None, help="Target prebuilt directory (default: <repo>/prebuilt)")
    ap.add_argument("--status", action="store_true", help="Report prebuilt availability and hashes")
    ap.add_argument("--verify", action="store_true", help="Exit non-zero if any required w221 prebuilt is missing")
    ap.add_argument("--from-local", action="store_true", help="Populate from local workspace/SDK/builds")
    ap.add_argument("--allow-mesa23-fallback", action="store_true", help="Allow extracting Mesa 23.0.4 from w128/AAR")
    ap.add_argument("--from-device", action="store_true", help="Pull w221 prebuilts from installed APK on ADB device")
    ap.add_argument("--from-remote", action="store_true", help="Download Turnip v27.0.0 + Mesa 25.0.7 from GitHub")
    ap.add_argument("--turnip-variant", choices=["standard", "oneui"], default="standard")
    ap.add_argument("--fcl-apk", type=Path, default=None, help="Extract FCL .so files from a local FCL APK")
    args = ap.parse_args()

    dest_dir = (args.dest or witness_env.prebuilt_dir(ROOT)).resolve()

    if args.from_local:
        populate_from_local(ROOT, dest_dir, allow_mesa23=args.allow_mesa23_fallback)
    if args.fcl_apk:
        if not args.fcl_apk.is_file():
            raise SystemExit(f"missing --fcl-apk: {args.fcl_apk}")
        _extract_fcl_archive(args.fcl_apk, dest_dir)
    if args.from_device:
        populate_from_device(dest_dir)
    if args.from_remote:
        dl = dest_dir / "_downloads"
        t_zip = _download(TURNIP_URLS[args.turnip_variant], dl / f"turnip-{args.turnip_variant}.zip")
        _extract_turnip_zip(t_zip.read_bytes(), dest_dir)
        m_tar = _download(MESA257_URL, dl / "kopper-zink-arm64-v8a.tar.gz")
        _extract_mesa257_tar(m_tar.read_bytes(), dest_dir)
        libcxx = witness_env.find_ndk_libcxx()
        if libcxx and libcxx.is_file():
            _install_so(libcxx.read_bytes(), dest_dir / "ndk/libc++_shared.so", str(libcxx))

    rc = print_status(ROOT, dest_dir)
    if args.verify:
        return rc
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
