# AI Handoff Prompt & Master Reference — `witness-android`

> **كيف تبدأ أي جلسة ذكاء اصطناعي جديدة:**
> انسخ المربع الكامل في **القسم 1** أدناه والصقه مباشرة كأول رسالة في جلستك الجديدة (على **Windows** أو **Fedora Linux**). يحتوي البرومبت على كل ما يحتاجه الوكيل فوراً: الهدف، مواصفات الهاتف، مسارات الملفات والنسخة النظيفة من الـ APK، أوامر البناء واسترجاع الـ prebuilts، قواعد REA و`Ghidra +0x100000`، قائمة التجارب الفاشلة الممنوع تكرارها، وبروتوكول الـ Ledger والرجوع للخلف قبل لمس أي كود.

---

## 1. Copy-Paste Onboarding Prompt (Any Future AI Session — Windows or Fedora Linux)

```text
You are continuing engineering work on `witness-android` (`com.nvidia.thekla.witness` v62, NVIDIA SHIELD TV 2017 ARM64 port of *The Witness* running natively on Samsung Galaxy S23 Ultra `SM-S918B` / Adreno 740, NO emulator/Wine/Box64).

FIRST, read these repository files before making any plan or edit:
1. `HANDOFF.md` (current `w221` technical baseline, architecture, env defaults, Phase 2-4 targets)
2. `docs/INDEX.md` (complete map of all docs, scripts, probes, and artifacts)
3. `docs/ROLLBACK_AND_EXPERIMENT_GUIDE.md` (mandatory branch/ledger/rollback workflow)
4. `docs/REA_WORKBOOK.md` & `docs/REA-VERSIONS.md` (cross-platform REA rules & exact symbol addresses)
5. `docs/CHANGE-AUDIT.md` & `CHANGES.json` (all 23 active patches/hooks)

CURRENT BASELINE (`w221` / tag `v1.0-w221-consolidated`):
- Status: Phase 1 DONE. Standalone rootless APK (`42,371,264 B` w221-signed.apk) bundling `Banners-Turnip v27.0.0-20261115` (`libvulkan_freedreno.so`) + `Mesa 25.0.7` Kopper/Zink (`libgallium_dri.so`, `libEGL_mesa.so`, `libglxshim.so`) inside isolated `"vulkan-loader-NS"` (`libandroidnsbypass.so` + `liblinkerhook.so` + `libvkshim.so` + NDK `libc++_shared.so`) wrapped by `VULKAN_PTR` proxy and custom shims (`libEGX.so`, `libGLESvX.so`, `libnvsi.so`, `libcutils.so`, `libhardware.so`).
- Verified metrics (45s DualSense walkthrough, no `loop_env.txt`): `78.72 FPS` avg (min `46.6`), `60.9-61.0 FPS` indoor (vase room), `76.8-109.2 FPS` (`81-109` outdoor), `0` bundle errors, `0` duplicate errors, `0` GPU hangs, `0` black frames.
- Target device (`SM-S918B` / `dm3q`): Evolution X 16 (Android 16, `debug.hwui.renderer=skiavk`), GoRhanHee `5.15.220` kernel, KernelSU Next + NoMount, stock Qualcomm `0762.40` `/vendor/lib64/hw/vulkan.adreno.so` UNTOUCHED.

BASE APK & HEAVY LOCAL FILES (NEVER COMMIT BINARIES):
- PREFERRED clean base APK (Windows): `C:\Users\A\Downloads\the witness from archive\The Witness.apk` (`7,864,889 B`, `326` entries, sha256 `9e9068574fc3a3704d488e76e1c01392d6bb699a20372196fec96050a479b0e`).
- AVOID when clean APK is present: `C:\Users\A\Downloads\Compressed\the-witness-v62-full-www.androidp1.com.apk` (`8,912,691 B`, adware repack adding `assets/config.bin` + modified `classes.dex`).
- OBB pair: `main.60.com.nvidia.thekla.witness.obb` (`1,317,348,233 B`, sha256 `7e38b923...`) + `patch.51.com.nvidia.thekla.witness.obb` (`878,750,471 B`, sha256 `bf1b2377...`) in `C:\Users\A\Downloads\the witness from archive\The Witness (Cache)\` and on device `/sdcard/Android/obb/com.nvidia.thekla.witness/`.
- NOTE ON `witness-p0`: Hermes auto-pruned `C:\Users\A\AppData\Local\hermes\profiles\re\cache\scratch\witness-p0` (`6.42 GB`) on 2026-11-20 (`SCRATCH_MAX_IDLE_HOURS = 24`). NEVER keep durable artifacts in scratch/temp dirs. All prebuilts now go into gitignored `<repo>/prebuilt/` via `scripts/fetch_prebuilts.py`.

BUILD / PREBUILT / PACK / SIGN COMMANDS (Windows Git-Bash/WSL & Fedora Linux):
- Check/populate prebuilts (`prebuilt/{mesa,turnip,fcl,ndk,dex}`):
  - `python scripts/fetch_prebuilts.py --status`
  - `python scripts/fetch_prebuilts.py --from-device` (pulls w221 Mesa 25.0.7 + Turnip + FCL + libc++_shared.so + classes.dex from connected S23 Ultra)
  - OR `python scripts/fetch_prebuilts.py --from-remote --turnip-variant standard --fcl-apk <path/to/FCL.apk>`
- Full shim compile + pack + sign + install + triage (or `--build-only`):
  - `bash src/cycle.sh <tag> <seconds>` (compiles `src/*.c` with `-Wl,-z,max-page-size=16384` and `-landroid`, strips via `llvm-strip`, runs `src/pack_stack.py` + `src/tools/sign.sh`, installs & triages via `src/triage.sh`)
- Fast incremental APK update (`ZIP_STORED` `.so`s + `zipalign -p -f 4` + `out/witnesstest.keystore` sign):
  - `python src/repack_w221.py --base out/w221-signed.apk --out out/<tag>-signed.apk lib/arm64-v8a/libEGX.so=build-shim/libEGX.so`
- Note: `src/libGLESvX.c` (`2,441` lines) is the authoritative hand-maintained GL layer; do NOT overwrite it with `src/gen_gl_typed.py`, and do NOT bundle `src/vulkan_adapter.c` or `build-mesa/` (Mesa 26.3.0 Freedreno, non-Kopper).

REA MCP & REVERSE ENGINEERING RULES:
- Health check: `rea doctor --json` (Linux/WSL) or `C:\tools\node-v24.22.3-win-x64\node.exe C:\tools\rea-mcp\node_modules\rea-agents\scripts\rea.mjs doctor --json` (Windows — portable Node 24.22.3 is required; system Node 24.19.0 fails `rea@6.9.0`).
- Setup scripts: `bash env/setup-rea.sh` (Fedora) | `powershell -NoProfile -ExecutionPolicy Bypass -File .\env\setup-rea-windows.ps1` (Windows). Keep `REA_MCP_INPUT_SCHEMA_PROFILE=compact`, `GHIDRA_MAXMEM=8G`, `NODE_OPTIONS=--max-old-space-size=8192`, and pinned `jadx-headless-mcp-0.7.1-all.jar`.
- CRITICAL HOST RULE: **Windows Ghidra P0 rejects Android ELF `.so` files** (`target_format_unsupported`). Run Ghidra ELF analysis on **Fedora Linux**, **WSL (`target="linux"`)**, or **`phone`** (`rea-hub`). Use Windows REA natively for JADX (`classes.dex`), Apktool, ADB, Frida, and `inspect-binary-layout`.
- CRITICAL GHIDRA REBASING RULE: Ghidra imports `libwitness_android64F.so` at **`image_base = 0x100000`**. Always subtract `0x100000` from Ghidra VAs (`ELF_VA = Ghidra_VA - 0x100000`), convert `ELF_VA -> file_offset` via `PT_LOAD`, and verify opcode bytes before patching.
- DEX/Smali rule: Always run `apktool d` / `apktool b` on the **x64 host** (never inside arm64 `rea24` phone container) and assert extracted `.smali` count == `6180` (`class_defs_size`).
- Frida note: On this target, Frida `Interceptor` callbacks on `libwitness_android64F.so` have historically stalled/missed boot paths; prefer `libEGX.so` C hooks/telemetry where deterministic native logging is needed, and keep `frida_memfd_policy` disabled when idle.

MANDATORY CHANGE-LEDGER & ROLLBACK PROTOCOL (BEFORE RISKY EDITS):
1. `bash scripts/rollback.sh new-exp <name>` (opens `exp/<name>` branch — NEVER test unverified work directly on `main`).
2. Test runtime knobs via `/sdcard/Android/data/com.nvidia.thekla.witness/files/loop_env.txt` (`bash scripts/rollback.sh device-env push <file>`) before editing C.
3. After building & testing, run `python scripts/record_build.py --tag <tag> --apk out/<tag>-signed.apk --log out/<tag>.log --notes "..."` (updates `plans/build_ledger.jsonl` and `CHANGELOG.md`).
4. If you add/modify binary patches or shim hooks, update `src/gen_changes.py` -> regenerate `CHANGES.json` and update `docs/CHANGE-AUDIT.md`.
5. Tag verified wins (`bash scripts/rollback.sh tag-good <tag> "<msg>"`) or roll back (`bash scripts/rollback.sh revert <sha>` / `to-tag v1.0-w221-consolidated` / `device-env reset`).
6. NEVER commit `*.apk`, `*.obb`, `*.so`, `*.keystore`, `prebuilt/`, `build-shim/`, `out/`, or secrets/tokens.

HARD RULES — DO NOT REPEAT THESE FAILED EXPERIMENTS / HAZARDS:
1. NEVER install Turnip system-wide (`/vendor/lib64/hw/vulkan.adreno.so`) on EvoX 16 -> breaks `SurfaceFlinger` (`SIGABRT` UBWC/YUV `2141391878`). Keep Turnip bundled inside the APK.
2. NEVER omit `libc++_shared.so` alongside `fcl/` (`libandroidnsbypass.so` silently fails `dlopen`), and NEVER use `src/vulkan_adapter.c` (`dev[14]` `close()` bug).
3. NEVER switch to `MobileGlues`, `GL4ES`, AMD FSR 1.0, SGSR v2, or FrameGen (`AFME`) — all proved infeasible/broken for The Witness's GL 4.6 + bindless UBO + puzzle line requirements.
4. NEVER set `GALLIUM_THREAD=0` (14.4 GB DMA-buf OOM / 6 GPU hangs). Keep `1`.
5. NEVER use `ZINK_DESCRIPTORS=auto` or `lazy` (220 MHz stalls / GPU hangs). Keep `compact`.
6. NEVER call `textureSize()` in `k_sgsr1_blit_ps` on bindless samplers (`SIGSEGV` at `libgallium_dri.so+0xd43ae8`). Keep `ps_uv_scale` math.
7. NEVER set `WITNESS_SHADER_QUALITY < 2`, `WITNESS_SHADOW_QUALITY < 2`, or `User_Settings` preset `4` (NULL `Shader_Catalog` pointer `SIGSEGV`).
8. NEVER set `WITNESS_QUERY_MODE=2` (`-29%` FPS) or `3` (trees/mountains vanish), or `WITNESS_SUN_SHADOW_RES=128` (yellow/dark ground speckles). Keep `QUERY_MODE=0` and `SUN_SHADOW_RES=256`.
9. NEVER lower culling below `C28 / L36 / DFE48 / CULL=0.004` (`C4/L18` breaks `m_10` roofs and freezes movement at `f_06`).
10. NEVER use unaligned `WITNESS_DISP_PCT` / `WITNESS_VK_CLAMP_EXTENT=1` without `16px` (`& ~15`) + `mesa_got_cb`, and don't force `RES_PCT=50` over `use_disp=0` (`+619` lake draws).
11. NEVER set `USE_BUNDLED_ASSETS=0` (`-7.4 FPS`), never mutate `.rodata` `0x640e66` (keep `.dynstr`-only), never write big-endian `d503201f` (ARM64 LE `NOP` is `1f2003d5`), and never hook PC-relative prologues (`use_streaming`, `is_asset_type_streamable`, `enable_async_operations`, `are_async_operations_enabled`, `Game_Resource_Manager::update`) with 1-insn trampolines.
12. NEVER keep `/sdcard/Android/data/com.nvidia.thekla.witness/files/data-android/` around during tests (32k errors), never test with screen off/locked (`mWakefulness=Dozing`), never rely on `debuggerd -b`, never paste raw multi-thousand-line logs (always use `bash src/triage.sh`), never write `/sys/devices/system/cpu/*/cpufreq/*` on `GoRhanHee` (kernel panic), never run `stop adbd; start adbd` in KSU root, and NEVER downgrade Samsung Bit-9 firmware partitions (`S918BXXS9EZB6` ARB risk).

NEXT TASK STARTING CHECKLIST (Phases 2 -> 4):
- Phase 2 (Audio - NEXT): Decompile `Sound_Handler::init` (ELF `0x2bf51c` / Ghidra `0x3bf51c`), `play` (`0x2bf90c`/`0x3bf90c`), `send_buffer` (`0x2bf9e0`/`0x3bf9e0`), `Sound_Player::init` (`0x2c03fc`/`0x3c03fc`), `update_from_async_thread` (`0x2c5a68`/`0x3c5a68`) on Linux/WSL Ghidra; instrument OpenSL ES `SLresult` / `BufferQueue::Enqueue` (`SL_RESULT_PARAMETER_INVALID`) with `src/pack_stack.py --no-audio-mute`; fix root cause, verify clean audio & shutdown, remove `APK-003` default mutes, tag `v2.0-audio-ok`.
- Phase 3 (GameHub-style Overlay): Design zero-overhead-when-hidden GL/EGL overlay in `libEGX.so`/`libGLESvX.so` + `Engine::handleInput` (`0x13c290`/`0x23c290`) exposing presets, scale/SGSR, `FIFO_KHR` FPS caps (`WITNESS_VK_PRESENT_MODE=2`), quality/audio controls, and hidden Dev Mode.
- Phase 4 (Touch Controls & Release Polish): Inspect `Engine::handleInput` (`0x13c290`/`0x23c290`), `Input_Devices_Android::update` (`0x41ad58`/`0x51ad58`), `NvGestureAddInput` (`0x542a70`/`0x642a70`), and `TheWitnessNativeActivity$Joystick` in `classes.dex`; build touch layout editor (drag/scale/opacity/save/reset, L1/R1 stick mapping) + auto-hide on live controller input; verify autosave, strip heavy debug logs, ship standalone rootless APK.
```

---

## 2. Quick Reference Tables for Agents

### Repository Layout Summary

| Path | Role |
|---|---|
| [`HANDOFF.md`](HANDOFF.md) / [`docs/INDEX.md`](docs/INDEX.md) | Current `w221` technical handoff & complete verified repository index |
| [`src/egl_mesa_shim.c`](src/egl_mesa_shim.c) & [`src/libGLESvX.c`](src/libGLESvX.c) | Active `w221` EGL/VK/runtime hooks (`libEGX.so`) and GL 4.6 + UBO ring + SGSR v1 layer (`libGLESvX.so`) |
| [`src/nvsi_stub.c`](src/nvsi_stub.c), [`src/cutils_stub.c`](src/cutils_stub.c), [`src/hw_stub.c`](src/hw_stub.c) | `libnvsi.so` (DRM + camera/ray sync), `libcutils.so`, `libhardware.so` |
| [`src/cycle.sh`](src/cycle.sh), [`src/pack_stack.py`](src/pack_stack.py), [`src/repack_w221.py`](src/repack_w221.py) | Cross-platform Windows + Linux compile, binary-patch, pack, and incremental repack pipeline |
| [`src/patch_bindless.py`](src/patch_bindless.py), [`src/patch_vars.py`](src/patch_vars.py), [`src/patch_dex.py`](src/patch_dex.py) | Mesa 25.0.7 (`75` hunks + `2` `_eglLog` NOPs), `w215` `android.variables`, and `TheWitnessDownloaderActivity` bypass |
| [`src/tools/sign.sh`](src/tools/sign.sh), [`src/triage.sh`](src/triage.sh) | `zipalign -p 4` + local keystore signer (`out/witnesstest.keystore`) & 35-line log triager |
| [`scripts/fetch_prebuilts.py`](scripts/fetch_prebuilts.py) | Populates/verifies gitignored `prebuilt/{mesa,turnip,fcl,ndk,dex}` |
| [`scripts/record_build.py`](scripts/record_build.py), [`scripts/rollback.sh`](scripts/rollback.sh) | Experiment branching, ledger (`plans/build_ledger.jsonl`), `CHANGELOG.md` appending, `git revert`/`bisect`/device env reset |
| [`env/setup-rea.sh`](env/setup-rea.sh), [`env/setup-rea-windows.ps1`](env/setup-rea-windows.ps1) | Idempotent Fedora Linux & Windows x64 REA (`6.9.0`) + Ghidra + JADX `0.7.1` + Apktool setups |
| [`CHANGES.json`](CHANGES.json), [`src/gen_changes.py`](src/gen_changes.py), [`docs/CHANGE-AUDIT.md`](docs/CHANGE-AUDIT.md) | Machine-readable change manifest (`23` active changes) & human audit |

### REA MCP Quick Commands

```bash
# Health check
rea doctor --json                                                    # Linux / WSL
C:\tools\node-v24.22.3-win-x64\node.exe C:\tools\rea-mcp\node_modules\rea-agents\scripts\rea.mjs doctor --json  # Windows

# Native ELF analysis (Linux / WSL / rea-hub target="linux" — NOT Windows Ghidra P0)
rea search /path/to/libwitness_android64F.so --pattern "Sound_Handler" --json
rea decompile /path/to/libwitness_android64F.so 0x3bf51c --json      # Ghidra VA = ELF 0x2bf51c + 0x100000
rea execute-rizin-command /path/to/libwitness_android64F.so "is~Sound_Handler" --json

# DEX / Java inspection (Windows or Linux)
rea inspect-android-package "/abs/path/The Witness.apk" --detail summary --json
rea search-android-classes "/abs/path/The Witness.apk" --query "TheWitness" --json
rea inspect-android-class "/abs/path/The Witness.apk" --class-name com.nvidia.thekla.witness.TheWitnessNativeActivity --json
rea inspect-android-jni-bindings "/abs/path/The Witness.apk" --json
```

### Phase 2–4 Target Quick Sheet

| Phase | Target | ELF VA (`libwitness_android64F.so`) | Ghidra VA (`+0x100000`) | First Step |
|---|---|---|---|---|
| **Phase 2 (Audio)** | `Sound_Handler::init` / `play` / `send_buffer` / `count_buffered_bytes` | `0x2bf51c` / `0x2bf90c` / `0x2bf9e0` / `0x2bf9b4` | `0x3bf51c` / `0x3bf90c` / `0x3bf9e0` / `0x3bf9b4` | Decompile OpenSL setup & test `--no-audio-mute` with `Enqueue` logging |
| **Phase 2 (Audio)** | `Sound_Player::init` / `fill_sample_buffer` / `update_from_async_thread` | `0x2c03fc` / `0x2c55ac` / `0x2c5a68` | `0x3c03fc` / `0x3c55ac` / `0x3c5a68` | Verify `Thread::start` `this` arg & `Sound_Handler*` lifetime |
| **Phase 3 (Overlay)** | `Render::apply_antialiasing` / `timed_egl_swap` / `Engine::handleInput` | `0x145b74` / (`libEGX.so`) / `0x13c290` | `0x245b74` / — / `0x23c290` | Wire zero-overhead-when-hidden menu + profile/FPS/SGSR controls |
| **Phase 4 (Touch)** | `Engine::handleInput` / `Input_Devices_Android::update` / `NvGestureAddInput` | `0x13c290` / `0x41ad58` / `0x542a70` | `0x23c290` / `0x51ad58` / `0x642a70` | Touch layout editor + `SOURCE_JOYSTICK` auto-hide + `classes.dex` check (`6180`) |
