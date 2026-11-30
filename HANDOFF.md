# The Witness (NVIDIA SHIELD APK) on Non-Tegra Android — Technical Handoff (`w221`)

> **ابدأ من هنا (الملخص السريع):**
> هذا هو المرجع التقني المعتمد لحالة **`w221`** (`v1.0-w221-consolidated`، بتاريخ `2026-11-30`).
> اللعبة (`com.nvidia.thekla.witness` v62، معمارية `arm64`) تعمل الآن بشكل أصلي كامل على هاتف **Galaxy S23 Ultra (`SM-S918B` / Adreno 740 / EvoX 16 Android 16)** بمتوسط **`78.72 FPS`** وبدون الحاجة لصلاحيات Root وقت التشغيل، عبر حزم **Banners-Turnip `v27.0.0-20261115`** + **Mesa `25.0.7` (Kopper/Zink)** داخل الـ APK نفسه عبر عزل `vulkan-loader-NS` و`VULKAN_PTR`.
> العمل المتبقي ينقسم إلى 3 مراحل واضحة: **Phase 2** (إعادة صوت OpenSL ES)، **Phase 3** (قائمة Overlay خفيفة)، **Phase 4** (محرر أزرار اللمس + الإخفاء التلقائي مع اليد).
>
> *(للمرجعية التاريخية: نُسخة الملاحظات الأولية بتاريخ 12 نوفمبر 2026 محفوظة حرفياً في [`docs/HISTORY_2026-11-12_HANDOFF.md`](docs/HISTORY_2026-11-12_HANDOFF.md).)*

---

## 1. Current Verified State (`w221`, 2026-11-16 / Consolidated 2026-11-30)

- **App / Target:** `com.nvidia.thekla.witness` v62 (`6.0-2438415`, 2017 NVIDIA SHIELD TV `arm64`, Thekla in-house C++ engine) running natively on **Samsung Galaxy S23 Ultra (`SM-S918B` / `dm3q`, Snapdragon 8 Gen 2 / Adreno 740, Evolution X 16 Android 16, kernel `5.15.220-GoRhanHee`)** — zero emulator, zero Wine/Box64.
- **Standalone Rootless Runtime (`w216+` → `w221`):**
  - Bundles **Banners-Turnip `v27.0.0-20261115`** (`libvulkan_freedreno.so`, `8,382,168 B`, `Vulkan 1.4.368`) + **Mesa `25.0.7` (`git-0258c8e57c`) Kopper/Zink** (`libgallium_dri.so`, `libEGL_mesa.so`, `libglxshim.so`, `libhardware.so`) + **FCL linker-namespace isolation** (`libandroidnsbypass.so`, `liblinkerhook.so`, `libvkshim.so`) + NDK **`libc++_shared.so`** directly inside `lib/arm64-v8a/`.
  - **Root is NOT required at runtime**, and the device's system Vulkan HAL (`/vendor/lib64/hw/vulkan.adreno.so` Qualcomm `0762.40`) remains **100% stock** (`SurfaceFlinger`, HWUI, and Camera HAL stay completely isolated from Turnip).
- **Measured `w221-signed.apk` (`42,371,264 B`, `45s` DualSense walkthrough, clean no-`loop_env.txt` run):**
  - **Performance:** **`78.72 FPS` avg** (min `46.6`), **`60.9–61.0 FPS` indoor (vase room)**, **`76.8–109.2 FPS` (`81–109` outdoor)**; visual capture run **`73.68 FPS`** (`61.1` vase room).
  - **Visuals & Stability:** **`0` bundle errors** (`1,935 → 0`), **`0` duplicate asset errors** (`8,729 → 0`), **`0` GPU hangs**, **`0` black screen flashes** (`VK_SUBOPTIMAL_KHR` swapchain thrash suppressed, `RGBA_8888` surface fixed, `16px`-aligned scaling), clean blue sky (`sampler3D` LUT `B==0` fixed), clean foliage (`2x2` stipple bypass), intact `m_10` roofs/walls & `f_06` dirt path (`C28/L36/DFE48/CULL=0.004`), clean `512x512` puzzle panels + `(A)` line-draw raycast.

---

## 2. Runtime Stack & Architecture

```text
libwitness_android64F.so (8,133,528 B; .dynstr DT_NEEDED -> libEGX.so, libGLESvX.so)
  ├─ libnvsi.so     (src/nvsi_stub.c)      : 11 DRM stubs + 256 KiB g_fake_segment + nvsiRunSnippet cam/ray sync
  ├─ libEGX.so      (src/egl_mesa_shim.c)  : env defaults, WSI/VK proxy (VULKAN_PTR), 120Hz hint, 16px GOT hooks,
  │                                          input scaling, sign-in bypass, PFQ PBO warmup, bundle fix, spike log
  ├─ libGLESvX.so   (src/libGLESvX.c)      : 122 gl* + 5 witness_gl_* exports, NV->ARB bindless rewrite,
  │                                          32 MB coherent UBO ring, SGSR v1 companion pass, stipple bypass
  └─ libEGL_mesa.so + libgallium_dri.so + libglxshim.so + libhardware.so (Mesa 25.0.7 Kopper/Zink GL 4.6)
       └─ VULKAN_PTR -> libEGX.so WSI proxy -> "vulkan-loader-NS" (libandroidnsbypass + liblinkerhook + libc++_shared)
            └─ /system/lib64/libvulkan.so -> libvulkan_freedreno.so (Banners-Turnip v27.0.0-20261115) -> /dev/kgsl-3d0
```

### Active Modifications Summary (23 Tracked Changes in [`CHANGES.json`](CHANGES.json))

Full line-level audit and revert instructions live in [`docs/CHANGE-AUDIT.md`](docs/CHANGE-AUDIT.md) and [`CHANGELOG.md`](CHANGELOG.md):

| Layer | IDs | What Is Active in `w221` |
|---|---|---|
| **Engine ELF / APK** | `APK-001..007` | `.dynstr`-only `libEGL.so→libEGX.so` (`0xde154`) & `libGLESv3.so→libGLESvX.so` (`0xde160`, `.rodata` `0x640e66` untouched); temporary OpenSL crash mutes (`0x2bf9b4`, `0x2c5a68`); `libnvsi.so` stub; 16 KB aligned `ZIP_STORED` `.so` bundling; `zipalign -p 4` + local `out/witnesstest.keystore` v1/v2/v3 signing. |
| **Mesa 25.0.7 Patches** | `MESA-001..003` | [`src/patch_bindless.py`](src/patch_bindless.py): `69` `ZINK_MAX_BINDLESS_HANDLES` sites (`1024→32768`), `update_swapchain` `preTransform=IDENTITY` (`0xc91f44`/`65`), `lower_bindless_instr` `sampler3D` LUT `B==0` NOPs (`0xd3f718`/`e4`), `libEGL_mesa.so` `_eglLog` NOPs (`0x2c600`/`14`). |
| **Assets & DEX** | `VAR-001`, `DEX-001` | [`src/patch_vars.py`](src/patch_vars.py): `w215` `w_testB2` `assets/data/android.variables` (`28` keys, `1,105 B` CRLF); [`src/patch_dex.py`](src/patch_dex.py): `TheWitnessDownloaderActivity.onCreate` direct launch to `TheWitnessNativeActivity` (skips adware/OBB/controller dialogs). |
| **EGL / Runtime Shim** | `SHIM-001..006` | [`src/egl_mesa_shim.c`](src/egl_mesa_shim.c) (`2,971` lines): `env_from_file()` + `icd_setup()` defaults; `vulkan-loader-NS` + `VULKAN_PTR` proxy suppressing `VK_SUBOPTIMAL_KHR`; `ANativeWindow_setFrameRateWithChangeStrategy(120.0)` + `16px`-aligned `mesa_got_cb`; `RGBA_8888` (`format 0→1`) + touch scaling; `getSignedInState`/branch bypass; `frame_marker()` `16x` warmup + `hook_add_bundle` (`0x438760`); `SPIKE #` (`>80ms`) & `180`-frame pacing telemetry; `WITNESS_DEBUG`-gated `dlog()`. |
| **GL 4.6 Layer** | `GL-001..005` | [`src/libGLESvX.c`](src/libGLESvX.c) (`2,441` lines): `122` `gl*` + `5` `witness_gl_*` exports; `GL_ATI_meminfo` cap (`262144` KB) + `GL_NV_bindless_texture` advertisement; `32 MB` (`4x8 MB`) persistent-coherent UBO ring (`WITNESS_UBO_RING=1`, eliminating `3,477+` `glNamedBufferSubData` stalls/frame); SGSR v1 companion shader on `"blit"` (`k_sgsr1_blit_ps`, `u_sgsr_sharpness=1.35`, `ps_uv_scale` `texSize`); `NV→ARB` + `#extension` hoist + `2x2` foliage stipple bypass; `GL_BACK→GL_COLOR_ATTACHMENT0`, `WITNESS_QUERY_MODE=0`, `WITNESS_ANISO=0`. |

> [!IMPORTANT]
> [`src/libGLESvX.c`](src/libGLESvX.c) is the **authoritative hand-maintained `w221` source**. [`src/gen_gl_typed.py`](src/gen_gl_typed.py) is an older baseline generator (safe now because it outputs to `build-shim/libGLESvX.gen.c` unless `--overwrite-src` is passed), and [`src/vulkan_adapter.c`](src/vulkan_adapter.c) is superseded by `driver_hooks()` in [`src/egl_mesa_shim.c`](src/egl_mesa_shim.c#L2055-L2147).

### Active `w221` Runtime Defaults & Hot-Override Knobs

On every boot, `env_from_file()` reads `/sdcard/Android/data/com.nvidia.thekla.witness/files/loop_env.txt` **before** `icd_setup()` calls `env_default()` (`setenv(k, v, 0)`), so `loop_env.txt` overrides any built-in default without rebuilding the APK:

| Variable | `w221` Default | Purpose / Safe Override Notes |
|---|---|---|
| `ZINK_DESCRIPTORS` | `compact` | Most stable descriptor mode (`auto` stalls at `220 MHz`, `lazy` risks hangs). |
| `ZINK_DEBUG` | `optimal_keys,gpl,noreorder` | Enables GPL + prevents renderpass reorder hazards. |
| `GALLIUM_THREAD` | `1` | **Never set `0`** (`14.4 GB` DMA-buf leak / `6` GPU hangs). |
| `TEX_MEM_KB` | `262144` | Clamped `GL_ATI_meminfo` texture budget (`256 MB`). |
| `WITNESS_DISP_PCT` / `RES_PCT` | `60` / `67` | `16px`-aligned display extent (`& ~15`) + internal render scale (`67%`). |
| `WITNESS_CLUSTER_DIST` / `LOD_DIST` | `28` / `36` | Minimum balanced distances avoiding `m_10` pop-in and `f_06` freeze. |
| `WITNESS_DETAIL_FADE_END` / `CULL_THRESH` | `48` / `0.004` | Balanced detail fade + culling threshold. |
| `WITNESS_PT_SHADOW_RES` / `SPOT_LIGHTS` / `LOW_RES_REFL` | `64` / `0` / `1` | Tuned lighting/reflection budget (`sun_shadow_resolution` stays `256` from `android.variables`). |
| `USE_BUNDLED_ASSETS` / `WITNESS_BUNDLE_FIX` | `1` / `1` | Short-circuits `1,935` missing `save_*_0.pkg` probes in `0x438760`. |
| `WITNESS_UBO_RING` / `WITNESS_FIX_STIPPLE` | `1` / `1` | `32 MB` coherent UBO ring (`4.03x` FPS) + removes foliage `2x2` screen-door shimmer. |
| `WITNESS_SGSR` / `WITNESS_SGSR_SHARP` | `1` / `1.35` | Single-pass SGSR v1 upscaling inside GMEM (`0` to disable). |
| `WITNESS_QUERY_MODE` / `WITNESS_ANISO` | `0` / `0` | **`0`** = safe occlusion queries (`2` loses `-29%` FPS; `3` pops trees/mountains). |
| `WITNESS_SWAP_INTERVAL` / `WITNESS_LOCK_120HZ` | `0` / `120.0` | Uncapped swap + seamless 120 Hz display hint (`WITNESS_VK_PRESENT_MODE=2` forces `FIFO`). |
| `WITNESS_FIX_SUBOPTIMAL` / `WITNESS_VK_CLAMP_EXTENT` | `1` / `1` | Suppresses `VK_SUBOPTIMAL_KHR` (`72x/s` swapchain rebuild) + aligns extents. |
| `WITNESS_DEBUG` / `WITNESS_SYS_VULKAN` | unset (`0`) | Set `WITNESS_DEBUG=1` for `egl_diag.txt` + `Log::print`; `WITNESS_SYS_VULKAN=1` skips in-APK Turnip. |

---

## 3. Prebuilts Recovery & Base Assets (Post-Hermes Prune)

- **Why `witness-p0` vanished:** On `2026-11-20 21:50:59`, Hermes auto-pruned `C:\Users\A\AppData\Local\hermes\profiles\re\cache\scratch\witness-p0` (`6,422,308,345 B`) per `SCRATCH_MAX_IDLE_HOURS = 24` in `hermes_constants.py` (`90` days applies only to SQLite session history — see [`docs/WINDOWS_AND_S23_ISSUES.md`](docs/WINDOWS_AND_S23_ISSUES.md#L182-L198)). **Never store durable artifacts in agent scratch caches.**
- **Recovering `prebuilt/` cleanly into `<repo>/prebuilt/` (gitignored):**
  Use [`scripts/fetch_prebuilts.py`](scripts/fetch_prebuilts.py):
  ```bash
  python scripts/fetch_prebuilts.py --status
  python scripts/fetch_prebuilts.py --from-device                     # fastest: pulls w221 Mesa 25.0.7 + Turnip + FCL + libc++_shared.so + classes.dex from S23 Ultra
  # OR online fetch (then supply --fcl-apk for libandroidnsbypass/liblinkerhook/libvkshim):
  python scripts/fetch_prebuilts.py --from-remote --turnip-variant standard --fcl-apk /path/to/FCL.apk
  ```
  - **Mesa 25.0.7 Kopper/Zink (`mesa257`):** `LXK-98/zalith-voxy` `prebuilt-libs/kopper-zink-arm64-v8a.tar.gz` (`libgallium_dri.so` `17,970,152 B` `.orig sha256: 77b9ab03...` → `1827e748...` after `patch_bindless.py`; `libEGL_mesa.so` `597,440 B`).
  - **Banners-Turnip `v27.0.0-20261115`:** `The412Banner/Banners-Turnip` release `v27.0.0-20261115` (`libvulkan_freedreno.so` `8,382,168 B`, `sha256: d724a751...`). Note `8G2-OneUI` differs by 1 byte (`0x2f6227` `enable_tp_ubwc_flag_hint`), controllable at runtime via `FD_DEV_FEATURES=enable_tp_ubwc_flag_hint=1`.
  - **Base APK & OBBs on Windows (`C:\Users\A\Downloads`):**
    - **Prefer clean stock SHIELD v62 APK:** `C:\Users\A\Downloads\the witness from archive\The Witness.apk` (`7,864,889 B`, `sha256: 9e9068574fc3a3704d488e76e1c01392d6bb699a20372196fec96050a479b0e`).
    - Avoid `the-witness-v62-full-www.androidp1.com.apk` (`8,912,691 B`, adds adware `assets/config.bin` + modified `classes.dex`) when clean `The Witness.apk` is available (both share byte-identical `libwitness_android64F.so` `8,133,528 B`, `sha256: 16453d85...`).
    - OBB pair: `main.60.com.nvidia.thekla.witness.obb` (`1,317,348,233 B`, `sha256: 7e38b923...`) + `patch.51.com.nvidia.thekla.witness.obb` (`878,750,471 B`, `sha256: bf1b2377...`).
  - **Note on [`build.sh`](build.sh):** Local `build-mesa/` builds **Mesa 26.3.0 Freedreno/KGSL** ([`BUILD_STATUS.md`](BUILD_STATUS.md)), **not** Mesa 25.0.7 Kopper/Zink (upstream Mesa 26.3 compiles out Android Kopper — see [`docs/2026-build-references.md`](docs/2026-build-references.md)).

---

## 4. Remaining 3 Phases (Post-`w221` Roadmap)

> **CRITICAL Address Rebasing Rule (Ghidra vs ELF):**
> Ghidra loads `libwitness_android64F.so` with **`image_base = 0x100000`**. Always convert **`ELF_VA = Ghidra_VA - 0x100000`** before computing `PT_LOAD` file offsets or hook addresses, and remember **Windows Ghidra P0 rejects ELF** (`target_format_unsupported` — run Ghidra ELF analysis on Fedora Linux, WSL `"linux"`, or `"phone"`). See [`docs/REA_WORKBOOK.md`](docs/REA_WORKBOOK.md).

### Phase 2 (Next) — Full OpenSL ES Audio Restoration
- **Current status:** Temporarily muted by `APK-003` in [`src/pack_stack.py`](src/pack_stack.py#L118-L140) (`0x2bf9b4`: `1f1000b9 → e0031f2a`; `0x2c5a68`: `ff4304d1 → c0035fd6`). Pass `--no-audio-mute` to test unmuted builds.
- **Root failure before mutes:** `libOpenSLES: Leaving BufferQueue::Enqueue (SL_RESULT_PARAMETER_INVALID)` followed by `SIGSEGV` in `Sound_Handler::count_buffered_bytes()` (`0x2bf9b4` storing `wzr` at `[x0 + 0x10]` on a null/uninitialized `Sound_Handler*`), even though `48 kHz` Fast Track initialized partially on `AudioFlinger`.
- **Exact target symbols (`libwitness_android64F.so`):**
  - `Sound_Handler::Sound_Handler()` (`ELF 0x2bf4e0` / `Ghidra 0x3bf4e0`)
  - `Sound_Handler::init()` (`ELF 0x2bf51c` / `Ghidra 0x3bf51c`, `0x318` B — `slCreateEngine(+0x50)`, `SLDataLocator_AndroidSimpleBufferQueue` `0x800007bd` `numBuffers=3`, `48 kHz` 16-bit stereo PCM, `CreateAudioPlayer(+0x68)`, check `SL_IID_BUFFERQUEUE` vs `SL_IID_ANDROIDSIMPLEBUFFERQUEUE` & `SLresult` checks)
  - `player_callback(...)` (`ELF 0x2bf4d0` / `Ghidra 0x3bf4d0`)
  - `Sound_Handler::shutdown()` (`0x2bf834` / `0x3bf834`), `play()` (`0x2bf90c` / `0x3bf90c`), `count_buffered_bytes()` (`0x2bf9b4` / `0x3bf9b4`), `release_fill_regions()` (`0x2bf9c0` / `0x3bf9c0`), `send_buffer()` (`0x2bf9e0` / `0x3bf9e0`), `get_fill_regions()` (`0x2bfa58` / `0x3bfa58`)
  - `Sound_Player::init()` (`0x2c03fc` / `0x3c03fc`), `fill_sample_buffer(void*, int)` (`0x2c55ac` / `0x3c55ac`), `update_from_async_thread(bool)` (`0x2c5a68` / `0x3c5a68` — verify `this` pointer `Sound_Player*` vs `Sound_Handler*` at `*(this + 0x38)` passed by `Thread::start`).
- **Action plan:** Decompile `0x3bf51c`, `0x3bf90c`, `0x3bf9e0`, and `0x3c03fc` via Linux/WSL Ghidra → trace `SLresult` / `Enqueue` args via shim/Frida on a `--no-audio-mute` test branch → fix root cause cleanly in shim or surgical patch → verify zero audio clicks/SIGSEGV/shutdown leaks → remove `APK-003` default mutes and tag `v2.0-audio-ok`.

### Phase 3 — Lightweight GameHub-Style In-Game Overlay
- **Goal:** Zero-overhead overlay when hidden; instant swipe/hotkey toggle rendered cleanly after `Tone_Mapper` / SGSR blit without interfering with puzzle line drawing.
- **Features to expose via [`src/libGLESvX.c`](src/libGLESvX.c) + [`src/egl_mesa_shim.c`](src/egl_mesa_shim.c) + `Engine::handleInput` (`0x13c290` / `0x23c290`):**
  - Presets (`120Hz Max + Cooler`, `Balanced`, `Battery Saver`).
  - Live `WITNESS_DISP_PCT` / `WITNESS_RES_PCT`, SGSR on/off + sharpness (`witness_gl_set_sgsr_enabled`, `witness_gl_set_sgsr_sharpness`), `FIFO_KHR` `60/90/120` FPS cap (`WITNESS_VK_PRESENT_MODE=2` / `WITNESS_SWAP_INTERVAL`), quality/audio volume toggles.
  - Hidden **Advanced / Dev Mode** section for `Zink`/`Turnip` diagnostics (`WITNESS_DEBUG`, `ZINK_DESCRIPTORS`, live FPS/spike stats).

### Phase 4 — Customizable Touch Controls, Controller Auto-Hide & Release Polish
- **Target symbols (`libwitness_android64F.so` & `classes.dex`):**
  - Native: `Engine::handleInputThunk` (`0x13cbb8` / `0x23cbb8`), `Engine::handleInput(AInputEvent*)` (`0x13c290` / `0x23c290`, dispatches joystick `0x1000010`, touchscreen `0x1002`, mouse `0x2002`; triggers `22`/`23`), `Input_Devices_Android::update()` (`0x41ad58` / `0x51ad58`, `gInput_Devices_Android` `0x26ad9b0`), `init_gamepad()` (`0x3dc22c`), `update_gamepad()` (`0x3dc240`), `get_gamepad_aim_deadzone()` / `move_deadzone()` / `aim_scale_3d()` (`0x29df2c` / `0x29df74` / `0x2a46a0`), `NvGestureAddInput` (`0x542a70`).
  - Java/DEX: `TheWitnessNativeActivity` + `TheWitnessNativeActivity$Joystick` (`checkCurrentJoystickDevices`, `checkNewInputDevice`, `JavaCallback_hasJoystickTriggers`, `NativeCallback_sendNoJoystickEvent`).
- **Goals:** Touch layout editor (drag, scale, opacity, save/reset, `L1`/`R1`/stick emulation, respecting `hook_AMotionEvent_getX/Y` scaling), **auto-hide touch controls on live gamepad input** (restore on touch/disconnect), verify autosave (`enable_autosave true`), strip heavy debug logging, deliver clean standalone rootless APK. *(Remember: always run `apktool` rebuilds on x64 host — never arm64 phone container — and assert `smali_file_count == 6180`.)*

---

## 5. Do-Not-Repeat Rules & S23 Ultra Gotchas

### Rejected Experiments & Engine Traps (Full Data in [`docs/LINUX_SESSIONS_DIGEST.md`](docs/LINUX_SESSIONS_DIGEST.md))
1. **System-wide KernelSU Turnip module (`turnip-mesa`):** Breaks Evolution X 16 `SurfaceFlinger` (`SIGABRT` on Qualcomm UBWC/YUV `format:2141391878`) and camera provider; stale caches even crash stock Adreno (`VK_ERROR_DEVICE_LOST`). Keep Turnip bundled inside the APK (`w216+`).
2. **`src/vulkan_adapter.c` or omitting `libc++_shared.so`:** `vulkan_adapter.c` has a `dev[14]` `close()` off-by-one bug, and `Banners-Turnip` lacks `VK_KHR_android_surface` (`RELA -0x1`); omitting `libc++_shared.so` silently breaks `libandroidnsbypass.so` and falls back to QCOM Vulkan.
3. **`MobileGlues` / `GL4ES` / AMD FSR 1.0 / SGSR v2 / FrameGen (`AFME`):** `MobileGlues` cannot handle `GL_NV_bindless_texture` UBO samplers or GL 4.3 `Bink` compute shaders; `GL4ES` is GL 1.5/2.1 only; FSR 1.0 spills 3 MB GMEM; SGSR v2 & FrameGen lack motion vectors/jitter and corrupt puzzle lines.
4. **`GALLIUM_THREAD=0`:** Leaks `14.4 GB` DMA-buf → `lmkd` kill (`w217`) or causes `501–525 ms` stalls and `6` GPU hangs (`w218`). Keep `1`.
5. **`ZINK_DESCRIPTORS=auto` or `lazy`:** `auto` triggers `220 MHz` DVFS stalls & hangs; `lazy` is less stable (`gpu_hang=3` on `20261110-r3`). Keep `compact`.
6. **`SGSR v1` calling `textureSize()` on bindless UBO sampler:** Deterministic `SIGSEGV` at `libgallium_dri.so+0xd43ae8` (`lower_bindless_instr+0x4a8`). Always derive `texSize` from `ps_uv_scale`.
7. **`WITNESS_SHADER_QUALITY < 2` or `WITNESS_SHADOW_QUALITY < 2` or preset index `4`:** Android `Shader_Catalog` only ships tier `2`; lower values return `NULL` and `SIGSEGV` in `TokenMap::findIndex`.
8. **`WITNESS_QUERY_MODE=2` or `3` / `WITNESS_SUN_SHADOW_RES=128`:** `2` costs `-29%` FPS; `3` causes whole trees/mountains to flicker out; `128` sun shadow causes yellow/dark ground speckles. Keep `QUERY_MODE=0` and `SUN_SHADOW_RES=256`.
9. **Over-aggressive world culling (`C4/L18/CULL=0.025`):** Dissolves roofs/walls (`m_10`) and **freezes player movement at `f_06`**. Keep **`C28 / L36 / DFE48 / CULL=0.004`** minimum.
10. **Unaligned `WITNESS_DISP_PCT` / `RES_PCT=50` vs `use_disp=0`:** Odd extents (`1494x720`) caused `gpu_hang=1..2` or flipped lake occlusion (`+619` draws/frame). Always keep `16px` (`& ~15`) alignment + `mesa_got_cb`.
11. **`USE_BUNDLED_ASSETS=0` / `.rodata` `0x640e66` mutation / big-endian `d503201f` / hooking PC-relative prologues:** Unbundled mode loses `~7.4 FPS`; keep `.dynstr`-only patching, little-endian `1f2003d5`, and never hook `use_streaming`, `is_asset_type_streamable`, `enable_async_operations`, `are_async_operations_enabled`, or `Game_Resource_Manager::update` with 1-insn trampolines.
12. **Stale `gen_gl_typed.py`, ATI meminfo/zram tweaks, `snap_cursor_to_start` hack, `files/data-android/`, `mWakefulness=Dozing`, `debuggerd -b`:** Delete `files/data-android/` before tests (otherwise 32k asset errors), keep screen unlocked/awake, and triage logs via [`src/triage.sh`](src/triage.sh).

### S23 Ultra (`SM-S918B` EvoX 16 + `GoRhanHee 5.15.220` + KernelSU Next) Device Hazards
Detailed root-cause forensics live in [`docs/WINDOWS_AND_S23_ISSUES.md`](docs/WINDOWS_AND_S23_ISSUES.md) and [`docs/REA_WORKBOOK.md`](docs/REA_WORKBOOK.md):
- **Never write `/sys/devices/system/cpu/*/cpufreq/*` on `GoRhanHee 5.15.220`:** Writing `scaling_governor` or `scaling_min_freq` triggers a kernel NULL-deref panic (`cpufreq_walt_get_adaptive_freq`). Leave `walt` untouched.
- **Never run `stop adbd; start adbd` in KSU root / `service.d`:** `start adbd` silently fails; use `setprop service.adb.tcp.port 5555; setprop ctl.restart adbd` only when port `5555` is closed. Also note offline-charger panic (`init.qcom.rc:710`) strips `adb` from `persist.sys.usb.config`, and `persist.adb.tradeinmode=-1` stops `adbd` on reboot.
- **NEVER downgrade Bit-9 firmware partitions (`xbl/aop/hyp/keymaster/tz_kg` `S918BXXS9EZB6`) to Bit 8:** Samsung ARB fuse mismatch risks a hard brick! (`2026-11-29` `65s` `SensorService` Watchdog bootloop was a cold-boot `adsp_sleepmon` `-517` + SSR race on mismatched `/vendor` vs kernel, not a reason to touch ARB fuses.)
- **`ThreeSixtyRA` Camera HAL:** Keep `libupmix-lib.so` under `system/vendor/lib64/hw/`, never directly in `system/vendor/lib64/`.
- **KernelSU Safe Mode & `NoMount` recovery:** `Volume Down + Power` (~7 s) → tap `Volume Down` 5–10 times at splash; before normal reboot remove `NoMount` auto-disable lock (`/data/adb/nomount/disable` and `.booting`).
- **Shader cache purge safety:** When cleaning system Skia caches, **explicitly preserve** `/data/user/0/com.nvidia.thekla.witness/cache/mesa_shader_cache`.

---

## 6. Mandatory Change-Ledger & Rollback Protocol

Before any code/patch experiment, follow [`docs/ROLLBACK_AND_EXPERIMENT_GUIDE.md`](docs/ROLLBACK_AND_EXPERIMENT_GUIDE.md):
1. Create an experiment branch: `bash scripts/rollback.sh new-exp <name>` (`git checkout -b exp/<name>`).
2. Test runtime knobs via `loop_env.txt` first (`bash scripts/rollback.sh device-env push <file>` / `reset`).
3. Build/test via `bash src/cycle.sh <tag> <secs>` (or incremental `python src/repack_w221.py`), then record metrics via `python scripts/record_build.py --tag <tag> --apk out/<tag>-signed.apk --log out/<tag>.log ...`.
4. Regenerate [`CHANGES.json`](CHANGES.json) with `python src/gen_changes.py` and update [`docs/CHANGE-AUDIT.md`](docs/CHANGE-AUDIT.md) whenever modifying patches/hooks.
5. Tag good milestones (`bash scripts/rollback.sh tag-good <tag> "<msg>"`) or roll back cleanly (`revert`, `to-tag`, `git bisect`).
