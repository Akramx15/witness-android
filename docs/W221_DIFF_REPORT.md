# `w221` Diff & Reconstruction Report — `C:\Users\A\Projects\witness-android\src\` vs Linux Sessions

Audit of every file edit, binary patch, dex/asset modification, and build/repack script executed in `0090c10c` (and subagents `21b10893`, `6d6ec146`, `636e74ca`) across **`w214` → `w221`**, compared against the current Windows repository ([src/](file:///C:/Users/A/Projects/witness-android/src), [builds/](file:///C:/Users/A/Projects/witness-android/builds)).

---

## 1. Executive Sync Verdict

| Layer / File in Repo | Sync Status vs Final **`w221`** | Exact State & Verification |
|---|---|---|
| [src/egl_mesa_shim.c](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c) (`141,591 B`, `2,971` lines) | **SYNCED TO `w221` ✅** | Contains all final edits including `@5077`/`@5088` (`timed_egl_swap`, `WITNESS_BUNDLE_FIX`, `hook_add_bundle`) and `@5522` (`C28/L36/DFE48/CULL=0.004`, `USE_BUNDLED_ASSETS=1`, `WITNESS_BUNDLE_FIX=1`). Zero missing edits. |
| [src/libGLESvX.c](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c) (`123,440 B`, `2,441` lines) | **SYNCED TO `w221` ✅** | Identical to final `@3697` state (`w219`–`w221` unchanged after `@3697`): `32 MB` `WITNESS_UBO_RING`, `QUERY_MODE` `0..3`, `WITNESS_FIX_STIPPLE`, fixed `SGSR v1` (`u_sgsr_inv_size` + `OperationMode=1`), `WITNESS_ANISO`. |
| [src/nvsi_stub.c](file:///C:/Users/A/Projects/witness-android/src/nvsi_stub.c) (`2,398 B`, `47` lines) | **SYNCED TO `w221` ✅** | Identical to `@1567` state: `nvsiGetSharedSegment` writes `*out = g_fake_segment; return 0;`, `nvsiRunSnippet` syncs camera quaternion/origin (`+0x10→+0x00`, `+0x4c→+0x40/+0x64`). |
| [src/cutils_stub.c](file:///C:/Users/A/Projects/witness-android/src/cutils_stub.c) (`1,081 B`, `29` lines), [src/hw_stub.c](file:///C:/Users/A/Projects/witness-android/src/hw_stub.c) (`341 B`, `3` lines) | **Unchanged (`w127` stubs)** | `cutils_stub.c` never modified in Linux; compiled via clang (`libcutils.so`). `w216+` APK shipped `mesa257/libhardware.so` (`5,664 B`) & `libcutils.so` (`6,840 B`). |
| [src/vulkan_adapter.c](file:///C:/Users/A/Projects/witness-android/src/vulkan_adapter.c) (`5,160 B`, `123` lines) | **BROKEN / UNUSED ❌** | Contains `dev[14..16]` off-by-one bug (`dev[14]` = `close()`); superseded by `VULKAN_PTR` + `vulkan-loader-NS` in [src/egl_mesa_shim.c L2055](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L2055). Do **not** link into `w221`. |
| [src/gen_gl_typed.py](file:///C:/Users/A/Projects/witness-android/src/gen_gl_typed.py) (`19,173 B`, `407` lines) | **SEVERELY STALE (PRE-`w127`) ⚠️** | Covers only `15/119` GL entry points in `libGLESvX.c` (`104` missing) and `0/7` `WITNESS_*` env vars. **Running it will clobber `libGLESvX.c`.** |
| [src/pack_stack.py](file:///C:/Users/A/Projects/witness-android/src/pack_stack.py) (`7,565 B`, `182` lines) | **SEVERELY STALE (`w127` era) ⚠️** | Hardcodes deleted Hermes `witness-p0/` & `mesa_aar/arm64/` paths, skips Turnip/FCL/`libc++_shared.so`, skips `dex`/`android.variables`/`libgallium_dri`/`libEGL_mesa` patches, and has big-endian `NOP_EXITS` bug (`d503201f`). |
| [src/cycle.sh](file:///C:/Users/A/Projects/witness-android/src/cycle.sh) (`1,627 B`, `22` lines) | **STALE (`w9`/`w127` era) ⚠️** | Calls stale `pack_stack.py` and omits **`-landroid`** (required by `ANativeWindow_*` / `AMotionEvent_*` calls in `w220+` `egl_mesa_shim.c`) + `llvm-strip`. |
| [src/patch_vars.py](file:///C:/Users/A/Projects/witness-android/src/patch_vars.py) (`1,576 B`, `44` lines) | **STALE / INCOMPATIBLE ⚠️** | Patches only 8 distance vars to ultra-short `16/12` instead of `w215`’s 16 `w_testB2` values (`msaa 1`, `cluster 28`, `lod 26`, shadows, reflections, foam) and leaves broken `META-INF` / unaligned entries. |
| Binary patches, smali dex fix, `repack_w220/w221.py`, `mesa257/`, `Banners-Turnip`, `fcl/libs/` | **MISSING FROM REPO 🚨** | See §3–§6 below. **`builds/` only stops at `w128-signed.apk` (`Mesa 23.0.4`).** |

---

## 2. Edit-by-Edit Verification of `0090c10c`, `21b10893`, `6d6ec146`

Every `edit_file` / `replace_file_content` / `write_file` call touching `egl_mesa_shim.c`, `libGLESvX.c`, and `nvsi_stub.c` across the Linux sessions was programmatically checked against [src/](file:///C:/Users/A/Projects/witness-android/src):

- **`src/nvsi_stub.c` (`39ae1220cc10db70...`):**
  - `[0090@347]` (`nvsiGetSharedSegment` `*out`), `[0090@1565]`, and `[0090@1567]` (`nvsiRunSnippet` camera quaternion/origin sync) are **all present verbatim** (`IN_SRC`). Only `[0090@1216]` temporary `#include <stdio.h>` debug trace was superseded by `[0090@1565/@1567]`.
- **`src/libGLESvX.c` (`2503043967b44259...`):**
  - Final edits `[0090@3697]` (all 7 replacement chunks fixing `SGSR v1` `u_sgsr_inv_size` uniform, `OperationMode=1`, and adding `WITNESS_QUERY_MODE=3`) plus un-superseded chunks of `@1980..@3416` (`UBO_RING`, `FIX_STIPPLE`, `QUERY_MODE`, `WITNESS_ANISO`) are **all present verbatim** (`IN_SRC`). Any `@1982..@3406` `NOT_IN_SRC` hits were directly overwritten by `@3697`.
  - Key verified implementation locations in [src/libGLESvX.c](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c):
    - `witness_gl_get_stats`: [L136](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L136)
    - `WITNESS_*` env readers: [L164-214](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L164-L214) (`UBO_RING`, `QUERY_MODE`, `FIX_STIPPLE`, `SGSR`, `ANISO`)
    - `32 MB` persistent-coherent UBO ring (`glNamedBufferSubData`): [L349-470](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L349-L470), [L2373-2441](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L2373-L2441)
    - `k_sgsr1_blit_ps` & `"blit"` companion mirroring: [L668-833](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L668-L833)
    - `glGetQueryObjectuiv` cache (`g_q_cache`): [L1786-1829](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L1786-L1829)
    - `glSamplerParameterf/i` (`WITNESS_ANISO`): [L1922-1941](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L1922-L1941)
    - `glShaderSource` (`WITNESS_FIX_STIPPLE` bypass & `NV→ARB` rewrite): [L2040-2072](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L2040-L2072)
- **`src/egl_mesa_shim.c` (`57d586a10213faf5...`):**
  - Final edits `[0090@5088]` (`timed_egl_swap` return `0` fix) and `[0090@5522]` (`C28/L36/DFE48/CULL=0.004`, `USE_BUNDLED_ASSETS=1`, `WITNESS_BUNDLE_FIX=1` in `icd_setup`), as well as un-superseded edits at `@4583`, `@5077` (other 3 chunks), `@4390`, `@4357`, `@4223`, `@3430`, `@3432`, `21b1@320`, are **all present verbatim** (`IN_SRC`). All older `NOT_IN_SRC` chunks (`@770..@5077[3]`) were superseded by `@5088` and `@5522`.
  - Key verified sections in [src/egl_mesa_shim.c](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c):
    - `wdbg_enabled` & `env_from_file`: [L50-80](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L50-L80)
    - `hook_release_batch` (`1048576`) & `force_bundled_assets`: [L741-775](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L741-L775)
    - `hook_ANativeWindow_setBuffersGeometry` (`format 0→1`): [L847](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L847), [L1328-1400](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L1328-L1400)
    - Vulkan proxy (`vkGetPhysicalDeviceSurfaceCapabilitiesKHR`, `vkQueuePresentKHR` `VK_SUBOPTIMAL_KHR` suppression): [L976-1160](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L976-L1160)
    - `ANativeWindow_setFrameRateWithChangeStrategy(120.0)` & `mesa_got_cb` (`16px` align): [L1219-1325](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L1219-L1325)
    - `hook_add_bundle` (`WITNESS_BUNDLE_FIX=1`, `0x26b0d28/30`, `0x438760`): [L1657-1713](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L1657-L1713), [L1985-1996](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L1985-L1996)
    - `apply_render_env_overrides` & `hook_adjust_render_extents`: [L1716-1871](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L1716-L1871)
    - `driver_hooks` (`vulkan-loader-NS`, `VULKAN_PTR`) & `icd_setup` (`w221` defaults): [L2055-2304](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L2055-L2304)
    - `timed_egl_swap` (`SPIKE #` >80ms) & `eglSwapBuffers` telemetry: [L2556-2655](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L2556-L2655)

---

## 3. Exact `gen_gl_typed.py`, `pack_stack.py`, `cycle.sh`, & `patch_vars.py` Drift

1. **[src/gen_gl_typed.py](file:///C:/Users/A/Projects/witness-android/src/gen_gl_typed.py) vs [src/libGLESvX.c](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c):**
   - `libGLESvX.c` exports `119` `gl*` functions; `gen_gl_typed.py` references only `15` matching `gl*` tokens (`104` missing) and `0` of the `7` `WITNESS_*` knobs. Treat `src/libGLESvX.c` as the authoritative hand-maintained C source until `gen_gl_typed.py` is retired or rebuilt around it.
2. **[src/pack_stack.py](file:///C:/Users/A/Projects/witness-android/src/pack_stack.py):**
   - Hardcodes `P0 = "C:/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0/"` ([L13](file:///C:/Users/A/Projects/witness-android/src/pack_stack.py#L13)) and `LOADER = "C:/Users/A/Projects/witness-android/build-loader/loader/libvulkan.so"` ([L14](file:///C:/Users/A/Projects/witness-android/src/pack_stack.py#L14)), pulling Mesa 23.0.4 from `mesa_aar/arm64/` ([L17-31](file:///C:/Users/A/Projects/witness-android/src/pack_stack.py#L17-L31)).
   - **Endianness bug at [L147](file:///C:/Users/A/Projects/witness-android/src/pack_stack.py#L147):** `NOP_EXITS` writes `bytes.fromhex("d503201f")` (big-endian word) instead of ARM64 little-endian `1f2003d5` (`0xD503201F`). *(Note: `SOUND_BUG` `1f1000b9` / `SOUND_FIX` `e0031f2a` at [L47-48](file:///C:/Users/A/Projects/witness-android/src/pack_stack.py#L47-L48) and `0x2C5A68` `c0035fd6` at [L71](file:///C:/Users/A/Projects/witness-android/src/pack_stack.py#L71) ARE correct little-endian bytes, and all `w214`–`w221` APKs retain those `4` binary patch runs in `libwitness_android64F.so` until Phase 2 audio restoration.)*
   - Missing vs `w221`: `libvulkan_freedreno.so` (`v27.0.0-20261115`), `libandroidnsbypass.so`, `liblinkerhook.so`, `libvkshim.so`, `libc++_shared.so`, `mesa257/` libs (without `libglapi.so` / duplicate `libzink_dri.so`), patched `classes.dex`, `w215` `android.variables`, and `libgallium_dri.so` / `libEGL_mesa.so` binary patches.
3. **[src/cycle.sh](file:///C:/Users/A/Projects/witness-android/src/cycle.sh) Compile Flags Mismatch:**
   - [src/cycle.sh L11](file:///C:/Users/A/Projects/witness-android/src/cycle.sh#L11) compiles `libEGX.so` with `-llog -ldl`, **missing `-landroid`** (required by `ANativeWindow_setBuffersGeometry` / `ANativeWindow_getWidth` / `ANativeWindow_getHeight` calls added in `w217`/`w220`!).
   - Exact verified `w221` `clang` commands (`0090@3709` & `0090@5524`, NDK r26 `aarch64-linux-android21`):
     ```bash
     # libGLESvX.so (from 0090@3709):
     clang --target=aarch64-linux-android21 --sysroot="$NDK_PRE/sysroot" \
       -resource-dir="$NDK_PRE/lib/clang/17" -fuse-ld=lld \
       -L"$NDK_PRE/sysroot/usr/lib/aarch64-linux-android/21" \
       -shared -fPIC -O2 -Wall -Wno-unused-function \
       -Wl,-soname,libGLESvX.so -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 \
       src/libGLESvX.c -o libGLESvX.so -llog -ldl

     # libEGX.so (final w221 flags from 0090@5524):
     clang --target=aarch64-linux-android21 --sysroot="$SYSROOT" -fuse-ld=lld \
       -shared -fPIC -O2 -Wall -nodefaultlibs -Wl,-soname,libEGX.so \
       -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 \
       src/egl_mesa_shim.c -o libEGX.so \
       -L"$SYSROOT/usr/lib/aarch64-linux-android/21" "$BUILTINS" \
       -lc -lm -ldl -llog -landroid
     llvm-strip --strip-unneeded libEGX.so
     ```
     *(Notice adding `-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384` keeps 16 KB Android 15+ page alignment as in [src/cycle.sh](file:///C:/Users/A/Projects/witness-android/src/cycle.sh#L11). Standard NDK `aarch64-linux-android21-clang` also works without manual `-nodefaultlibs` / `$BUILTINS` as long as `-landroid -llog -ldl` is supplied.)*
4. **[src/patch_vars.py](file:///C:/Users/A/Projects/witness-android/src/patch_vars.py) vs `w215` `w_testB2` `assets/data/android.variables`:**
   - [src/patch_vars.py](file:///C:/Users/A/Projects/witness-android/src/patch_vars.py#L16-L25) only edits 8 keys (too aggressive: `cluster 16`, `lod 12`, etc.) and fails to strip `META-INF/` or re-align `.so`s. Below is the exact full `w215` `android.variables` shipped inside `w215`–`w221` (with `CRLF` line endings, `ZIP_DEFLATED`):
     ```ini
     # Warning!
     # this file is copied from the "run_tree\data"
     :/controls
     gamepad_forward_deadzone 0.2
     gamepad_strafe_deadzone 0.3

     #:/lightmap
     #use_bc3_rgbm true

     :/misc
     exported_build true
     enable_autosave true
     enable_streamsave false
     player_dz_dframe_for_smoothing 0.3

     #:/dev
     #profiling false

     :/render
     disable_developer_shaders true
     debug_shadow_maps false
     fast_shader_reload false

     :/display
     vsync false

     # settings for android
     :/render/Shield_ATV
     render_width 1280
     render_height 720
     low_res_reflections true
     shadow_quality 2
     sun_shadow_resolution 256
     point_shadow_resolution 128
     antialias_panel_rendering true
     panel_fade_begin 10.0
     panel_fade_end 22.0
     foam_buffer_size_divisor_w 2
     foam_buffer_size_divisor_h 2
     do_foam_buffer false
     do_foam_decals false
     eppps_scale 0.5
     mipmap_filter_quality 0
     skip_mipmaps 0
     aa_mode 0
     msaa_sample_count 1
     msaa_coverage false
     cluster_distance 28
     lod_distance 26
     detail_fade_begin 18
     detail_fade_end 38
     grass_detail 0.65
     grass_fade_begin 12
     grass_fade_end 28
     water_lod_scale 1
     shader_quality 2
     panel_render_width 512
     ```
     *(Runtime `w221` `egl_mesa_shim.c` env defaults override `cluster_distance`→`28`, `lod_distance`→`36`, `detail_fade_end`→`48`, `cull_threshold`→`0.004`, `point_shadow_resolution`→`64`, `spot_lights`→`0`, `low_res_reflections`→`1` at `adjust_render_extents`, while keeping `sun_shadow_resolution=256`, `msaa_sample_count=1`, `do_foam_decals=false` from this file.)*

---

## 4. Exact Missing Binary & Smali Patches (`w214` → `w221`)

### A. `lib/arm64-v8a/libwitness_android64F.so` (`8,133,528 B`, Stock → `w221`)
Verified via `0090@1182` (`len = 8,133,528 B`, `4` diff runs = `10` bytes total — unlike [w127](file:///C:/Users/A/Projects/witness-android/docs/CHANGE-AUDIT.md#L10), does **not** touch `.rodata` `0x640e66`):
1. `0xde154..0xde158`: `45474c2e → 4547582e` (`libEGL.so` → `libEGX.so`)
2. `0xde160..0xde164`: `45537633 → 45537658` (`libGLESv3.so` → `libGLESvX.so`)
3. `0x2bf9b4..0x2bf9b8`: `1f1000b9 → e0031f2a` (`Sound_Handler::count_buffered_bytes`: `str wzr,[x0,#0x10]` → `mov w0,wzr`)
4. `0x2c5a68..0x2c5a6c`: `ff4304d1 → c0035fd6` (`Sound_Player::update_from_async_thread`: prologue → `ret`)

### B. `lib/arm64-v8a/libEGL_mesa.so` (`mesa257/`, `597,440 B`, `w217`+)
Suppresses per-frame `droid_swrast_get_drawable_info` `_eglLog` spam (`21b1@311`, `TEXT_BIAS = 0x4000`):
- File offset `0x2c600` (VA `0x30600`): `16e5ff97` → `1f2003d5` (`nop`)
- File offset `0x2c614` (VA `0x30614`): `11e5ff97` → `1f2003d5` (`nop`)

### C. `lib/arm64-v8a/libgallium_dri.so` (`mesa257/`, `17,970,152 B`, `.orig sha256 77b9ab03...` → `w215+ sha256 1827e748...`)
All `75` diff hunks audited in `636e74ca@78` come from **three** clean patches (`TEXT_BIAS = 0x4000` for `.text`, `0x0` for `.rodata`):
1. **`update_swapchain` (`w215` pre-existing Mesa WSI fix):**
   - File `0xc91f44` (VA `0xc95f44`): `aba640b9` → `2b008052` (`mov w11, #1`, forces `preTransform = IDENTITY`)
   - File `0xc91f65` (VA `0xc95f65`, word `0xc95f64`): `1f050071` → `1f0d0071` (`05 → 0d`, `cmp w8, #3`)
2. **`lower_bindless_instr` (`w215`, `0090@1922`, fixes green sky / `B == 0` `sampler3D` LUT bug):**
   - File `0xd3f718` (VA `0xd43718`): `760300b5` (`cbnz x22`) → `1f2003d5` (`nop`)
   - File `0xd3f7e4` (VA `0xd437e4`): `350c00b5` (`cbnz x21`) → `1f2003d5` (`nop`)
3. **`patch_bindless.py` (`w215`, `0090@1475`, `ZINK_MAX_BINDLESS_HANDLES` `1024 → 32768` across `8` `.rodata` + `61` `.text` = `69` sites):**
```python
#!/usr/bin/env python3
"""
Patch ZINK_MAX_BINDLESS_HANDLES from 1024 (0x400) to N (default 32768 = 0x8000)
in libgallium_dri.so (Mesa 25.0.7 mesa257, orig sha256 77b9ab03f0cc9384...).
"""
import argparse, shutil, struct, subprocess

SRC = "libgallium_dri.so.orig"
DST = "libgallium_dri.so"
TEXT_BIAS = 0x4000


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
    cond = (orig >> 12) & 0xf
    if cond == 0x8:
        new_cond = 0x2
    elif cond == 0x9:
        new_cond = 0x3
    else:
        raise ValueError(f"Unexpected condition code {cond:#x} at {vma:#x} (insn={orig:#010x})")
    return (orig & ~(0xf << 12)) | (new_cond << 12)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--shift", type=int, default=15, choices=[14, 15], help="14=16384, 15=32768")
    args = ap.parse_args()
    N = 1 << args.shift
    imm12_n = N >> 12
    sh = args.shift

    shutil.copyfile(SRC, DST)
    with open(DST, "r+b") as f:
        buf = bytearray(f.read())
        read_u32 = lambda off: struct.unpack_from("<I", buf, off)[0]
        write_u32 = lambda off, val: struct.pack_into("<I", buf, off, val)

        ro_sites = [
            (0x6c664, 0x400, N, "pool1[0].descriptorCount"),
            (0x6c66c, 0x400, N, "pool1[1].descriptorCount"),
            (0x6c9b4, 0x400, N, "pool0[0].descriptorCount"),
            (0x6c9bc, 0x400, N, "pool0[1].descriptorCount"),
            (0x6caa8, 0x400, N, "bind0.descriptorCount"),
            (0x6d508, 0x400, N, "bind1.descriptorCount"),
            (0x6d268, 0x400, N, "bind2.descriptorCount"),
            (0x6c7b8, 0x400, N, "bind3.descriptorCount"),
        ]
        for off, exp, new, desc in ro_sites:
            assert read_u32(off) == exp, f"{desc} @ {off:#x}"
            write_u32(off, new)

        specs = [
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
            (0xca37b8, 0x52808001, enc_movz_w(1, 0, N), "ctx_create: util_idalloc_init #1"),
            (0xca37cc, 0x52808001, enc_movz_w(1, 0, N), "ctx_create: util_idalloc_init #2"),
            (0xca37f8, 0x52940000, enc_movz_w(0, 1, (40 * N) >> 16), "ctx_create: malloc(40*N) #1"),
            (0xca3828, 0xf140291f, enc_cmp_imm_lsl12(8, True, (40 * N) >> 12), "ctx_create: loop cmp 40*N #1"),
            (0xca3a70, 0x52840000, enc_movz_w(0, 1, (8 * N) >> 16), "ctx_create: malloc(8*N) #1"),
            (0xca3a80, 0x528c0000, enc_movz_w(0, 1, (24 * N) >> 16), "ctx_create: malloc(24*N) #1"),
            (0xca3af0, 0x52808001, enc_movz_w(1, 0, N), "ctx_create: util_idalloc_init #3"),
            (0xca3b04, 0x52808001, enc_movz_w(1, 0, N), "ctx_create: util_idalloc_init #4"),
            (0xca3b30, 0x52940000, enc_movz_w(0, 1, (40 * N) >> 16), "ctx_create: malloc(40*N) #2"),
            (0xca3b60, 0xf140291f, enc_cmp_imm_lsl12(8, True, (40 * N) >> 12), "ctx_create: loop cmp 40*N #2"),
            (0xca3c24, 0x52840000, enc_movz_w(0, 1, (8 * N) >> 16), "ctx_create: malloc(8*N) #2"),
            (0xca3c34, 0x528c0000, enc_movz_w(0, 1, (24 * N) >> 16), "ctx_create: malloc(24*N) #2"),
            # zink_create_texture_handle / delete / resident
            (0xcadc48, 0xd376d6a8, enc_lsl_x_imm(8, 21, sh), "create_tex_handle: lsl x8, x21, sh"),
            (0xcadcac, 0xf10ffc3f, enc_cmp_imm_lsl12(1, True, imm12_n), "del_tex_handle: cmp x1, N"),
            (0xcadcb8, 0x9a888136, patch_csel_hi_to_hs(0x9a888136, 0xcadcb8), "del_tex_handle: csel x22, hs"),
            (0xcadea0, 0xf10ffc3f, enc_cmp_imm_lsl12(1, True, imm12_n), "res_tex_handle: cmp x1, N"),
            (0xcadeb4, 0x9a898148, patch_csel_hi_to_hs(0x9a898148, 0xcadeb4), "res_tex_handle: csel x8, hs"),
            (0xcadf08, 0xd110029a, enc_addsub_imm_lsl12(True, True, 26, 20, imm12_n), "res_tex_handle: sub x26, x20, N"),
            (0xcadf18, 0xf110029f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_tex_handle: cmp x20, N (#1)"),
            (0xcadfac, 0xf110029f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_tex_handle: cmp x20, N (#2)"),
            (0xcae7e8, 0xf110029f, enc_cmp_imm_lsl12(20, True, imm12_n), "res_tex_handle: cmp x20, N (#3)"),
            # zink_create_image_handle / delete / resident
            (0xcae94c, 0xd376d6e8, enc_lsl_x_imm(8, 23, sh), "create_img_handle: lsl x8, x23, sh"),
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
            (0xcc1ea8, 0x8b0a2908, enc_add_x_lsl(8, 8, 10, sh), "update_bindless: add x8, x8, x10, lsl sh"),
            # NIR compiler bindless array type
            (0xd37b38, 0x52808001, enc_movz_w(1, 0, N), "handle_bindless_var: array N"),
            (0xd4373c, 0x52808001, enc_movz_w(1, 0, N), "lower_bindless_instr: img array N"),
            (0xd4380c, 0x52808001, enc_movz_w(1, 0, N), "lower_bindless_instr: sampler array N"),
        ]
        for vma, exp, new, desc in specs:
            off = vma - TEXT_BIAS
            assert read_u32(off) == exp, f"{desc} @ {vma:#x}"
            write_u32(off, new)
        f.seek(0); f.write(buf); f.truncate()

if __name__ == "__main__":
    main()
```

### D. `classes.dex` (`TheWitnessDownloaderActivity.smali`, `0090@1558`, `w215`+)
Replaces lines `254..399` of `smali/com/nvidia/thekla/witness/TheWitnessDownloaderActivity.smali` (removes `Lru/lenovo/banner;->lenovo`, OBB size dialog, controller check, and license downloader; compiled cleanly via `apktool`):
```smali
.method public onCreate(Landroid/os/Bundle;)V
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
.end method
```

---

## 5. Missing `repack_w221.py` & Path Mismatches

Neither `repack_w220.py` (`0090@4209`) nor `repack_w221.py` (`0090@5082`) was committed to `src/`. Full `repack_w221.py` (with Linux `/run/media/akram/...` paths that must be parameterized for Windows `C:\Users\A\Projects\witness-android`):
```python
#!/usr/bin/env python3
import argparse, os, subprocess, zipfile

WDIR = "/run/media/akram/A01A0BDC1A0BAE7A/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0"
DEFAULT_BASE = os.path.join(WDIR, "out", "w220-signed.apk")

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base", default=DEFAULT_BASE)
    ap.add_argument("--out", default=os.path.join(WDIR, "out", "w221-signed.apk"))
    ap.add_argument("replacements", nargs="*", help="zip_path=local_path")
    args = ap.parse_args()
    reps = dict(r.split("=", 1) for r in args.replacements)
    raw_apk = args.out + ".raw.apk"
    aligned_apk = args.out + ".aligned.apk"
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with zipfile.ZipFile(args.base, "r") as zin, zipfile.ZipFile(raw_apk, "w") as zout:
        for info in zin.infolist():
            if info.filename.startswith("META-INF/"):
                continue
            ni = zipfile.ZipInfo(info.filename, date_time=info.date_time)
            ni.external_attr = info.external_attr
            if info.filename in reps:
                with open(reps[info.filename], "rb") as f:
                    data = f.read()
                ni.compress_type = zipfile.ZIP_STORED
            else:
                data = zin.read(info.filename)
                ni.compress_type = (
                    zipfile.ZIP_STORED
                    if info.filename.endswith(".so") or info.compress_type == zipfile.ZIP_STORED
                    else zipfile.ZIP_DEFLATED
                )
            zout.writestr(ni, data)
    subprocess.check_call(["zipalign", "-p", "-f", "4", raw_apk, aligned_apk])
    subprocess.check_call([
        "apksigner", "sign",
        "--ks", "tools/keys/witnesstest.keystore",
        "--ks-key-alias", "witnesstest",
        "--ks-pass", "pass:android",
        "--key-pass", "pass:android",
        "--out", args.out,
        aligned_apk,
    ])
    for p in (raw_apk, aligned_apk):
        if os.path.exists(p):
            os.remove(p)

if __name__ == "__main__":
    main()
```

### Path Mismatches Requiring Update for `@code-and-pipeline`
- **Hardcoded Linux paths** in `0090c10c` scripts: `/run/media/akram/A01A0BDC1A0BAE7A/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0` and `/home/akram/Android/build-tools/34.0.0/{zipalign,apksigner}` → must point to Windows repo / Android SDK build-tools.
- **Hardcoded deleted Hermes scratch path** in [src/pack_stack.py](file:///C:/Users/A/Projects/witness-android/src/pack_stack.py#L13) (`witness-p0` pruned on Windows) and `build-mesa` / `mesa_aar/arm64/` → repo's `build-mesa/` contains Mesa `26.3.0` Freedreno (not Kopper `25.0.7`), and `builds/w128-signed.apk` contains older Mesa `23.0.4` (`12.5 MB` `libgallium_dri.so`).
- **Signing keystore:** `tools/keys/witnesstest.keystore` (referenced by [src/tools/sign.sh](file:///C:/Users/A/Projects/witness-android/src/tools/sign.sh) and `repack_w221.py` — note top-level `tools/` in repo appeared empty in listing; verify keystore availability before signing or regenerate debug keystore if rebuilding standalone).

---

## 6. CRITICAL MISSING BINARIES & ARTIFACTS (Flagged)

**`@code-and-pipeline` CANNOT rebuild `w221-signed.apk` from `C:\Users\A\Projects\witness-android\src\` and `builds/` alone.** While **100% of custom C shim source edits** ([egl_mesa_shim.c](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c), [libGLESvX.c](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c), [nvsi_stub.c](file:///C:/Users/A/Projects/witness-android/src/nvsi_stub.c)), **all binary patch offsets**, and **the smali/`android.variables` diffs** are recovered above, the following prebuilt native `.so` binaries are **completely absent** from both this Windows repository and JSONL text transcripts:

| Missing Prebuilt Artifact | Exact Role & Size in `w221-signed.apk` | Recoverability |
|---|---|---|
| **`mesa257/libgallium_dri.so`** (`Mesa 25.0.7 git-0258c8e57c`) | `17,970,152 B` (`.orig sha256 77b9ab03...`, patched `75` hunks → `1827e748...`) — desktop GL 4.6 Zink/Kopper driver. | **MISSING from repo.** Pull from installed `w221` APK on S23 Ultra, restore from upstream `LXK-98/zalith-voxy` Mesa `25.0.7`, or rebuild Mesa `25.0.7` (`git-0258c8e57c`). |
| **`mesa257/libEGL_mesa.so`** | `597,440 B` (patched `0x2c600` / `0x2c614` `_eglLog` NOPs). | **MISSING from repo.** Pull from `w221` APK on phone or `zalith-voxy` prebuilts. |
| **`mesa257/{libglxshim.so, libhardware.so, libcutils.so}`** | `261,600 B`, `5,664 B`, `6,840 B`. | `libcutils.so` / `libhardware.so` can be compiled from [src/cutils_stub.c](file:///C:/Users/A/Projects/witness-android/src/cutils_stub.c) & [src/hw_stub.c](file:///C:/Users/A/Projects/witness-android/src/hw_stub.c); `libglxshim.so` must match Mesa 25.0.7 (`builds/w128-signed.apk` also has `261,600 B` `libglxshim.so`, verify exports). |
| **`banners_20261115/libvulkan_freedreno.so`** | `8,382,168 B` (`Mesa Turnip v27.0.0-20261115`, `git 9591426`). | Fetch directly: `https://github.com/The412Banner/Banners-Turnip/releases/download/v27.0.0-20261115/Turnip-v27.0.0-20261115.zip`. |
| **`fcl/libs/{libandroidnsbypass,liblinkerhook,libvkshim}.so`** | `20,880 B`, `6,608 B`, `15,456 B` (`vulkan-loader-NS` + `libvulkan.so` hook). | Extract from upstream Fold Craft Launcher (`fcl.apk`) or pull from `w221` APK on S23 Ultra. |
| **`libc++_shared.so`** (NDK r26 `arm64-v8a`) | `1,292,896 B` (`0x4000`-aligned; runtime dep of `libandroidnsbypass.so`). | Copy from local Android NDK (`26.1.10909125` `sources/cxx-stl/llvm-libc++/libs/arm64-v8a/libc++_shared.so` / `sysroot/usr/lib/aarch64-linux-android/`). |
| **`tools/keys/witnesstest.keystore`** | APK v1/v2/v3 signing key used by `sign.sh` & `repack_w221.py`. | **Not seen in `tools/` listing**; verify location or extract/create signing key. |
| **`replay_dualsense_sync.c` & `/tmp/w221_work/walk_bench.py`** | Test harnesses created in Linux `/tmp/` (`0090@5288..5480`). | Not needed inside `w221-signed.apk`, only for automated `uinput` regression replay. |
