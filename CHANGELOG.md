# Changelog — The Witness (`com.nvidia.thekla.witness` on Adreno 740)

Track of every verified milestone build (`w127` → `w221` → `v1.0-w221-consolidated`), measured FPS/stability metrics, and rollback tags.
Future test runs are appended automatically under `## Recorded Builds` via [`scripts/record_build.py`](scripts/record_build.py).

---

## `v1.0-w221-consolidated` (2026-11-30) — Portable `w221` Consolidation

- **Git baseline tag:** [`v0.1-pre-consolidation`](docs/ROLLBACK_AND_EXPERIMENT_GUIDE.md) (`3d134ae`)
- **Summary:**
  - Consolidated all `w214`–`w221` C/GL/EGL/NVSI shim fixes ([`src/egl_mesa_shim.c`](src/egl_mesa_shim.c), [`src/libGLESvX.c`](src/libGLESvX.c), [`src/nvsi_stub.c`](src/nvsi_stub.c)) with portable cross-platform Windows Git-Bash + Fedora Linux build/pack/sign tooling.
  - Codified missing `w215`–`w221` binary/smali/config patches in repo:
    - [`src/patch_bindless.py`](src/patch_bindless.py): Mesa 25.0.7 `libgallium_dri.so` (`69` bindless sites `1024→32768`, `update_swapchain` `0xc91f44`/`0xc91f65`, `lower_bindless_instr` `0xd3f718`/`0xd3f7e4`) + `libEGL_mesa.so` (`0x2c600`/`0x2c614` `_eglLog` NOPs).
    - [`src/patch_vars.py`](src/patch_vars.py): full `w215` `w_testB2` `assets/data/android.variables` (`28` settings).
    - [`src/patch_dex.py`](src/patch_dex.py): `TheWitnessDownloaderActivity.onCreate` launcher bypass (`apktool`).
    - [`src/pack_stack.py`](src/pack_stack.py): surgical `.dynstr`-only patching (keeps `.rodata` `0x640e66` intact), fixed little-endian `NOP_EXITS` (`1f2003d5`), Turnip + FCL + `libc++_shared.so` bundling, `ZIP_STORED` `.so` alignment.
    - [`src/repack_w221.py`](src/repack_w221.py): fast incremental APK repacker.
    - [`src/cycle.sh`](src/cycle.sh) & [`src/tools/sign.sh`](src/tools/sign.sh): dynamic `REPO_ROOT`, `build-shim/`, `out/`, `-landroid` + `llvm-strip`, auto-generated local dev keystore in `out/witnesstest.keystore`.
  - Added [`scripts/fetch_prebuilts.py`](scripts/fetch_prebuilts.py), [`scripts/record_build.py`](scripts/record_build.py), [`scripts/rollback.sh`](scripts/rollback.sh), updated [`CHANGES.json`](CHANGES.json), [`docs/CHANGE-AUDIT.md`](docs/CHANGE-AUDIT.md), and [`docs/ROLLBACK_AND_EXPERIMENT_GUIDE.md`](docs/ROLLBACK_AND_EXPERIMENT_GUIDE.md).

---

## Milestone Lineage (`w127` → `w221`)

### `w221` (2026-11-16) — Bundle Fix, Cluster Tuning & Final Phase 1 Target
- **Key changes:**
  - `WITNESS_BUNDLE_FIX=1` + `USE_BUNDLED_ASSETS=1` (`Asset_Loader::add_bundle` `0x438760` hook checks OBB ZIP map `0x26b0d28/30` and short-circuits missing `save_<id>_*.pkg` FUSE probes).
  - `timed_egl_swap` >80 ms spike telemetry (`SPIKE #...`).
  - Tuned default world distances to **`C28 / L36 / DFE48 / CULL=0.004`** (`WITNESS_DISP_PCT=60`, `WITNESS_RES_PCT=67`).
- **Measured (`45s` DualSense walkthrough, clean no-`loop_env.txt`, `42,371,264 B` APK):**
  - **Performance:** **`78.72 FPS` avg** (min `46.6`), **`60.9–61.0 FPS` indoor (vase room)**, **`76.8–109.2 FPS` (`81–109` outdoor)**; visual capture run **`73.68 FPS`** (`61.1` vase room).
  - **Stability & Visuals:** `0` bundle errors (`1,935 → 0`), `0` duplicate errors (`8,729 → 0`), `0` GPU hangs, `0` black frames; `f_06` dirt path unobstructed and `m_10` roofs/walls intact.

### `w220` (2026-11-16) — WSI Proxy, 120 Hz Hint & Anti-Shimmer Restoration
- **Key changes:**
  - Vulkan proxy around `VULKAN_PTR`: `hook_vkQueuePresentKHR` suppresses `VK_SUBOPTIMAL_KHR` (stopping `72x/sec` swapchain recreation & VRR tear).
  - `ANativeWindow_setFrameRateWithChangeStrategy(120.0)` (`vrr_switch=0`).
  - `mesa_got_cb` GOT hooks on `libEGL_mesa.so` with `16px` (`& ~15`) extent alignment.
  - Restored `WITNESS_QUERY_MODE=0` (fixes tree popping), `ZINK_DESCRIPTORS=compact`, `ZINK_DEBUG=optimal_keys,gpl,noreorder`, `GALLIUM_THREAD=1`, `WITNESS_SUN_SHADOW_RES=256`.
- **Measured:** **`79.77 FPS`** stand / `70.04` walk (`16.0 ms` max, `idle_osc6=0.001%`, `0` black frames, `0` hangs); `max_d50_r60` **`87.85 FPS`**.

### `w219` (2026-11-16) — SGSR v1 Fix
- **Key changes:** Replaced `textureSize()` in `k_sgsr1_blit_ps` with `texSize` computed from `ps_uv_scale` (`uv_scale.zw / uv_scale.xy`), `OperationMode=1` green luma, `u_sgsr_sharpness=1.35`, `WITNESS_SHADER_QUALITY>=2` / `SHADOW_QUALITY>=2` guards.
- **Measured:** `p1_disp50_res70_sgsr1` **`71.8 FPS`** stand / `69.53 FPS` pan (`prog=686/695`). Exposed `VK_SUBOPTIMAL_KHR` swapchain thrash fixed in `w220`.

### `w218` (2026-11-15) — 32 MB UBO Ring & Stipple Bypass
- **Key changes:** `32 MB` (`4x8 MB`) persistent-coherent UBO ring (`WITNESS_UBO_RING=1`) eliminating `3,477+` `glNamedBufferSubData` stalls/frame; `WITNESS_FIX_STIPPLE=1` bypassing `2x2` foliage screen-door discard; `WITNESS_QUERY_MODE`, `WITNESS_ANISO`, `apply_render_env_overrides`.
- **Measured (`SGSR=0`):** **`50.84 FPS` stand / `50.97 FPS` pan** (`4.03x` vs `w217`), `0 >33ms`, clean foliage (`SLOW osc6=3.28%`).

### `w217` (2026-11-15) — `RGBA_8888`, `_eglLog` NOPs & Profiling Matrix
- **Key changes:** Forced `format 0 → 1` (`RGBA_8888`) in `ANativeWindow_setBuffersGeometry`; NOP'd `libEGL_mesa.so` `0x2c600`/`0x2c614`; fixed `wdbg_enabled()` latch; added `180`-frame pacing telemetry.
- **Measured:** `52.3–52.5 FPS` idle shed, `12.61 FPS` heavy shed stand (`220 MHz` stall) / `26.27 FPS` pan; `42,350,784 B` APK.

### `w216` (2026-11-15) — In-APK Banners-Turnip (Rootless)
- **Key changes:** Bundled `Banners-Turnip v27.0.0-20261115` + FCL (`libandroidnsbypass`, `liblinkerhook`, `libvkshim`) + NDK `libc++_shared.so` inside `vulkan-loader-NS` (`VULKAN_PTR`), eliminating system KernelSU Turnip module `SurfaceFlinger` crashes.
- **Measured:** `52.1–62.1 FPS` initial (`28.4–36.1` throttled), clean blue sky.

### `w215` (2026-11-14) — Bindless 32K, Green-Sky Fix, Smali Bypass & `w_testB2` Vars
- **Key changes:** `nvsiRunSnippet` camera quat/ray sync; `patch_bindless.py` (`69` sites `1024→32768`); `lower_bindless_instr` NOPs (`0xd3f718`, `0xd3f7e4`) fixing `sampler3D` LUT `B==0` green sky; `TheWitnessDownloaderActivity.smali` bypass; `w_testB2` `android.variables`.
- **Measured:** Harbor overview **`9.1–10.7 FPS`** (`3.53 GB` PSS) → **`63.6–68.1 FPS`** stand / **`75.6–79.4 FPS`** moving (`1.70 GB` PSS); `32,618,301 B` APK.

### `w214` (2026-11-14) — Puzzle Panels Fixed
- **Key changes:** Fixed `nvsiGetSharedSegment(void **out)` to write `*out = g_fake_segment; return 0;` (`globals[0x3c8]=1`); raised `hook_release_batch` cap `4096 → 1048576`.
- **Measured:** Clean `512x512` puzzle panels + `(A)` control hints (`refusing bad batch id` `20 → 0`).

### `w213` (2026-11-13/14) — First 3D Rendering on Mesa 25.0.7
- **Key changes:** Switched to `mesa257` (Mesa 25.0.7); `hook_process_finished` ticks `frame_marker()` `16x` per batch (`WARMUP_MAX_TICKS`) to retire 1 MB PBO staging rings during warmup.
- **Measured:** 3D world + tunnel rendered for the first time (`64x64` panel noise fixed in `w214`).

### `w127` / `w128` (`v0.1-pre-consolidation`, 2026-11-11..19) — Initial Bringup Baseline
- **Key changes:** `.dynstr` `libEGX`/`libGLESvX` redirect, `nvsi_stub.c` no-op, Mesa 23.0.4 AAR, `pt_app_initial_load` sign-in bypass, `Sound_Handler`/`Sound_Player` mute, `glGetIntegerv` ATI meminfo clamp, `Log::print` + `PFQ` instrumentation (`w128`).
- **Measured:** Boots & loads `41,985–46,343` entities (`~12 FPS`, black frame before `frame_marker` / Mesa 25.0.7 in `w213`).
- **Rollback tag:** `v0.1-pre-consolidation` (`3d134ae`).

---

## Planned Phases (Post-`w221`)

- **Phase 2 (Next):** Restore OpenSL ES audio (`Sound_Handler::init` `0x2bf51c`, `SL_DATALOCATOR_ANDROIDSIMPLEBUFFERQUEUE`, remove `0x2bf9b4`/`0x2c5a68` mutes with `--no-audio-mute`).
- **Phase 3:** Lightweight in-game GameHub-style overlay (0 overhead when hidden; profiles + `FIFO_KHR` FPS caps + Dev Mode).
- **Phase 4:** Touch controls layout editor + auto-hide on gamepad connect + release cleanup.

---

## Recorded Builds

<!-- RECORDED_BUILDS_START -->
