#!/usr/bin/env python3
"""Binary patchers for Mesa 25.0.7 (mesa257) Kopper/Zink Android drivers.

Applies three verified w215-w221 fixes idempotently:
1. libgallium_dri.so (Mesa 25.0.7 git-0258c8e57c, orig sha256 77b9ab03...):
   - 69 sites: ZINK_MAX_BINDLESS_HANDLES 1024 (0x400) -> 32768 (0x8000)
   - 2 sites:  update_swapchain preTransform=IDENTITY (0xc91f44, 0xc91f65)
   - 2 sites:  lower_bindless_instr sampler3D LUT B==0 NOPs (0xd3f718, 0xd3f7e4)
   (produces sha256 1827e74807dab22a9b9dee1e8a4f38fdfcafad45dcf96cf87a7e3bb79f3eea77)
2. libEGL_mesa.so (Mesa 25.0.7, 597,440 B):
   - 2 sites:  droid_swrast_get_drawable_info _eglLog NOPs (0x2c600, 0x2c614)

usage:
  python3 patch_bindless.py --dri path/to/libgallium_dri.so [--egl path/to/libEGL_mesa.so] [--shift 15]
"""
from __future__ import annotations

import argparse
import shutil
import struct
from pathlib import Path

TEXT_BIAS = 0x4000

ORIG_DRI_SHA256 = "77b9ab03f0cc938474af08fb4783ca31e401ff9f6813e4f029dfa1a1cad8b864"
PATCHED_DRI_SHA256 = "1827e74807dab22a9b9dee1e8a4f38fdfcafad45dcf96cf87a7e3bb79f3eea77"


def enc_cmp_imm_lsl12(rn: int, is64: bool, imm12: int) -> int:
    assert 0 <= rn < 32 and 0 <= imm12 < 4096
    sf = 1 if is64 else 0
    return (sf << 31) | (0b1110001 << 24) | (1 << 22) | (imm12 << 10) | (rn << 5) | 31


def enc_addsub_imm_lsl12(is_sub: bool, is64: bool, rd: int, rn: int, imm12: int) -> int:
    assert 0 <= rd < 32 and 0 <= rn < 32 and 0 <= imm12 < 4096
    sf = 1 if is64 else 0
    op = 1 if is_sub else 0
    return (sf << 31) | (op << 30) | (0b010001 << 24) | (1 << 22) | (imm12 << 10) | (rn << 5) | rd


def enc_movz_w(rd: int, hw: int, imm16: int) -> int:
    assert 0 <= rd < 32 and hw in (0, 1) and 0 <= imm16 < 65536
    return (0b010100101 << 23) | (hw << 21) | (imm16 << 5) | rd


def enc_lsl_x_imm(rd: int, rn: int, shift: int) -> int:
    assert 0 <= rd < 32 and 0 <= rn < 32 and 1 <= shift <= 63
    return (0b110100110 << 23) | (1 << 22) | ((64 - shift) << 16) | ((63 - shift) << 10) | (rn << 5) | rd


def enc_add_x_lsl(rd: int, rn: int, rm: int, shift: int) -> int:
    assert 0 <= rd < 32 and 0 <= rn < 32 and 0 <= rm < 32 and 0 <= shift < 64
    return (0b10001011000 << 21) | (rm << 16) | (shift << 10) | (rn << 5) | rd


def patch_csel_hi_to_hs(orig: int, vma: int) -> int:
    cond = (orig >> 12) & 0xF
    if cond == 0x8:
        new_cond = 0x2
    elif cond == 0x9:
        new_cond = 0x3
    else:
        raise ValueError(f"Unexpected condition code {cond:#x} at {vma:#x} (insn={orig:#010x})")
    return (orig & ~(0xF << 12)) | (new_cond << 12)


def _dri_patch_specs(shift: int = 15) -> tuple[list[tuple[int, int, int, str]], list[tuple[int, int, int, str]]]:
    n = 1 << shift
    imm12_n = n >> 12
    ro_sites = [
        (0x6c664, 0x400, n, "pool1[0].descriptorCount"),
        (0x6c66c, 0x400, n, "pool1[1].descriptorCount"),
        (0x6c9b4, 0x400, n, "pool0[0].descriptorCount"),
        (0x6c9bc, 0x400, n, "pool0[1].descriptorCount"),
        (0x6caa8, 0x400, n, "bind0.descriptorCount"),
        (0x6d508, 0x400, n, "bind1.descriptorCount"),
        (0x6d268, 0x400, n, "bind2.descriptorCount"),
        (0x6c7b8, 0x400, n, "bind3.descriptorCount"),
    ]
    text_specs = [
        # w215 update_swapchain preTransform = IDENTITY (0xc91f44, 0xc91f64/65)
        (0xc95f44, 0xb940a6ab, 0x5280002b, "update_swapchain: mov w11, #1"),
        (0xc95f64, 0x7100051f, 0x71000d1f, "update_swapchain: cmp w8, #3"),
        # w215 lower_bindless_instr sampler3D LUT B==0 fix (0xd3f718, 0xd3f7e4)
        (0xd43718, 0xb5000376, 0xd503201f, "lower_bindless_instr: nop cbnz x22"),
        (0xd437e4, 0xb5000c35, 0xd503201f, "lower_bindless_instr: nop cbnz x21"),
        # zink_reset_batch_state
        (0xc980a4, 0x710ffd1f, enc_cmp_imm_lsl12(8, False, imm12_n), "reset_batch: cmp w8, N"),
        (0xc980a8, 0x5110010a, enc_addsub_imm_lsl12(True, False, 10, 8, imm12_n), "reset_batch: sub w10, w8, N"),
        (0xc980ac, 0x1a9f97e9, patch_csel_hi_to_hs(0x1a9f97e9, 0xc980ac), "reset_batch: cset w9, hs"),
        (0xc980b0, 0x1a888141, patch_csel_hi_to_hs(0x1a888141, 0xc980b0), "reset_batch: csel w1, w10, w8, hs"),
        (0xc980ec, 0x710ffd1f, enc_cmp_imm_lsl12(8, False, imm12_n), "reset_batch: cmp w8, N (#2)"),
        (0xc980f0, 0x51100109, enc_addsub_imm_lsl12(True, False, 9, 8, imm12_n), "reset_batch: sub w9, w8, N"),
        (0xc980f4, 0x9a9682ea, patch_csel_hi_to_hs(0x9a9682ea, 0xc980f4), "reset_batch: csel x10, x23, x22, hs"),
        (0xc980f8, 0x1a888121, patch_csel_hi_to_hs(0x1a888121, 0xc980f8), "reset_batch: csel w1, w9, w8, hs"),
        # zink_context_create
        (0xca37b8, 0x52808001, enc_movz_w(1, 0, n), "ctx_create: util_idalloc_init #1"),
        (0xca37cc, 0x52808001, enc_movz_w(1, 0, n), "ctx_create: util_idalloc_init #2"),
        (0xca37f8, 0x52940000, enc_movz_w(0, 1, (40 * n) >> 16), "ctx_create: malloc(40*N) #1"),
        (0xca3828, 0xf140291f, enc_cmp_imm_lsl12(8, True, (40 * n) >> 12), "ctx_create: loop cmp 40*N #1"),
        (0xca3a70, 0x52840000, enc_movz_w(0, 1, (8 * n) >> 16), "ctx_create: malloc(8*N) #1"),
        (0xca3a80, 0x528c0000, enc_movz_w(0, 1, (24 * n) >> 16), "ctx_create: malloc(24*N) #1"),
        (0xca3af0, 0x52808001, enc_movz_w(1, 0, n), "ctx_create: util_idalloc_init #3"),
        (0xca3b04, 0x52808001, enc_movz_w(1, 0, n), "ctx_create: util_idalloc_init #4"),
        (0xca3b30, 0x52940000, enc_movz_w(0, 1, (40 * n) >> 16), "ctx_create: malloc(40*N) #2"),
        (0xca3b60, 0xf140291f, enc_cmp_imm_lsl12(8, True, (40 * n) >> 12), "ctx_create: loop cmp 40*N #2"),
        (0xca3c24, 0x52840000, enc_movz_w(0, 1, (8 * n) >> 16), "ctx_create: malloc(8*N) #2"),
        (0xca3c34, 0x528c0000, enc_movz_w(0, 1, (24 * n) >> 16), "ctx_create: malloc(24*N) #2"),
        # zink_create_texture_handle / delete / resident
        (0xcadc48, 0xd376d6a8, enc_lsl_x_imm(8, 21, shift), "create_tex_handle: lsl x8, x21, sh"),
        (0xcadcac, 0xf10ffc3f, enc_cmp_imm_lsl12(1, True, imm12_n), "del_tex_handle: cmp x1, N"),
        (0xcadcb8, 0x9a888136, patch_csel_hi_to_hs(0x9a888136, 0xcadcb8), "del_tex_handle: csel x22, hs"),
        (0xcadea0, 0xf10ffc3f, enc_cmp_imm_lsl12(1, True, imm12_n), "res_tex_handle: cmp x1, N"),
        (0xcadeb4, 0x9a898148, patch_csel_hi_to_hs(0x9a898148, 0xcadeb4), "res_tex_handle: csel x8, hs"),
        (0xcadf08, 0xd110029a, enc_addsub_imm_lsl12(True, True, 26, 20, imm12_n), "res_tex_handle: sub x26, x20, N"),
        (0xcadf18, 0xf110029f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_tex_handle: cmp x20, N (#1)"),
        (0xcadfac, 0xf110029f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_tex_handle: cmp x20, N (#2)"),
        (0xcae7e8, 0xf110029f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_tex_handle: cmp x20, N (#3)"),
        # zink_create_image_handle / delete / resident
        (0xcae94c, 0xd376d6e8, enc_lsl_x_imm(8, 23, shift), "create_img_handle: lsl x8, x23, sh"),
        (0xcae9bc, 0xf10ffc3f, enc_cmp_imm_lsl12(1, True, imm12_n), "del_img_handle: cmp x1, N"),
        (0xcae9c8, 0x9a888136, patch_csel_hi_to_hs(0x9a888136, 0xcae9c8), "del_img_handle: csel x22, hs"),
        (0xcaeb98, 0xf10ffc3f, enc_cmp_imm_lsl12(1, True, imm12_n), "res_img_handle: cmp x1, N"),
        (0xcaeba8, 0x9a888128, patch_csel_hi_to_hs(0x9a888128, 0xcaeba8), "res_img_handle: csel x8, hs"),
        (0xcaec0c, 0xd1100288, enc_addsub_imm_lsl12(True, True, 8, 20, imm12_n), "res_img_handle: sub x8, x20, N"),
        (0xcaec10, 0xf10ffe9f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_img_handle: cmp x20, N (#1)"),
        (0xcaec14, 0x9a94811b, patch_csel_hi_to_hs(0x9a94811b, 0xcaec14), "res_img_handle: csel x27, hs (#1)"),
        (0xcaec4c, 0xd1100289, enc_addsub_imm_lsl12(True, True, 9, 20, imm12_n), "res_img_handle: sub x9, x20, N (#1)"),
        (0xcaec50, 0xf10ffe9f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_img_handle: cmp x20, N (#2)"),
        (0xcaec58, 0x9a94813b, patch_csel_hi_to_hs(0x9a94813b, 0xcaec58), "res_img_handle: csel x27, hs (#2)"),
        (0xcaec64, 0xf110029f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_img_handle: cmp x20, N (#3)"),
        (0xcaed0c, 0xf10ffe9f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_img_handle: cmp x20, N (#4)"),
        (0xcaed18, 0xd1100289, enc_addsub_imm_lsl12(True, True, 9, 20, imm12_n), "res_img_handle: sub x9, x20, N (#2)"),
        (0xcaed1c, 0x9a94813b, patch_csel_hi_to_hs(0x9a94813b, 0xcaed1c), "res_img_handle: csel x27, hs (#3)"),
        (0xcaed30, 0xf110029f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_img_handle: cmp x20, N (#5)"),
        (0xcaf040, 0x11100369, enc_addsub_imm_lsl12(False, False, 9, 27, imm12_n), "res_img_handle: add w9, w27, N"),
        (0xcaf044, 0xf10ffe9f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_img_handle: cmp x20, N (#6)"),
        (0xcaf04c, 0x1a9b8138, patch_csel_hi_to_hs(0x1a9b8138, 0xcaf04c), "res_img_handle: csel w24, hs"),
        (0xcaf110, 0xf110029f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_img_handle: cmp x20, N (#7)"),
        # zink_descriptors_update_bindless
        (0xcc1d60, 0xf10ffeff, enc_cmp_imm_lsl12(23, True, imm12_n), "update_bindless: cmp x23, N"),
        (0xcc1d64, 0x1a9c9796, patch_csel_hi_to_hs(0x1a9c9796, 0xcc1d64), "update_bindless: cinc w22, hs"),
        (0xcc1d70, 0x711002ff, enc_cmp_imm_lsl12(23, False, imm12_n), "update_bindless: cmp w23, N (#1)"),
        (0xcc1d98, 0x511002e8, enc_addsub_imm_lsl12(True, False, 8, 23, imm12_n), "update_bindless: sub w8, w23, N (#1)"),
        (0xcc1db4, 0x710ffeff, enc_cmp_imm_lsl12(23, False, imm12_n), "update_bindless: cmp w23, N (#2)"),
        (0xcc1dbc, 0x511002e8, enc_addsub_imm_lsl12(True, False, 8, 23, imm12_n), "update_bindless: sub w8, w23, N (#2)"),
        (0xcc1dc8, 0x1a978109, patch_csel_hi_to_hs(0x1a978109, 0xcc1dc8), "update_bindless: csel w9, hs"),
        (0xcc1dcc, 0x711002ff, enc_cmp_imm_lsl12(23, False, imm12_n), "update_bindless: cmp w23, N (#3)"),
        (0xcc1ea8, 0x8b0a2908, enc_add_x_lsl(8, 8, 10, shift), "update_bindless: add x8, x8, x10, lsl sh"),
        # NIR compiler bindless array type
        (0xd37b38, 0x52808001, enc_movz_w(1, 0, n), "handle_bindless_var: array N"),
        (0xd4373c, 0x52808001, enc_movz_w(1, 0, n), "lower_bindless_instr: img array N"),
        (0xd4380c, 0x52808001, enc_movz_w(1, 0, n), "lower_bindless_instr: sampler array N"),
    ]
    return ro_sites, text_specs


def _apply_u32_specs(buf: bytearray, specs: list[tuple[int, int, int, str]], bias: int = 0) -> tuple[int, int, int]:
    applied = already = mismatched = 0
    for addr, exp, new, _desc in specs:
        off = addr - bias
        if off < 0 or off + 4 > len(buf):
            mismatched += 1
            continue
        cur = struct.unpack_from("<I", buf, off)[0]
        if cur == new:
            already += 1
        elif cur == exp:
            struct.pack_into("<I", buf, off, new)
            applied += 1
        else:
            mismatched += 1
    return applied, already, mismatched


def patch_gallium_dri_bytes(blob: bytes, shift: int = 15) -> tuple[bytes, str]:
    """Idempotently patch Mesa 25.0.7 libgallium_dri.so; leave foreign builds untouched."""
    if len(blob) != 17970152:
        return blob, f"skipped (size {len(blob)} != Mesa 25.0.7 17970152 B)"
    ro_sites, text_specs = _dri_patch_specs(shift)
    buf = bytearray(blob)
    a1, k1, m1 = _apply_u32_specs(buf, ro_sites, bias=0)
    a2, k2, m2 = _apply_u32_specs(buf, text_specs, bias=TEXT_BIAS)
    if m1 or m2:
        return blob, f"skipped ({m1 + m2} mismatched sites; unrecognized libgallium_dri.so)"
    if a1 + a2 == 0:
        return blob, f"already patched ({k1 + k2} sites intact)"
    return bytes(buf), f"patched {a1 + a2} sites ({k1 + k2} already set)"


def patch_egl_mesa_bytes(blob: bytes) -> tuple[bytes, str]:
    """Idempotently NOP the two per-frame _eglLog calls in Mesa 25.0.7 libEGL_mesa.so."""
    if len(blob) != 597440:
        return blob, f"skipped (size {len(blob)} != Mesa 25.0.7 597440 B)"
    specs = [
        (0x2c600, 0x97ffe516, 0xd503201f, "droid_swrast_get_drawable_info _eglLog #1"),
        (0x2c614, 0x97ffe511, 0xd503201f, "droid_swrast_get_drawable_info _eglLog #2"),
    ]
    buf = bytearray(blob)
    applied, already, mismatched = _apply_u32_specs(buf, specs, bias=0)
    if mismatched:
        return blob, f"skipped ({mismatched} mismatched sites)"
    if applied == 0:
        return blob, f"already patched ({already} sites intact)"
    return bytes(buf), f"patched {applied} _eglLog NOPs"


def patch_file(path: Path, fn, backup_orig: bool = True) -> str:
    data = path.read_bytes()
    out, status = fn(data)
    if out != data:
        if backup_orig:
            orig = path.with_suffix(path.suffix + ".orig")
            if not orig.exists():
                shutil.copy2(path, orig)
        path.write_bytes(out)
    return status


def main() -> int:
    ap = argparse.ArgumentParser(description="Apply Mesa 25.0.7 (w215-w221) binary patches")
    ap.add_argument("--dri", type=Path, help="Path to libgallium_dri.so")
    ap.add_argument("--egl", type=Path, help="Path to libEGL_mesa.so")
    ap.add_argument("--shift", type=int, default=15, choices=[14, 15], help="14=16384, 15=32768")
    ap.add_argument("--no-backup", action="store_true", help="Do not write .orig backup before patching")
    args = ap.parse_args()
    if not args.dri and not args.egl:
        ap.error("specify --dri and/or --egl")
    if args.dri:
        st = patch_file(args.dri, lambda b: patch_gallium_dri_bytes(b, args.shift), backup_orig=not args.no_backup)
        print(f"libgallium_dri.so: {st}")
    if args.egl:
        st = patch_file(args.egl, patch_egl_mesa_bytes, backup_orig=not args.no_backup)
        print(f"libEGL_mesa.so: {st}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
