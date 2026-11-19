# The Witness (`com.nvidia.thekla.witness` v62 arm64) — Root-Cause Diagnosis & Shim Fix

## Summary of Blind Spots Corrected
1. **"Zero GL textures created (`glGenTextures`/`glCreateTextures` = 0)" was a measurement artifact:**
   - Mesa 25.0.7 (`zink` GL 4.6) advertises `GL_ARB_direct_state_access`, setting `Device::ARB_direct_state_access` (`0x26b0767`) to `1`.
   - Even with DSA enabled, `Texture_Map_ANDROID::tex_create_2d` (`0x431850`) does **not** call `glCreateTextures`; at `0x4318cc` it calls `Device_Context::gen_texture_name()` (`0x423de4`), which allocates IDs in batches of 512 via `Names_Pool<Texture_Name_Generator, 512, 32768>::need_more_names()` (`0x423fe8`) -> `glGenTextures(512, ...)` (`0x112c40`), then binds (`glBindTexture`), sets sampler params (`glTextureParameteri`), and allocates immutable storage (`glTextureStorage2D`).
   - `gen_gl_typed.py` previously logged `glGenBuffers` in `SPECIAL_BODIES` but had no logging or counter for `glGenTextures`, `glDeleteTextures`, or `glDeleteBuffers`.
   - `glCompressedTextureSubImage2D` was also un-wrapped in `eglGetProcAddress` inside `egl_mesa_shim.c`.
   - Moreover, in `loop_results.md`, `exit#01` (`libwitness_android64F.so+0x423ea0`) is immediately after `bl exit(-1)` (`0x423e9c`) inside `Device_Context::gen_texture_name()` (`0x423de4`), NOT `gen_buffer_name()` (`0x423b04`, whose `bl exit` is at `0x423bbc`).
2. **"`game_log_latest.txt` stalled at `Loading processed entities`" was stdio block buffering:**
   - `Log::print` (`0x40d5f4`) writes to a 4 KB block-buffered `FILE*` without `fflush()`. `/proc/$pid/mem` dumps (`eng0808.txt`, `eng0844.txt`, `eng0847.txt`) prove entity loading finished in `< 150 ms` and the engine reached `Warm up streaming data:`.

---

## Answers to Questions 1–4 (from Disassembly & Memory Telemetry)

### 1. Is `32768` (`0x7fff`) a real design ceiling, and what recycles names before Frame 1?
- **Yes, it is a hard ceiling (`0x7fff = 32767`)** compiled into both:
  - `Device_Context::gen_buffer_name()` (`0x423b04`, pool pointer at `0x26b0560`) -> `exit(-1)` at `0x423bbc`
  - `Device_Context::gen_texture_name()` (`0x423de4`, pool pointer at `0x26b0568`) -> `exit(-1)` at `0x423e9c`
- **Mechanism:** `Names_Pool<T, 512, 32768>` stores an `std::list<GLuint>` sentinel (`+0x00`/`+0x08`) and `int32_t live_count` (`+0x10`). `need_more_names()` calls `glGen*(512, ...)` and increments `live_count += 512`. Only `Device_Context::free_buffer_name` (`0x42329c`) and `Device_Context::free_texture_name` (`0x42351c`) decrement `live_count -= 1` when calling `glDeleteBuffers(1, ...)` / `glDeleteTextures(1, ...)`.
- **What is supposed to recycle names before Frame 1, and why it didn't:**
  1. **Texture deletions during `warmup_data` / `on_post_load_end`:** When `Game_Resource_Manager::unload_cluster` (`0x2614a4`) unloads streamed clusters, textures are queued into `Texture_Catalog::delete_texture_deferred` (`0x460c9c`) and only freed in `Texture_Catalog::post_frame_cleanup()` (`0x460d38`, called by `free_catalog_resources()` at `0x25ae64`).
  2. **1 MB PBO staging rings (`get_scratch_ring()` at `0x464c70` and `ptb_ring_frame_marker()` at `0x46266c`):** Both `Device_Mesh_ANDROID::preload_stage` (`0x4243d0`) and `Texture_Map_ANDROID::pbo_create` (`0x431568`) sub-allocate `GL_PIXEL_UNPACK_BUFFER` nodes (`1 MB` each). Excess ring nodes are ONLY retired and passed to `free_buffer_name()` inside `Device_Context::frame_marker()` (`0x4232d4`)—which is only called by `Display_System_ANDROID::end_draw_cycle()` (`0x4285f4`), and even then only cleans nodes every 16 frames (`(frame_counter & 0xf) == 0`) that are > 3 frames old (`last_used_frame < current_frame - 3`).
  - Because `end_draw_cycle()` does not tick fast enough (or at all between synchronous/phased warmup steps before Frame 1 starts rendering), `frame_marker()` never retires the PBO ring, while `Game_Resource_Manager::warmup_data()` (`0x261cd8`) walks the island (`data/precache.txt`, 3,144 poses) before Frame 1.

### 2. Which subsystem creates and is supposed to retire the ~285k `[anon:scudo:secondary]` allocations?
- Comparing `maps_t70.txt` (7,323 `scudo:secondary` VMAs = 1.58 GB) with `maps_t165.txt` (285,168 `scudo:secondary` VMAs = 2.86 GB; `scudo:primary` = 8.18 GB):
  - **256,634 (90.0%) of the 285,168 `scudo:secondary` mappings are 4,096-byte (1-page) allocations.**
  - In Android Scudo, small `<= 4 KB` allocations spill into `SecondaryT` (`mmap` per allocation + 2 guard pages = 577,137 total VMAs) once a 256 MB `Primary64` region class saturates (`scudo:primary` hit 8.18 GB).
- **Subsystems driving that growth:**
  - Unretired staging buffers (`get_scratch_ring` / `ptb_ring`), unretired `Query_Data` payloads, and Mesa/Zink `st_texture_object` / `zink_resource` / Turnip BO metadata kept alive across the 3,144-pose `warmup_data` pass when `frame_marker()` is absent and `exit(-1)` is suppressed (`exit_ignore` / `NOP_EXITS`), allowing pools to exceed 32,768 objects cleanly until `scudo:primary` overflows and kernel VMA/memory exhaustion triggers Scudo abort.

### 3. Does `Async_Asset_Loader::process_finished_queries` run during `Loading processed entities`?
- **No.** `Async_Asset_Loader::process_finished_queries` (`0x43c834`) has only two callers in the binary: `Game_Resource_Manager::process_queries(bool)` (`0x261a8c`) and `Game_Resource_Manager::update()` (`0x262cf8`).
- `Entity_Manager::load_entities_*` (`0x23dc74`–`0x23e680`) completes in `< 150 ms`. Before `Game_Resource_Manager::update()`, async asset completion is driven by:
  1. `Asset_Package::load_package_phased_sync` (`0x220b28`, states `0x295` / `0x337`): runs synchronously (`Query_Processor::process_callbacks_immediately` at `0x43c9c0`).
  2. `Game_Resource_Manager::on_post_load_end` (`0x262ed4`, state `0x3ca`): calls `process_queries()` at `0x262fd0` -> `process_finished_queries()`.
  3. `Game_Resource_Manager::warmup_data` (`0x261cd8`, state `0x3e6`): loops `check_clusters_and_entities_to_stream` + `process_queries()` (`0x261a8c`) + `free_catalog_resources()` (`0x25ae64`).

### 4. Instrumentation & Fix Applied
Updated files:
- `C:/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0/gen_gl_typed.py` -> regenerated `libGLESvX.c`
  - Added atomic counters + logging for `glGenBuffers`, `glDeleteBuffers`, `glGenTextures`, `glDeleteTextures`, and exported `witness_gl_get_stats(long *out6)`.
- `C:/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0/egl_mesa_shim.c` (synced to `C:/Users/A/Projects/witness-android/src/egl_mesa_shim.c`)
  - Enabled `Log::print` (`_ZN3Log5printEPKcz`) hook routing every engine log line immediately to `logcat` (`WitnessEngine`) and forwarding `"%s\n"` to original `Log::print`.
  - Wrapped `glCompressedTextureSubImage2D` and added atomic counters for DSA texture upload calls (`glCreateTextures`, `glTextureStorage2D`, `glTextureSubImage2D`, `glCompressedTextureSubImage2D`).
  - Hooked `Async_Asset_Loader::process_finished_queries` (`0x43c834`) to log `Names_Pool` live counts (`0x26b0560`, `0x26b0568`), scratch ring stats (`0x66b1ea0`), and GL counters, and to tick `Device_Context::frame_marker()` (`0x4232d4`) 16 times per batch (unless `NO_PFQ_FRAME_MARKER=1` is set) so the 1 MB staging PBO ring retires old buffers during initial load/warmup.
  - Hooked `Game_Resource_Manager::warmup_data` (`0x261cd8`) to cap pre-frame-1 island warmup at 8 ticks (`WARMUP_MAX_TICKS` env override; `-1` disables cap) so the engine enters real frame rendering instead of walking all 3,144 poses in `data/precache.txt` first.
- Built and verified signed APK:
  - `C:/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0/out/w128-signed.apk`
  - `C:/Users/A/Projects/witness-android/builds/w128-signed.apk`
