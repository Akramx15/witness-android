#!/usr/bin/env python3
"""Cross-platform path, SDK/NDK, prebuilt, and ELF discovery for witness-android.

Works on Windows (native Python or Git-Bash) and Fedora/Linux without hardcoded
user directories. Every lookup honors explicit environment variable overrides
first and falls back to repository-relative paths and standard SDK locations.
"""
from __future__ import annotations

import hashlib
import os
import platform
import re
import shutil
import struct
import subprocess
from pathlib import Path
from typing import Iterable, Optional


def is_windows() -> bool:
    return os.name == "nt" or platform.system().lower().startswith("windows")


def repo_root() -> Path:
    override = os.environ.get("WITNESS_REPO_ROOT")
    if override:
        return Path(override).expanduser().resolve()
    return Path(__file__).resolve().parent.parent


def prebuilt_dir(root: Optional[Path] = None) -> Path:
    root = root or repo_root()
    return Path(os.environ.get("WITNESS_PREBUILT_DIR") or (root / "prebuilt")).expanduser().resolve()


def build_shim_dir(root: Optional[Path] = None) -> Path:
    root = root or repo_root()
    return Path(os.environ.get("BUILD_SHIM_DIR") or (root / "build-shim")).expanduser().resolve()


def out_dir(root: Optional[Path] = None) -> Path:
    root = root or repo_root()
    return Path(os.environ.get("OUT_DIR") or (root / "out")).expanduser().resolve()


def _ver_key(name: str) -> tuple[int, ...]:
    nums = [int(x) for x in re.findall(r"\d+", name)]
    return tuple(nums) if nums else (0,)


def _first_existing(paths: Iterable[Path]) -> Optional[Path]:
    for p in paths:
        if p and p.exists():
            return p
    return None


def find_android_sdk() -> Optional[Path]:
    for var in ("ANDROID_SDK", "ANDROID_SDK_ROOT", "ANDROID_HOME"):
        val = os.environ.get(var)
        if val and Path(val).expanduser().is_dir():
            return Path(val).expanduser().resolve()
    home = Path.home()
    candidates = [
        home / "AppData/Local/Android/Sdk",
        home / "Android/Sdk",
        home / "Android",
        Path("/opt/android-sdk"),
        Path("/usr/local/android-sdk"),
    ]
    return _first_existing(p for p in candidates if p.is_dir())


def find_build_tools(sdk: Optional[Path] = None) -> Optional[Path]:
    override = os.environ.get("BUILD_TOOLS")
    if override and Path(override).expanduser().is_dir():
        return Path(override).expanduser().resolve()
    sdk = sdk or find_android_sdk()
    if sdk and (sdk / "build-tools").is_dir():
        dirs = [d for d in (sdk / "build-tools").iterdir() if d.is_dir()]
        if dirs:
            dirs.sort(key=lambda d: _ver_key(d.name), reverse=True)
            return dirs[0].resolve()
    return None


def find_ndk() -> Optional[Path]:
    for var in ("ANDROID_NDK", "ANDROID_NDK_HOME", "ANDROID_NDK_ROOT", "NDK_HOME"):
        val = os.environ.get(var)
        if val:
            p = Path(val).expanduser()
            # Accept either NDK root or .../toolchains/llvm/prebuilt/<host>/bin
            if (p / "toolchains/llvm/prebuilt").is_dir():
                return p.resolve()
            if p.name == "bin" and p.parent.parent.parent.parent.name == "llvm":
                return p.parents[4].resolve()
    sdk = find_android_sdk()
    roots: list[Path] = []
    if sdk and (sdk / "ndk").is_dir():
        roots.extend(d for d in (sdk / "ndk").iterdir() if d.is_dir())
    home = Path.home()
    for base in (
        home / "Android/Sdk/ndk",
        home / "AppData/Local/Android/Sdk/ndk",
        Path("/opt"),
        home / ".cache/bs1451-tools",
    ):
        if base.is_dir():
            for d in base.iterdir():
                if d.is_dir() and "ndk" in d.name.lower() and (d / "toolchains/llvm/prebuilt").is_dir():
                    roots.append(d)
    if roots:
        roots.sort(key=lambda d: _ver_key(d.name), reverse=True)
        return roots[0].resolve()
    return None


def ndk_host_prebuilt(ndk: Optional[Path] = None) -> Optional[Path]:
    ndk = ndk or find_ndk()
    if not ndk:
        return None
    pre = ndk / "toolchains/llvm/prebuilt"
    if not pre.is_dir():
        return None
    preferred = ["windows-x86_64", "linux-x86_64", "darwin-x86_64", "darwin-arm64"] if is_windows() else [
        "linux-x86_64", "linux-aarch64", "darwin-arm64", "darwin-x86_64"
    ]
    for name in preferred:
        p = pre / name
        if p.is_dir():
            return p.resolve()
    subs = [d for d in pre.iterdir() if d.is_dir()]
    return subs[0].resolve() if subs else None


def find_ndk_bin(tool_stem: str, ndk: Optional[Path] = None) -> Optional[Path]:
    pre = ndk_host_prebuilt(ndk)
    if not pre:
        return None
    b = pre / "bin"
    exts = (".exe", ".cmd", "") if is_windows() else ("", ".sh")
    for ext in exts:
        cand = b / f"{tool_stem}{ext}"
        if cand.is_file():
            return cand
    return None


def find_ndk_libcxx(ndk: Optional[Path] = None) -> Optional[Path]:
    pre = ndk_host_prebuilt(ndk)
    if not pre:
        return None
    candidates = [
        pre / "sysroot/usr/lib/aarch64-linux-android/libc++_shared.so",
        (ndk or find_ndk()) / "sources/cxx-stl/llvm-libc++/libs/arm64-v8a/libc++_shared.so",
    ]
    return _first_existing(candidates)


def find_adb() -> Optional[str]:
    override = os.environ.get("ADB")
    if override and Path(override).expanduser().exists():
        return str(Path(override).expanduser().resolve())
    found = shutil.which("adb")
    if found:
        return found
    sdk = find_android_sdk()
    if sdk:
        name = "adb.exe" if is_windows() else "adb"
        cand = sdk / "platform-tools" / name
        if cand.is_file():
            return str(cand)
    return None


def find_java() -> str:
    found = shutil.which("java")
    if found:
        return found
    jhome = os.environ.get("JAVA_HOME")
    if jhome:
        name = "java.exe" if is_windows() else "java"
        cand = Path(jhome) / "bin" / name
        if cand.is_file():
            return str(cand)
    for base in (Path("C:/Program Files/Eclipse Adoptium"), Path("/usr/lib/jvm")):
        if base.is_dir():
            for sub in sorted(base.iterdir(), reverse=True):
                cand = sub / "bin" / ("java.exe" if is_windows() else "java")
                if cand.is_file():
                    return str(cand)
    return "java"


def find_zipalign(bt: Optional[Path] = None) -> list[str]:
    override = os.environ.get("ZIPALIGN")
    if override and Path(override).expanduser().is_file():
        return [str(Path(override).expanduser().resolve())]
    found = shutil.which("zipalign")
    if found:
        return [found]
    bt = bt or find_build_tools()
    if bt:
        for name in ("zipalign.exe", "zipalign"):
            cand = bt / name
            if cand.is_file():
                return [str(cand)]
    raise FileNotFoundError("zipalign not found (set BUILD_TOOLS, ANDROID_SDK, or ZIPALIGN)")


def find_apksigner(bt: Optional[Path] = None) -> list[str]:
    override = os.environ.get("APKSIGNER")
    if override:
        p = Path(override).expanduser()
        if p.suffix.lower() == ".jar" and p.is_file():
            return [find_java(), "-jar", str(p.resolve())]
        if p.is_file():
            return [str(p.resolve())]
    found = shutil.which("apksigner")
    if found:
        return [found]
    bt = bt or find_build_tools()
    if bt:
        names = ("apksigner.bat", "apksigner.exe", "apksigner") if is_windows() else ("apksigner",)
        for name in names:
            cand = bt / name
            if cand.is_file():
                return [str(cand)]
        jar = bt / "lib/apksigner.jar"
        if jar.is_file():
            return [find_java(), "-jar", str(jar)]
    raise FileNotFoundError("apksigner not found (set BUILD_TOOLS, ANDROID_SDK, or APKSIGNER)")


def find_witness_apk(root: Optional[Path] = None) -> Optional[Path]:
    root = root or repo_root()
    override = os.environ.get("WITNESS_APK")
    if override:
        p = Path(override).expanduser()
        if p.is_file():
            return p.resolve()
    home = Path.home()
    pre = prebuilt_dir(root)
    candidates = [
        pre / "stock/The Witness.apk",
        pre / "stock/the-witness-v62-full-www.androidp1.com.apk",
        home / "Downloads/the witness from archive/The Witness.apk",
        home / "Downloads/Compressed/the-witness-v62-full-www.androidp1.com.apk",
        root / "stock/The Witness.apk",
    ]
    found = _first_existing(candidates)
    if found:
        return found
    for folder in (pre / "stock", home / "Downloads", home / "Downloads/Compressed"):
        if folder.is_dir():
            for apk in sorted(folder.glob("*.apk")):
                if "witness" in apk.name.lower():
                    return apk.resolve()
    return None


def find_mesa_dir(root: Optional[Path] = None) -> Optional[Path]:
    root = root or repo_root()
    for val in (os.environ.get("MESA_DIR"),):
        if val and Path(val).expanduser().is_dir():
            return Path(val).expanduser().resolve()
    pre = prebuilt_dir(root)
    candidates = [
        pre / "mesa",
        root / "mesa257",
        root / "deps-mesa257",
    ]
    return _first_existing(p for p in candidates if p.is_dir())


def find_turnip_lib(root: Optional[Path] = None) -> Optional[Path]:
    root = root or repo_root()
    val = os.environ.get("TURNIP_LIB")
    if val:
        p = Path(val).expanduser()
        if p.is_file():
            return p.resolve()
        if p.is_dir() and (p / "libvulkan_freedreno.so").is_file():
            return (p / "libvulkan_freedreno.so").resolve()
    pre = prebuilt_dir(root)
    return _first_existing([
        pre / "turnip/libvulkan_freedreno.so",
        root / "banners_20261115/libvulkan_freedreno.so",
    ])


def find_fcl_dir(root: Optional[Path] = None) -> Optional[Path]:
    root = root or repo_root()
    val = os.environ.get("FCL_DIR")
    if val and Path(val).expanduser().is_dir():
        return Path(val).expanduser().resolve()
    pre = prebuilt_dir(root)
    return _first_existing(p for p in (pre / "fcl", root / "fcl/libs", root / "fcl") if p.is_dir())


def find_keystore(root: Optional[Path] = None) -> Path:
    root = root or repo_root()
    val = os.environ.get("WITNESS_KEYSTORE")
    if val:
        return Path(val).expanduser().resolve()
    legacy = root / "tools/keys/witnesstest.keystore"
    if legacy.is_file():
        return legacy
    return out_dir(root) / "witnesstest.keystore"


def ensure_keystore(root: Optional[Path] = None, alias: str = "witnesstest", password: str = "android") -> Path:
    ks = find_keystore(root)
    if ks.is_file():
        return ks
    ks.parent.mkdir(parents=True, exist_ok=True)
    keytool = shutil.which("keytool")
    if not keytool:
        java_bin = Path(find_java()).parent
        cand = java_bin / ("keytool.exe" if is_windows() else "keytool")
        if cand.is_file():
            keytool = str(cand)
    if not keytool:
        raise FileNotFoundError("keytool not found; install JDK or set JAVA_HOME")
    subprocess.check_call([
        keytool, "-genkeypair",
        "-keystore", str(ks),
        "-storepass", password,
        "-keypass", password,
        "-alias", alias,
        "-keyalg", "RSA",
        "-keysize", "2048",
        "-validity", "10000",
        "-dname", "CN=Witness Test, O=Local, C=US",
    ])
    return ks


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def verify_elf_aarch64(blob_or_path: bytes | Path) -> tuple[bool, str]:
    """Verify ELF64 little-endian AArch64 shared object header."""
    if isinstance(blob_or_path, (Path, str)):
        with open(blob_or_path, "rb") as f:
            hdr = f.read(20)
    else:
        hdr = blob_or_path[:20]
    if len(hdr) < 20 or hdr[:4] != b"\x7fELF":
        return False, "not an ELF file"
    ei_class = hdr[4]
    ei_data = hdr[5]
    e_type, e_machine = struct.unpack_from("<HH", hdr, 16)
    if ei_class != 2:
        return False, f"unexpected ELF class {ei_class} (expected 64-bit)"
    if ei_data != 1:
        return False, f"unexpected ELF endianness {ei_data}"
    if e_machine != 183:
        return False, f"unexpected ELF machine {e_machine} (expected EM_AARCH64=183)"
    return True, f"ELF64 aarch64 type={e_type}"
