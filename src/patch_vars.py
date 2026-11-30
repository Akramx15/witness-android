#!/usr/bin/env python3
"""Rewrite assets/data/android.variables to the w215 (w_testB2) baseline.

Upgrades from the pre-w127 8-key prototype to the 28-setting w215 profile used
in w215-w221 (CRLF line endings, ZIP_DEFLATED, strips stale META-INF and keeps
all .so entries ZIP_STORED for Android 16 page alignment).

usage:
  python3 patch_vars.py IN.apk OUT.apk [--no-sign]
  python3 patch_vars.py --emit-file OUT.variables
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import witness_env  # noqa: E402

TARGET = "assets/data/android.variables"

W215_ANDROID_VARIABLES = (
    "# Warning!\r\n"
    "# this file is copied from the \"run_tree\\data\"\r\n"
    ":/controls\r\n"
    "gamepad_forward_deadzone 0.2\r\n"
    "gamepad_strafe_deadzone 0.3\r\n"
    "\r\n"
    "#:/lightmap\r\n"
    "#use_bc3_rgbm true\r\n"
    "\r\n"
    ":/misc\r\n"
    "exported_build true\r\n"
    "enable_autosave true\r\n"
    "enable_streamsave false\r\n"
    "player_dz_dframe_for_smoothing 0.3\r\n"
    "\r\n"
    "#:/dev\r\n"
    "#profiling false\r\n"
    "\r\n"
    ":/render\r\n"
    "disable_developer_shaders true\r\n"
    "debug_shadow_maps false\r\n"
    "fast_shader_reload false\r\n"
    "\r\n"
    ":/display\r\n"
    "vsync false\r\n"
    "\r\n"
    "# settings for android\r\n"
    ":/render/Shield_ATV\r\n"
    "render_width 1280\r\n"
    "render_height 720\r\n"
    "low_res_reflections true\r\n"
    "shadow_quality 2\r\n"
    "sun_shadow_resolution 256\r\n"
    "point_shadow_resolution 128\r\n"
    "antialias_panel_rendering true\r\n"
    "panel_fade_begin 10.0\r\n"
    "panel_fade_end 22.0\r\n"
    "foam_buffer_size_divisor_w 2\r\n"
    "foam_buffer_size_divisor_h 2\r\n"
    "do_foam_buffer false\r\n"
    "do_foam_decals false\r\n"
    "eppps_scale 0.5\r\n"
    "mipmap_filter_quality 0\r\n"
    "skip_mipmaps 0\r\n"
    "aa_mode 0\r\n"
    "msaa_sample_count 1\r\n"
    "msaa_coverage false\r\n"
    "cluster_distance 28\r\n"
    "lod_distance 26\r\n"
    "detail_fade_begin 18\r\n"
    "detail_fade_end 38\r\n"
    "grass_detail 0.65\r\n"
    "grass_fade_begin 12\r\n"
    "grass_fade_end 28\r\n"
    "water_lod_scale 1\r\n"
    "shader_quality 2\r\n"
    "panel_render_width 512\r\n"
).encode("latin-1")


def patch_apk_vars(src: Path, out: Path, sign: bool = True) -> None:
    out.parent.mkdir(parents=True, exist_ok=True)
    raw_out = out.with_suffix(".raw.apk") if sign else out
    with zipfile.ZipFile(src, "r") as zin, zipfile.ZipFile(raw_out, "w") as zout:
        for item in zin.infolist():
            if item.filename.startswith("META-INF/"):
                continue
            ni = zipfile.ZipInfo(item.filename, date_time=item.date_time)
            ni.external_attr = item.external_attr
            if item.filename == TARGET:
                data = W215_ANDROID_VARIABLES
                ni.compress_type = zipfile.ZIP_DEFLATED
            else:
                data = zin.read(item.filename)
                ni.compress_type = (
                    zipfile.ZIP_STORED
                    if item.filename.endswith(".so") or item.compress_type == zipfile.ZIP_STORED
                    else zipfile.ZIP_DEFLATED
                )
            zout.writestr(ni, data)
    print(f"patched {TARGET} ({len(W215_ANDROID_VARIABLES)} bytes, w215 profile) -> {raw_out}")
    if sign:
        sign_sh = witness_env.repo_root() / "src/tools/sign.sh"
        bash = "bash" if not witness_env.is_windows() else (
            "C:/Program Files/Git/bin/bash.exe" if Path("C:/Program Files/Git/bin/bash.exe").is_file() else "bash"
        )
        try:
            subprocess.check_call([bash, str(sign_sh), str(raw_out), str(out)])
        finally:
            if raw_out.exists() and raw_out != out:
                raw_out.unlink()


def main() -> int:
    ap = argparse.ArgumentParser(description="Apply w215 android.variables settings")
    ap.add_argument("src", nargs="?", type=Path, help="Input APK")
    ap.add_argument("out", nargs="?", type=Path, help="Output APK")
    ap.add_argument("--no-sign", action="store_true", help="Write unsigned APK without calling sign.sh")
    ap.add_argument("--emit-file", type=Path, help="Write raw android.variables file instead of patching APK")
    args = ap.parse_args()
    if args.emit_file:
        args.emit_file.parent.mkdir(parents=True, exist_ok=True)
        args.emit_file.write_bytes(W215_ANDROID_VARIABLES)
        print(f"wrote {args.emit_file} ({len(W215_ANDROID_VARIABLES)} bytes)")
        return 0
    if not args.src or not args.out:
        ap.error("provide IN.apk OUT.apk or --emit-file PATH")
    patch_apk_vars(args.src, args.out, sign=not args.no_sign)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
