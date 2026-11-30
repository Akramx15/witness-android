# `witness-android` — Complete File & Documentation Index

Master index of every document, source file, script, probe, analysis extract, patch, and artifact in `C:\Users\A\Projects\witness-android` (consolidated `w221` / `v1.0-w221-consolidated`).

---

## 1. Entry Points, Handoffs & Change Ledger

| File | Purpose |
|---|---|
| [`../README.md`](../README.md) | Bilingual (Arabic + English) quickstart, `w221` status, repo map, prerequisites, and rollback summary |
| [`../HANDOFF.md`](../HANDOFF.md) | Authoritative current technical handoff (`w221` architecture, env defaults, prebuilts recovery, Phases 2–4, do-not-repeat rules) |
| [`../AI_HANDOFF_PROMPT.md`](../AI_HANDOFF_PROMPT.md) | Copy-paste onboarding prompt + cheat sheet for starting any future AI session (Windows or Fedora Linux) |
| [`../CHANGELOG.md`](../CHANGELOG.md) | Chronological milestone history (`w127` → `w221` → `v1.0-w221-consolidated`) + `Recorded Builds` ledger section |
| [`../CHANGES.json`](../CHANGES.json) | Machine-readable manifest (`witness-change-manifest/2`) tracking all `23` active modifications (`APK`, `MESA`, `VAR`, `DEX`, `SHIM`, `GL`) |

---

## 2. Documentation (`docs/`)

| Document | Scope & Contents |
|---|---|
| [`INDEX.md`](INDEX.md) | This complete repository index |
| [`CHANGE-AUDIT.md`](CHANGE-AUDIT.md) | Human-readable line-level audit of all `23` active modifications & exact revert commands |
| [`LINUX_SESSIONS_DIGEST.md`](LINUX_SESSIONS_DIGEST.md) | Forensic digest of Linux engineering sessions (`w127` → `w221`), A/B benchmarks, visual fixes, SGSR/FSR/FrameGen analysis, Turnip URLs, 19 rejected experiments, and ELF/Mesa/Turnip symbol map |
| [`W221_DIFF_REPORT.md`](W221_DIFF_REPORT.md) | Edit-by-edit diff audit comparing repo files against Linux sessions (`w214` → `w221`), Mesa binary patches, smali bypass, and `w_testB2` variables |
| [`WINDOWS_AND_S23_ISSUES.md`](WINDOWS_AND_S23_ISSUES.md) | Galaxy S23 Ultra (`SM-S918B` EvoX 16 / `GoRhanHee 5.15.220` / KernelSU Next) forensics: system Turnip `SurfaceFlinger` crashes, ADSP `glink_channel_migration.c:678` & `65s` bootloop analysis, `ThreeSixtyRA` fix, Safe Mode, and exact proof of Hermes `24h` `witness-p0` pruning |
| [`ASSET_MANIFEST.md`](ASSET_MANIFEST.md) | Verified byte sizes, CRC32s, and SHA-256 hashes of clean `The Witness.apk` vs `androidp1` adware repack, `main.60` / `patch.51` OBBs, `w127` / `w128`, and local `build-*` trees |
| [`REA-VERSIONS.md`](REA-VERSIONS.md) | Audited cross-platform REA (`6.9.0`) tool pins across Fedora 44, Windows x64 (`C:\tools`), WSL, and `rea-phone` + Windows Ghidra P0 ELF constraint |
| [`REA_WORKBOOK.md`](REA_WORKBOOK.md) | Operational RE runbook: Ghidra `+0x100000` rebasing rule, `rea` CLI/MCP/hub commands, Phase 2 OpenSL ES & Phase 4 input targets, and `rea-phone` / `rea-hub` field rules |
| [`ROLLBACK_AND_EXPERIMENT_GUIDE.md`](ROLLBACK_AND_EXPERIMENT_GUIDE.md) | Bilingual (AR+EN) guide for `exp/*` branching, `record_build.py`, `git revert`, `to-tag`, `git bisect`, and `device-env` resets |
| [`HISTORY_2026-11-12_HANDOFF.md`](HISTORY_2026-11-12_HANDOFF.md) | Verbatim archived copy of the original `2026-11-12` bringup handoff (kept for historical provenance) |
| [`2026-build-references.md`](2026-build-references.md) | Technical deep-dive on why `Swung0x48/mesa` `25.0-kopper-android` is required over Mesa `26.3`, `NV_vertex_buffer_unified_memory` notes, 16 KB alignment, and Thekla OBB/LZ4/lightmap specs |

### Historical Root Investigation & Cross-Build Docs

| File | Scope & Status |
|---|---|
| [`../DIAGNOSIS_AND_FIX.md`](../DIAGNOSIS_AND_FIX.md) | Nov 13–14 root-cause breakthrough solving `Names_Pool<512,32768>`, `frame_marker()` PBO retirement, and `scudo:secondary` VMA explosion |
| [`../ROOT_CAUSE_2026-11-14.md`](../ROOT_CAUSE_2026-11-14.md) | Nov 14 forensic proof behind noisy `64x64` panels (flat OBB vs 5 `.pkg` files & `glCompressedTexImage2D` tracing gap) |
| [`../PLAN.md`](../PLAN.md) | Original Nov 10 Arabic/technical execution plan (`P0`–`P4` gates before `w221` completion) |
| [`../BUILD_STATUS.md`](../BUILD_STATUS.md) | Status of experimental Windows Mesa `26.3.0` Freedreno/KGSL cross-build ([`../build.sh`](../build.sh), **not** the active Kopper `25.0.7` stack) |
| [`../build.sh`](../build.sh) | Cross-build script (`zlib`, `libdrm`, `mesa`, `libs`, `all`) for the experimental Mesa `26.3.0` Freedreno track |
| [`../android-aarch64-cross.txt`](../android-aarch64-cross.txt) | Meson cross-compilation file used by [`../build.sh`](../build.sh) |
| [`../.gitignore`](../.gitignore) | Ignores `prebuilt/`, `build-*/`, `out/`, `builds/`, `tools/keys/`, `*.apk`, `*.obb`, `*.so`, `*.keystore`, dumps, and media |

---

## 3. Source Code, Pipeline & Frida Probes (`src/`)

### C Shims & Stubs (`libEGX.so`, `libGLESvX.so`, `libnvsi.so`, `libcutils.so`, `libhardware.so`)

| File | Output / Role |
|---|---|
| [`../src/egl_mesa_shim.c`](../src/egl_mesa_shim.c) | **`libEGX.so`** (`2,971` lines): `env_from_file` + `icd_setup` defaults, FCL `vulkan-loader-NS` + `VULKAN_PTR` WSI proxy, `120 Hz` hint, `16px` `mesa_got_cb`, `RGBA_8888`, touch scaling, sign-in bypass, `frame_marker()` warmup, `0x438760` bundle fix, `>80ms` spike telemetry |
| [`../src/libGLESvX.c`](../src/libGLESvX.c) | **`libGLESvX.so`** (`2,441` lines): **authoritative `w221` GL layer** (`122` `gl*` + `5` `witness_gl_*` exports), `GL_ATI_meminfo` clamp, `GL_NV_bindless_texture`, `32 MB` coherent UBO ring, SGSR v1 companion pass, `NV→ARB` + `#extension` hoist + `2x2` stipple bypass, `GL_BACK` remap, `QUERY_MODE`, `WITNESS_ANISO` |
| [`../src/nvsi_stub.c`](../src/nvsi_stub.c) | **`libnvsi.so`**: 11 NVIDIA TSEC DRM stubs + `256 KiB` `g_fake_segment` + `nvsiRunSnippet` camera quaternion/ray sync (`w214`/`w215`) |
| [`../src/cutils_stub.c`](../src/cutils_stub.c) | **`libcutils.so`**: `property_get` (via `__system_property_get`) + no-op `atrace` stubs |
| [`../src/hw_stub.c`](../src/hw_stub.c) | **`libhardware.so`**: minimal `hw_get_module*` stub returning `-1` for Mesa/Turnip link satisfaction |
| [`../src/vulkan_adapter.c`](../src/vulkan_adapter.c) | *Legacy (`libvulkn0.so`, unused in `w221`)* — superseded by `driver_hooks()` / `VULKAN_PTR` in `egl_mesa_shim.c` |
| [`../src/egl_shim.c`](../src/egl_shim.c) | *Legacy* P0 diagnostic EGL pass-through probe |
| [`../src/shadersrc2.c`](../src/shadersrc2.c), [`../src/shadersrc_body.c`](../src/shadersrc_body.c) | *Legacy* `glShaderSource` snippet variants integrated into `gen_gl_typed.py` / superseded by `libGLESvX.c` |

### Portable Build, Binary Patching, Repacking & Verification Scripts (`src/`)

| File | Purpose |
|---|---|
| [`../src/witness_env.py`](../src/witness_env.py), [`../src/witness_env.sh`](../src/witness_env.sh) | Cross-platform Windows + Fedora discovery for `REPO_ROOT`, `prebuilt/`, `build-shim/`, `out/`, SDK/NDK, `adb`, `zipalign`, `apksigner`, `keytool`, and base APK |
| [`../src/cycle.sh`](../src/cycle.sh) | Main end-to-end build/test driver (`clang` shims with `-landroid` + 16 KB align → `llvm-strip` → `pack_stack.py` → `sign.sh` → `adb` + `triage.sh`; supports `--build-only`) |
| [`../src/pack_stack.py`](../src/pack_stack.py) | Full `w221` APK packager: `.dynstr`-only edits, audio crash mutes (`--no-audio-mute`), `LE` `NOP_EXITS`, Mesa/Turnip/FCL/`libc++_shared.so` bundling (`ZIP_STORED`), `w215` `android.variables`, optional `--patch-dex` |
| [`../src/repack_w221.py`](../src/repack_w221.py) | Fast incremental APK repacker (`ZIP_STORED` `.so`s + `zipalign -p -f 4` + local keystore sign) |
| [`../src/patch_bindless.py`](../src/patch_bindless.py) | Idempotent Mesa 25.0.7 binary patcher: `69` `ZINK_MAX_BINDLESS_HANDLES` (`1024→32768`), `update_swapchain` (`0xc91f44`/`65`), `lower_bindless_instr` (`0xd3f718`/`e4`), `libEGL_mesa.so` `_eglLog` NOPs (`0x2c600`/`14`) |
| [`../src/patch_vars.py`](../src/patch_vars.py) | Applies the `28`-setting `w215` `w_testB2` `assets/data/android.variables` profile (`--emit-file` or APK repack) |
| [`../src/patch_dex.py`](../src/patch_dex.py) | Rebuilds `classes.dex` via `apktool` to bypass `TheWitnessDownloaderActivity.onCreate` directly to `TheWitnessNativeActivity` |
| [`../src/gen_changes.py`](../src/gen_changes.py) | Programmatically computes line spans, exports, and SHA-256 metadata to regenerate [`../CHANGES.json`](../CHANGES.json) |
| [`../src/tools/sign.sh`](../src/tools/sign.sh) | Portable `zipalign -p -f 4` + `apksigner` signer (`out/witnesstest.keystore` auto-generated if absent) + `aapt2` verify |
| [`../src/tools/repack.py`](../src/tools/repack.py) | Minimal stdlib APK entry replacer for `libnvsi.so` + 1 extra `.so` |
| [`../src/triage.sh`](../src/triage.sh) | Condenses multi-thousand-line logcat captures into ~35 diagnostic lines (stage, last frame, unique asset errors, GL histogram, crashes, RSS) |
| [`../src/run_game.sh`](../src/run_game.sh) | Launches app with `oom_score_adj` protection and reports stages/renders |
| [`../src/tstat.sh`](../src/tstat.sh) | On-device `/proc/<pid>/task/*` `comm`/`wchan`/`state` snapshot helper |
| [`../src/build_nvsi.sh`](../src/build_nvsi.sh) | Standalone builder for `build-shim/libnvsi.so` |
| [`../src/build_clean_obb.py`](../src/build_clean_obb.py), [`../src/build_pkgs.py`](../src/build_pkgs.py), [`../src/obb_touch.py`](../src/obb_touch.py) | OBB `.pkg` unbundling/rebuilding tools and `/proc/<pid>/pagemap` OBB access profiler |
| [`../src/build_mesa_apk.py`](../src/build_mesa_apk.py), [`../src/build_shim_apk.py`](../src/build_shim_apk.py) | Experimental Mesa 26.3 Freedreno APK packager and minimal `libEGX`/`libnvsi` test APK packager |
| [`../src/gen_gl_typed.py`](../src/gen_gl_typed.py), [`../src/gen_gl_forwarders.py`](../src/gen_gl_forwarders.py) | *Legacy* GL forwarder generators (now write to `build-shim/` by default so they never overwrite [`../src/libGLESvX.c`](../src/libGLESvX.c)) |
| [`../src/loop.sh`](../src/loop.sh), [`../src/loop2.sh`](../src/loop2.sh), [`../src/loop3.sh`](../src/loop3.sh) | Automated variant loops (binary patch matrix, `loop_env.txt` matrix, multi-run determinism) |
| [`../src/gate_run.sh`](../src/gate_run.sh), [`../src/gate_run2.sh`](../src/gate_run2.sh), [`../src/gate_run3.sh`](../src/gate_run3.sh), [`../src/gate_run4.sh`](../src/gate_run4.sh), [`../src/gate_run5.sh`](../src/gate_run5.sh) | Launch-gate (`files/GATE`) harnesses for synchronized Frida attachment |

### Frida Runtime Probes (`src/probe/`)

| Probe | Target / Purpose |
|---|---|
| [`../src/probe/asset_probe.js`](../src/probe/asset_probe.js), [`asset_probe2.js`](../src/probe/asset_probe2.js), [`asset_probe3.js`](../src/probe/asset_probe3.js), [`asset_probe4.js`](../src/probe/asset_probe4.js), [`asset_probe5.js`](../src/probe/asset_probe5.js) | Progressive OBB / `Asset_Loader` / `Async_Asset_Loader` probes |
| [`../src/probe/draw_probe.js`](../src/probe/draw_probe.js), [`../src/probe/egl_probe.js`](../src/probe/egl_probe.js) | Draw-call and EGL context/surface inspection probes |
| [`../src/probe/mods.js`](../src/probe/mods.js), [`../src/probe/probe_syms.js`](../src/probe/probe_syms.js), [`../src/probe/probe_syms2.js`](../src/probe/probe_syms2.js), [`../src/probe/threads_probe.js`](../src/probe/threads_probe.js) | Loaded module, exported symbol, and thread inspection scripts |

---

## 4. Operations, Prebuilts & Rollback (`scripts/`)

| File | Purpose |
|---|---|
| [`../scripts/fetch_prebuilts.py`](../scripts/fetch_prebuilts.py) | Populates & SHA-256/ELF-verifies `prebuilt/{mesa,turnip,fcl,ndk,dex}` via `--status`, `--from-device`, `--from-remote`, or `--from-local` |
| [`../scripts/record_build.py`](../scripts/record_build.py) | Extracts metrics from APK/logcat/git and appends structured entries to `plans/build_ledger.jsonl` and [`../CHANGELOG.md`](../CHANGELOG.md) |
| [`../scripts/rollback.sh`](../scripts/rollback.sh) | Safe workflow CLI: `status`, `list`, `new-exp`, `tag-good`, `to-tag`, `revert`, `device-env reset/push`, `bisect-help` |

---

## 5. Reverse-Engineering Environment (`env/`)

| File | Purpose |
|---|---|
| [`../env/setup-rea.sh`](../env/setup-rea.sh) | Idempotent Fedora Linux setup for `rea-agents 6.9.0`, Node floor check, SHA-256 locked JADX MCP `0.7.1`, `frida-tools`, `compact` schema, and `8G` memory limits |
| [`../env/setup-rea-windows.ps1`](../env/setup-rea-windows.ps1) | Idempotent Windows x64 `C:\tools` setup (portable Node `24.22.3`, Temurin JDK `21+`, `jadx-headless-mcp-0.7.1-all.jar`, `apktool 2.12.1`, `ghidra_12.1.4_PUBLIC`, `rea-agents@6.9.0`, `rea doctor --json`) |
| [`../env/rea.conf`](../env/rea.conf) | Reference Fedora `~/.config/environment.d/rea.conf` variable pins |
| [`../env/mcp_config.linux.template.json`](../env/mcp_config.linux.template.json), [`../env/mcp_config.windows.template.json`](../env/mcp_config.windows.template.json) | Sanitized `<USER>` MCP server templates with `REA_MCP_INPUT_SCHEMA_PROFILE=compact` and `8G`/`8192` JVM/Node heap settings |

---

## 6. Experiment Plans, Analysis Extracts & Patches (`plans/`, `analysis/`, `patches/`)

| File | Contents |
|---|---|
| [`../plans/PLAN-blackframe-measured.md`](../plans/PLAN-blackframe-measured.md) | Measured Nov 11 findings on OBB `mmap` and Frida `Interceptor` behavior |
| [`../plans/PLAN-blackframe-next.md`](../plans/PLAN-blackframe-next.md) | Superseded Nov 11 pre-measurement plan (retained for historical reference) |
| [`../plans/loop_results.md`](../plans/loop_results.md) | Measured `exit#01..04` stacktraces from `loop.sh` binary-patch tests |
| [`../plans/loop_env_results.md`](../plans/loop_env_results.md) | Measured Nov 11 driver env A/B results (`baseline`, `FD_GRALLOC_FORCE_LINEAR`, `ZINK_DEBUG=norp`, `LIBGL_KOPPER_DISABLE`) |
| [`../plans/det_results.md`](../plans/det_results.md) | Multi-run determinism check results (`32–33` draws before `exit(-1)`) |
| [`../analysis/plt_map.txt`](../analysis/plt_map.txt) | Extracted PLT import symbol address map (`421` entries) from `libwitness_android64F.so` |
| [`../analysis/got_caps.txt`](../analysis/got_caps.txt) | `Device::*` GL capability boolean globals (`65` entries) in `libwitness_android64F.so` |
| [`../analysis/global_xrefs.txt`](../analysis/global_xrefs.txt) | Xrefs to core global textures/states (`62` entries) |
| [`../patches/mesa-wincompat-target-only.patch`](../patches/mesa-wincompat-target-only.patch) | Windows Mesa `26.3` `meson.build` fix applying `win_flex --wincompat` only for Windows host targets |
| [`../patches/mesa-windows-awk-path.patch`](../patches/mesa-windows-awk-path.patch) | Windows Mesa `26.3` `freedreno/tests/check_xml_includes.awk` backslash normalization patch |

---

## 7. Local / Gitignored Artifacts & Build Directories

- **Local surviving APK builds (`builds/`, gitignored):** `builds/w127-signed.apk` (`17,188,740 B`, Mesa 23.0.4 deflated) and `builds/w128-signed.apk` (`35,420,036 B`, Mesa 23.0.4 `ZIP_STORED`).
- **Generated / populated directories (gitignored, not in repo):**
  - `prebuilt/{mesa,turnip,fcl,ndk,dex}/` — populated by [`../scripts/fetch_prebuilts.py`](../scripts/fetch_prebuilts.py).
  - `build-shim/` — compiled `libEGX.so`, `libGLESvX.so`, `libnvsi.so`, `libcutils.so`, `libhardware.so` (and `libvulkn0.so` legacy test compile).
  - `out/` — signed output APKs (`*-signed.apk`), `out/witnesstest.keystore`, and triage logs.
  - `build-mesa/`, `build-drm/`, `build-zlib/`, `build-loader/`, `build-vkh/`, `deps-android-arm64/`, `inst-vkh/` — Mesa 26.3.0 Freedreno/KGSL cross-build directories created by [`../build.sh`](../build.sh).
