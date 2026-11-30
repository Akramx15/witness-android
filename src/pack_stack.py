#!/usr/bin/env python3
"""Package the native stack into the Witness APK (w221 full pipeline).

Patches libwitness_android64F.so cleanly:
- .dynstr DT_NEEDED rewrites only (libEGL.so -> libEGX.so, libGLESv3.so -> libGLESvX.so)
  without mutating .rodata fallback strings.
- Audio crash mutes (Sound_Handler::count_buffered_bytes, Sound_Player::update_from_async_thread).
- Optional ad-hoc vaddr patches (PATCH_VADDR/PATCH_BYTES, PATCH_EXTRA, NOP_EXITS).

Bundles:
- Built shims from <repo>/build-shim/ (libEGX.so, libGLESvX.so, libcutils.so, libnvsi.so, libhardware.so)
- Mesa 25.0.7 Kopper/Zink (with w215/w217 binary patches applied idempotently) or Mesa 23.0.4 fallback
- Banners-Turnip libvulkan_freedreno.so + FCL namespace bypass (libandroidnsbypass/liblinkerhook/libvkshim)
- NDK libc++_shared.so (required by libandroidnsbypass.so)
- w215 w_testB2 assets/data/android.variables + optional patched classes.dex

usage:
  python3 pack_stack.py [SRC.apk] [OUT.apk] [--keep-gles] [--no-vars] [--no-audio-mute]
                        [--patch-dex] [--allow-partial] [--mode auto|w221|w127]
"""
from __future__ import annotations

import argparse
import os
import struct
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import patch_bindless  # noqa: E402
import patch_dex       # noqa: E402
import patch_vars      # noqa: E402
import witness_env     # noqa: E402

LIB_DIR = "lib/arm64-v8a/"
WITNESS_ENTRY = LIB_DIR + "libwitness_android64F.so"
NUL = b"\x00"


def _elf64_load_segments(blob: bytes) -> list[tuple[int, int, int]]:
    phoff = struct.unpack_from("<Q", blob, 0x20)[0]
    phes, phnum = struct.unpack_from("<HH", blob, 0x36)
    segs = []
    for i in range(phnum):
        o = phoff + i * phes
        if struct.unpack_from("<I", blob, o)[0] != 1:  # PT_LOAD
            continue
        p_off, p_va, _, p_fsz = struct.unpack_from("<QQQQ", blob, o + 8)
        segs.append((p_off, p_va, p_fsz))
    return segs


def _vaddr_to_off(segs: list[tuple[int, int, int]], vaddr: int) -> int:
    for p_off, p_va, p_fsz in segs:
        if p_va <= vaddr < p_va + p_fsz:
            return p_off + (vaddr - p_va)
    raise SystemExit(f"vaddr {vaddr:#x} not mapped in ELF PT_LOAD")


def _off_to_vaddr(segs: list[tuple[int, int, int]], off: int) -> int | None:
    for p_off, p_va, p_fsz in segs:
        if p_off <= off < p_off + p_fsz:
            return p_va + (off - p_off)
    return None


def _dynstr_span(blob: bytes) -> tuple[int, int]:
    """Locate ELF64 .dynstr section (fallback: DT_STRTAB..DT_STRSZ)."""
    shoff = struct.unpack_from("<Q", blob, 0x28)[0]
    shes, shnum, shstrndx = struct.unpack_from("<HHH", blob, 0x3A)
    if shoff and shnum and shstrndx < shnum:
        shstr_off, shstr_sz = struct.unpack_from("<QQ", blob, shoff + shstrndx * shes + 0x18)
        shstr = blob[shstr_off : shstr_off + shstr_sz]
        for i in range(shnum):
            ent = shoff + i * shes
            sh_name, sh_type = struct.unpack_from("<II", blob, ent)
            if sh_type == 3:  # SHT_STRTAB
                end = shstr.find(b"\x00", sh_name)
                name = shstr[sh_name : (end if end >= 0 else None)]
                if name == b".dynstr":
                    off, sz = struct.unpack_from("<QQ", blob, ent + 0x18)
                    return off, off + sz
    raise SystemExit("could not locate .dynstr in ELF64 binary")


def _replace_in_dynstr(buf: bytearray, old_s: bytes, new_s: bytes) -> int:
    assert len(old_s) == len(new_s)
    start, end = _dynstr_span(bytes(buf))
    pat = old_s + NUL
    rep = new_s + NUL
    idx = bytes(buf).find(pat, start, end)
    if idx < 0:
        if bytes(buf).find(rep, start, end) >= 0:
            return -1
        raise SystemExit(f".dynstr missing {old_s!r}")
    assert bytes(buf).count(pat, start, end) == 1
    buf[idx : idx + len(rep)] = rep
    return idx


def _apply_patch(buf: bytearray, segs: list[tuple[int, int, int]], vaddr: int, nb: bytes) -> None:
    off = _vaddr_to_off(segs, vaddr)
    print(f"  patch {vaddr:#x} (off {off:#x}): {buf[off:off+len(nb)].hex()} -> {nb.hex()}")
    buf[off : off + len(nb)] = nb


def patch_witness_so(orig: bytes, keep_gles: bool = False, mute_audio: bool = True) -> bytes:
    buf = bytearray(orig)
    segs = _elf64_load_segments(orig)

    off_egl = _replace_in_dynstr(buf, b"libEGL.so", b"libEGX.so")
    print(f"  .dynstr libEGL.so -> libEGX.so @ {off_egl:#x}")
    if not keep_gles:
        off_gl = _replace_in_dynstr(buf, b"libGLESv3.so", b"libGLESvX.so")
        print(f"  .dynstr libGLESv3.so -> libGLESvX.so @ {off_gl:#x}")

    if mute_audio:
        sound_bug = bytes.fromhex("1f1000b9" "00008052" "c0035fd6")  # str wzr,[x0,#0x10]; mov w0,#0; ret
        sound_fix = bytes.fromhex("e0031f2a" "00008052" "c0035fd6")  # mov w0,wzr; mov w0,#0; ret
        cnt = bytes(buf).count(sound_bug)
        if cnt == 1:
            idx = bytes(buf).index(sound_bug)
            buf[idx : idx + len(sound_fix)] = sound_fix
            print(f"  audio null-store removed @ {idx:#x}")
        elif bytes(buf).count(sound_fix) == 1:
            print("  audio null-store already removed")
        else:
            raise SystemExit(f"unexpected SOUND_BUG count={cnt}")

        off_async = _vaddr_to_off(segs, 0x2C5A68)  # Sound_Player::update_from_async_thread
        cur_w = bytes(buf[off_async : off_async + 4])
        if cur_w == bytes.fromhex("ff4304d1"):
            buf[off_async : off_async + 4] = bytes.fromhex("c0035fd6")  # ret
            print(f"  audio async-thread disabled @ {off_async:#x}")
        elif cur_w == bytes.fromhex("c0035fd6"):
            print("  audio async-thread already disabled")
        else:
            raise SystemExit(f"unexpected insn at 0x2C5A68: {cur_w.hex()}")

    pv = os.environ.get("PATCH_VADDR")
    if pv:
        _apply_patch(buf, segs, int(pv, 16), bytes.fromhex(os.environ.get("PATCH_BYTES", "")))

    for spec in filter(None, os.environ.get("PATCH_EXTRA", "").split(",")):
        a, h = spec.split(":")
        _apply_patch(buf, segs, int(a, 16), bytes.fromhex(h))

    if os.environ.get("NOP_EXITS") == "1":
        nop_le = bytes.fromhex("1f2003d5")  # ARM64 NOP (0xD503201F little-endian)
        n = 0
        for off in range(0, len(buf) - 4, 4):
            w = struct.unpack_from("<I", buf, off)[0]
            if (w >> 26) != 0x25:  # BL imm26
                continue
            imm = w & 0x03FFFFFF
            if imm & 0x02000000:
                imm -= 0x04000000
            va = _off_to_vaddr(segs, off)
            if va is not None and va + imm * 4 == 0x1127B0:
                buf[off : off + 4] = nop_le
                n += 1
        print(f"  NOP_EXITS: neutralised {n} exit() call sites")

    assert len(buf) == len(orig)
    return bytes(buf)


def collect_shipped_libs(
    root: Path,
    shim_dir: Path,
    mesa_dir: Path | None,
    turnip_lib: Path | None,
    fcl_dir: Path | None,
    libcxx: Path | None,
    keep_gles: bool,
    mode: str,
    allow_partial: bool,
) -> dict[str, bytes]:
    extras: dict[str, bytes] = {}
    missing: list[str] = []

    def add_blob(name: str, blob: bytes, src_label: str) -> None:
        ok, info = witness_env.verify_elf_aarch64(blob)
        if not ok:
            raise SystemExit(f"invalid ELF for {name} ({src_label}): {info}")
        extras[LIB_DIR + name] = blob
        print(f"  + {name} ({len(blob):,} B) <- {src_label}")

    def need_file(name: str, path: Path | None, hint: str) -> bytes | None:
        if path and path.is_file():
            return path.read_bytes()
        missing.append(f"{name} ({hint})")
        return None

    # 1. Compiled custom shims
    for lib_name in ("libEGX.so", "libGLESvX.so", "libcutils.so", "libnvsi.so"):
        if lib_name == "libGLESvX.so" and keep_gles:
            continue
        p = shim_dir / lib_name
        blob = need_file(lib_name, p, f"compile via bash src/cycle.sh into {shim_dir}")
        if blob is not None:
            add_blob(lib_name, blob, str(p))

    # 2. Mesa driver stack (Mesa 25.0.7 preferred, Mesa 23.0.4 fallback)
    if mesa_dir and mesa_dir.is_dir():
        egl_p = mesa_dir / "libEGL_mesa.so"
        if egl_p.is_file():
            egl_blob, egl_st = patch_bindless.patch_egl_mesa_bytes(egl_p.read_bytes())
            add_blob("libEGL_mesa.so", egl_blob, f"{egl_p} [{egl_st}]")
        else:
            missing.append(f"libEGL_mesa.so (missing in {mesa_dir})")

        dri_p = mesa_dir / "libgallium_dri.so"
        zink_p = mesa_dir / "libzink_dri.so"
        if dri_p.is_file():
            dri_blob, dri_st = patch_bindless.patch_gallium_dri_bytes(dri_p.read_bytes())
            add_blob("libgallium_dri.so", dri_blob, f"{dri_p} [{dri_st}]")
        elif zink_p.is_file():
            dri_blob = zink_p.read_bytes()
            add_blob("libgallium_dri.so", dri_blob, f"{zink_p} (renamed)")
        else:
            missing.append(f"libgallium_dri.so (missing in {mesa_dir})")

        for opt_name in ("libglxshim.so",):
            p = mesa_dir / opt_name
            if p.is_file():
                add_blob(opt_name, p.read_bytes(), str(p))
            else:
                missing.append(f"{opt_name} (missing in {mesa_dir})")

        hw_p = (mesa_dir / "libhardware.so") if (mesa_dir / "libhardware.so").is_file() else (shim_dir / "libhardware.so")
        hw_blob = need_file("libhardware.so", hw_p, "in mesa_dir or build-shim/libhardware.so")
        if hw_blob is not None:
            add_blob("libhardware.so", hw_blob, str(hw_p))

        # Mesa 23.0.4 legacy layout ships libglapi.so and duplicate libzink_dri.so
        glapi_p = mesa_dir / "libglapi.so"
        if glapi_p.is_file():
            add_blob("libglapi.so", glapi_p.read_bytes(), str(glapi_p))
            if zink_p.is_file():
                add_blob("libzink_dri.so", zink_p.read_bytes(), str(zink_p))
    else:
        missing.append("MESA_DIR / prebuilt/mesa/ (Mesa 25.0.7 Kopper+Zink)")

    # 3. w216-w221 Turnip + FCL namespace bypass + libc++_shared.so
    want_w221 = mode in ("w221", "auto")
    if want_w221:
        if turnip_lib and turnip_lib.is_file():
            add_blob("libvulkan_freedreno.so", turnip_lib.read_bytes(), str(turnip_lib))
        elif mode == "w221" or not allow_partial:
            missing.append("libvulkan_freedreno.so (TURNIP_LIB / prebuilt/turnip/)")

        fcl_libs = ("libandroidnsbypass.so", "liblinkerhook.so", "libvkshim.so")
        if fcl_dir and fcl_dir.is_dir():
            for fn in fcl_libs:
                fp = fcl_dir / fn
                if fp.is_file():
                    add_blob(fn, fp.read_bytes(), str(fp))
                else:
                    missing.append(f"{fn} (missing in {fcl_dir})")
            # libandroidnsbypass.so strictly requires libc++_shared.so
            if (fcl_dir / "libandroidnsbypass.so").is_file():
                if libcxx and libcxx.is_file():
                    add_blob("libc++_shared.so", libcxx.read_bytes(), str(libcxx))
                else:
                    missing.append("libc++_shared.so (required by libandroidnsbypass.so)")
        elif mode == "w221" or not allow_partial:
            missing.append("FCL_DIR / prebuilt/fcl/{libandroidnsbypass,liblinkerhook,libvkshim}.so")

    if missing and not allow_partial:
        msg = "Missing required components for APK packaging:\n  - " + "\n  - ".join(missing)
        msg += "\nRun: python scripts/fetch_prebuilts.py --status (or pass --allow-partial for shim-only tests)"
        raise SystemExit(msg)
    if missing:
        print("WARN (--allow-partial): skipped missing prebuilts: " + ", ".join(missing))
    return extras


def main() -> int:
    ap = argparse.ArgumentParser(description="Pack w221 native stack into Witness APK")
    ap.add_argument("src", nargs="?", type=Path, help="Base Witness APK (default: auto-detected)")
    ap.add_argument("out", nargs="?", type=Path, help="Output unsigned APK (default: out/w221-unsigned.apk)")
    ap.add_argument("--keep-gles", action="store_true", help="Do not rewrite libGLESv3.so -> libGLESvX.so")
    ap.add_argument("--no-vars", action="store_true", help="Keep original assets/data/android.variables")
    ap.add_argument("--no-audio-mute", action="store_true", help="Do not patch OpenSL crash sites")
    ap.add_argument("--patch-dex", action="store_true", help="Rebuild/apply w215 TheWitnessDownloaderActivity.smali dex bypass")
    ap.add_argument("--allow-partial", action="store_true", help="Allow building without full w221 Turnip/FCL prebuilts")
    ap.add_argument("--mode", choices=["auto", "w221", "w127"], default="auto")
    ap.add_argument("--shim-dir", type=Path, default=None)
    ap.add_argument("--mesa-dir", type=Path, default=None)
    ap.add_argument("--turnip", type=Path, default=None)
    ap.add_argument("--fcl-dir", type=Path, default=None)
    ap.add_argument("--libcxx", type=Path, default=None)
    args = ap.parse_args()

    root = witness_env.repo_root()
    src = args.src or witness_env.find_witness_apk(root)
    if not src or not src.is_file():
        raise SystemExit("base Witness APK not found; pass SRC.apk or set WITNESS_APK")
    out = args.out or (witness_env.out_dir(root) / "w221-unsigned.apk")
    out.parent.mkdir(parents=True, exist_ok=True)

    shim_dir = args.shim_dir or witness_env.build_shim_dir(root)
    mesa_dir = args.mesa_dir or witness_env.find_mesa_dir(root)
    turnip_lib = args.turnip or witness_env.find_turnip_lib(root)
    fcl_dir = args.fcl_dir or witness_env.find_fcl_dir(root)
    libcxx = args.libcxx or (
        Path(os.environ["LIBCXX_PATH"]) if os.environ.get("LIBCXX_PATH")
        else (witness_env.prebuilt_dir(root) / "ndk/libc++_shared.so"
              if (witness_env.prebuilt_dir(root) / "ndk/libc++_shared.so").is_file()
              else witness_env.find_ndk_libcxx())
    )

    print(f"pack_stack: src={src}")
    print(f"pack_stack: out={out} mode={args.mode}")

    with zipfile.ZipFile(src, "r") as zin:
        orig_witness = zin.read(WITNESS_ENTRY)
        patched_witness = patch_witness_so(
            orig_witness, keep_gles=args.keep_gles, mute_audio=not args.no_audio_mute
        )
        extras = collect_shipped_libs(
            root, shim_dir, mesa_dir, turnip_lib, fcl_dir, libcxx,
            keep_gles=args.keep_gles, mode=args.mode, allow_partial=args.allow_partial,
        )

        dex_override: bytes | None = None
        cached_dex = Path(os.environ.get("WITNESS_PATCHED_DEX") or (witness_env.prebuilt_dir(root) / "dex/classes.dex"))
        if cached_dex.is_file():
            dex_override = cached_dex.read_bytes()
            print(f"  + classes.dex <- {cached_dex} ({len(dex_override):,} B)")
        elif args.patch_dex:
            patch_dex.build_patched_dex(src, cached_dex)
            dex_override = cached_dex.read_bytes()

        written: set[str] = set()
        with zipfile.ZipFile(out, "w") as zout:
            def emit(name: str, blob: bytes, like: zipfile.ZipInfo, force_store: bool = False) -> None:
                if name in written:
                    return
                written.add(name)
                zi = zipfile.ZipInfo(name, like.date_time)
                zi.compress_type = (
                    zipfile.ZIP_STORED
                    if (force_store or name.endswith(".so") or like.compress_type == zipfile.ZIP_STORED)
                    else zipfile.ZIP_DEFLATED
                )
                zi.external_attr = like.external_attr
                zout.writestr(zi, blob)

            for info in zin.infolist():
                fn = info.filename
                if fn.startswith("META-INF/") or fn in written or fn in extras:
                    continue
                if fn == WITNESS_ENTRY:
                    emit(WITNESS_ENTRY, patched_witness, info, force_store=True)
                    for ename, eblob in extras.items():
                        emit(ename, eblob, info, force_store=True)
                    continue
                if not args.no_vars and fn == patch_vars.TARGET:
                    emit(fn, patch_vars.W215_ANDROID_VARIABLES, info, force_store=False)
                    print(f"  + {fn} (w215 w_testB2 profile, {len(patch_vars.W215_ANDROID_VARIABLES)} B)")
                    continue
                if dex_override is not None and fn == "classes.dex":
                    emit(fn, dex_override, info, force_store=False)
                    continue
                emit(fn, zin.read(fn), info)

    print(f"wrote {out} ({out.stat().st_size:,} bytes, {len(written)} entries)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
