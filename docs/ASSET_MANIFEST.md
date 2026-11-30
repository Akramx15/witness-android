# Asset & Artifact Manifest (`witness-android`)

Empirical inventory of base APKs, OBB packages, build outputs, cross-compiled native toolchains/libraries, intact vs. pruned assets, and instructions to fetch or regenerate missing prebuilts.

All local sizes, ZIP/RAR member counts, CRC32s, and SHA-256 hashes were computed directly on `C:\Users\A\Downloads` and `C:\Users\A\Projects\witness-android` on `2026-11-30`.

---

## 1. Base APKs & OBB Sources (`C:\Users\A\Downloads`)

### 1.1 Base APKs (Clean Stock vs. Adware Repack)

| Path | Size (Bytes) | Entries | SHA-256 | Status / Provenance |
|---|---|---|---|---|
| `C:\Users\A\Downloads\the witness from archive\The Witness.apk` | `7,864,889` | `326` | `9e9068574fc3a3704d488e76e1c01392d6bb699a20372196fec96050a479b0e` | **Clean stock NVIDIA SHIELD v62 APK** (`classes.dex` `5,279,536 B`, 0 adware) |
| `C:\Users\A\Downloads\Compressed\the-witness-v62-full-www.androidp1.com.apk` | `8,912,691` | `327` | `1df5611f3143f6f264b4b1d63978327291e5b950434ec9cf0020eeec2437f0f3` | **Third-party adware repack** — adds `assets/config.bin` (`1,045,624 B`), modified `classes.dex` (`5,285,128 B`, contains `lenov` ×5, `SavesRestoring` ×2), re-signed `META-INF` |

Both APKs share **byte-identical** core native libraries and manifest/game data files (`assets/data/*`):

| Inner Entry | Method | Uncompressed (Bytes) | Compressed (Bytes) | CRC32 | SHA-256 |
|---|---|---|---|---|---|
| `lib/arm64-v8a/libwitness_android64F.so` | `8` (DEFLATE) | `8,133,528` | `3,537,236` | `0x53b94eba` | `16453d85795f3511f965a12715328103ce4d6b93cb60fab4edecda58709287ac` |
| `lib/arm64-v8a/libnvsi.so` | `8` (DEFLATE) | `76,377` | `29,283` | `0xd3f9eb9f` | `34041b5d2549516e18bbbd6f9b1b917bd4ba390844f30b66ff3a642089bf7b8f` |
| `AndroidManifest.xml` | `8` (DEFLATE) | `6,532` | `1,834` | `0x2057c722` | — |

> [!TIP]
> Prefer `C:\Users\A\Downloads\the witness from archive\The Witness.apk` (`7,864,889 B`) over `the-witness-v62-full-www.androidp1.com.apk` for future repacks so `assets/config.bin` and modified adware DEX hooks are excluded, while retaining byte-identical `libwitness_android64F.so` and assets.

### 1.2 OBB Archives & Extracted OBB Files

All locally stored OBB sources carry **byte-identical** `main.60` and `patch.51` OBB payloads:

| Path | Size (Bytes) | Notes / CRC32 | SHA-256 |
|---|---|---|---|
| `C:\Users\A\Downloads\the witness from archive\The Witness (Cache)\main.60.com.nvidia.thekla.witness.obb` | `1,317,348,233` | Primary ZIP OBB (`CRC32 0xeaeb700c`): `40,718` flat root entries + `5` STORED `.pkg` bundles (`globals_0.pkg` `913`, `save_common_0.pkg` `578`, `save_common_1.pkg` `493`, `save_shared_0.pkg` `1,331`, `shaders_0.pkg` `2,710` = `6,025` inner entries) + `215` `save_*_0.pkg_asset_list.raw` indexes | `7e38b923302f1d71da086df0117bc3678d02478970dced933545cb02f7a9a2ee` |
| `C:\Users\A\Downloads\the witness from archive\The Witness (Cache)\patch.51.com.nvidia.thekla.witness.obb` | `878,750,471` | Patch ZIP OBB (`CRC32 0x4878938c`) | `bf1b237701aca8860f1ee4efa205f675a04662df3717b1fdd1a147b6814b7276` |
| `C:\Users\A\Downloads\com.nvidia.thekla.witness.zip` | `1,996,012,258` | 3 ZIP entries (`com.nvidia.thekla.witness/` + both OBBs deflated to `1,130,509,052 B` & `865,502,542 B`, matching CRCs `0xeaeb700c` & `0x4878938c`) | `3d47fee633c2c7a1c6907370e7eded7315b9fe76ec0a84e767db4dea90827b54` |
| `C:\Users\A\Downloads\the witness from archive\The Witness (Cache).rar` | `2,196,099,228` | RAR5 `m0` store containing `The Witness (Cache)/{main.60,patch.51}...obb` (`2,196,098,704 B` uncompressed) | `9ffd52012a8585badb1bcc696521fb3ea552c99c87b6ea901bbe5747a382693c` |

*OBB structure warning:* [src/build_clean_obb.py](../src/build_clean_obb.py) and [ROOT_CAUSE_2026-11-14.md](../ROOT_CAUSE_2026-11-14.md) note that the shipped `main.60` lacks ~23 level `.pkg` archives while already containing their assets flattened at OBB root; **unbundling** (removing shipped `.pkg` overlap or producing an unbundled/clean OBB) resolved `717` missing/duplicate asset load errors (`0` failing assets).

---

## 2. Signed Test APKs Locally Present in `builds/`

Only `w127` and `w128` (`2026-11-13` era, Mesa 23.0.4 AAR stack) survive on Windows disk under `C:\Users\A\Projects\witness-android\builds/`:

| File | Size (Bytes) | Entries | Native Lib Storage | SHA-256 |
|---|---|---|---|---|
| `builds/w127-signed.apk` | `17,188,740` | `335` | `method=8` (DEFLATE) on all 10 `.so`s | `2cfb5dc3b7f91b180f1ca52592bf6647538cc46867674238cf296848d5fbccaf` |
| `builds/w128-signed.apk` | `35,420,036` | `335` | `method=0` (`ZIP_STORED`) on all 9 shim/Mesa `.so`s; `method=8` on `libwitness_android64F.so` | `1509da6dd14340a583c55559821e7ec9b8edebd8106e791ce7d56ce1f858a3fe` |

### Exact `lib/arm64-v8a/*.so` Inside `w127-signed.apk` and `w128-signed.apk`

All Mesa libraries inside `w127` and `w128` are **byte-identical** copies of **Mesa 23.0.4** (`Swung0x48/mesa` branch `23.0-kopper-android` @ `9ea0decb31`, from `FCL-Team/FoldCraftLauncher` `kopper-zink-release.aar`):

| Library | Size (Bytes) | `w127` SHA-256 | `w128` SHA-256 | Role |
|---|---|---|---|---|
| `libwitness_android64F.so` | `8,133,528` | `237fee1744ce97decdebd08821d62947eebd4344da53d4740147f82343b7a51c` | `a6049f223fdfcb93e8f4d29e522645976c3fe42643657ab5ba763411cb071aea` | Binary-patched game engine (`w128` adds `Names_Pool`/warmup/sound fixes) |
| `libEGX.so` | `77,352` (`w127`) / `99,480` (`w128`) | `feeb329ddbc3a2d406f43c54b0bab9db0a49776e7f58909e7e44f3508ddf3b3c` | `503c5154669175c8a74e42ad625f9158ddf73ec9bc9ec1052fbe9e1e58bb7291` | Custom EGL + runtime hook shim ([src/egl_mesa_shim.c](../src/egl_mesa_shim.c)) |
| `libGLESvX.so` | `65,656` (`w127`) / `72,360` (`w128`) | `54822a0bd9d5db1eba8ec2a657bd25056d14ec921b085c342dea80aa67f7b76e` | `f2cd3d379aebbaad435b209d59bc84338a4edeb871dfe120eb58f5609ad00b31` | Generated GL typed wrapper ([src/libGLESvX.c](../src/libGLESvX.c)) |
| `libEGL_mesa.so` | `302,520` | `8fa8b21185a75506e28cd7020d9b8551c013afc1f3b227c028e038516c173f1e` | *(identical)* | Mesa 23.0.4 EGL / Kopper frontend |
| `libgallium_dri.so` | `12,506,640` | `585fbd021a1195465d1f42c2be8d8aa3b770bda4155d4c7dd16a9dac08f3fff0` | *(identical)* | Mesa 23.0.4 Zink Gallium DRI driver |
| `libzink_dri.so` | `12,506,640` | `585fbd021a1195465d1f42c2be8d8aa3b770bda4155d4c7dd16a9dac08f3fff0` | *(identical)* | Byte-identical duplicate of `libgallium_dri.so` |
| `libglapi.so` | `404,344` | `4e790174e44ce55507b522840e757dba54d1c838d2df9650cfc33e41b616388b` | *(identical)* | Mesa 23.0.4 shared GLAPI dispatch |
| `libglxshim.so` | `261,600` | `de28da7dad5c44377e65b1ff3d119a5ac382563b4df427aea6ad5d51121924ec` | *(identical)* | Kopper GLX/GL symbol bridge |
| `libcutils.so` | `6,840` | `cc86f5245d2a232cf8813674be31d44dfe51ff79dc672307db6e51c4d1b3f856` | `b6c42db69839b088a8ef1cc54bb85e97fbb0300d07598de65cdaf7820d9be667` | Minimal `property_get` stub ([src/cutils_stub.c](../src/cutils_stub.c)) |
| `libnvsi.so` | `6,544` | `3ffbf986354d2e8f6f940308dc303634cf6c4e9d4bff8a7572ba0d6b53a0f8ce` | *(identical)* | Custom NVSI no-op stub ([src/nvsi_stub.c](../src/nvsi_stub.c)) |

---

## 3. Repository Build Directories (`build-*`, `deps-android-arm64`, `inst-vkh`)

These trees were created by [build.sh](../build.sh) on `2026-11-19` (`local-5cf6eca86d40b1` / [BUILD_STATUS.md](../BUILD_STATUS.md)). **Important:** `build-mesa/` is upstream **Mesa 26.3.0 Freedreno/KGSL**, not the Mesa 25.0.7 Kopper/Zink stack running on the phone.

| Directory | File Count | Total Bytes | Notes |
|---|---|---|---|
| `build-mesa/` | `1,276` | `158,125,099` | Mesa 26.3.0 (`mesa` @ `34ad0a4`) `freedreno` + `egl` + `gles2` (`-Dvulkan-drivers=[]`) |
| `build-drm/` | `56` | `698,259` | `libdrm-2.4.134` (`libdrm` @ `e984d44`) with Freedreno KGSL support |
| `build-zlib/` | `52` | `2,698,480` | `zlib 1.3.1` AArch64 cross-build |
| `build-loader/` | `44` | `20,282,787` | Khronos Vulkan-Loader `1.4.368` (`vkl` @ `f61c41f`) built for Android arm64 |
| `deps-android-arm64/` | `35` | `1,753,761` | Installed `libdrm`, `libdrm_freedreno`, `zlib` staging prefix |
| `inst-vkh/` | `67` | `43,283,188` | Installed Vulkan-Headers `1.4.368` (`vkh` @ `88487f6`, headers/registry only) |
| `build-vkh/` | `24` | `1,049,876` | Vulkan-Headers CMake build tree |
| `analysis/` | `3` | `19,945` | `global_xrefs.txt` (`7,065 B`), `got_caps.txt` (`2,982 B`), `plt_map.txt` (`9,898 B`) |
| `plans/` | `5` | `28,262` | `PLAN-blackframe-measured.md` (`11,153 B`), `PLAN-blackframe-next.md` (`14,708 B`), `det_results.md` (`163 B`), `loop_env_results.md` (`637 B`), `loop_results.md` (`1,601 B`) |
| `patches/` | `2` | `1,241` | `mesa-wincompat-target-only.patch` (`765 B`, SHA-256 `9f4dda66531c2bcae7e8b8f3b338a09f10a07a0632a83926df8d80ab71554c98`), `mesa-windows-awk-path.patch` (`476 B`, SHA-256 `100680af26259ac32ca82cc9dbc736af2a8dc09d64d7b72d40732579dc754458`) |
| `tools/` | `0` | `0` | Empty directory (APK signing helpers live in [src/tools/](../src/tools/)) |

### Exact Key `.so` / `.a` Artifacts in Build & Staging Trees

| Artifact Path | Size (Bytes) | SHA-256 | Notes |
|---|---|---|---|
| `build-mesa/src/gallium/targets/dri/libgallium_dri.so` | `22,038,024` | `ce6d497d021bf1689b6ee842575413e847893add675fff332f52331d20ed5d40` | Mesa 26.3.0 Freedreno DRI driver |
| `build-mesa/src/egl/libEGL.so` | `378,784` | `f58731b6d9255eb87a74978938d9a527314d411915049cbaea57ec80d3d02a16` | Mesa 26.3.0 EGL frontend (`EGL_OPENGL_API` check patched in source) |
| `build-mesa/src/mesa/glapi/es2api/libGLESv2.so` | `88,448` | `86b705e10085ed1f473f50647e4be254612260ab93ad86772ef0546a3186d5a1` | Mesa 26.3.0 GLESv2 entrypoint lib |
| `build-mesa/src/android_stub/libhardware.so` | `5,144` | `f9ca759e59c2f22d668dbe3da12eecafe16db937c990ecd5e99b73f6e04dfcb1` | **Build-only Android stub — DO NOT SHIP in APK** |
| `build-mesa/src/android_stub/liblog.so` | `5,344` | `4a64293636e95916d2801fe8ef957bdce4c22ba8f584e663634fd8ba23adb30a` | **Build-only Android stub — DO NOT SHIP in APK** |
| `build-mesa/src/android_stub/libnativewindow.so` | `7,968` | `198f423fda0b5734e7b41afd227d623b0446345dec0d014809596aaf1a7ad5bf` | **Build-only Android stub — DO NOT SHIP in APK** |
| `build-mesa/src/android_stub/libsync.so` | `5,584` | `7cd8d7004c8e9bbd219df74c78e698a25b7bea9d41a8e48e165c8e23b9712b5e` | **Build-only Android stub — DO NOT SHIP in APK** |
| `build-drm/libdrm.so` | `99,960` | `206139df69f079a6d6456941203e08958837bb0df70b5ba3fb753bdc19a1836c` | Identical to `deps-android-arm64/usr/lib/libdrm.so` |
| `build-drm/freedreno/libdrm_freedreno.so` | `39,432` | `b5e2ae739a57686996adc9671dd4998e569890afe1c1a73f8fe5eca10a560a31` | Uninstalled build copy (differs in RPATH/install metadata from `deps-android-arm64`) |
| `deps-android-arm64/usr/lib/libdrm.so` | `99,960` | `206139df69f079a6d6456941203e08958837bb0df70b5ba3fb753bdc19a1836c` | Installed `libdrm.so` |
| `deps-android-arm64/usr/lib/libdrm_freedreno.so` | `39,432` | `ae7233ca1780a9180be1672be14b1b0819ce6fd108b29d1ec2b4643460fe83a4` | Installed `libdrm_freedreno.so` |
| `build-zlib/libz.so` | `341,544` | `4ab677ac5ac884f86cb67d27b9e59fe0f859881850e4d975195852abd204bd61` | Identical to `deps-android-arm64/usr/lib/libz.so` |
| `build-zlib/libz.a` | `561,444` | `ba809edb43cae48dfd1c11d39775f9fa67fd0c6b971075c59eeff3f871ebb11c` | Identical to `deps-android-arm64/usr/lib/libz.a` |
| `build-loader/loader/libvulkan.so` | `4,610,216` | `a1340e2e7de3430a9a2108d1088c99dddb6a61de59debd3413fb104abb2a7d76` | Khronos Vulkan Loader `1.4.368` arm64 |

*(Top-level repo files `README.md` (`8,723 B`), `PLAN.md` (`34,637 B`), `BUILD_STATUS.md` (`7,218 B`), `ROOT_CAUSE_2026-11-14.md` (`12,425 B`), `DIAGNOSIS_AND_FIX.md` (`7,775 B`), `HANDOFF.md` (`5,739 B`), `CHANGES.json` (`39,913 B`), `build.sh` (`5,598 B`), and `src/*` including `egl_mesa_shim.c` (`141,591 B`), `libGLESvX.c` (`123,440 B`), `vulkan_adapter.c` (`5,160 B`), and `pack_stack.py` (`7,565 B`) are intact on disk at Git commit `3d134ae`.)*

---

## 4. Intact Local Assets vs. Pruned / Missing Assets

### 4.1 What Is Intact Locally (Windows Disk)

- **Clean & repacked base APKs (`C:\Users\A\Downloads`)** and **pristine `main.60` + `patch.51` OBBs** (both raw `.obb` and `.zip` / `.rar` containers).
- **Mesa 23.0.4 AAR stack prebuilts** packed inside `builds/w127-signed.apk` and `builds/w128-signed.apk`.
- **All consolidated source scripts and RE notes** in `src/`, `docs/`, `analysis/`, `plans/`, and `patches/` as of commit `3d134ae`.
- **Upstream Git submodules / cross-build artifacts** for Mesa 26.3.0 Freedreno (`build-mesa`), `libdrm 2.4.134`, `zlib 1.3.1`, and `Vulkan-Loader 1.4.368`.

### 4.2 What Was Pruned on Windows (`2026-11-20 21:50:59`)

Per `C:\Users\A\AppData\Local\hermes\profiles\re\logs\scratch-prune.log` (`SCRATCH_MAX_IDLE_HOURS = 24`), Hermes permanently deleted `C:\Users\A\AppData\Local\hermes\profiles\re\cache\scratch\witness-p0` (`6,422,308,345 B`), destroying on Windows:
- **`mesa257/` (`zink26` / Mesa 25.0.7 Kopper+Zink prebuilt `.so` bundle)** (`libEGL_mesa.so`, `libgallium_dri.so`, etc. extracted from `LXK-98/zalith-voxy`).
- **APK-bundled Turnip binaries** (`libvulkan_freedreno.so` / `v27.0.0` Banners-Turnip and `libadrenotools` / linker-namespace binaries used in `w216+`).
- **Intermediate/later APK builds** (`w59`–`w126`, `w129`–`w221`, except `w127`/`w128` preserved in `builds/`).
- **Modified/unbundled OBB staging copies** (`main.60.unbundled.obb`, rebuilt `.pkg` staging folders).
- **Full disassembly/RE dumps** (`full.s`, `text.dis`, extracted binaries) stored under `witness-p0`.

### 4.3 Live Phone Backup Status (`SM-S918B` `R5CX21APY1D`, Measured `2026-11-28`)

The live device still retains the later working build and OBBs (read-only audit in `afdce813`):
- Installed app libraries under `/data/app/.../com.nvidia.thekla.witness-.../lib/arm64/` (14 `.so` files, including `libEGL_mesa.so` `597,440 B` dated `2026-11-16 14:03`, `libgallium_dri.so` `17.97 MB`, `libvulkan_freedreno.so` `8.38 MB`, `libwitness_android64F.so` `8.13 MB`).
- Active/backup OBBs under `/sdcard/Android/obb/com.nvidia.thekla.witness/` (`7.1 GiB` total across 6 files: active `main.60` + `patch.51` plus 4 backup OBBs ~`5.2 GiB`) and `/sdcard/Android/data/com.nvidia.thekla.witness/` (`1.4 GiB`).

---

## 5. How to Regenerate or Fetch Required Prebuilts

1. **Fetch Mesa 25.0.7 Kopper/Zink (`mesa257` runtime used by `w145`–`w221`):**
   - Upstream repo & fork: [`LXK-98/zalith-voxy`](https://github.com/LXK-98/zalith-voxy) release **`prebuilt-libs`**, asset **`kopper-zink-arm64-v8a.tar.gz`** (built from `Swung0x48/mesa` branch `25.0-kopper-android`, commit `0258c8e57c`).
   - Extract into a durable repo path (e.g. `deps-mesa257/`) and point `MESA_DIR` there when running `src/pack_stack.py`. Do **not** extract into `cache/scratch/`, and do **not** ship Mesa's build-only `libhardware.so` stub unless specifically required by the target loader layout (`src/hw_stub.c` handles local builds).
2. **Fetch Legacy Mesa 23.0.4 Kopper/Zink (optional fallback):**
   - Download `https://raw.githubusercontent.com/FCL-Team/FoldCraftLauncher/main/FCL/libs/kopper-zink-release.aar`, or extract `libEGL_mesa.so`, `libgallium_dri.so`, `libglapi.so`, `libglxshim.so` directly from `builds/w128-signed.apk`.
3. **Fetch Banners-Turnip (`libvulkan_freedreno.so`) for APK Bundling (`w216+`):**
   - Download the Adreno 740 release APK/ZIP from [`The412Banner/Banners-Turnip`](https://github.com/The412Banner/Banners-Turnip) (tested version on device: **`v27.0.0-20261110-r3`**, `vulkan.adreno.so` `8,371,768 B`, `BuildId: fdb8182bcd66ea3d47e42b451d4faab67497c779`), extract the `.so`, rename/bundle as `libvulkan_freedreno.so` inside `lib/arm64-v8a/` (never install as a system KernelSU module on Evolution X 16).
   - Or extract the already-tested 14 libraries directly from the connected device's `/data/app/.../com.nvidia.thekla.witness-.../lib/arm64/` via `adb pull`.
4. **Rebuild Custom Shims (`libEGX.so`, `libGLESvX.so`, `libcutils.so`, `libnvsi.so`, `libvulkn0.so`) & Pack/Sign APK:**
   - First update `P0` in [src/pack_stack.py](../src/pack_stack.py) and [src/cycle.sh](../src/cycle.sh) away from the pruned `witness-p0` scratch path.
   - Regenerate typed GL wrapper + compile with NDK `r26b` (`26.1.10909125`, `aarch64-linux-android21-clang`, `-Wl,-z,max-page-size=16384`):
     - `libGLESvX.so`: `python3 src/gen_gl_typed.py` -> compile `src/libGLESvX.c`
     - `libEGX.so`: compile `src/egl_mesa_shim.c` (`-llog -ldl`)
     - `libnvsi.so` / `libcutils.so` / `libvulkn0.so`: [src/build_nvsi.sh](../src/build_nvsi.sh), `src/cutils_stub.c`, [src/vulkan_adapter.c](../src/vulkan_adapter.c)
   - Repackage cleanly using `C:\Users\A\Downloads\the witness from archive\The Witness.apk` as base APK, ensuring all `lib/arm64-v8a/*.so` entries are **`ZIP_STORED`** (`pack_stack.py` / `build_mesa_apk.py`) for Android 16 dlopen mmap alignment, and sign with [src/tools/sign.sh](../src/tools/sign.sh).
5. **Regenerate Clean/Unbundled `main.60` OBB:**
   - Pristine source: `C:\Users\A\Downloads\the witness from archive\The Witness (Cache)\main.60.com.nvidia.thekla.witness.obb` (or extract from `com.nvidia.thekla.witness.zip`).
   - Run [src/build_clean_obb.py](../src/build_clean_obb.py) (`python3 src/build_clean_obb.py main.60.com.nvidia.thekla.witness.obb main.60.clean.obb`) or unbundle the 5 shipped `.pkg` files while retaining the `215` `_asset_list.raw` indexes cleanly in a durable local workspace before `adb push`.
6. **Optional Mesa 26.3.0 Freedreno Local Cross-Build (Experimental Non-Kopper Track):**
   - Run `bash build.sh` inside MSYS2/Git Bash (`BUILD_STATUS.md`); outputs `libgallium_dri.so`, `libEGL.so`, `libGLESv2.so` into `build-mesa/`. Remember to strip `build-mesa/src/android_stub/*.so` before APK packaging.
