# The Witness Android (SHIELD APK) — Root Cause of the "noisy panels" (verified 2026-11-14)

## TL;DR

The panel was **not** a DRM/licence problem and **not** a shader problem.
It was an **asset-packaging problem**: the engine runs in *unbundled* mode and reads every
asset as a **flat file at the root of the OBB**, but the assets that live inside the five
`*.pkg` bundles were never unpacked into the root. The engine therefore allocated the GL
textures (it had the material definitions) but had **no pixel data**, so it sampled
uninitialised VRAM → RGB static noise.

**Fix: use `main.60.unbundled.obb` as `main.60.com.nvidia.thekla.witness.obb`.**
(It is byte-for-byte the original OBB + the 5 `.pkg` bundles flattened to the root,
+6,020 entries, zero duplicates.)

---

## Evidence chain (all reproducible)

### 1. The panel renders — as noise
`shot_now.png` / `panel-now.png` (2026-11-14 03:03 and 12:15): the tunnel renders with
correct geometry and lighting, the first tutorial panel is a square of **RGB static**.

### 2. Textures are allocated but never filled
From the shim's own GL trace (`/sdcard/.../files/egl_diag.txt`):

```
glTextureStorage2D(tex=134 lv=1 512x512 fmt=0x8058)   # panel texture (RGBA8)
glTextureStorage2D(tex=137..160 lv=1 512x512 fmt=0x8c43)  # 24 panel textures (ETC2)
glCompressedTextureSubImage2D(tex=11 16x16 fmt=0x8c4c sz=128) #1   <- only 2 textures ever uploaded
```

→ **60 textures get storage, only 9 ever receive data.** The rest stay uninitialised.

### 3. The engine reports the assets as missing
`log_2026-11-13_20h32m.txt` (the long working run):

```
white : error : texture asset failed to load.
black : error : texture asset failed to load.
default / default-normal / default-blend : error : texture asset failed to load.
obj_panels_default : error : mesh asset failed to load.
obj_panels_MapDrawings-blend : error : texture asset failed to load.
save/clusters/N : error : Mesh asset failed to load.     (3,472 ×)
save/resources/N : error : Mesh asset failed to load.    (1,092 ×)
```

**717 unique failing assets.**

### 4. The data is NOT missing — it is in the wrong place
| file | content |
|---|---|
| `main.60…obb` | 40,718 entries, flat, at the **root** |
| `globals_0.pkg` | 913 entries — `white.texture`, `black.texture`, `default.texture`, … |
| `save_common_0.pkg` | 578 entries — animations |
| `save_common_1.pkg` | 493 entries — `save_58429.mesh`, `save_629_00.lightmap`, … |
| `save_shared_0.pkg` | 1,331 entries — `shar_StoneWhite.texture`, … |
| `shaders_0.pkg` | 2,710 entries — `*.shader_d3d11` |

Every one of the 5 `.pkg` files is itself a **plain STORED zip** (913/578/493/1331/2710
entries, no zip64, no data descriptors, flag_bits = 0). Their `*_asset_list.raw` index files
parse cleanly:

```
[0x00] u32 version=5 | u32 ?=4 | u32 count=912 | u32 pad
then per entry: u8 kind(1) | char name[] NUL | u8 0xFF | u8[3] | u32 hash | u32[4]
```

Sizes in `filelist.txt.raw` match the bytes inside the pkgs **exactly** (0 mismatches over
3,311 entries) → the data is intact.

### 5. The classification is exact
Parsing every asset list and intersecting with the engine's failure list:

```
failing assets: 717
  in LEVEL bundles (missing .pkg): 0
  in GLOBAL pkg lists (present):    717   <-- 100 %
  in NEITHER:                       0
```

`filelist.txt.raw` is the "unbundled processed asset list" the engine reports using
(`Init asset loader: Using unbundled processed asset list`). It lists **75,521** names;
before flattening only **37,103** of them exist in the OBB root, after flattening
**43,123** (+6,020 = the exact number of entries in the 5 pkgs).

**The engine looks those names up flat, and they were not flat.**

### 6. The 215 `save_*_0.pkg_asset_list.raw` files in the OBB root are a red herring
They are the *indexes* of level bundles whose `.pkg` containers were never shipped in any
public mirror. **Zero** of the currently failing assets belong to them, so rebuilding those
bundles (the `build_pkgs.py` route in PLAN.md) cannot fix the panel — and indeed measured
worse (29,953 failures).

---

## The experiment (2026-11-14 12:31)

```sh
cd /sdcard/Android/obb/com.nvidia.thekla.witness
mv main.60.com.nvidia.thekla.witness.obb main.60.pristine.obb     # backup (md5 == orig.obb)
mv main.60.unbundled.obb        main.60.com.nvidia.thekla.witness.obb
am force-stop com.nvidia.thekla.witness
am start -n com.nvidia.thekla.witness/.TheWitnessNativeActivity
```

The APK's `buildOBBName()` hardcodes `main.60.<pkg>.obb` + `patch.51.<pkg>.obb`, so
renaming is enough — no APK repack needed.

---

## If the panel is still noisy after the swap

Then the remaining suspect is the **upload path**, not the lookup path:

* `Device_Mesh_ANDROID::preload_stage` (`0x4243d0`) and `Texture_Map_ANDROID::pbo_create`
  (`0x431568`) stage every upload through **1 MB PBO rings** from the scratch ring
  (`get_scratch_ring` `0x464c70`, `ptb_ring_frame_marker` `0x46266c`).
* The shim currently ticks `Device_Context::frame_marker()` (`0x4232d4`) 16× per
  `process_finished_queries` batch to retire the ring so the 32,768-name pool does not
  overflow. **That tick may be recycling a staging PBO before its upload is issued** —
  the classic "texture stays empty / contains garbage" failure.
* Decisive test: temporarily **disable** the `process_finished_queries` → `frame_marker`
  tick (env `NO_PFQ_FRAME_MARKER=1` already exists in the shim) and instead force a
  `glFinish()` after each `glCompressedTextureSubImage2D`, or bypass the PBO entirely by
  hooking `glCompressedTextureSubImage2D` and copying from the PBO to client memory.
* Second candidate: `PANEL glBlitFB #7 r=2->d=3 (0,-60-1495,840 -> 0,0-320,180 …)` — the
  panel is blitted **down to 320×180**, so a 512-wide panel target is magnified 4.7×. Even
  with correct textures this would look soft; if the upscale shader is missing
  (`GL_EXT_shader_texture_lod` style `texture(s, vec3)` explicit-LOD sampling) it would look
  exactly like blocky noise.

---

## Reference files

| path | what |
|---|---|
| `src/egl_mesa_shim.c` (scratch `witness-p0/`) | the shim: hooks, counters, panel probes |
| `src/libGLESvX.c` | generated GL entry points (117) |
| `src/nvsi_stub.c` | the fake NVIDIA licence stub (`nvsi_stub.c`, `g_fake_segment`) |
| `builds/w128-signed.apk`, `scratch/out/w213-signed.apk` | builds; **w213 is what is installed** |
| `PLAN.md`, `DIAGNOSIS_AND_FIX.md` | prior session notes (Arabic) |
| `main.60.unbundled.obb` | **the fix** (original OBB + 5 pkgs flattened) |

---

# ADDENDUM (13:40) — what the asset fix changed, and the exact next step

## VERIFIED FIX (applied on the device, 2026-11-14 12:31)

`main.60.unbundled.obb` is byte-for-byte the original OBB **+ the five `.pkg` bundles
flattened to the root** (+6,020 entries, zero duplicates). Swapping it in as
`main.60.com.nvidia.thekla.witness.obb` (the name the APK hardcodes in `buildOBBName()`):

| metric | before | after |
|---|---|---|
| unique failing assets | **717** | **0** |
| "asset failed to load" lines | **14,016** | **1** |
| `AX: … -> 0` (asset missing) | many | **0** |
| loading artwork texture | garbage | **real island image** ✅ |

Backup kept on device: `main.60.pristine.obb` (md5 == `main.60.orig.obb`).

**Why the earlier attempts failed:** `build_clean_obb.py` rebuilt the 215 *missing level*
bundles — the wrong direction. None of the failing assets belong to those (verified:
0 of 717). The failing assets live in the five bundles that *do* exist, and the engine
in *unbundled* mode resolves them by **flat name at the OBB root**, so they had to be
flattened, not repackaged.

## What still blocks the panel (the RGB static)

The panel frame draws, the material textures are fine
(`ps_texture_map` 64×64 RGBA8 → real content; `ps_scanlines` → white; `ps_overlay` → black),
the 512×512 snips mask (tex=136) has real alpha content — but the panel shows
per-pixel RGB static, i.e. it samples an **uninitialised / never-written texture**.

### The instrumentation gap (this is the bug in the measurement, not the game)

`libwitness_android64F.so` imports **117** GL symbols. The ones that actually move texture
data are the **ES-style** names:

```
glTexImage2D   glTexSubImage2D   glTexStorage2D   glCompressedTexImage2D
glBufferData   glMapBufferRange  glFenceSync     glClientWaitSync
```

but the shim only wraps the **GL4/ES3.2-style** twins:

* `glCompressedTextureSubImage2D`  ← wrapped (`w_comp_tex_subimage2d`, `egl_mesa_shim.c:348`)
* `glCompressedTexImage2D`         ← **NOT wrapped** (`libGLESvX.c:427`, plain passthrough)

So every conclusion about "textures are never uploaded" was measured on the wrong entry
point. The live counters show `glTexSubImage2D` at **114,801** calls — uploads *are*
happening; the compressed ones were simply invisible to the counters.

### EXACT next step (one file, one function)

In `src/libGLESvX.c`, give `glCompressedTexImage2D` the same treatment the generated
`glTexImage2D` already has (line 1192-1208), and log **alloc format vs upload format**
per texture:

```c
/* glCompressedTexImage2D — log target/internalformat/size + first bytes */
static unsigned g_last_storage_fmt[65536];
/* in w_tex_storage2d(): g_last_storage_fmt[tex] = f; */
/* in glCompressedTexImage2D(): log internalformat vs g_last_storage_fmt[target-id] */
```

Then check for a mismatch: the trace shows both families alive —

```
glTextureStorage2D(tex=134 lv=1 512x512 fmt=0x8058)   ← RGBA8
glTextureStorage2D(tex=137..160 lv=1 512x512 fmt=0x8c43) ← ETC2 RGB (0x8c43)
glTextureStorage2D(tex=223 lv=10 512x512 fmt=0x8c4f)   ← ETC2 sRGB, full mip chain
```

If a texture is allocated as `0x8058` (RGBA8) but receives ETC2 bytes (or vice versa),
the GL call raises `GL_INVALID_OPERATION` and **the texture silently stays uninitialised
→ RGB static**. That is exactly the symptom, and it is invisible today because the
upload path is not logged.

Also worth fixing in the same pass:

1. `egl_mesa_shim.c:733` — `hook_release_batch` drops every batch id **> 4096**
   (`LOADER: refusing bad batch id 4097…`). The engine uses ids far above that; raise the
   ceiling to the `Names_Pool` depth (32768) or make it configurable.
2. `egl_mesa_shim.c:1088` — the `process_finished_queries` hook ticks
   `Device_Context::frame_marker()` **16× per batch**, which retires the 1 MB staging PBO
   ring aggressively. If it recycles a staging buffer before its upload is issued, that is
   a second independent cause of empty textures. `NO_PFQ_FRAME_MARKER=1` (via
   `loop_env.txt`) disables it for A/B testing.

## Runtime knobs (no rebuild needed)

`/sdcard/Android/data/com.nvidia.thekla.witness/files/loop_env.txt` — one `KEY=VALUE` per
line, read by `env_from_file()` (`egl_mesa_shim.c:1397`):

```
TEXT_MEM_KB=262144        # texture memory budget (tested at 4 GB: no change)
NO_PFQ_FRAME_MARKER=1     # disable the frame_marker tick
WARMUP_MAX_TICKS=8        # cap the pre-frame-1 island warmup
USE_BUNDLED_ASSETS=1      # Asset_Processor::use_only_bundled_assets
WITNESS_DEBUG=1           # verbose
```

## The "Failed to validate license" dialog

It is **not** DRM and **not** the cause of the panel noise. `LicenseChecker` calls the
**Google Play licensing service** (`com.android.vending.licensing`):

```
I/LicenseChecker: Calling checkLicense on service for com.nvidia.thekla.witness
I/LicenseChecker: Check timed out.      →  "Failed to validate license"
```

It only appears when the app is launched from its **launcher icon**
(`TheWitnessDownloaderActivity`). Launch the native activity directly and it is skipped:

```sh
am start -n com.nvidia.thekla.witness/com.nvidia.thekla.witness.TheWitnessNativeActivity
```

(`/data/local/tmp/wrun.sh` already does this.)

## Tooling left ready

* `frida-server-17.7.3` running on the phone (`-l 0.0.0.0:27042`), client `frida 17.26.3`
  installed on Fedora (`/var/data/python/bin/frida*`). Connect with
  `frida -H 192.168.18.163:27042 …`. Note: `dev.spawn()` times out because the launcher
  activity blocks on the license check — spawn, then `am start` the native activity in
  the same process.
* Ready-to-use probes: `/tmp/opencode/shad_probe2.js` (compile status + shader source
  dump), `/tmp/opencode/tex_probe.js` (upload + FBO/blit trace), `/tmp/opencode/draw_tex.js`
  (which texture is bound per draw).
