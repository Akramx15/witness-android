# The Witness / zink — where it stops before creating textures

Status: **measured on device 2026-11-11**, not inferred. Everything below came from
files pulled off the phone or from the running process. Unverified items are marked.

Working dir: `C:\Users\A\AppData\Local\hermes\profiles\re\cache\scratch\witness-p0`

---

## 1. What was believed before, and what is now false

| belief | measured result |
|---|---|
| "hook the engine's asset layer with Frida" | **Frida cannot hook this process.** Attach works, symbol lookup works, but `Interceptor` callbacks never run and agent timers never fire. Proof: with `eglSwapBuffers` in our own `libEGX.so` hooked, logcat shows swaps at 08:51:40 and 08:51:47 and the hook printed nothing. Timers: a `setTimeout(…,3000)` never fired over 25 s. |
| "`asset_load()` is the asset reader" | It exists (`bool asset_load(char const*, char const*, int*, bool)` @0x439e5c) but **it is not on the boot path** — nothing observed. |
| "the engine opens the OBB through AAssetManager / pread" | It opens both OBB files with `open()` and **`mmap`s them read-only** (`r--s`, 1317 MB + 878 MB in `/proc/<pid>/maps`). Every zip entry read is a memory read; no `pread`, no `AAsset` for OBB content. |

Also verified about Frida on this device: server `17.7.3` exists at
`/data/local/tmp/frida-server-17.7.3` but is not running by default (start it with
`setsid`); static `Module.getExportByName` is gone in 17.7 (use
`Process.getModuleByName(x).getExportByName(y)`); `module.enumerateExports()` returns 0
for `libwitness_android64F.so`; `frida -U -f` spawn is flaky
(`Failed to spawn: unexpectedly timed out while waiting for app to launch`).

---

## 2. The measurement that answers the question

Root can read `/proc/<pid>/pagemap`, and the OBB is a file mapping, so the set of
touched OBB bytes is readable without any hook: `obb_touch.py` decodes the present
bits of the mapping and intersects them with the zip central directory
(`obbprobe/obb_index.json`). Fault-around maps 64 KB at a time, so treat it as fuzzy
at that granularity.

```bash
cd /c/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0
python obb_touch.py            # uses pidof com.nvidia.thekla.witness
```

Result for a complete run (app up 6 min, 1010-line engine log, 46343 entities):

```
mapping 1317 MB, resident 179 MB
save_common_0.pkg    66.61 MB  pages 16264/16264   <- read end to end
save_shared_0.pkg    43.97 MB  pages 10736/10736
save_common_1.pkg    29.96 MB  pages  7315/7315
globals_0.pkg        10.93 MB  pages  2670/2670
shaders_0.pkg         6.22 MB  pages  1521/1521
save.entities         3.54 MB  pages   866/866
filelist.txt.raw      2.64 MB  pages   645/645
by extension: android_shader 651, raw 21, ogl_shader 18, pkg 5,
              texture 3, lightmap 2, sound 2, entities 1
```

So, on a full run the engine:
* reads **all five packages completely** (157 MB), the entity set, and the asset list;
* compiles **651 android_shader** files;
* touches **3 `.texture` files** — all `end2_eyelidtest_*` (front-end/credits art);
* touches **2 of 28 267 lightmaps** and **0 of 3 480 meshes**.

Conclusion: the stop is **not** I/O, not the OBB layout, and not the shader path. The
engine finishes front-end init, loads the entity set, and never starts world
streaming — therefore no material is ever materialised, therefore `glGenTextures`
is never reached. The engine's own log agrees: `Init materials: 0.00 ms`,
`error : Unknown material 'default'`, `Loaded 46343 entities`, then silence.

The only two lightmaps requested include `save_249756_00`, which is genuinely absent
from the OBB (the asset map references 27 383 lightmaps; ~218 unique ones are missing,
this is one of them), logged as `Lightmap asset failed to load`.

What the engine reads as loose files (17 `AAssetManager_open` calls, full list, via
the interposer in `io_probe2.inc`):

```
data/precache.txt, data/strings/{ar,en}.mo, data-android/android.variables.raw,
data/android.variables, data-android/display.variables.raw, data/display.variables,
data/shader_whitelist.bin, data/sounds/footsteps.txt, data/sounds/footsteps_texture.txt,
data/id_ranges, data/grass_avoidance.txt, data/teleport.txt,
data-android/save_249756_00.lightmap
```

Note the `data-android/` platform-overlay prefix: the lightmap was looked for in the
APK's android overlay, not in the OBB.

---

## 3. Next experiments, in priority order

### E0 — give the engine the missing lightmap (2 min, no code)

The region the player spawns in asks for `save_249756_00.lightmap`, which is not in
the OBB. If that failure aborts the region load, this single file unblocks streaming.

```bash
PKG=com.nvidia.thekla.witness
OBB=/sdcard/Android/obb/$PKG/main.60.$PKG.obb
adb shell am force-stop $PKG
adb shell "su -c 'cp $OBB /sdcard/obb.bak'"
adb push save_249756_00.lightmap /sdcard/            # any existing lightmap, renamed
adb shell "su -c 'cd /sdcard/Android/obb/$PKG && zip -0 main.60.$PKG.obb /sdcard/save_249756_00.lightmap'"
```

Simpler and safer: build the patched OBB on the PC (copy an existing lightmap entry to
the missing name, rewrite the zip with `zipfile`), `adb push` it, keep the backup.
Then run the app and:

```bash
python obb_touch.py       # expect: lightmap count >> 2, meshes > 0, textures > 3
adb shell 'ls -t /sdcard/Android/data/'"$PKG"'/files/log_*.txt | head -1'
```

**Confirms:** touched lightmaps/meshes jump, textures appear, and the frame may stop
being black. **Refutes:** numbers stay the same → the lightmap warning is cosmetic and
streaming is gated elsewhere (go to E1/E2).

### E1 — is the game simply sitting in the front-end? (5 min, no code)

The entity set is loaded, but nothing streams. Two candidate states: (a) the region
load fails, (b) the game never leaves the front-end / never gets a spawn. Test the
override channel that the engine already prints about:

```bash
PKG=com.nvidia.thekla.witness
adb shell "echo -n > /sdcard/Android/data/$PKG/files/teleport.txt"   # empty -> no crash
adb shell am force-stop $PKG
adb shell am start -n $PKG/$PKG.TheWitnessNativeActivity
sleep 20
adb shell 'ls -t /sdcard/Android/data/'"$PKG"'/files/log_*.txt | head -1'
```

If the new log no longer says `teleport.txt missing!`, the `files/` override channel is
live — then put real coordinates in it (format unknown **[UNVERIFIED]**) and see whether
a spawn starts streaming. Same test with a save slot: `files/SaveData/0/`.

### E2 — inline hook (Dobby) in `libEGX.so` — the only way into libwitness now

Frida is out, the OBB is mmapped, and `AAssetManager_open` only covers APK assets.
An inline hook library shipped in our own `.so` is the remaining lever. Dobby builds
with the NDK (2 C files + asm) and hooks by absolute address, so the existing static
addresses work:

| function | address |
|---|---|
| `Asset_Loader::load_asset(Asset_Type, char const*, uint, long, Asset*)` | 0x439700 |
| `Asset_Loader::getAssetBundleAndOffset(char const*, nv::String&, long&, long*)` | 0x439d00 |
| `Asset_Loader::add_bundle(char const*, char const*, Bundle_Cache_Mode)` | 0x438760 |
| `Render_Material_Catalog::load_given_full_name(char const*, char const*, long, Render_Material*, bool)` | 0x2ad078 |
| `Texture_Catalog::load_asset(Async_Asset_Loader::Query_Data*)` | 0x460a3c |
| `Lightmap_Page_Catalog::load_asset(Async_Asset_Loader::Query_Data*)` | 0x216f14 |
| `Async_Asset_Loader::start_thread()` | 0x43bfa0 |
| `Asset_Loader::init(char const*)` | 0x43a300 |

Sketch inside `egl_mesa_shim.c`:

```c
static int (*orig_load_asset)(int, const char *, unsigned, long, void *);
static int hook_load_asset(int type, const char *name, unsigned a, long b, void *out) {
    __android_log_print(ANDROID_LOG_INFO, "WitnessHook", "load_asset t=%d %s", type, name);
    return orig_load_asset(type, name, a, b, out);
}
/* constructor (after libwitness is mapped): base = dlopen("libwitness_android64F.so", RTLD_NOLOAD) */
DobbyHook((char *)base + 0x439700, (void *)hook_load_asset, (void **)&orig_load_asset);
```

Log at most N calls per hook to logcat tag `WitnessHook`; the decision tree is the same:
does `load_asset` ever see `.texture`, does `Texture_Catalog::load_asset` ever fire,
does `Render_Material_Catalog::load_given_full_name("default")` fire.

**[UNVERIFIED]** whether Dobby hooks this binary cleanly (PAC/BTI on Android 14 arm64);
fallback is ShadowHook, or `frida-gadget` loaded as a DT_NEEDED (same Interceptor code,
but no ptrace — the injection mechanism, not the hook engine, is what failed).

### E3 — repair Frida (timeboxed, optional)

Try, in order: (a) an older `frida-server` (16.x) with the matching client;
(b) `libfrida-gadget.so` added as a DT_NEEDED by `pack_stack.py` (no ptrace, agent runs
in-process); (c) `frida-server --runtime=v8`. If Interceptor still never fires, drop it —
E2 is strictly better because we ship the code anyway.

### E4 — non-hooking shortcuts (what exists, with sources)

* **`files/` override channel.** Proven by the engine's own line
  `… /files/teleport.txt missing! Using default file.` (log_2026-11-11_08h44m.txt).
  `files/Local.variables` is the natural place for `:/render` overrides but is
  **[UNVERIFIED]** — test it the same way (drop the file, grep the new run log for the
  `Var:` lines).
* **`All.variables.raw` dev flags** (`obbprobe/All.variables.raw`): `:/dev profiling
  true` (more timing blocks), `:/render fast_shader_reload`, `disable_developer_shaders`.
* **`Local.variables.raw`** ships in the OBB (297 B): `:/render disable_developer_shaders
  true, fast_shader_reload false` — so the variable tree is a supported override point.
* **`gpu_db.txt`** (59 KB, vendor/device → profile) is not a lever: zink's IDs are not in
  it and the log already reports `PROFILE=Shield_ATV`.
* **`profile.txt`** in `files/` is a 3-byte save-slot marker, not a graphics profile.

---

## 4. Artifacts in this directory

| file | what it is |
|---|---|
| `obb_touch.py` | **the new instrument**: pagemap → OBB entry residency (works with mmap, no hooks) |
| `io_probe2.inc` | AAsset/open interposer appended to `egl_mesa_shim.c` (verified: 17 opens logged) |
| `egl_mesa_shim.c` | now contains `launch_gate()` (waits for `files/GATE`, 60 s ceiling) and the interposer |
| `gate_run5.sh` | launch parked on the gate → attach → release → collect |
| `asset_probe3/4/5.js`, `draw_probe.js`, `threads_probe.js` | Frida scripts; kept, but Interceptor does not run on this target |
| `eng0808.txt`, `eng0844.txt`, `eng0847.txt` | engine logs (normal run, gated run, hook run) |
| `obbprobe/` | `obb_index.json` (40 718 entries), `filelist.txt.raw`, `save.asset_map.raw`, `All.variables.raw`, `Local.variables.raw`, `gpu_db.txt.raw`, `globals_0.pkg` |

### Known state left on the device

* The installed APK is the `g3` build: `libEGX.so` has the interposer **and the launch
  gate**. The gate only waits while
  `/sdcard/Android/data/com.nvidia.thekla.witness/files/GATE` exists, at most 60 s.
  Remove that file (or strip `launch_gate` from `egl_mesa_shim.c`) before normal play.
* `frida-server-17.7.3` is running as root (started by hand).
