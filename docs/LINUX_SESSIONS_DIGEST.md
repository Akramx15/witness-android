# Linux Sessions Forensics Digest — The Witness Android (`w127` → `w221`)

Forensic synthesis of the Linux Antigravity engineering sessions for **The Witness** (`com.nvidia.thekla.witness`, NVIDIA SHIELD TV ARM64 v62, `6.0-2438415`) running natively on a **Samsung Galaxy S23 Ultra (`SM-S918B`, Snapdragon 8 Gen 2 / Adreno 740, Custom AOSP ROM)** via **Mesa 25.0.7 Zink/Kopper** + **Banners-Turnip**.

All facts below were mined directly from the Linux conversation logs and compared against the current Windows repository ([README.md](file:///C:/Users/A/Projects/witness-android/README.md), [HANDOFF.md](file:///C:/Users/A/Projects/witness-android/HANDOFF.md), [docs/INDEX.md](file:///C:/Users/A/Projects/witness-android/docs/INDEX.md), [docs/CHANGE-AUDIT.md](file:///C:/Users/A/Projects/witness-android/docs/CHANGE-AUDIT.md), and [src/](file:///C:/Users/A/Projects/witness-android/src)).

---

## 1. Audited Linux Sessions & Subagents

| UUID | Role | Scope & Outcome |
|---|---|---|
| `0090c10c-fb7c-42f1-bbe5-170e55520c22` | Coordinator / Main (`5,556` steps) | Drove `w214` → `w215` → `w219` → `w220` → `w221` + `implementation_plan.md` (continued from OpenCode `opencode.db` `SEQ 858..1123`, `w213`). |
| `21b10893-798f-443a-8433-a9fb33e77cd9` | `android-gfx-worker` (Phase 1/2) | Bundled `Banners-Turnip v27.0.0-20261115` (`w216`), built `w217` (`RGBA_8888`, `_eglLog` NOPs, pacing stats), ran Part A visual diagnosis + 25-run Part B matrix. |
| `6d6ec146-4f3c-49f8-99b6-130c801d0660` | Device Profiler & `w218` Bench | Frida 1-frame GL histogram (`12,766` calls), `simpleperf` callstacks, decoded `.android_shader` GLSL, built/tested `w218` (`32 MB` UBO ring `4.03x`), caught `SGSR=1` `textureSize` SIGSEGV. |
| `c63bf119-971e-4f99-b848-5a24efe9c61f` | REA Graphics & Resolution Analyst | Static Ghidra analysis (`image_base = 0x100000`) of `libwitness_android64F.so`: `GL_ALPHA_TEST`, `PREPASS_LOD_DISSOLVE`, `0x7cc008..0x7cc014`, `Render_Settings`, `apply_antialiasing`. |
| `8763e744-1c5b-424c-83fb-fbe7028b126d` | `upscale-researcher` | Designed drop-in single-pass `#version 150` SGSR v1 shader for `blit.fx` + Safe Hook Architecture + anti-shimmer trade-offs. |
| `85fa3887-07a1-42e1-8f62-7d8fbfaffc2d` | Turnip vs QCOM / DualSense Tester | Analyzed Turnip vs Adreno 740 native GLES/Vulkan, DroidDeck/GameNative, `4PDA`/REA porting limits; recorded `45s` real DualSense walkthrough + `walk_rec/` identifying `w220` LOD/pop-in & `f_06` bugs. |
| `45de5e12-06c1-45c2-a2dc-aad9bc549f9b` | GLES / `MobileGlues` Feasibility | Proved `MobileGlues` infeasible (`GL_NV_bindless_texture` UBO samplers, `Create_Bink_shaders` GL 4.3 compute, mandatory S3TC/RGTC); recommended `Zink + Turnip + libadrenotools`. |
| `636e74ca-3f23-4bd2-a93c-eb0491ebe018` | Binary Audit Worker (`libgallium_dri.so`) | Audited all `75` diff hunks between `mesa257/libgallium_dri.so.orig` and patched `w215+`; verified `VULKAN_PTR` path & driver WSI tables. *(Final summary hit Gemini filter after tool outputs were collected.)* |
| `1614ec76-366d-4bf4-b594-898da93db6ee` | Vulkan Loader / FCL REA Worker | Disassembled `fcl/libs/{libandroidnsbypass,liblinkerhook,libvkshim}.so`; diagnosed missing `libc++_shared.so` and `Banners-Turnip` missing `VK_KHR_android_surface` (`RELA -0x1`). *(Final summary hit Gemini filter after tool outputs were collected.)* |
| `dc49018e-f2b1-4bac-b8f5-7166b643ba0e` | Bundle/OBB Inspector | Confirmed `8,729` `Duplicate bundled asset` hits across `216` pkgs and `Asset_Loader::add_bundle` (`0x438760`); `rea` MCP timed out at steps 40–42 before `0090c10c` implemented `WITNESS_BUNDLE_FIX=1`. |
| `27327e0a`, `b2e54b1a`, `fae21d7b`, `cd460801` | Research Workers | Literature/repo surveys (`GameFrame`/`unbanished`, `XenonRecomp`, `MobileGlues-release`, `AndroidModLoader`/`REA`). |

---

## 2. Complete Milestone Timeline (`w127` → `w221`)

| Build | Date | Core Fixes Implemented | Measured Performance & Visual / Stability Result |
|---|---|---|---|
| **`w127`** (Windows repo baseline) | 2026-11-11 | `pack_stack.py`: `.dynstr` `libEGL.so`→`libEGX.so`, `libGLESv3.so`→`libGLESvX.so`; `nvsi_stub.c` (11 no-ops); Mesa 23.0.4 AAR; sign-in gate patch (`0x22cc18/1c`); `Sound_Handler`/`Sound_Player` mute (`0x2bf9b4`, `0x2c5a68`); unbundled OBB (`+6,020` entries cut asset errors `16,158 → 5..8`). | Boots & streams 41,985–46,343 entities; black frame, `~12 FPS`, hits `0x7fff` buffer pool crash or 285k scudo OOM unless PBO/ring retired. |
| **`w213`** (OpenCode `SEQ 858..1123`) | 2026-11-13/14 | Mesa 25.0.7 (`mesa257`); `hook_process_finished` ticks `frame_marker()` `16x` per batch (`WARMUP_MAX_TICKS`) so 1 MB PBO staging rings retire during load. | 3D world + tunnel render for first time; puzzle panels & hints show `64x64` RGB static (`tex=104`); startup stall / `refusing bad batch id`. |
| **`w214`** (`0090c10c@380..429`) | 2026-11-14 | Fixed `nvsiGetSharedSegment(void **out)` to write `*out = g_fake_segment; return 0` (`globals[0x3c8] = 1`); raised `hook_release_batch` ceiling `4096 → 1048576` (`libEGX.so` `121,544 B`, `libnvsi.so` `6,600 B`). | Clean `512x512` puzzle panels (`tex=141/143`) + `(A)` control hints visible; `refusing bad batch id` dropped `20 → 0`; focus mode enters (`mode=0`). |
| **`w215`** (`0090c10c@1475..2457`) | 2026-11-14 | 1. `nvsiRunSnippet()` syncs `+0x10→+0x00` (quat) and `+0x4c→+0x40/+0x64` (cam/ray origin) fixing `(A)` line-draw raycast.<br>2. `patch_bindless.py` (`69` sites: `8` `.rodata` + `61` `.text`) raises `ZINK_MAX_BINDLESS_HANDLES` `1024 → 32768` (fixes 360°/zone-load crash).<br>3. `lower_bindless_instr` NOPs at `0xd3f718` & `0xd3f7e4` fix `sampler3D` `hdr_to_ldr` `B == 0` green sky.<br>4. `TheWitnessDownloaderActivity.smali` bypasses `ru.lenovo.banner` + OBB/license check.<br>5. Patched `assets/data/android.variables` (`w_testB2`: `msaa 1`, `low_res_reflections true`, `do_foam_decals false`, `sun_shadow 256`, `cluster 28`, `lod 26`) & removed `WITNESS_RES_PCT=75` from `loop_env.txt`. | Relied on system Vulkan (Turnip module or QCOM); Harbor overview jumped from **`9.1–10.7 FPS`** (`3.53 GB` PSS, `2.27 GB` gfx, `87–98` queued `2990x1440` surfaces) → **`63.6–68.1 FPS`** standing (**`75.6–79.4 FPS`** moving), **`1.70 GB`** PSS, `669 MB` gfx, `4` surfaces; APK `32,618,301 B`. |
| **`w216`** (`21b10893@28..263`) | 2026-11-15 | Bundled **Banners-Turnip `v27.0.0-20261115`** (`8,382,168 B`) + FCL libs (`libandroidnsbypass.so`, `liblinkerhook.so`, `libvkshim.so`) + NDK `libc++_shared.so` inside APK (`VULKAN_PTR` exported from isolated `vulkan-loader-NS` opening `/system/lib64/libvulkan.so`). No root required. | Confirmed `libvulkan_freedreno.so` + `/dev/kgsl-3d0` mapped in-process; clean blue sky (`right_sky=(88.6, 161.0, 203.9)`). **`52.1–62.1 FPS`** initial (`32.8–40.4 FPS` pans), throttling to `28.4–36.1 FPS` (`475 MHz`). Fixed diagnostic latch note caught for `w217`. |
| **`w217`** (`21b10893@311..973`, `6d6ec146@1..873`) | 2026-11-15 | 1. NOP'd 2 `_eglLog` calls in `libEGL_mesa.so` (`0x2c600`, `0x2c614`).<br>2. Forced `format 0 → 1` (`RGBA_8888`) in `ANativeWindow_setBuffersGeometry` (`Native format mismatch = 0`).<br>3. Fixed `wdbg_enabled()` early latch, added `ZINK_DESCRIPTORS=auto` default, `CLOCK_MONOTONIC` 180-frame pacing telemetry, `WITNESS_SWAP_INTERVAL`, `WITNESS_NO_MTX_HOOKS`. | Idle shed `52.3–52.5 FPS` (`475 MHz`); heavy shed spot **`12.61 FPS` stand** (`220 MHz` DVFS stall) / **`26.27 FPS` pan** (`446 MHz` avg). Profiled **25-run Part B matrix**, Frida 1-frame `12,766` GL calls (`3,477` `glNamedBufferSubData`), `simpleperf`, & diagnosed shimmer + GMU black flash. APK `42,350,784 B`. |
| **`w218`** (`0090c10c@3378..3434`, `6d6ec146@885..1081`) | 2026-11-15 | Added `32 MB` (`4x8 MB`) persistent-coherent **`WITNESS_UBO_RING=1`** in `libGLESvX.c`, `WITNESS_FIX_STIPPLE=1`, `WITNESS_QUERY_MODE` (`0/1/2`), `WITNESS_ANISO` / `AA_MODE` / `MIP_QUALITY`, `apply_render_env_overrides` / `adjust_render_extents` (`+0x8c=0`). | **Default `WITNESS_SGSR=1` crashed 100%** at `lower_bindless_instr+0x4a8` (`libgallium_dri.so+0xd43ae8`) on `textureSize()`. With **`WITNESS_SGSR=0`**: **`50.84 FPS`** stand / **`50.97 FPS`** pan (`0 >33ms`, **4.03x** vs `w217`), `UBO` stalls `→ 0`. APK `42,379,456 B`. |
| **`w219`** (`0090c10c@3697..3997`) | 2026-11-16 | Fixed SGSR v1 (`textureSize()` replaced by `u_sgsr_inv_size` uniform + `OperationMode=1` Green luma); added `QUERY_MODE=3`; guarded `SHADER_QUALITY>=2` & `SHADOW_QUALITY>=2`; `ZINK_DEBUG=optimal_keys,gpl`. | SGSR v1 active cleanly (`prog=686/695`); `p1_disp50_res70_sgsr1` hit **`71.8 FPS`** stand / **`69.53 FPS`** pan. `simpleperf` & `Kopper` trace exposed `VK_SUBOPTIMAL_KHR` destroying/rebuilding swapchains `72x/sec`. |
| **`w220`** (`0090c10c@4207..4606`) | 2026-11-16 | 1. Vulkan proxy wrapping `VULKAN_PTR` (`vkQueuePresentKHR` suppresses `VK_SUBOPTIMAL_KHR`, `vkGetPhysicalDeviceSurfaceCapabilitiesKHR`).<br>2. `ANativeWindow_setFrameRateWithChangeStrategy(120.0)` (`vrr_switch=0`).<br>3. `mesa_got_cb` GOT hooks on `libEGL_mesa.so` (`getWidth`/`getHeight`/`query`) with **`16px` (`& ~15`) alignment**.<br>4. Restored **`WITNESS_QUERY_MODE=0`**, **`ZINK_DESCRIPTORS=compact`**, `ZINK_DEBUG=optimal_keys,gpl,noreorder`, `GALLIUM_THREAD=1`, `SUN_SHADOW_RES=256`. | Phase 1 Checkpoint (`loop_env.txt` cleared): Default (`DISP=60/RES=67`) **`79.77 FPS`** (`16.0ms max`, `idle_osc6=0.001%`, `black_frames=0`, `hang=0`); `max_d50_r60` **`87.85 FPS`**; `s3_d50_r100` (with `QM=3`) **`90.61 FPS`** pan / `99.5 FPS` peak. External DualSense walkthrough (`85fa`) later exposed `C4` `f_06` freeze, `m_10` pop-in, and `~480ms` bundle hitches. |
| **`w221`** (`0090c10c@5077..5555`) | 2026-11-16 | 1. **`WITNESS_BUNDLE_FIX=1` + `USE_BUNDLED_ASSETS=1`** (`Asset_Loader::add_bundle` `0x438760` hook checks ZIP/disk and short-circuits missing `save_*_0.pkg`).<br>2. `timed_egl_swap` >80ms spike telemetry (`SPIKE #...`).<br>3. Built `replay_dualsense_sync.c` (`EVIOCGRAB` + `EventHub` wait).<br>4. Tuned world defaults to **`C28 / L36 / DFE48 / CULL=0.004`** (`DISP=60 / RES=67`). | Final clean no-`loop_env.txt` verification (`w221-signed.apk`, **`42,371,264 B`**): **`78.72 FPS` avg** (`min 46.6`), **`60.9–61.0 FPS`** indoor vase room, **`76.8–109.2 FPS`** (`81–109`) outdoor; visual run **`73.68 FPS`** (`61.1` vase room); `0` bundle/duplicate errors (`1935→0`, `8729→0`); `0` GPU hangs; `f_06` dirt path unobstructed. |

---

## 3. Root-Cause Visual & Composition Fixes

1. **Green World / `B == 0` LUT Bug (`w215`):**
   - `hdr_to_ldr.fx` (`Program 272`) samples a 3D color-grading LUT (`sampler3D` inside bindless UBO). Mesa's `lower_bindless_instr` (`0xd43640`) reused `state->samplers[0]` (`Dim2D`) across `sampler2D` and `sampler3D`, truncating the `Z`/Blue LUT coordinate to `0`.
   - Fix (`0090c10c@1922`): NOP'd `cbnz x21` at `0xd437e4` (file `0xd3f7e4`) and `cbnz x22` at `0xd43718` (file `0xd3f718`) in `mesa257/libgallium_dri.so` (`1f 20 03 d5`). Verified in `w215`/`w216`: `right_sky=(88.6, 161.0, 203.9)`, `center_sky=(102.6, 176.5, 215.0)`.
2. **`64x64` Noise Puzzle Panels (`w214`) & Missing Hints:**
   - `nvsiGetSharedSegment(void **out)` previously returned `(long)g_fake_segment` instead of writing `*out = g_fake_segment; return 0;`. `_Z13update_camerav` (`0x2a557c`) marked `globals[0x3c8] = 0`, causing `Entity_Machine_Panel::set_render_parameters` (`0x1a4b00`) and `draw_hud_hints` (`0x27943c`) to substitute `noise_texture_2d` (`tex=104`, `64x64`).
3. **Pixel Format Mismatch & Log Flood (`w217`):**
   - Engine requested `format = 0`, defaulting surface to `RGB_565` (`0x4`) against `RGBA_8888` (`0x1`) EGLConfig, emitting `Native format mismatch: 0x4 != 0x1` and per-frame `_eglLog` spam in `libEGL_mesa.so` (`droid_swrast_get_drawable_info`). Fixed via `hook_ANativeWindow_setBuffersGeometry` (`format == 0 → 1`) and two `nop` patches (`0x2c600`, `0x2c614`).
4. **Foliage "PWM-like" Temporal Shimmer (`w217`–`w220`):**
   - `21b10893` MP4 frame analysis proved stationary shimmer (`IDLE`) was `0.00%` (ruling out `120 Hz` VRR and `LRZ`), climbing strictly with camera motion (`FAST osc6` `17.85–26.14%`).
   - `6d6ec146` decompressed all `15` `.android_shader` assets (`12-byte` header `ver=3, cflag=1` + `LZ4_decompress_fast`) and proved `prepass_grass`, `grass`, `foliage`, and `vegetation` execute a **4-tier `2x2` screen-door `gl_FragCoord & 1` `discard` stipple** for fade/LOD dissolve (`GL_SAMPLE_ALPHA_TO_COVERAGE` `0x809e` is never used; `GL_ALPHA_TEST` `0x0bc0` + `glAlphaFunc` is used instead). Fixed in `w218` via `WITNESS_FIX_STIPPLE=1` (`t1_pan_grass_crop.png` clean).
5. **Tree/Mountain Popping & Disappearance (`w219` → `w220`):**
   - `WITNESS_QUERY_MODE=3` returned stale `prev_res=0` when `GL_QUERY_RESULT_AVAILABLE == 0` without resetting on `glBeginQuery`/ID reuse, causing whole trees and mountains to flash out (`idle osc6=1.455%`, `max=8.856%`). Restoring **`WITNESS_QUERY_MODE=0`** dropped stationary oscillation to **`0.001%–0.002%`**.
   - `WITNESS_SUN_SHADOW_RES=128` caused yellow/dark shadow speckles on ground tiles; restoring **`256`** eliminated it cleanly (`p4_d67_r67_s256`).
6. **Intermittent ~1s Black Screen Flashes, `VK_SUBOPTIMAL_KHR` & `HWC CLIENT` (`w217` → `w220`):**
   - `screenrecord` showed `0` black rendered frames, isolating blackouts to two display/driver causes:
     1. **72x/sec Swapchain Thrashing (`w219`/`w220`):** `vkQueuePresentKHR` returned `VK_SUBOPTIMAL_KHR (1000001003)` on every frame (`preTransform` / extent mismatch), making Zink/Kopper destroy & recreate `6` Gralloc4 buffers + disconnect/reconnect the Surface every frame (`216/216` in 3s), flipping LTPO display VRR (`120HS ↔ 10HS`, `ss_dbg_tear`). Suppressed in `hook_vkQueuePresentKHR` + `ANativeWindow_setFrameRateWithChangeStrategy(120.0)` (`vrr_switch = 0`).
     2. **`RenderEngine` GMU Hangs (`w217`):** `libEGL_mesa.so` sets `GRALLOC_USAGE_HW_RENDER` (`0x200`) without UBWC, forcing `SurfaceFlinger` into `CLIENT` (`RenderEngine VK`). Turnip `20261115` without `enable_tp_ubwc_flag_hint` triggered `adreno-gen7-gmu: GPU hang detected` (`ctx_type VK status 00E504E7`), blanking physical display for ~1s. Testing `8G2-OneUI` (`0x2f6227` `0x00 → 0x01` UBWC hint) + `ZINK_DESCRIPTORS=compact` + `16px`-aligned `DISP_PCT` achieved `0` hangs and `black_frames = 0`. *(Full `HWC DEVICE` `0x800` overlay composition patch was deferred beyond Phase 1 since `0` black frames were achieved cleanly.)*
7. **Bundle Hitches (`~480ms`) & `f_06` / `m_10` World Streaming (`w221`):**
   - `main.60.orig.obb` ships only `5` `.pkg` archives (`globals_0`, `shaders_0`, `save_common_0/1`, `save_shared_0`), while `216` level pkgs exist only as `.pkg_asset_list.raw` in `filelist.txt.raw`. `add_bundle` (`0x438760`) probed ZIP/FUSE (`~35 ms/file`, totaling `480–504 ms` spikes) and logged `1,935` errors (or `8,729` `Duplicate bundled asset` when mixed). `WITNESS_BUNDLE_FIX=1` caches/short-circuits missing `.pkg` lookups (`0` errors, `0` spikes).
   - Raising `w220`'s aggressive culling (`C4/L18/CULL=0.006`) to **`C28 / L36 / DFE48 / CULL=0.004`** restored roofs/walls (`m_10`), prevented premature low-poly trees, and eliminated the `f_06` `CLUSTER_DIST=4` player movement freeze.

---

## 4. Shader Rewrites & Custom GLSL (`src/libGLESvX.c`)

Implemented inside [src/libGLESvX.c](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c) (notably **NOT** in stale [src/gen_gl_typed.py](file:///C:/Users/A/Projects/witness-android/src/gen_gl_typed.py)):

1. **NV → ARB Bindless Extension & Directive Rewriter (`glShaderSource`):**
   - Strips/rewrites `GL_NV_gpu_shader5` / `GL_NV_bindless_texture` to `#extension GL_ARB_bindless_texture : require` and `#extension GL_ARB_gpu_shader5 : enable` (needed because Mesa Zink rejects NVIDIA bindless extensions on desktop GL 4.6, while `Create_Bink_shaders` `#version 430 core` compute + UBO samplers inside `ps_all_per_item` / `vs_all_per_item` work under `ARB_bindless_texture`). Hoists `#extension` lines immediately after `#version`.
   - Note: `GL_NV_vertex_buffer_unified_memory` is probed at startup and never used (`45de5e12`).
2. **`2x2` Screen-Door Stipple Dissolve Bypass (`WITNESS_FIX_STIPPLE=1`):**
   - Intercepts foliage/grass shaders at `glShaderSource` ([libGLESvX.c L2070](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L2070-L2072)) and bypasses the 6 `gl_FragCoord.x/y & 1` `discard` fade branches (`STIPPLE: bypassed 6 stipple coords in shader 38`).
3. **Qualcomm SGSR v1 Single-Pass Companion Fragment Shader (`k_sgsr1_blit_ps`, [L668-833](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L668-L833)):**
   - Paired lazily as a companion program (`g_is_blit_prog` / `glUniformBlockBinding` mirroring) ONLY when `glUseProgram` targets `"blit"` on `FBO 0` during `Render::apply_antialiasing` (`0x245b74`).
   - Uses `#version 150` + `GL_ARB_bindless_texture` + `GL_ARB_gpu_shader5` (`OperationMode = 1` Green channel, `4x` `textureGather` + `1x` `texture`, `dFdx/dFdy >= 0.98` automatic `1:1`/downscale passthrough, `u_sgsr_inv_size` uniform avoiding the `textureSize` bindless NIR bug). Default `EdgeSharpness` (`WITNESS_SGSR_SHARP`) = `1.35` (`loc=5`).
4. **`32 MB` Persistent-Coherent UBO Ring (`WITNESS_UBO_RING=1`, [L349-470](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L349-L470)):**
   - Eliminates `3,477–3,526/frame` `glNamedBufferSubData` buffer-invalidation churn (`tc_invalidate_buffer`) by suballocating small (`<= 320 B`) repeated UBO updates in a `32 MB` (`4 x 8 MB`) persistently mapped coherent ring (`glBufferStorage` + `glBindBufferRange`, `256 B` aligned).
5. **Occlusion Query Caching (`WITNESS_QUERY_MODE`, [L1786-1829](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L1786-L1829)) & Anisotropic Sampling (`WITNESS_ANISO`, [L1922-1941](file:///C:/Users/A/Projects/witness-android/src/libGLESvX.c#L1922-L1941)):**
   - `0` = passthrough (safest, zero visual glitches), `1` = async cache, `2` = fake visible (`-29%` FPS penalty), `3` = last-seen cache (causes tree disappearance).

---

## 5. Key A/B Benchmark Matrices (`ZINK_*`, `GALLIUM_THREAD`, Presets, Final `w221`)

### A. `w217` Highlights (`21b10893` 25-run Part B @ `1495x720 -> 2990x1440`)
- Unpinned governor (`min_pwrlevel=8`): `B1_auto` `12.50 FPS` (`220 MHz`), `B1_lazy` `19.88`, `B1_db` `32.19`, `B2_gpl` `27.12`, `B2_optkeys` `30.76`, `B2_rp` `33.08` (`2` hangs).
- Locked `680 MHz` (`min_pwrlevel=1`): ALL `13` runs (`L_auto` `19.56`, `L_lazy` `17.50`, `L_db` `19.65`, `L_db_gpl` `19.51`, `L_db_glthread` `19.55`, `L_auto_swap1` `20.50`) hit the **`~19.5 FPS` (`51 ms`, `43–50%` GPU busy)** CPU serialization wall caused by `glNamedBufferSubData` (`0 >80ms` hitches when `680 MHz` locked).
- `6d6ec146` `GALLIUM_THREAD=0` in `w217` jumped to `27.59 FPS` (+36%) stand, **then OOM'd via `14.4 GB` `heaviest_task_dma_buf` -> `lmkd` kill** during pan; in `w218` `t2b_gallium_thread0` dropped to `32.30/32.80 FPS` with `501–525 ms` hitches and **`6` GPU hangs**. Keep **`GALLIUM_THREAD=1`** (`+4.4..+7.3 FPS` in `w220` vs `0`).

### B. `w218` Test 1 / Test 2 / Test 3 (`6d6ec146`, `SGSR=0`, `UBO_RING=1`, `DISP=100%`)
| Run / Group | Stand FPS (`ms`) | Pan FPS (`ms`) | CLK (MHz) | `ahb/hang` | Finding |
|---|---:|---:|---:|---|---|
| `t1_default_sgsr0` | **50.84** (`19.67`) | **50.97** (`19.62`) | `719` | `140 / 1` | **4.03x** `w217` (`12.61`), `0 >33ms`, clean foliage (`SLOW osc6=3.28%`). |
| `t2_qmode0` (`QUERY_MODE=0`) | **49.05** (`20.39`) | **50.36** (`19.86`) | `719` | `110 / 2` | Normalized to `680`: `~46.4 / 47.6`. Winner (correct occlusion culling). |
| `t2_qmode1` (`QUERY_MODE=1`) | **46.32** (`21.59`) | **48.22** (`20.74`) | `680` | `110 / 2` | Matches `qmode0` within `~1%`. |
| `t2_qmode2` (`QUERY_MODE=2`) | **33.08** (`30.23`) | **38.22** (`26.17`) | `680` | `110 / 0` | **-29% FPS**: fake visibility forces hidden shed geometry to draw. |
| `t2b_zink_debug_gpl` | **48.05** (`20.81`) | **49.32** (`20.27`) | `680` | `120 / 0` | Cleanest `w218` driver config (`0 >33ms`). |
| `t2b_glthread_true` vs `false` | `48.07` vs `48.21` | `43.19` vs `41.49` | `680/577` vs `543` | `120/0` vs `110/1` | `mesa_glthread=true` neutral/slightly smoother during pan (`35` vs `57 >33ms`). |
| `t3cool_res50/67/100` (`AA=2,MIP=1,ANISO=4`) | `36.27 / 33.08 / 27.71` | `45.93 / 38.05 / 30.22` | `680` | `100 / 1..2` | Native `1495x720` (`use_disp=0`) beat `RES_PCT=50` (`1494x720`) by `+5.2..6.4 ms` because lake occlusion test flipped `0 → +619` draws/frame. |

### C. `w220` Driver, Vulkan, Descriptor & Preset Matrix (`0090c10c`)
- **Turnip `20261115` vs `20261110-r3` (`DISP=100%, RES=50%, CLU4`, `719 MHz`):**
  - `20261115` + `lazy` + `noreorder`: **`77.61` stand / `84.49` pan** (`hang=0`), vs `compact`: `76.03 / 83.25` (`hang=0`), vs **`UBO_RING=0`**: `64.32 / 69.40` (`UBO_RING` = `+11.7..+13.9 FPS`).
  - `20261110-r3` + `compact`: `77.15 / 82.20` (`hang=0`), but with `lazy` dropped to `680 MHz` + **`gpu_hang=3`**.
- **Step 3a/3b & `final_ab` (`QM=0` vs `QM=3`, `SGSR=1`):**
  - `s3_d50_r100` (`QM=3`!): **`82.47` stand / `90.61` pan** (`99.5 peak`), `s3_d67_r75`: `79.55 / 87.84`, `v6_qm3_compact`: `83.47 / 77.59` (**glitched trees**: `idle osc6=1.455%`).
  - With `QM=0` (`p1..p6`, `compact`): `p2_d50_r67` `85.93` stand / `73.66` walk (`hang=1` unaligned), `p3_d60_r70` `79.27 / 68.12` (`hang=0`), `p4_d67_r67_s256` `75.40 / 65.20` (`hang=0`, clean ground shadows), `p5_nodbg` `73.80 / 62.19` (`51.9ms` max, `gt33=3`).
  - Final `w220` defaults (`ver_default_no_env`: `DISP=60/RES=67`, `QM=0`, `compact`, `optimal_keys,gpl,noreorder`, `16px`-aligned `1792x864`, `C4`): **`79.77 FPS`** stand / `70.04` walk (`max 16.0ms`, `hang=0`, `blk=0`); `max_d50_r60`: **`87.85 FPS`** (`hang=0`, `blk=0`).

### D. `w221` Thermally-Neutral (`VIRTUAL-SKIN <= 40.9°C`) `45s` DualSense Walkthrough (`DISP=60/RES=67`, `BUNDLE_FIX=1`)
| Config | Avg FPS | Min FPS | Post-boot `max_ms` | Vase Room (`#1440–1800`) | Visual Notes |
|---|---:|---:|---:|---:|---|
| **`C28 / L36 / DFE48 / CULL=0.004`** **(w221 default)** | **`78.41`** (`79.73` w/ shots) | **`46.7`** | **`89.3 ms`** (`1 >80ms`) | **`57.4–60.9 FPS`** | Full glass-factory roofs/walls (`m_10` fixed), full pink & olive foliage (`f_06` verified). |
| `C32 / L38 / DFE50 / CULL=0.004` | `75.47` | `45.7` | `365.2 ms` | `45.7–47.4 FPS` | Pulls heavy cluster inside building. |
| `C36 / L36 / DFE48 / CULL=0.004` | `76.38` | `46.3` | `87.5 ms` | `46.3–47.5 FPS` | Good visuals, `-13 FPS` inside vase room. |
| `C48 / L42 / DFE56 / CULL=0.004` | `73.10` | `44.8` | `92.3 ms` | `45.2–47.6 FPS` | Longer draw distance, slower everywhere. |
| `C64 / L48 / DFE64 / CULL=0.004` | `65.22` | `40.1` | `84.0 ms` | `40.1–46.7 FPS` | `-13.2 FPS` vs `C28/L36`. |

- **Final `w221-signed.apk` Clean Verification (no `loop_env.txt`):**
  - **`final_w221_perf` (no screencap):** **`78.72 FPS` avg**, `min 46.6`, **`60.9–61.0 FPS` indoor (vase room)**, **`76.8–109.2 FPS` (`81–109` outdoor)**, `0` bundle errors, `0` duplicates, `0` GPU hangs (`2` OS spikes only: `#890` DualSense connect / `#2665` Wi-Fi/BT).
  - **`final_w221_vis` (6 screencaps):** **`73.68 FPS` avg**, `min 49.6`, `61.1 FPS` vase room, `89.9 ms` post-boot max.

---

## 6. Upscaling / FrameGen Evaluation & 4-Phase Roadmap

### Upscaling & FrameGen (`0090c10c@2801, 4606` + `8763e744`)
- **Qualcomm SGSR v1 (`SnapdragonGameStudios/snapdragon-gsr`) — SELECTED ✅:**
  - Single pass (`4x textureGather + 1x texture`), ~`0.30 ms` at `1080p` / ~`0.45–0.55 ms` at `2990x1440` on Adreno 740, stays resident inside `3 MB` GMEM. Injected into `"blit"` at `Render::apply_antialiasing` (`0x245b74`), which runs strictly **after** `Tone_Mapper_ANDROID::process` (`GL_R11F_G11F_B10F` → `GL_SRGB8_ALPHA8`) and **before** `2D HUD/Menu/Puzzle` rendering on `FBO 0`.
- **AMD FSR 1.0 — REJECTED ❌:** Requires 2 passes (`EASU + RCAS`: `12 textureGather + 5 texelFetch` + full-res intermediate buffer) spilling out of `3 MB` GMEM.
- **Qualcomm SGSR v2 & FrameGen (`AFME` / `GL_QCOM_frame_extrapolation`) — INFEASIBLE ❌:**
  - Engine exports no dense Motion Vectors, no sub-pixel camera jitter / `clipToPrevClip`, and no 3D/HUD separation before `FBO 0`; `GL_QCOM_frame_extrapolation` is proprietary QCOM-only and unsupported on `Mesa 25.0.7 Zink + Turnip`. Attempting fake FrameGen adds latency and corrupts puzzle line tracing.

### 4-Phase Engineering Roadmap (`implementation_plan.md`)
1. **Phase 1 — DONE (`w220` / `w221`):** Eliminate shimmer, black-screen flashes, HWC/VRR bugs, bundle hitches, and `f_06`/`m_10` streaming issues; maximize FPS (`78.72 FPS` avg) with SGSR v1. Checkpoints `w215`–`w221` preserved.
2. **Phase 2 — NEXT:** Restore full **OpenSL ES** audio (`Sound_Handler::init` `0x2bf51c`, `SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE` `0x800007bd` vs `SL_IID_BUFFERQUEUE`, remove `0x2bf9b4` and `0x2c5a68` mute patches). *(Note: `21b1@374` saw active `48 kHz` Fast Track session on `AudioFlinger`, so audio init already runs partially — only `count_buffered_bytes` & async refill are muted.)*
3. **Phase 3:** Lightweight **in-game GameHub-style overlay** (zero overhead when hidden): profiles (`120Hz Max + Cooler`, `Balanced`, `Battery Saver`), render scale / SGSR / `FIFO_KHR` `60/90/120` FPS limiter (`WITNESS_VK_PRESENT_MODE=2`), quality/audio controls + hidden **Advanced/Dev Mode** for `Zink/Turnip` env vars.
4. **Phase 4:** **Customizable touch-control layout editor** (`AInputEvent` / `classes.dex` / `L1/R1` stick mapping: drag, scale, opacity, save/reset) with **auto-hide on gamepad connect**, strip heavy debug logs, autosave verification, rootless standalone APK delivery.

---

## 7. Prebuilts, Source URLs, Hashes & Bundling Mechanics

### External Sources & Release URLs (Observed in Linux Logs)
- **Banners-Turnip `v27.0.0-20261115` (Standard AOSP / Custom ROM — USED in `w216`–`w221`):**
  - URL: `https://github.com/The412Banner/Banners-Turnip/releases/download/v27.0.0-20261115/Turnip-v27.0.0-20261115.zip`
  - Built from Mesa `main` commit `https://gitlab.freedesktop.org/mesa/mesa/-/commit/95914260c9a6ce20e8df1933d87cf488d6e6d463` (published `2026-11-15`, `Vulkan 1.4.368`, `minApi: 28`, 4 `PT_LOAD` segments `0x4000`-aligned).
  - Extracted binary: `banners_20261115/libvulkan_freedreno.so` (`8,382,168 B`), sha256 on device in `w217`: `d724a751cc23bb86e6fa4f5913cdc1d68045c3b62b7fca037301352271f19d77`.
- **Banners-Turnip `v27.0.0-20261115-8G2-OneUI`:**
  - URL: `https://github.com/The412Banner/Banners-Turnip/releases/download/v27.0.0-20261115/Turnip-v27.0.0-20261115-8G2-OneUI.zip`
  - Differs from standard build only in `.note.gnu.build-id` and **1 byte** (`0x2f6227`: `0x00 → 0x01`, `FD740` `enable_tp_ubwc_flag_hint`). Same runtime effect via `FD_DEV_FEATURES=enable_tp_ubwc_flag_hint=1`.
- **Banners-Turnip `v27.0.0-20261110-r3` (`banners/` & `turnip27-module.zip`):**
  - `meta.json`: `"Mesa Turnip v27.0.0-20261110-r3"`, Mesa `main` `git 4f24077`, `"Vulkan 1.4.368"`, `minApi: 28`, `libvulkan_freedreno.so` `8,371,768 B`. Tested in `w220` → slower/hotter & `gpu_hang=3` with `lazy`.
- **Qualcomm SGSR v1:** `https://github.com/SnapdragonGameStudios/snapdragon-gsr`
- **Mesa / FCL / MobileGlues / Porting Refs:**
  - `https://github.com/The412Banner/Banners-Turnip/releases` | `https://gitlab.freedesktop.org/mesa/mesa`
  - `https://github.com/LXK-98/zalith-voxy` (Mesa 25.0.7 Kopper/Zink AAR lineage / `FCL`)
  - `https://github.com/MobileGL-Dev/MobileGlues` & `https://github.com/MobileGL-Dev/MobileGlues-release`
  - `https://raw.githubusercontent.com/v3kt0r-87/Mesa-Turnip-Builder/refs/heads/stable/update.json`
  - `https://github.com/morluto/rea` | `https://github.com/Droid-Deck/DroidDeck` | `https://github.com/utkarshdalal/GameNative`

### Prebuilt Binary Inventory in Linux `witness-p0` (Missing from Windows Git Repo)
- **`mesa257/` (`Mesa 25.0.7 (git-0258c8e57c)`, built `android-aarch64`):**
  - `libgallium_dri.so.orig` (`17,970,152 B`, `sha256 77b9ab03f0cc938474af08fb4783ca31e401ff9f6813e4f029dfa1a1cad8b864`) → patched `75` hunks → `w215+` `libgallium_dri.so` (`17,970,152 B`, `sha256 1827e74807dab22a9b9dee1e8a4f38fdfcafad45dcf96cf87a7e3bb79f3eea77`). Note `libglapi.so` & duplicate `libzink_dri.so` from Mesa 23.0.4 are NOT used in `w210–w221`.
  - `libEGL_mesa.so` (`597,440 B`, `sha256 9d07bf9d...`, patched `+0x2c600`/`0x2c614` in `w217+`)
  - `libglxshim.so` (`261,600 B`), `libcutils.so` (`6,840 B`), `libhardware.so` (`5,664 B`)
- **`fcl/` (`fcl.apk` `168,725,101 B`) + NDK r26 `libc++_shared.so`:**
  - `fcl/libs/libandroidnsbypass.so` (`20,880 B`, imports `liblog, libm, libc++_shared.so, libdl, libc`)
  - `fcl/libs/liblinkerhook.so` (`6,608 B`, imports `libandroidnsbypass.so, libm, libdl, libc`)
  - `fcl/libs/libvkshim.so` (`15,456 B`, imports `libdl, libm, libc`)
  - `fcl/libs/libvulkan_freedreno.so` (`9,414,112 B`, Mesa `24.3.4` — unused once `banners_20261115` substituted)
  - `libc++_shared.so` (`1,292,896 B`, `0x4000`-aligned from NDK r26 — required by `libandroidnsbypass.so`!)
- **Other Unused Alternatives Inspected:**
  - `mesa_aar/turnip2/`: `"Turnip Android main (Adreno 6xx/7xx)"`, author `ducvd89`, Mesa `26.3.0-devel` (`35b085c4`), `minApi: 30`, exports `vk_icd*`.
  - `mesa_aar/turnip/`: `"DD-Turnip v0.5.0"`, Mesa `27.0.0-devel` (`56541164ee`), `minApi: 29`.
  - `chk3/libvulkn0.so` (`4,610,216 B`): Standalone loader (`terminator_CreateAndroidSurfaceKHR`), unused once `VULKAN_PTR` + `vulkan-loader-NS` was wired.

### In-APK Turnip Bundling Mechanics (`w216` → `w221`)
1. `Banners-Turnip` leaves `VK_KHR_android_surface` disabled (`RELA -0x1` / `0` in table `@0xbf4a8`, `0090@2681`, `1614@114`), expecting Android's system `/system/lib64/libvulkan.so` to supply `ANativeWindow` WSI.
2. In [src/egl_mesa_shim.c](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L2055-L2120) (`driver_hooks` called by `icd_setup` at [L2289](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L2289)):
   - Sets `DRIVER_PATH=<app_lib_dir>`, `DRIVER_LIB=libvulkan_freedreno.so`.
   - Loads `libandroidnsbypass.so` → creates isolated namespace `"vulkan-loader-NS"` (`type=3`) linked to `get_escape_namespace()` → loads `liblinkerhook.so` (which intercepts `android_dlopen_ext`/`android_load_sphal_library` for `vulkan.` to load `DRIVER_PATH/DRIVER_LIB` in `"custom-driver-NS"`) → opens `/system/lib64/libvulkan.so` via `linker_ns_dlopen_unique(..., cachedir, ...)` → extracts `/data/user/0/com.nvidia.thekla.witness/cache/0libvulkan.so_patched.so`.
   - Wraps the returned `libvulkan.so` handle via `VULKAN_PTR` (and in `w220+` proxies `vkGetInstanceProcAddr` / `vkGetDeviceProcAddr` through `hook_vkQueuePresentKHR` + `hook_vkGetPhysicalDeviceSurfaceCapabilitiesKHR`).
   - Compiled with NDK r26 sysroot, `-Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384`, **`-landroid`** (`w221` uses `-nodefaultlibs` + `libclang_rt.builtins` + `-lc -lm -ldl -llog -landroid` + `llvm-strip`), packed `ZIP_STORED` via `repack_w221.py` (`zipalign -p -f 4` + `apksigner` `witnesstest.keystore`).

---

## 8. Rejected / Failed Experiments ("Do Not Repeat")

1. **System-wide KernelSU Turnip module (`turnip-mesa`)**: Breaks `SurfaceFlinger` (`AHB`/YUV import) with soft reboots / `VK_ERROR_DEVICE_LOST`. Always keep disabled; bundle Turnip inside the APK (`w216+`).
2. **`vulkan_adapter.c` (`HMI` HAL wrapper) without `libc++_shared.so` / `vulkan-loader-NS`**: Off-by-one bug reads `hwvulkan_device_t` `dev[14..16]` (`dev[14]` is `close()`, freeing `dev`), AND `Banners-Turnip` lacks `VK_KHR_android_surface` on its own.
3. **Omitting `libc++_shared.so` with `fcl/libs/`**: Silently breaks `libandroidnsbypass.so` `dlopen`, falling back to slow/broken QCOM system Vulkan.
4. **Switching to `MobileGlues` / `GL4ES`**: Impossible without writing a runtime GLSL UBO-sampler de-bindlesser + desktop GL 4.3 `Bink` compute shader translator + dual-source blend/TBO layer; **`GL4ES`** only handles GL 1.5/2.1.
5. **AMD FSR 1.0, SGSR v2, & Mobile FrameGen (`AFME`)**: FSR 1.0's 2 passes spill 3 MB GMEM; SGSR v2 and FrameGen lack engine Motion Vectors / jitter matrices and corrupt puzzle lines.
6. **`GALLIUM_THREAD=0`**: Leaks **`14.4 GB`** `heaviest_task_dma_buf` → `lmkd` kill during movement (`w217`), or triggers `501–525 ms` stalls and **`6` GPU hangs** (`w218`). Keep `GALLIUM_THREAD=1`.
7. **`ZINK_DESCRIPTORS=auto` or `lazy`**: `auto` triggers `220 MHz` DVFS stalls & `GPU hang detected` (`L_auto`, `B1_lazy`, `B2_gpl`, `b0_base`); `lazy` (`20261110-r3` `gpu_hang=3`) is less stable than **`ZINK_DESCRIPTORS=compact`**.
8. **`SGSR v1` calling `textureSize()` on bindless UBO sampler**: Deterministic `SIGSEGV` at `libgallium_dri.so+0xd43ae8` (`lower_bindless_instr+0x4a8`). Always pass `u_sgsr_inv_size` uniform.
9. **`WITNESS_SHADER_QUALITY < 2` or `WITNESS_SHADOW_QUALITY < 2`**: Android APK's `Shader_Catalog` only ships quality tier `2`; lower values return `NULL` shader pointers and crash (`SIGSEGV` in `TokenMap::findIndex`). Similarly `User_Settings` quality preset index `4` indexes `NULL` in `0x7bb1d0` (`"render/(null)"`).
10. **`WITNESS_QUERY_MODE=2` or `3`**: `2` (always visible) drops standing FPS `-29%` (`46.32 → 33.08`) by breaking occlusion culling; `3` (stale cache) causes trees and mountains to flash out of existence (`idle osc6 = 1.455%`). Keep **`0`**.
11. **`WITNESS_SUN_SHADOW_RES=128`**: Introduces yellow/dark shadow speckles on ground surfaces (`w220` `p2/p5/p6`); keep **`256`**.
12. **`WITNESS_CLUSTER_DIST=4`, `LOD_DIST=10/18`, `CULL_THRESH=0.025`**: Causes roof/building pop-in (`m_10`), low-poly trees up close, and **freezes player movement at `f_06`** while camera still turns; minimum safe balanced preset is **`C28 / L36 / DFE48 / CULL=0.004`**.
13. **`WITNESS_DISP_PCT < 100` without `libEGL_mesa.so` GOT hook + `16px` align, or `WITNESS_VK_CLAMP_EXTENT=1`**: Shrinks game into bottom-left quarter screen, double-clamps extents horizontally (`b6`), and `1494x720` unaligned triggers `gpu_hang=1..2`. Must pair `mesa_got_cb` + `& ~15` alignment.
14. **`WITNESS_RES_PCT=50` (`1494x720`) vs unset `use_disp=0` (`1495x720`)**: Odd-1 width delta flipped lake occlusion visibility (`+619` draws/frame), losing `-5.2..-6.4 ms`.
15. **`USE_BUNDLED_ASSETS=0` (unbundled OBB mode fallback)**: Costs `~7.4 FPS`; keep **`USE_BUNDLED_ASSETS=1` + `WITNESS_BUNDLE_FIX=1`**.
16. **Repacking `android.variables` or APKs without `zipalign -p 4` / `META-INF` cleanup, or keeping `/files/data-android/` / screen locked**: Causes silent pre-log hangs (`HANDOFF.md`), 32k asset errors, or `0`-swap hangs (`mWakefulness=Dozing`).
17. **Hooking PC-relative functions with 1-insn trampoline** (`use_streaming`, `Game_Resource_Manager::update`) or letting `glx_init` constructor latch `wdbg()` before `env_from_file()`: Either relocates PC-relative insns to wrong addresses or misses `loop_env.txt` debug flags.
18. **`android.permission` / `NOP_EXITS` big-endian typo (`d503201f`) / ATI meminfo clamping (`1.5 GB`/`256 MB`) / zram tweaks**: Meminfo/zram tweaks don't cure unretired buffer pools; `pack_stack.py` line 147 wrote big-endian `nop` bytes.
19. **Controller `snap_cursor_to_start` hack (`egl_mesa_shim.c.exp_asnap`)**: Bad screen-to-ray math missed puzzle start circle; superseded by `nvsiRunSnippet()` camera sync (`w215`).

---

## 9. Master Symbol, Address & Binary Patch Reference

*(Engine `libwitness_android64F.so` ELF VAs shown directly; `c63bf119` Ghidra VAs rebased `- 0x100000` where noted.)*

### `libwitness_android64F.so` (`8,133,528 B`)
| Address (ELF VA) | Symbol / Purpose |
|---|---|
| `0xde154` / `0xde160` | `.dynstr` `libEGL.so` → `libEGX.so` (`4c → 58`), `libGLESv3.so` → `libGLESvX.so` (`33 → 58`) |
| `0x13c290` | `Engine::handleInput(AInputEvent*)` (uses `gAndroidWindowHeight - y`) |
| `0x139fa8` / (`0x239fa8-0x100000`) | `Engine::initUI` (`*(this+0x10)+0x24/+0x28` → `0x7cc010/14`; *note Ghidra `0x239fa8` = ELF `0x139fa8`*) |
| `0x145164` / `0x145b74` | `Render::create_antialiasing_resources` / `Render::apply_antialiasing` (**SGSR v1 hook point**; Ghidra `0x245164` / `0x245b74`) |
| `0x195eb8` / `0x1a4b00` / `0x27943c` | `get_render_translucents_parameters` / `Entity_Machine_Panel::set_render_parameters` / `draw_hud_hints`: read `globals[0x3c8]` (`0x7ca488`) DRM gate |
| `0x220814` / `0x220b28` | `Asset_Package::cache_file_operations` / `Asset_Package::load_package_phased_sync` |
| `0x229a20` | `read_input` |
| `0x22cc18` / `0x22cc1c` | `pt_app_initial_load`: `bl getSignedInState` (`nop` `0xd503201f`) + `cbnz w0, +0xc88` → `b +0xc88` (`0x14000322`) |
| `0x253c28` | `compute_cull_distance_squared(Entity const*, float)` |
| `0x284e5c` *(Ghidra; check `-0x100000`)* | `Entity_Grass_Chunk::get_instance_count_lod_factor` (`render_settings+0x24` `grass_detail`) |
| `0x2881b8` | `start_main_menu()` → calls `save_campaign()` (used to create `f_06` savepoint) |
| `0x29d7f8` / `0x2a46a0` / `0x2a46f8` | `get_player_control_dt()` / `get_gamepad_aim_scale_3d` / `do_camera_orientation_input` |
| `0x2a557c..0x2a5594` | `_Z13update_camerav` (`nvsiGetSharedSegment` caller; writes `globals[0x3c8]`) |
| `0x2add1c` (`Ghidra 0x3add1c`) | `Render::allocate_main_targets` (`+0x8c render_use_display_resolution` check) |
| `0x2bf4e0..0x2bfadc` | `Sound_Handler::{C1, init @ 0x2bf51c, shutdown @ 0x2bf834, play @ 0x2bf90c, count_buffered_bytes @ 0x2bf9b4 [patched], release_fill_regions, send_buffer @ 0x2bf9e0, get_fill_regions, needs_async_update, restore_buffers}` |
| `0x2c02e4..0x2c5a68` | `Sound_Player::init` (`0x2c03fc`) / `Sound_Player::update_from_async_thread` (`0x2c5a68`, patched `ff4304d1 → c0035fd6`) |
| `0x2da868` / `0x3dc240` | `get_processed_right_stick_dir` / `update_gamepad` |
| `0x329f54` *(Ghidra)* | `Client_Globals::update_z_near_and_far_from_fov` (`DAT_008de00c`) |
| `0x340fd4` *(Ghidra)* | `Entity_Predicates::use_temporal_visibility_queries` (returns `0` for `Cluster`, `Lake`, `Grass`, `Grass_Chunk`) |
| `0x423b28` / `0x423b40` | `Device_Context::gen_buffer_name` `0x7fff` (`32768`) ceiling checks (`Names_Pool<...,512,32768>`) |
| `0x438760` / `0x439fdc` | `Asset_Loader::add_bundle` (**`w221` hook**) / `Asset_Loader::asset_exists` |
| `0x445684` (`Ghidra 0x545684`) | `adjust_render_extents` (**`w218+` hook**) |
| `0x456bd4` (`Ghidra 0x556bd4`) | `Render_Settings::init` (`+0x11` `low_res_reflections`, `+0x14/18/1c` shadows, `+0x24..2c` grass, `+0x30` mipmap, `+0x34` `aa_mode`, `+0x38` msaa, `+0x78` `shader_quality`, `+0x80` `dynamic_res`, `+0x84/88/8c` render w/h/use_disp, `+0x90/94` screen w/h, `+0x98/9c/a0` panel fade/width) |
| `0x457430` (`Ghidra 0x557430`) | `Render_Settings::set_shader_options` (bakes `QUALITY="0"|"1"|"2"` before catalog load) |
| `0x462a0c` (`Ghidra 0x562a0c`) | `is_ptb_ring_available()` (`0` on Zink, forcing `3,477` `glNamedBufferSubData`/frame) |
| `0x463684..0x463a78` (`Ghidra 0x563...`) | `User_Settings::{apply_shading_quality, apply_reflection/texture/detail}` (`0x7bb1d0` preset table `[low, medium, high, ultra, NULL]`) |
| `0x7cc008` / `0x7cc00c` | `gAndroidSurfaceWidth` / `gAndroidSurfaceHeight` (init `720`/`1280`; forced to `DISP_PCT` scaled swapchain) |
| `0x7cc010` / `0x7cc014` | `gAndroidWindowHeight` / `gAndroidWindowWidth` (init `1080`/`1920`) |
| `0x7ca380` / `0x7ca488` / `0x7dd000..0x7e1718` | Engine globals (`globals[0x3c8]`, `Shader_Catalog`, `noise_texture_2d/3d`, `use_only_bundled_assets` `0x7cea60`) |
| `0x26b0560` / `0x26b0568` | Buffer-name / Texture-name live pool counters read by `read_pool_live()` |
| `0x26b0d28` / `0x26b0d30` | `Asset_Loader` bundle mutex & bundle map (read/used by `WITNESS_BUNDLE_FIX=1` in [egl_mesa_shim.c L1668](file:///C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c#L1668-L1669)) |

*(Note: Symbols sourced via `c63bf119` (`Ghidra image_base = 0x100000`) such as `Blend_State_Object::init` `0x52cc60`, `GL_ALPHA_TEST` `0x52dd8c`, `msaa_mode_descriptions` `0x8ce598` (`ELF 0x7ce598`), `Shadow_Map_Manager` `0x3b7d20..0x3ba81c` map to `ELF_VA = Ghidra_VA - 0x100000`.)*

### Mesa 25.0.7 (`mesa257/`) & Turnip (`v27.0.0-20261115`)
- **`libgallium_dri.so` (`17,970,152 B`):** `75` diff hunks from `.orig` (`77b9ab03...`) → `w215+` (`1827e748...`):
  - `69` bindless capacity sites (`8` `.rodata` + `61` `.text` in `patch_bindless.py`: `0x400 → 0x8000` across `zink_reset_batch_state`, `zink_context_create`, `zink_{create,delete,make_*_resident}`, `zink_descriptors_update_bindless`, `handle_bindless_var`, `lower_bindless_instr`).
  - `2` `update_swapchain` WSI sites (`0xc91f44` `VA 0xc95f44`: `aba640b9 → 2b008052` [`mov w11,#1`]; `0xc91f65` `VA 0xc95f65`: `05 → 0d` [`cmp w8,#3`]).
  - `2` `lower_bindless_instr` NOPs (`0xd3f718` `VA 0xd43718`: `760300b5 → 1f2003d5`; `0xd3f7e4` `VA 0xd437e4`: `350c00b5 → 1f2003d5`).
  - Fault VA observed on `w218` `SGSR=1` `textureSize` crash: `0xd43ae8` (`lower_bindless_instr+0x4a8`).
- **`libEGL_mesa.so` (`597,440 B`):** `_eglLog` NOPs at file offsets `0x2c600` (`16e5ff97 → 1f2003d5`) & `0x2c614` (`11e5ff97 → 1f2003d5`) (`droid_swrast_get_drawable_info`); `droid_create_surface` sets `0x200` usage at `0x30dc4..0x30e24`.
- **`libvulkan_freedreno.so` (`8,382,168 B`):** `enable_tp_ubwc_flag_hint` byte at `0x2f6227` (`0x00 → 0x01` in `8G2-OneUI`); `vkCreateAndroidSurfaceKHR` string `@ 0x2fe490` / extension flags `@ 0xbf4a8`; KGSL `adreno_drawctxt_wait` `ioctl` caller `@ +0x4a5d54` / `+0x4a5cfc`.
