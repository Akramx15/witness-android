# The Witness (NVIDIA SHIELD APK) on a non-Tegra Android phone — technical handoff

Date: 2026-11-12. Target: Galaxy S23 Ultra (Adreno 740), Android 16, rooted (KernelSU-Next).
App: `com.nvidia.thekla.witness` v62 (6.0-2438415, 2017, arm64, Thekla in-house engine).
Goal: run the SHIELD build natively (no emulator/Wine/Box64), personal use.

## Stack

- Driver: Turnip (Mesa, KernelSU module) as system Vulkan driver — `cmd gpu vkjson` reports
  `turnip Mesa driver`, API 1.4.368.
- GL: Mesa 25.0.7 kopper + zink (`libzink_dri.so`, `libglapi.so`), loaded by a custom EGL/GL shim.
- Shim (`libEGX.so`, replaces `libEGL.so`) provides: EGL forwarding, `eglGetProcAddress` override,
  a generated `libGLESvX.so` with 117 GL entry points (the exact set the engine imports),
  `glGetIntegerv` clamp, NV→ARB extension rewriter, crash handler, inline hooks.
- Asset data: official OBB pair (`main.60...obb` 1,317,348,233 B + `patch.51...obb`
  878,750,471 B), byte-identical to every public mirror.

## What currently works

- Engine boots, initialises GL, compiles/loads shaders, loads the world:
  **41,985 objects created** (SHIELD reference log: 48,757 entities, 248 cluster entities).
- Log reaches `Init game:` / `Warm up streaming data` in good runs.
- `Async_Asset_Loader` init + `start_thread` do run on a clean boot.
- Memory measurements are stable: RSS peak ~5 GB, then swap.

## The wall

1. **No texture has ever been created** (`glGenTextures`/`glCreateTextures` = 0 in every run).
2. The engine stops at `41,985` created objects and then either:
   - calls `exit(-1)` from `Device_Context::gen_buffer_name` when the buffer-name pool passes
     `0x7fff` (`Names_Pool<Buffer_Name_Generator,512,32768>`, compare at `0x423b28`/`0x423b40`), or
   - keeps allocating and dies: `[anon:scudo:secondary]` mappings 7k → **285k**, total VM ~28 GB,
     zram swap 14 GB, then `Scudo ERROR: internal map failure (Out of memory)` or LMK kill.
3. NOPping the two ceiling branches removes the early exit but produces the unbounded growth above;
   raising the `0x7fff` compare constant crashes much earlier (the pool itself is only 32768 deep).

## Measured facts about the engine (binary analysis + official sources)

- `Game_Resource_Manager::update()` (`0x262e24`) and `::process_queries()` (`0x261a8c`) are the only
  callers of `Async_Asset_Loader::process_finished_queries` (the streaming completion pump).
- `Catalog<T>` classes exist per asset type (Mesh, Texture_Map, Lightmap_Page, Render_Material,
  Bitmap_Data, Sound, Raw_Asset) with `get_memory_used()` / `unload_item()` / `construct_blank_item()`.
- The game is **single-world, no zoning** (Blow, 2011): ~48.7k entities resident, of which 248 are
  clusters that gate heavy resources via `cluster_distance` / `lod_distance`.
- `Device::init_extensions` decides the asset cache budget from `glGetIntegerv(0x87FB/0x87FC/0x87FD)`
  (`GL_ATI_meminfo`). On this phone the driver reported 8.4 GB free texture memory; clamping it to
  1.5 GB or 256 MB changed nothing at the `Loading processed entities` phase.
- Android build = "unbundled" asset layout: 5 global `.pkg` (globals_0, shaders_0, save_common_0/1,
  save_shared_0) with **no** `_asset_list.raw`, and 215 level indexes with **no** `.pkg`.
  Building those 215 pkgs from the flat assets cut `opening bundle file` errors 20 → 3.

## Things already tried and rejected (do not repeat)

- Rebuilding/patching the OBB (packing level bundles with and without dropping the flat members,
  removing all pkgs, unbundled mode) — best case 3 bundle errors left, no textures.
- Repacking the APK to edit `assets/data/android.variables` (cluster_distance/lod_distance) — even
  a byte-preserving value-only rewrite + zipalign produces a build that hangs before the first log.
- Clamping ATI meminfo (1.5 GB, 256 MB) — no effect on the actual wall.
- zram 8/12/16 GB, `oom_score_adj=-1000`, `vm.max_map_count=2,097,152` — each extends the run but
  does not change the outcome.
- NOPping `exit()`, disabling/raising the buffer-name ceiling, disabling all our hooks.
- Hooking `use_streaming`, `is_asset_type_streamable`, `enable_async_operations`,
  `are_async_operations_enabled`, `Game_Resource_Manager::update` — **must not be hooked**: they
  begin with PC-relative instructions and our trampoline relocates them incorrectly.

## Environment gotchas that each cost hours

- A stray `<app files>/data-android/` directory makes the engine read a loose data dir instead of the
  OBB: every asset fails (32k errors, 0 textures).
- The engine idles forever if the screen is off / the shade has focus (`mWakefulness=Dozing`).
- `debuggerd -b` fails here (`Failed to parse maps`); use logcat + `/proc/<pid>/maps` instead.
- Failure counts are only comparable per run length; compare unique failing asset names, stage
  reached, peak RSS and mapping count.

## The open questions we want answered

1. Given the SHIELD shipped on a 3 GB Tegra X1 and loaded 48,757 entities, **how does the engine
   recycle buffer names**? Is `32768` the true design ceiling, and what normally frees names during
   the initial load (before any frame is drawn)?
2. Why would a load path allocate ~285k secondary allocations (8–64 KB) monotonically, when the same
   content fits on the SHIELD? Which subsystem is expected to retire them before the first frame?
3. Is `process_finished_queries` expected to run during `Loading processed entities`, i.e. before the
   first `Game_Resource_Manager::update()`? If yes, what drives it at that stage?
4. What is the cheapest instrumentation to distinguish "assets are never retired" from "the engine
   legitimately keeps everything resident"? (We have inline-hook capability and full root/adb.)
