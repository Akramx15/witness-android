# The Witness (NVIDIA SHIELD build) on a non-Tegra Android phone

Running `com.nvidia.thekla.witness` — the 2017 NVIDIA SHIELD port of *The Witness*, arm64,
Thekla in-house engine — on a Galaxy S23 Ultra (Adreno 740) instead of a Tegra X1, with
**Turnip** as the Vulkan driver and **Mesa zink** as the desktop-GL implementation, loaded
through a hand-written EGL/GLES shim. Personal use only.

**State (last build `w221`, 2026-11-16):** boots, loads the world (~42k of 48.7k entities),
renders frames, playable. Open work is visual, not structural — see [Known issues](#known-issues).

---

## ابدأ من هنا

```bash
git clone <this repo> && cd witness-android
bash env/setup-rea.sh          # أدوات الهندسة العكسية (Ghidra/JADX/apktool/Rizin/Frida)
bash src/cycle.sh w230 120     # بناء + توقيع + تثبيت + تشغيل + لوق
```

الحالة الكاملة والتفاصيل في `HANDOFF.md` (المعمارية) و`DIAGNOSIS_AND_FIX.md`
(تشخيص الجدار الأخير) و`plans/` (خطط التجارب).

---

## Repo map

```
src/                 our code: EGL/GLES shim, stubs, generators, APK pipeline
src/tools/           repack.py (rewrite one member, keep compression), sign.sh (zipalign+apksigner)
src/probe/           frida/JS probes used against the live engine
plans/               measured experiment plans + results (blackframe series, loop logs)
analysis/            small symbol/xref extracts used for the patches (full dumps are gitignored)
patches/             the two Mesa 26.3 Windows cross-build patches
docs/                index, change audit, REA version pins, build references
env/                 setup-rea.sh — rebuild the RE toolkit from zero
build.sh             Mesa/libdrm/zlib aarch64 cross-build (zlib|drm|mesa|libs|all)
HANDOFF.md           architecture, measured engine facts, rejected approaches
DIAGNOSIS_AND_FIX.md the shim-side fixes that unblocked texture creation
BUILD_STATUS.md      cross-build status + every Windows blocker and its fix
CHANGES.json         machine-readable change log (APK-*/SHIM-*/GL-* ids)
```

## Where the heavy stuff lives (not in git)

| what | path | size |
|---|---|---|
| live artifact + build workspace | `C:/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0` | ~6 GB |
| signed APKs `w214…w221` | `…/witness-p0/out/` | ~40 MB each |
| Mesa / Turnip / FCL prebuilts | `…/witness-p0/mesa_aar`, `banners*`, `fcl/` | ~300 MB |
| extracted OBB index, maps dumps | `…/witness-p0/analysis`, `maps_t*.txt` | ~50 MB |
| Mesa cross-build tree (618 MB of source) | `C:/Users/A/Projects/witness-android/{mesa,libdrm,zlib}` | ignored |
| original APK (yours) | `C:/Users/A/Downloads/Compressed/the-witness-v62-full-www.androidp1.com.apk` | — |

Scratch retention on this box is 90 days, not 24 h — but treat the workspace as the only copy
of the APK lineage and copy `out/` somewhere safe before wiping it.

## Prerequisites

- Windows 10/11 + git-bash, Android SDK (build-tools with `zipalign`/`apksigner`/`aapt2`), NDK 26.1.10909125
- Python 3.11+, Java 21 (for apksigner), `adb`
- Fedora side: `java-25-openjdk` + Node 22 for the Ghidra/JADX work (see `env/setup-rea.sh`)
- Device: rooted (KernelSU-Next), Turnip module installed, USB debugging on

## Build

**Stage 1 — native stack** (only when touching Mesa/libdrm/zlib):

```sh
sh build.sh all            # verify with BUILD_STATUS.md's artifact table
```

**Stage 2 — APK** (the normal loop). `src/cycle.sh <tag> <seconds>` does everything:

```sh
bash src/cycle.sh w230 120
#   clang  cutils_stub.c    -> libcutils.so
#   clang  egl_mesa_shim.c  -> libEGX.so     (EGL shim + hooks + crash handler)
#   gen_gl_typed.py         -> libGLESvX.c   (117 typed GL entry points the engine imports)
#   clang  libGLESvX.c      -> libGLESvX.so
#   pack_stack.py  <base.apk> out/<tag>.apk  (patch DT_NEEDED, ship stack, binary patches)
#   tools/sign.sh  -> out/<tag>-signed.apk
#   adb install -r -d --bypass-low-target-sdk-block
#   am start + logcat dump -> /tmp/<tag>.log
```

`pack_stack.py` is the only thing that touches the original APK; it rewrites entries in place,
keeping each member's compression method, and asserts every byte patch is length-preserving.
Set `SRC` at the top of `cycle.sh` to your base APK path.

Bulk experiments: `src/loop.sh` runs a variant table (binary patch × exit-suppression flag) and
appends to `plans/loop_results.md`; `src/gate_run*.sh` are single-purpose probes.

Read a log through `src/triage.sh` (3000 lines → ~25): stage reached, last frame, unique asset
failures, GL histogram, exit frames, peak RSS. Never paste a raw log into a conversation.

## What we change in the game

| id | target | change |
|---|---|---|
| A1 | `libwitness_android64F.so` `.dynstr` | `libEGL.so` → `libEGX.so` (same length) |
| A2 | same | `libGLESv3.so` → `libGLESvX.so` |
| A3 | `libzink_dri.so` `.dynstr` | `libvulkan.so` → `libvulkn0.so` (Turnip-adapter build only) |
| B1 | `libEGX.so` | EGL → Mesa zink (`GALLIUM_DRIVER`, `MESA_LOADER_DRIVER_OVERRIDE`) |
| B2 | `libGLESvX.so` | typed forwarders + `#extension` hoist + `GL_NV_*` → `GL_ARB_bindless_texture` |
| B3 | `libEGX.so` | inline branch hook: boot-state sign-in gate |
| B4 | `libEGX.so` | GC-free runtime probes, each behind an env flag |
| C1 | engine `.text` | audio null-store `str wzr,[x0,#0x10]` → `mov w0,wzr` (OpenSL error path SIGSEGV) |
| C2 | engine `.text` | async audio thread update → no-op (garbage `Sound_Handler*`) |

## Known issues

1. **Pink/red foliage and shadow shimmer** — trees flicker and lose their shadow tint when the camera
   moves. Shader path, not geometry: the engine's foliage material assumes a Tegra-specific
   extension the rewriter does not map yet.
2. **LOD pop at close range** — `WITNESS_CLUSTER_DIST=4` / `LOD_DIST=18` in
   `assets/data/android.variables`; buildings and roofs dissolve a few metres away.
3. **Invisible barrier near the house** — walking out of the house hits a wall that isn't there;
   collision data loads but a cluster boundary is not cleared.
4. Turnip as a **system** Vulkan driver breaks SurfaceFlinger on this ROM (AHB/YUV import →
   soft reboots). Keep the KernelSU module disabled except while testing, or scope it per-app.

## Reverse-engineering environment

`env/setup-rea.sh` installs and registers **REA** (`rea-agents`, 196 CLI commands / 255 MCP tools)
with Ghidra, JADX headless MCP, apktool, Rizin, Kuna, WABT and Frida, then wires it into
Antigravity / Claude Code / Codex / Gemini CLI as an MCP server. Version pins from the machine this
was built on: `docs/REA-VERSIONS.md`. Health check: `rea doctor --json`.

Useful entry points for this project:

```sh
rea doctor --json                                  # whole chain resolves?
rea list-adb-devices --json                        # device visible?
rea inspect-apk-manifest --json <apk>              # manifest/permissions/exports
rea decompile-with-jadx --json <apk>               # Java/Kotlin side
rea analyze-with-ghidra --json libwitness_android64F.so   # native side (slow, headless)
rea execute-rizin-command <bin> "afl"              # fast disassembly/xrefs
```

## Rules that cost hours (do not relearn these)

- **Scratch ≠ workspace.** `…/hermes/profiles/re/cache/scratch/witness-p0` is the live tree; this repo is
  the durable copy. Two `egl_mesa_shim.c` copies went out of sync once already (Aug 13 vs Nov 16 builds).
- A stray `<app files>/data-android/` makes the engine read loose assets instead of the OBB → 32k
  asset errors and zero textures. Delete it before every test.
- The engine idles forever if the screen is off or the shade has focus (`mWakefulness=Dozing`).
- `debuggerd -b` fails on this app (`Failed to parse maps`); use logcat + `/proc/<pid>/maps`.
- Failure counts are only comparable per run length — compare **unique** failing asset names, stage
  reached, peak RSS and mapping count.
- Do **not** hook `use_streaming`, `is_asset_type_streamable`, `enable_async_operations`,
  `are_async_operations_enabled`, `Game_Resource_Manager::update` — they start with PC-relative
  instructions and the trampoline relocates them wrong.
- The `.pkg` bundles in the OBB are ZIPs (STORE) with a 12-byte header + LZ4 body per member; the
  level indexes exist but most level `.pkg` files do not ship — `build_pkgs.py` rebuilds them.
- `libnvsi.so` is a stub for an NVIDIA secure-service library: it returns success and `NULL`. A crash
  right after is expected, not a build defect.
