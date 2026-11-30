#!/usr/bin/env python3
"""Patch TheWitnessDownloaderActivity.smali in classes.dex (w215+ launcher bypass).

Replaces TheWitnessDownloaderActivity.onCreate() so launch goes directly to
com.nvidia.thekla.witness.TheWitnessNativeActivity, removing the adware
Lru/lenovo/banner;->lenovo call (in androidp1 repacks) plus the NVIDIA
downloader/controller/OBB-size gate.

Requires apktool (APKTOOL env, PATH, ~/.local/bin/apktool, or apktool.jar).
Outputs the rebuilt classes.dex to --out-dex (or caches under prebuilt/dex/).
"""
from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import tempfile
import zipfile
from pathlib import Path

import witness_env

BYPASS_ONCREATE = """.method public onCreate(Landroid/os/Bundle;)V
    .locals 2

    invoke-super {p0, p1}, Lcom/nvidia/lightspeed/downloader/LightspeedDownloaderActivity;->onCreate(Landroid/os/Bundle;)V

    new-instance v0, Landroid/content/Intent;

    const-class v1, Lcom/nvidia/thekla/witness/TheWitnessNativeActivity;

    invoke-direct {v0, p0, v1}, Landroid/content/Intent;-><init>(Landroid/content/Context;Ljava/lang/Class;)V

    const/high16 v1, 0x14000000

    invoke-virtual {v0, v1}, Landroid/content/Intent;->setFlags(I)Landroid/content/Intent;

    invoke-virtual {p0, v0}, Lcom/nvidia/thekla/witness/TheWitnessDownloaderActivity;->startActivity(Landroid/content/Intent;)V

    invoke-virtual {p0}, Lcom/nvidia/thekla/witness/TheWitnessDownloaderActivity;->finish()V

    return-void
.end method"""


def find_apktool() -> list[str] | None:
    env_cmd = os.environ.get("APKTOOL") or os.environ.get("REA_APKTOOL_COMMAND")
    if env_cmd:
        p = Path(env_cmd).expanduser()
        if p.suffix.lower() == ".jar" and p.is_file():
            return [witness_env.find_java(), "-jar", str(p)]
        if p.is_file():
            return [str(p)]
    which = shutil.which("apktool")
    if which:
        return [which]
    home = Path.home()
    for cand in (
        home / ".local/bin/apktool",
        home / ".local/share/rea/android/apktool_3.0.3.jar",
        Path("C:/tools/rea-engines/apktool.jar"),
    ):
        if cand.is_file():
            if cand.suffix.lower() == ".jar":
                return [witness_env.find_java(), "-jar", str(cand)]
            return [str(cand)]
    return None


def build_patched_dex(src_apk: Path, out_dex: Path) -> Path:
    cmd = find_apktool()
    if not cmd:
        raise FileNotFoundError("apktool not found (set APKTOOL or install via env/setup-rea)")
    with tempfile.TemporaryDirectory(prefix="witness-dex-") as tmp:
        tmp_path = Path(tmp)
        dec_dir = tmp_path / "dec"
        rebuilt_apk = tmp_path / "rebuilt.apk"
        subprocess.check_call([*cmd, "d", "-f", "-r", "-o", str(dec_dir), str(src_apk)])
        smali = dec_dir / "smali/com/nvidia/thekla/witness/TheWitnessDownloaderActivity.smali"
        if not smali.is_file():
            raise FileNotFoundError(f"missing expected smali: {smali}")
        txt = smali.read_text(encoding="utf-8")
        pat = re.compile(r"\.method public onCreate\(Landroid/os/Bundle;\)V[\s\S]*?\.end method")
        new_txt, n = pat.subn(BYPASS_ONCREATE, txt, count=1)
        if n != 1:
            raise RuntimeError(f"unexpected onCreate match count={n} in {smali}")
        smali.write_text(new_txt, encoding="utf-8", newline="\n")
        subprocess.check_call([*cmd, "b", "-o", str(rebuilt_apk), str(dec_dir)])
        with zipfile.ZipFile(rebuilt_apk, "r") as z:
            dex_bytes = z.read("classes.dex")
        out_dex.parent.mkdir(parents=True, exist_ok=True)
        out_dex.write_bytes(dex_bytes)
        print(f"wrote patched classes.dex ({len(dex_bytes)} bytes) -> {out_dex}")
    return out_dex


def main() -> int:
    ap = argparse.ArgumentParser(description="Build w215+ patched classes.dex via apktool")
    ap.add_argument("--apk", type=Path, default=None, help="Input APK (default: auto-detect stock APK)")
    ap.add_argument("--out-dex", type=Path, default=None, help="Output classes.dex path")
    args = ap.parse_args()
    src = args.apk or witness_env.find_witness_apk()
    if not src or not src.is_file():
        raise SystemExit("base APK not found; pass --apk or set WITNESS_APK")
    out_dex = args.out_dex or (witness_env.prebuilt_dir() / "dex/classes.dex")
    build_patched_dex(src, out_dex)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
