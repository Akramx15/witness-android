# The Witness / zink — where does it stop before creating textures?

> **SUPERSEDED — do not follow this file.** It was written before the device run and two
> of its premises were measured false (Frida Interceptor does not run on this target;
> `asset_load` is not the boot-path reader; the OBB is mmapped, not pread/AAsset).
> The measured version is `PLAN-blackframe-measured.md` in this directory.

Next diagnostic experiment. Everything below is grounded in files pulled from the
device on 2026-11-11; anything unverified is marked **[UNVERIFIED]**.

Working dir: `C:\Users\A\AppData\Local\hermes\profiles\re\cache\scratch\witness-p0`

---

## 0. What the last run already proves (don't re-measure it)

The engine writes its own log to
`/sdcard/Android/data/com.nvidia.thekla.witness/files/log_<date>_<time>.txt`
(pulled copy: `witness-p0/eng0808.txt`). The tail of a normal run:

```
Init catalogs:            3.78 ms
Init materials:           0.00 ms        <-- does no work at all
...
Load Entities Begin: ... Loaded 46343 entities.
<end of file>
```

and in the middle of entity loading:

```
error : Unknown material 'default'
Lightmap asset failed to load: 'save_249756_00'
```

Facts checked against the shipped data (OBB read directly, not guessed):

| fact | evidence |
|---|---|
| OBB `main.60…obb` = 40 718 entries, complete ZIP (EOCD 1317348233 = file size) | `obbprobe/obb_index.json` |
| contents: 28 267 `.lightmap`, 3 480 `.mesh`, 2 709 `.ogl_shader`, 903 `.android_shader`, 1 779 `.grass`, 2 488 `.sound`, **841 `.texture`**, **5 `.pkg`** | same |
| the 5 packages are `shaders_0`, `globals_0`, `save_common_0/1`, `save_shared_0` (157 MB of 736 MB promised) | same |
| the OBB's own master list `filelist.txt.raw` (75 521 assets) promises **220 `.pkg`**; every per-region `save_<id>_0.pkg` is absent | `obbprobe/filelist.txt.raw` |
| patch OBB = 20 movie/audio files only (no assets) | parsed EOCD |
| `save.asset_map.raw` maps short id → path, incl. `save/lightmaps/56/249756_00` → `data/worlds/save/lightmaps/56/249756_00.lightmap`; the map entry exists, the file does not | `obbprobe/save.asset_map.raw` |
| `Local.variables.raw` ships inside the OBB (297 B): `:/render disable_developer_shaders true, fast_shader_reload false` | `obbprobe/Local.variables.raw` |
| `All.variables.raw` has `:/display`, `:/render/low..ultra`, `:/dev profiling false` | `obbprobe/All.variables.raw` |

So: the asset system finds *some* files (shaders, entity data, meshes), one named
lightmap is genuinely missing from the OBB, and **the material catalog is empty at
the moment entities ask for `default`**. Zero `glGenTextures` follows from that:
no material → no `Device_Material` → no `Texture_Map` → no GL texture object.

That is the leading hypothesis. The experiment below proves or kills it, and
separates "engine never asks" from "engine asks, data missing" from "data is
there, upload dropped".

---

## 1. The one hook that matters

`libwitness_android64F.so` has 13 378 dynamic symbols (unstripped C++), so every
hook is resolved by name — no address hard-coding.

* `bool asset_load(char const* name, char const* filename, int* size, bool quiet)`
  **@0x439e5c** — the single real reader. The 2-arg overload **@0x439fa0** is a
  3-instruction wrapper (`nv::Path::fileName`) that tail-calls it.
* `bool Asset_Loader::asset_exists(char const*, bool)` **@0x439fdc**
* `void Texture_Map_ANDROID::tex_load(void const*)` **@0x43212c** ← the upload entry
* `Device_Material* create_device_material()` **@0x440ff0**
* `ZipFile::init_standard/init_cached/init_file_mapping(const char*)`
  **@0x43799c / 0x437ab4 / 0x437b58** ← which archive is opened
* `File_Manager::translate_filename` **@0x402248**, `File_Manager::open` **@0x402378**

`asset_load` is where "Read asset '%s', %d bytes" (string @0x656fc8) belongs, so
the hook reproduces the engine's own asset log with the return value attached.

---

## 2. Environment facts that change the commands (measured, not assumed)

* frida-server **is** on the phone: `/data/local/tmp/frida-server-17.7.3`, client
  `frida.exe` is 17.7.3 — versions match. It is **not running by default** (a
  stale log shows it died on `Unable to load SELinux policy`; a KernelSU module
  `frida_memfd_policy` supplies the types). Start it with `setsid`.
* Attach **by PID works** on the non-debuggable app, as root:
  `frida -U -p <pid> -l script.js -q`. No manifest patch, no `run-as`, no
  `--no-pause` needed (`frida -f` spawns *and* resumes by itself in 16+; the flag
  is gone). `frida -n com.nvidia.thekla.witness` fails (it looks for a *process
  name*, the process is called `The Witness`) — use `pidof`.
* Spawn injection is **flaky** here: `frida -U -f` returned
  `Failed to spawn: unexpectedly timed out while waiting for app to launch`
  on 2 of 3 attempts. Don't build the experiment on it → gate the launch (§3).
* Frida 17.7 gotchas, verified on this device:
  * static `Module.getExportByName(mod, sym)` → **`not a function`**; use
    `Process.getModuleByName(mod).getExportByName(sym)`.
  * `module.enumerateExports()` returns **0** for this .so (parse quirk);
    per-symbol lookup still works (`0x736ec6cfa0 − base 0x736e833000 = 0x439fa0`,
    exactly the static offset).
  * **`setTimeout` / `setInterval` never fire in the agent.** Counters must be
    printed from hook callbacks or read from the host. All scripts below follow
    that rule; the earlier silent probes failed for this reason.
* GL needs **no Frida at all**: the engine imports only `glDrawArrays`,
  `glDrawElements`, `glDrawElementsInstanced`, `glDrawBuffers`, and they land in
  our own `libGLESvX.so` (logcat `WitnessGLX: glDrawArrays … #11200`). The shim
  *is* the hook; Frida is only for the engine's own C++ layer.
* Behaviour of a fresh run: it draws an empty scene for ~2 min
  (`eglSwapBuffers #3840`) and then goes quiet — after that an idle process
  receives ~1 draw/18 s, so "no hook fired" can just mean "no frames".

---

## 3. E1 — launch gate + asset stream (the experiment)

### 3.1 Gate (once, 5 lines, rebuild cycle ~90 s)

The gate makes the launch deterministic: the engine blocks in a constructor
before any asset is requested, we attach, then release it.

```bash
cd /c/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0
cat >> egl_mesa_shim.c <<'EOF'

/* launch gate: hold the engine at load until this file is deleted, so frida can
   attach before the first asset request. shortcut: poll only, 60 s ceiling. */
__attribute__((constructor)) static void launch_gate(void) {
    const char *g = "/storage/emulated/0/Android/data/com.nvidia.thekla.witness/files/GATE";
    for (int i = 0; i < 600 && access(g, F_OK) == 0; i++) usleep(100000);
}
EOF
adb shell 'touch /sdcard/Android/data/com.nvidia.thekla.witness/files/GATE'
bash cycle.sh g1 15        # rebuild libEGX + repack + install + launch, ~90 s
```

### 3.2 Attach, hook, release

```bash
PID=$(adb shell pidof com.nvidia.thekla.witness | tr -d '\r'); echo pid=$PID
frida -U -p $PID -l asset_probe3.js -q        # leave running in its own shell
# when it prints  "# hooked asset_load @ …", "# hooked asset_exists @ …", "READY":
adb shell 'rm /sdcard/Android/data/com.nvidia.thekla.witness/files/GATE'
```

`asset_probe3.js` (written) hooks `asset_load` (name + return + size),
`asset_exists`, `Texture_Map_ANDROID::tex_load`, `create_device_material`,
`ZipFile::init_*`; it writes to
`/sdcard/Android/data/com.nvidia.thekla.witness/files/frida_assets.log`.

```bash
sleep 40; adb pull /sdcard/Android/data/com.nvidia.thekla.witness/files/frida_assets.log .
grep -c '^LOAD' frida_assets.log
grep -E '\.texture' frida_assets.log | head
grep -E '^(FAIL|EXISTS=NO|TEX_LOAD|CREATE_DEVICE_MATERIAL|ZIP)' frida_assets.log | head -20
```

### 3.3 Reading the result — three outcomes, three next steps

| observation | conclusion | next |
|---|---|---|
| `LOAD …*.texture` lines present, `TEX_LOAD ≥ 1` or `CREATE_DEVICE_MATERIAL ≥ 1` | the engine *does* reach the texture path; the break is between tex_load and GL → go to E4 | E4 |
| `LOAD` lines stop at `.lightmap/.mesh/.raw`, **no `.texture`**, `CREATE_DEVICE_MATERIAL = 0` | material catalog empty → no texture ever requested. Matches `Init materials: 0.00 ms` + `Unknown material 'default'` | E5 |
| no `LOAD` lines at all after the entity stage / `ZIP` shows only one archive | engine is waiting on an async job that never completes | E2 first |

Expected for the leading hypothesis: outcome 2, with `ZIP` showing the OBB opened
once plus the 5 `.pkg` reads, and `EXISTS=NO` for the missing lightmap.

---

## 4. E2 — do the loading workers ever run?

No hooks needed first; sample the process while it is stuck:

```bash
PID=$(adb shell pidof com.nvidia.thekla.witness | tr -d '\r')
adb shell "su -c 'for i in 1 2 3 4 5; do ls /proc/$PID/task | wc -l; sleep 1; done'"
adb shell "su -c 'for t in /proc/$PID/task/*; do cat \$t/comm; done | sort | uniq -c | sort -rn'"
adb shell "su -c 'cat /proc/$PID/status | grep -E \"Threads|VmRSS\"'"
```

The engine's own log says `Setting up ThreadPool with 3 workers.` — expect ≥3
worker threads (names like `Asset Loader`/`Package Loader`, exact strings
unknown **[UNVERIFIED]**). Then, optionally, who creates threads:

```bash
frida -U -p $PID -l threads_probe.js -q     # counts pthread_create by caller
```

**Confirms:** thread count static at N≈9–12, no `pthread_create` after init, and
no worker ever touches an asset → the async layer never dispatches. **Refutes:**
several new creates during entity/level load → workers run, the problem is
downstream (E1 outcome 1).

---

## 5. E3/E4 — GL side, from inside the shim (no Frida needed for GL)

Attach `draw_probe.js` during a live frame loop; it hooks the shim's
`glDraw*` + a canary on `glGenTextures/glCreateTextures/glTexImage2D/…` and
resolves each caller into `libwitness_android64F.so` symbols:

```bash
PID=$(adb shell pidof com.nvidia.thekla.witness | tr -d '\r')
frida -U -p $PID -l draw_probe.js -q
```

Expected: `DRAW glDrawElements <- <engine symbol>+0x…` naming the render path
(terrain vs UI vs clear), and **no canary line** — which re-confirms "zero
texture objects" from the other side and tells you *which* engine function is
drawing an empty frame.

If you want it permanently instead of per-session, the shim already has
`my_backtrace()` (`_Unwind_Backtrace`) + `dladdr`: print 6 frames once on the
1000th `glDrawElements` and read it in logcat.

---

## 6. E5 — if the material catalog is empty, why

Hook the catalog itself (same gate, new script):

* `_ZN7CatalogI15Render_MaterialE20construct_blank_itemEPKc` **@0x207d18**
* `_ZN7CatalogI15Render_MaterialE16get_item_by_hashEjPKcbbb` **@0x207d4c**
* `_ZN23Render_Material_CatalogD0Ev` (vtable present ⇒ class exists)
* and grep the E1 stream for `materials/` — `save.asset_map.raw` shows the
  material shaders live at `data/shaders/materials/*.fx`, i.e. inside
  `shaders_0.pkg`, which **is** shipped.

Expected if the catalog is never populated: `construct_blank_item` fires for
`default`, `get_item_by_hash` returns 0, and the stream contains no
`materials/…` names → the catalog's own load path (file list / pkg index) is
skipped or fails silently. Expected if it is populated: items exist and the
`'default'` lookup is a name-mapping miss → different bug, fixable in data.

---

## 7. Non-hooking shortcuts (what exists, with sources)

1. **Per-file override in the app's files dir — proven to work.** The engine
   prints
   `Loading teleport locations. /storage/…/files/teleport.txt missing! Using default file.`
   so `files/<name>.txt` is consulted before the packaged copy. Prove the channel
   with an empty file (no behaviour change, the message must disappear):
   ```bash
   adb shell 'echo -n > /sdcard/Android/data/com.nvidia.thekla.witness/files/teleport.txt'
   adb shell am force-stop com.nvidia.thekla.witness
   adb shell am start -n com.nvidia.thekla.witness/com.nvidia.thekla.witness.TheWitnessNativeActivity
   sleep 12; NEW=$(adb shell 'ls -t /sdcard/Android/data/com.nvidia.thekla.witness/files/log_*.txt | head -1' | tr -d '\r')
   adb shell "grep -c 'teleport.txt missing' $NEW"      # 0 = override channel live
   adb shell 'rm /sdcard/Android/data/com.nvidia.thekla.witness/files/teleport.txt'
   ```
   If that returns 0, `Local.variables` in the same directory is worth a cycle.
2. **`Local.variables`** — the name exists (`%s.variables` template + the OBB
   ships `Local.variables.raw` with `:/render disable_developer_shaders true`).
   Whether the *files-dir* copy is read is **[UNVERIFIED]**. Test: drop
   `files/Local.variables` with
   ```
   :/render
   fast_shader_reload true
   ```
   and grep the new run log for a changed `Var:` line or the shader-cache reload.
3. **`All.variables` dev flags** (`obbprobe/All.variables.raw`): `:/dev profiling
   false`, `:/render fast_shader_reload false`, `disable_developer_shaders`.
   `profiling true` is the cheapest way to get more timing lines around material
   init (it is the flag that produces the `elapsed` blocks you already parse).
4. **`gpu_db.txt`** (59 KB, `obbprobe/gpu_db.txt.raw`) maps `VendorID DeviceID →
   low/medium/high …`. zink's vendor/renderer strings are not in it, yet the log
   says `PROFILE=Shield_ATV`, so the profile is chosen elsewhere — **not** a
   lever for textures.
5. **`profile.txt`** in files/ is 3 bytes (save slot), not a graphics profile —
   don't waste a cycle on it.

---

## 8. What is still unverified

* Whether the 5 shipped `.pkg` are sufficient for the region the save is in
  (the 215 missing region packages are real, but their necessity is inferred
  from `filelist.txt`, not proven at runtime).
* Whether `files/Local.variables` is read at all.
* Whether `Texture_Map_ANDROID::tex_load` is the only upload path
  (`Texture_Map_ANDROID::tex_create_cube` @0x431a30 and
  `Device::create_texture_cube_color` @0x433a70 exist as well).
* Worker thread names/roles.
* Why the run goes quiet after ~2 min with `eglSwapBuffers` still returning 1.

---

## 9. Artifacts written for this plan

| file | purpose |
|---|---|
| `asset_probe3.js` | E1: asset_load / asset_exists / tex_load / create_device_material / ZipFile hooks |
| `threads_probe.js` | E2: pthread_create count by caller |
| `draw_probe.js` | E3: which engine symbol draws + texture canary |
| `probe_syms.js`, `probe_syms2.js`, `hello.js`, `t.js`, `t2.js` | feasibility probes used to verify the Frida notes in §2 |
| `eng0808.txt` | engine log from the last real run |
| `obbprobe/` | OBB index, filelist, asset_map, All/Local.variables, gpu_db |
