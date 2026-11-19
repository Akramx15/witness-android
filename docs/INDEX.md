# witness-android — index

Port of **The Witness** (NVIDIA SHIELD build, `com.nvidia.thekla.witness`, arm64) to a rooted
S23 Ultra (SM-S918B, Adreno 740) with **Mesa Turnip as the Vulkan driver** and **zink** as the
desktop-GL implementation. Personal use only.

## Layout

```
src/      our own code (shim, generators, repack, cycle runner)
patches/  binary patches and their offsets (one file per patch)
builds/   signed APKs worth keeping (currently w127 = sign-in gate bypassed)
docs/     this index, PLAN.md, CHANGES.json (machine-readable change log), NOTES
```

Everything else (Mesa AAR, FCL libs, Banners drivers, extracted OBB index) is *upstream
material*, not our code — it lives in the scratch workspace and can be re-downloaded.

## Pipeline

```
cycle.sh <tag> <seconds>
  ├─ clang  cutils_stub.c     -> libcutils.so
  ├─ clang  egl_mesa_shim.c   -> libEGX.so      (EGL shim + env + inline hooks)
  ├─ python gen_gl_typed.py   -> libGLESvX.c    (GL forwarders + shader rewriter)
  ├─ clang  libGLESvX.c       -> libGLESvX.so
  ├─ python pack_stack.py <original.apk> out/<tag>.apk
  ├─ tools/sign.sh
  ├─ adb install -r -d --bypass-low-target-sdk-block
  └─ am start + logcat dump  (/tmp/<tag>.log)
```
`pack_stack.py` is the only thing that touches the original APK.

## What we change in the game (summary — see CHANGES.json)

| id | target | what |
|---|---|---|
| A1 | `libwitness_android64F.so` `.dynstr` | `libEGL.so` → `libEGX.so` (same length) |
| A2 | same | `libGLESv3.so` → `libGLESvX.so` |
| A3 | `libzink_dri.so` `.dynstr` | `libvulkan.so` → `libvulkn0.so` (only for the Turnip-adapter build) |
| B1 | `libEGX.so` | EGL → Mesa zink (`GALLIUM_DRIVER`, `MESA_LOADER_DRIVER_OVERRIDE`) |
| B2 | `libGLESvX.so` | 114 typed GL forwarders + `#extension` hoist + `GL_NV_*`→`GL_ARB_bindless_texture` rewrite |
| B3 | `libEGX.so` | inline branch hook: bypass the boot-state sign-in gate (`getSignedInState`) |
| B4 | `libEGX.so` | GC-free runtime probes (asset/state logging), each behind a flag |

## Device-side changes

* KernelSU module `turnip-mesa` → `/vendor/lib64/hw/vulkan.adreno.so` (Banners v27, md5 `264aa6d6…`).
  **System-wide Turnip breaks SurfaceFlinger on this ROM** (AHB/YUV import) → soft reboots.
  Keep it disabled unless actively testing, or scope it per-app.
* Lock screen disabled during testing: `locksettings set-disabled false` to restore.
* Leftovers in `/data/local/tmp`, `/data/adb/turnip` — see the restore runbook in docs/.

## Known state

* Game boots, loads 46,343 entities, streams the campaign (`Load campaign File:`, 2,325
  `Streaming entities:` batches, meshes read from the OBB).
* 16,158 `asset failed to load` per run: the engine is in *unbundled processed asset list*
  mode and looks for loose files, while the content sits inside the five `.pkg` bundles
  (`save.asset_map.raw` is touched for 1 page out of 1,114). That is the current blocker.
* Rendering: black frame, ~12 fps, no crash.

## 2026-11-11 (later) — OBB verified + unbundling result

* The archive.org copy (`the-witness-android-DroNNI`) is **byte-identical** to our OBB:
  `main.60` md5 `c6f049cd…`, `patch.51` md5 `4986dc40…`. No corruption; the 23
  `data-android/save_*_0.pkg` bundles the engine asks for are simply not shipped.
* The five `.pkg` files in the OBB are **ZIPs (Stored)**; each member carries a 12-byte
  header (type, compression, revision, decompressed size) + LZ4 body.
* Unbundling them (`unbundle_obb.py`: +6,020 loose entries) changes the asset picture
  dramatically: **16,158 → 5..8 `asset failed to load`**, and the engine reaches
  `Load campaign` + `Warm up streaming data`.
* New crash, in the streaming system: `Game_Resource_Manager::load_group/load_cluster`
  hand `Async_Asset_Loader::release_batch()` a garbage batch id (struct field at +0xc,
  `-1` = unused). Guarded in the shim (`refuse bad batch id`); the crash then moves into
  `libzink_dri.so` (fault 0xc8) or back to `Mutex::lock`.
* Remaining work: the intermittent crash in the engine's async loading + zink. Options:
  newer zink/Mesa than 23.0.4, or serialise/guard the streaming entry points further.
