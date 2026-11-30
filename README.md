# The Witness (NVIDIA SHIELD build) on Non-Tegra Android

Running `com.nvidia.thekla.witness` (v62, 2017 NVIDIA SHIELD TV `arm64`, Thekla in-house C++ engine) natively on **Samsung Galaxy S23 Ultra (`SM-S918B`, Adreno 740)** — no emulator, no Wine/Box64 — using **APK-bundled Banners-Turnip `v27.0.0-20261115`** + **Mesa `25.0.7` Kopper/Zink (desktop GL 4.6)** loaded via our custom EGL/GLES/NVSI shims (`libEGX.so`, `libGLESvX.so`, `libnvsi.so`). Personal use only.

**Current Verified State (`w221` / `v1.0-w221-consolidated`):**
- **Standalone & Rootless at Runtime (`w216+` → `w221`):** Turnip (`libvulkan_freedreno.so`) + Mesa `25.0.7` + FCL linker-namespace isolation (`libandroidnsbypass`, `liblinkerhook`, `libvkshim`) + NDK `libc++_shared.so` live inside the APK. System `/vendor/lib64/hw/vulkan.adreno.so` stays stock (`SurfaceFlinger` stays safe).
- **Measured Performance (`w221-signed.apk`, `42,371,264 B`, `45s` DualSense walkthrough, clean defaults):**
  - **`78.72 FPS` avg** (min `46.6`), **`60.9–61.0 FPS` indoor (vase room)**, **`76.8–109.2 FPS` (`81–109` outdoor)**
  - **`0` bundle errors** (`1,935 → 0`), **`0` duplicate errors** (`8,729 → 0`), **`0` GPU hangs**, **`0` black frames**, clean sky, clean foliage, working `(A)` raycast puzzles.
- **Next Milestones:** Phase 2 (**OpenSL ES audio restoration**), Phase 3 (**GameHub-style overlay**), Phase 4 (**touch layout editor + controller auto-hide**).

---

## ابدأ من هنا (Quickstart — Windows & Fedora Linux)

### 1. تجهيز البيئة والاعتماديات (`prebuilt/`)
```bash
git clone <this repo> && cd witness-android

# أ) تجهيز أدوات الهندسة العكسية (اختياري للتحليل / مطلوب لـ apktool --patch-dex)
# Fedora Linux:
bash env/setup-rea.sh
# Windows 10/11 (PowerShell):
powershell -NoProfile -ExecutionPolicy Bypass -File .\env\setup-rea-windows.ps1

# ب) فحص وجلب ملفات Mesa 25.0.7 + Turnip v27.0.0 + FCL + libc++_shared إلى مجلد prebuilt/
python scripts/fetch_prebuilts.py --status
python scripts/fetch_prebuilts.py --from-device
# أو الجلب من الإنترنت (مع تمرير ملف FCL APK لاستخراج مكتبات عزل مساحة الأسماء):
python scripts/fetch_prebuilts.py --from-remote --turnip-variant standard --fcl-apk /path/to/FCL.apk
```

### 2. البناء والتوقيع والتشغيل (`w221` Cross-Platform Pipeline)
```bash
# بناء الشيمات (build-shim/) + ترقيع وجمع الحزمة + التوقيع + التثبيت والقياس:
bash src/cycle.sh w222 60

# أو البناء والتوقيع فقط بدون adb:
bash src/cycle.sh w222 --build-only

# تحديث سريع لملف C/SO واحد فوق APK جاهز بدون إعادة بناء كامل:
python src/repack_w221.py --base out/w221-signed.apk --out out/w222-signed.apk \
  lib/arm64-v8a/libEGX.so=build-shim/libEGX.so

# تلخيص سجل logcat من آلاف السطور إلى ~35 سطراً:
bash src/triage.sh out/w222.log
```
> **ملاحظة Windows NDK:** سكربتا [`src/witness_env.sh`](src/witness_env.sh) و[`src/witness_env.py`](src/witness_env.py) تكتشفان تلقائياً `ANDROID_NDK` و`ANDROID_SDK` و`adb` و`apksigner` على Windows (Git-Bash / WSL) وFedora Linux. إذا لم يكن لديك `Sdk/ndk/` مثبتاً على Windows مباشرة، شغّل `bash src/cycle.sh` داخل **WSL (`Ubuntu-24.04`)** مع ضبط `ANDROID_NDK`.

### 3. القراءة التالية حسب هدفك
- الوضع التقني الكامل لنسخة `w221` وتفاصيل **Phases 2–4**: [`HANDOFF.md`](HANDOFF.md)
- برومبت جاهز للنسخ لبدء أي جلسة ذكاء اصطناعي جديدة: [`AI_HANDOFF_PROMPT.md`](AI_HANDOFF_PROMPT.md)
- الفهرس الكامل لكل ملفات المشروع: [`docs/INDEX.md`](docs/INDEX.md)
- سجل التغييرات والرجوع الآمن: [`CHANGELOG.md`](CHANGELOG.md) و[`docs/ROLLBACK_AND_EXPERIMENT_GUIDE.md`](docs/ROLLBACK_AND_EXPERIMENT_GUIDE.md)

---

## Experiment & Rollback Quick-Reference

Never test unverified changes directly on `main` (full guide in [`docs/ROLLBACK_AND_EXPERIMENT_GUIDE.md`](docs/ROLLBACK_AND_EXPERIMENT_GUIDE.md)):

```bash
# 1. Start an isolated experiment branch
bash scripts/rollback.sh new-exp phase2-opensl-audio

# 2. Hot-override runtime knobs on device without rebuilding APK
bash scripts/rollback.sh device-env push safe_env.txt
bash scripts/rollback.sh device-env reset          # removes loop_env.txt, GATE, exit_ignore, data-android/

# 3. Record build metrics into plans/build_ledger.jsonl & CHANGELOG.md
python scripts/record_build.py --tag w222 --apk out/w222-signed.apk --log out/w222.log --notes "Audio test"

# 4. Tag a verified win or roll back cleanly
bash scripts/rollback.sh tag-good v2.0-audio-ok "OpenSL ES audio working"
bash scripts/rollback.sh revert <commit-hash>
bash scripts/rollback.sh to-tag v1.0-w221-consolidated
```

---

## Repo Map

```text
witness-android/
├── README.md                              # Arabic + English entry point (this file)
├── HANDOFF.md                             # Authoritative w221 technical handoff + Phase 2-4 targets
├── AI_HANDOFF_PROMPT.md                   # Copy-paste onboarding prompt & cheat sheet for AI sessions
├── CHANGELOG.md                           # Milestone history (w127 -> w221 -> v1.0-w221-consolidated) + Recorded Builds
├── CHANGES.json                           # Machine-readable manifest of all 23 active modifications (schema v2)
├── src/
│   ├── egl_mesa_shim.c                    # libEGX.so: EGL bootstrap, VULKAN_PTR proxy, 120Hz/16px WSI, hooks, bundle fix
│   ├── libGLESvX.c                        # libGLESvX.so: authoritative w221 122 GL + 5 control exports, UBO ring, SGSR v1, stipple fix
│   ├── nvsi_stub.c                        # libnvsi.so: 11 DRM stubs + g_fake_segment + nvsiRunSnippet camera/ray sync
│   ├── cutils_stub.c / hw_stub.c          # libcutils.so (property_get/atrace) & libhardware.so stub
│   ├── witness_env.py / witness_env.sh    # Cross-platform Windows + Linux SDK/NDK/ADB/prebuilt path discovery
│   ├── cycle.sh                           # Compile shims (-landroid, 16KB align) -> pack_stack.py -> sign.sh -> adb -> triage
│   ├── pack_stack.py                      # Surgical .dynstr + audio mute + Mesa/Turnip/FCL/vars/dex APK packager
│   ├── repack_w221.py                     # Fast incremental APK updater (ZIP_STORED .so + zipalign + apksigner)
│   ├── patch_bindless.py                  # Mesa 25.0.7 idempotent binary patcher (69 bindless + WSI + LUT + _eglLog NOPs)
│   ├── patch_vars.py / patch_dex.py       # w215 w_testB2 android.variables & TheWitnessDownloaderActivity.onCreate bypass
│   ├── gen_changes.py                     # Programmatic generator for CHANGES.json
│   ├── triage.sh / run_game.sh / obb_touch.py / build_clean_obb.py / build_pkgs.py / loop*.sh / gate_run*.sh
│   ├── gen_gl_typed.py / gen_gl_forwarders.py / vulkan_adapter.c / egl_shim.c  # Legacy generators/prototypes
│   ├── tools/                             # sign.sh (zipalign -p 4 + apksigner) & repack.py
│   └── probe/                             # 11 Frida instrumentation probes
├── scripts/
│   ├── fetch_prebuilts.py                 # Populate/verify Mesa 25.0.7, Turnip v27.0.0, FCL, NDK libc++ into prebuilt/
│   ├── record_build.py                    # Parse logs/APKs -> append plans/build_ledger.jsonl & CHANGELOG.md
│   └── rollback.sh                        # Branching, tagging, git revert/bisect, device loop_env.txt helper
├── env/
│   ├── setup-rea.sh / setup-rea-windows.ps1  # Idempotent Fedora & Windows x64 REA (6.9.0) environment installers
│   ├── rea.conf                           # Fedora REA path config reference
│   └── mcp_config.{linux,windows}.template.json  # Sanitized MCP server config templates
├── docs/
│   ├── INDEX.md                           # Complete verified index of every file in the repository
│   ├── CHANGE-AUDIT.md                    # Line-level audit of all 23 changes in CHANGES.json
│   ├── LINUX_SESSIONS_DIGEST.md           # Forensic timeline w127 -> w221, A/B matrices, SGSR/FSR/FrameGen, all symbols
│   ├── W221_DIFF_REPORT.md                # Full w214 -> w221 code/binary/smali diff reconstruction
│   ├── WINDOWS_AND_S23_ISSUES.md          # S23 Ultra ROM/Turnip/ADSP/Bootloop forensics & Hermes prune proof
│   ├── ASSET_MANIFEST.md                  # SHA-256 inventory of base APKs, OBBs, w127/w128, and build-* dirs
│   ├── REA-VERSIONS.md / REA_WORKBOOK.md  # Pinned RE toolchains + Ghidra (+0x100000) / JADX / rea-hub playbooks
│   ├── ROLLBACK_AND_EXPERIMENT_GUIDE.md   # Bilingual (AR+EN) experiment, ledger & rollback guide
│   ├── HISTORY_2026-11-12_HANDOFF.md      # Verbatim preserved Nov 12 early bringup handoff
│   └── 2026-build-references.md           # Mesa 25.0.7 vs 26.3.0 & NV-to-ARB technical references
├── plans/                                 # Measured blackframe plans, loop/env matrices, determinism logs
├── analysis/                              # Extracted plt_map.txt, got_caps.txt, global_xrefs.txt
├── patches/                               # Mesa 26.3 Windows cross-build patches (experimental track)
├── builds/                                # Local gitignored w127/w128 APKs (Mesa 23.0.4 historical artifacts)
└── build.sh / BUILD_STATUS.md / PLAN.md / DIAGNOSIS_AND_FIX.md / ROOT_CAUSE_2026-11-14.md
```

---

## Where Heavy & Base Files Live (Not in Git)

| Artifact | Location | Notes |
|---|---|---|
| **Clean Base APK (Preferred)** | `C:/Users/A/Downloads/the witness from archive/The Witness.apk` | `7,864,889 B`, `326` entries, SHA-256 `9e906857...` (0 adware). |
| Third-Party Repack (Avoid) | `C:/Users/A/Downloads/Compressed/the-witness-v62-full-www.androidp1.com.apk` | `8,912,691 B`, adds adware `assets/config.bin` + modified DEX. |
| Official OBB Pair | `C:/Users/A/Downloads/the witness from archive/The Witness (Cache)/` | `main.60` (`1,317,348,233 B`) + `patch.51` (`878,750,471 B`) — copy to `/sdcard/Android/obb/com.nvidia.thekla.witness/`. |
| Prebuilt Runtime Stack | `<repo>/prebuilt/{mesa,turnip,fcl,ndk,dex}/` *(gitignored)* | Populated via `python scripts/fetch_prebuilts.py` (`--from-device` or `--from-remote`). |
| Compiled Shims & Output APKs | `<repo>/build-shim/`, `<repo>/out/` *(gitignored)* | Generated by `src/cycle.sh`, `src/repack_w221.py`, `src/tools/sign.sh` (`out/witnesstest.keystore`). |
| Historical Mesa 23.0.4 APKs | `<repo>/builds/w127-signed.apk`, `w128-signed.apk` *(gitignored)* | Early Nov 13 artifacts (`35.4 MB`); superseded by `w221`. |
| Experimental Mesa 26.3 Build | `<repo>/build-{mesa,drm,zlib,loader}/`, `deps-android-arm64/` *(gitignored)* | Mesa 26.3.0 Freedreno/KGSL cross-build ([`BUILD_STATUS.md`](BUILD_STATUS.md)), **not** Kopper 25.0.7. |

> [!WARNING]
> **Hermes Scratch Prune Notice:** Earlier docs referenced `C:\Users\A\AppData\Local\hermes\profiles\re\cache\scratch\witness-p0` (`6.42 GB`) and assumed a 90-day retention window. Hermes `hermes_constants.py` enforces **`SCRATCH_MAX_IDLE_HOURS = 24`**, and `witness-p0` was pruned on `2026-11-20 21:50:59`. Never store durable build trees, prebuilts, or APKs inside `%LOCALAPPDATA%\hermes\...\cache\scratch\` or `/tmp` — keep them in `<repo>/prebuilt/` and `<repo>/out/`.

---

## Prerequisites

- **Build Host (Windows 10/11 Git-Bash/WSL2 or Fedora Linux):**
  - Python `3.11+`, JDK `21+` (for `apksigner` / `keytool` / `apktool`), Android SDK `build-tools` (`zipalign`, `apksigner`, `aapt2`), Android NDK `r26+`/`r27+` (`aarch64-linux-android21-clang`), `adb`.
- **Target Device (to run `w221`):**
  - Any Snapdragon/Adreno 7xx arm64 Android device with OBBs placed in `/sdcard/Android/obb/com.nvidia.thekla.witness/` (`main.60` + `patch.51`). **Root is not required at runtime** (`w216+` bundles Turnip inside the APK).
  - *Note:* System-wide Turnip KernelSU modules break `SurfaceFlinger` on Evolution X 16 (`skiavk` UBWC/YUV import failure) — always keep them uninstalled/disabled.

---

## What We Change in the Game (Summary — [`docs/CHANGE-AUDIT.md`](docs/CHANGE-AUDIT.md))

| Layer | IDs | Change Summary |
|---|---|---|
| Engine / APK | `APK-001..007` | `.dynstr`-only `libEGL.so→libEGX.so` & `libGLESv3.so→libGLESvX.so` (`.rodata` `0x640e66` untouched); temporary audio mutes (`0x2bf9b4`, `0x2c5a68`); `libnvsi.so` DRM+raycast stub; 16 KB aligned `ZIP_STORED` `.so` packaging; v1/v2/v3 signing. |
| Mesa 25.0.7 | `MESA-001..003` | `69` `ZINK_MAX_BINDLESS_HANDLES` patches (`1024→32768`), `update_swapchain` `preTransform=IDENTITY`, `lower_bindless_instr` `sampler3D` LUT `B==0` NOPs, `libEGL_mesa.so` `_eglLog` NOPs. |
| Assets / DEX | `VAR-001`, `DEX-001` | `w215` `w_testB2` `android.variables` (`28` tuned settings) & `TheWitnessDownloaderActivity.onCreate` direct launch bypass. |
| `libEGX.so` | `SHIM-001..006` | `w221` env defaults + `loop_env.txt` hot overrides; FCL `vulkan-loader-NS` + `VULKAN_PTR` WSI proxy (`VK_SUBOPTIMAL_KHR` suppression, `120 Hz` hint, `16px` GOT alignment); `RGBA_8888` + touch scaling; sign-in gate bypass; `frame_marker()` warmup + `0x438760` bundle bypass; conditional `WITNESS_DEBUG` logging + `>80ms` spike telemetry. |
| `libGLESvX.so` | `GL-001..005` | `122` typed `gl*` + `5` control exports; `GL_ATI_meminfo` clamp (`256 MB`) + `GL_NV_bindless_texture`; `32 MB` coherent UBO ring (`4.03x` FPS); single-pass SGSR v1 (`u_sgsr_sharpness=1.35`); `NV→ARB` bindless + `#extension` hoist + `2x2` foliage stipple bypass; `GL_BACK` remap, `QUERY_MODE=0`, `WITNESS_ANISO`. |

---

## Remaining Issues & 4-Phase Roadmap

1. **Phase 1 — DONE (`w221`):** Shimmer, green-sky LUT bug, black-screen flashes, `VK_SUBOPTIMAL_KHR` thrash, bundle hitches, `f_06` freeze, and `m_10` pop-in resolved (`78.72 FPS` avg, `0` errors, `0` hangs).
2. **Phase 2 — NEXT (OpenSL ES Audio):** Audio is currently muted (`APK-003` `0x2bf9b4`/`0x2c5a68`) to avoid `SL_RESULT_PARAMETER_INVALID` → `SIGSEGV` in `Sound_Handler::count_buffered_bytes`. Next step: fix `Sound_Handler::init` (`0x2bf51c`) / `Sound_Player::update_from_async_thread` (`0x2c5a68`) and remove `--audio-mute`.
3. **Phase 3 — GameHub-Style Overlay:** Lightweight zero-overhead-when-hidden menu for profiles (`120Hz Max + Cooler`, `Balanced`, `Battery Saver`), render scale / SGSR / `FIFO_KHR` `60/90/120` FPS caps, audio/quality toggles, and hidden Dev Mode.
4. **Phase 4 — Touch Controls & Release Polish:** Touch layout editor (drag/scale/opacity/save/reset, `L1`/`R1` stick mapping) + auto-hide on live controller connect, autosave verification, verbose log cleanup, standalone rootless APK release.
5. **Known Technical Debt:** Hardcoded SHIELD v62 engine offsets and Mesa 25.0.7 binary patch offsets (validated by exact binary sizes/opcodes in `patch_bindless.py` & `pack_stack.py`).

---

## Reverse-Engineering Environment (`REA`)

[`env/setup-rea.sh`](env/setup-rea.sh) (Fedora Linux) and [`env/setup-rea-windows.ps1`](env/setup-rea-windows.ps1) (Windows x64) provision **REA (`rea-agents 6.9.0`, 196 CLI commands / 255 MCP tools)** with Ghidra, JADX headless MCP (`0.7.1`, SHA-256 locked), Apktool, Rizin, Kuna, WABT, and Frida. See [`docs/REA-VERSIONS.md`](docs/REA-VERSIONS.md) and [`docs/REA_WORKBOOK.md`](docs/REA_WORKBOOK.md).

```bash
rea doctor --json                                                # Linux/WSL health check
rea inspect-android-package "The Witness.apk" --detail summary --json  # DEX/manifest (Windows or Linux)
rea decompile /path/to/libwitness_android64F.so 0x3bf51c --json  # Native ELF (Linux/WSL ONLY; Ghidra VA = ELF + 0x100000)
```
> **Two critical REA rules:** (1) **Windows Ghidra P0 rejects ELF** (`target_format_unsupported`) — run native `.so` Ghidra analysis on Fedora Linux, WSL (`target="linux"`), or `phone`; (2) Ghidra loads `libwitness_android64F.so` at **`image_base = 0x100000`**, so always subtract `0x100000` before writing binary patches.

---

## Rules That Cost Hours (Do Not Relearn)

- **Delete `/sdcard/Android/data/com.nvidia.thekla.witness/files/data-android/` before testing** — a stray loose folder makes the engine ignore the OBB (32k asset errors).
- **Keep the screen awake and unlocked** during tests (`mWakefulness=Dozing` stalls rendering at 0 swaps).
- **Never run `src/gen_gl_typed.py` expecting `w221` output** — [`src/libGLESvX.c`](src/libGLESvX.c) is hand-maintained; `gen_gl_typed.py` safely writes to `build-shim/libGLESvX.gen.c` by default.
- **Keep `GALLIUM_THREAD=1`, `ZINK_DESCRIPTORS=compact`, `WITNESS_QUERY_MODE=0`, `WITNESS_SUN_SHADOW_RES=256`, `WITNESS_SHADER_QUALITY>=2`, and `C28/L36/DFE48/CULL=0.004`.**
- **Never hook PC-relative prologues** (`use_streaming`, `is_asset_type_streamable`, `enable_async_operations`, `are_async_operations_enabled`, `Game_Resource_Manager::update`) with 1-insn trampolines.
- **Never use `debuggerd -b` or paste raw logcat** — always reduce logs with `bash src/triage.sh <log>` (or `scripts/record_build.py`).
- **S23 Ultra safety:** Never write `/sys/devices/system/cpu/*/cpufreq/*` on `GoRhanHee 5.15.220` (kernel panic), never run `stop adbd; start adbd` in KSU root, and never downgrade Samsung Bit-9 firmware (`S918BXXS9EZB6` ARB risk). See [`docs/WINDOWS_AND_S23_ISSUES.md`](docs/WINDOWS_AND_S23_ISSUES.md).
