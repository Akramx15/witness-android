# REA Reverse-Engineering Workbook — `witness-android`

Operational runbook for using **REA (`rea-agents 6.9.0`)** across **Windows x64**, **Fedora Linux**, **WSL**, and the **S23 Ultra (`rea-phone` / `rea-hub`)** on `com.nvidia.thekla.witness` (v62, arm64 NVIDIA SHIELD build).

> Companion docs: [docs/REA-VERSIONS.md](REA-VERSIONS.md) (pinned tool versions & SHA-256 hashes), [env/setup-rea.sh](../env/setup-rea.sh), [env/setup-rea-windows.ps1](../env/setup-rea-windows.ps1).

---

## 1. Verified Target Identities & Host Routing

### Shipped Target Artifacts (Audited `androidp1` Copy — see [docs/ASSET_MANIFEST.md](ASSET_MANIFEST.md) for clean vs repacked APK diff)

| Artifact | Size | Format | SHA-256 | Notes |
|---|---|---|---|---|
| `lib/arm64-v8a/libwitness_android64F.so` | `8,133,528` B | ELF64 AArch64 | `16453d85795f3511f965a12715328103ce4d6b93cb60fab4edecda58709287ac` | `.dynsym` exports `13,375` symbols (C++ engine symbols intact in `.dynsym`) |
| `classes.dex` (`androidp1` copy) | `5,285,128` B | `dex\n035` | `a45e640466ee2c3c4dbe46bdc4d123eddb660e79cce5445dadd3ab0a9e39f1a0` | `6,180` `class_defs`, `45,433` `method_ids`, `35,755` `string_ids` (compare against clean `The Witness.apk` before DEX modding) |

### Host Routing Rule (Do Not Waste Time on Unsupported Hosts)

| Workload | Best Host / `rea-hub` Target | Why |
|---|---|---|
| Ghidra ELF64 decompilation (`libwitness_android64F.so`) | **Fedora Linux** or **`linux` (WSL)** (or **`phone`** for `<2 min` single-function queries) | **Windows Ghidra P0 rejects ELF** (`target_format_unsupported`: accepts PE, DOS MZ, raw 6502 only) and disallows DB mutations |
| JADX APK/DEX (`classes.dex`) & Apktool (`AndroidManifest.xml`, `res/`) | **Windows** or **Fedora Linux** (or **`phone`** for quick queries) | Full JDK + `jadx-headless-mcp-0.7.1-all.jar` (SHA-256 locked). Always build APKs on x64 host (`aapt2`), never inside arm64 phone container |
| Offline ELF inspection (`inspect-binary-layout`, `inspect-native-exports`, `rizin`, `objdump`) | **Windows** or **Fedora Linux** | Target-free; does not invoke Windows Ghidra P0 |
| Live device (`list-adb-devices`, `read-adb-logcat`, `capture-adb-screen`, `frida`) | **Windows / Fedora** (`<phone-ip>:5555` or USB) or **`phone`** (`127.0.0.1:5555`) | Shared netns lets the phone container inspect its own `adbd` over loopback |

### CRITICAL Address Rebasing Rule (Ghidra `0x100000` vs Raw ELF)

Ghidra imports `libwitness_android64F.so` with default **`image_base = 0x100000`**. Every address returned by `binary_overview`, `search_procedures`, `xrefs`, or `procedure_pseudo_code` is **`elf_vaddr + 0x100000`**:

| Symbol | Raw ELF `.dynsym` / `llvm-objdump` VA | Ghidra VA (`+0x100000`) |
|---|---|---|
| `Sound_Handler::init()` | `0x2bf51c` | `0x3bf51c` |
| `Sound_Handler::count_buffered_bytes()` | `0x2bf9b4` | `0x3bf9b4` |
| `Sound_Player::init()` | `0x2c03fc` | `0x3c03fc` |
| `Sound_Player::update_from_async_thread(bool)` | `0x2c5a68` | `0x3c5a68` |
| `Engine::handleInput(AInputEvent*)` | `0x13c290` | `0x23c290` |
| `Input_Devices_Android::update()` | `0x41ad58` | `0x51ad58` |

Before writing a binary patch in `src/pack_stack.py`, subtract `0x100000` from the Ghidra address, convert `elf_vaddr -> file_offset` via `PT_LOAD` (`p_offset + (vaddr - p_vaddr)`), and verify the exact AArch64 opcode bytes with `llvm-objdump` or `rea instructions`.

---

## 2. `rea` CLI & MCP Workflows

### Health Preflight

```bash
# Linux / WSL
rea doctor --json
rea providers --json

# Windows (always use portable Node 24.22.3 if system Node < 24.22.1)
C:\tools\node-v24.22.3-win-x64\node.exe C:\tools\rea-mcp\node_modules\rea-agents\scripts\rea.mjs doctor --json
```

### A. Native Binary Workflow (`libwitness_android64F.so`, ELF64 on Linux / WSL)

**MCP sequence** (always keep `REA_MCP_INPUT_SCHEMA_PROFILE=compact`):

1. `open_binary` with `{"path": "/abs/path/to/libwitness_android64F.so"}`
   - Wait for Ghidra auto-analysis to settle; check `binary_session` `{}` if tools report unavailable.
2. Focused discovery (avoid `binary_overview` on huge C++ `.so`s unless metadata is missing):
   - `search_procedures` `{"pattern": "Sound_Handler"}` or `{"pattern": "handleInput"}`
   - `list_strings` / `search` for string literals (`"SL_RESULT"`, `"Sound_Player"`, `"joystick"`)
   - `xrefs` `{"address": "0x3bf51c"}` (note Ghidra `0x100000` base!)
3. Decompile & inspect without blowing MCP stdio budgets:
   - `procedure_pseudo_code` `{"procedure": "0x3bf51c"}`
   - `analyze_function` `{"procedure": "0x23c290"}` -> if large or `resource_constraint` (`transport`), **do not retry**; page the retained `evidence_id` with:
     `inspect_analysis_view` `{"source": {"kind": "retained-evidence", "evidence_id": "ev_..."}, "view": {"kind": "native", "facet": "pseudocode", "offset": 0, "limit": 4000}}`
4. `close_binary` `{}` as soon as the session is finished to free Ghidra JVM + native `decompile` RAM.

**CLI equivalents (useful in scripts or when avoiding MCP frame limits):**

```bash
rea inspect-binary-layout /path/to/libwitness_android64F.so --json > layout.json
rea inspect-native-exports /path/to/libwitness_android64F.so --json | head -n 60
rea search /path/to/libwitness_android64F.so --pattern "Sound_Handler" --json
rea decompile /path/to/libwitness_android64F.so 0x3bf51c --json
rea function /path/to/libwitness_android64F.so --procedure 0x23c290 --json > handleInput.json
rea execute-rizin-command /path/to/libwitness_android64F.so "is~Sound_Handler" --json
```

### B. Android APK / `classes.dex` Workflow (Windows or Linux)

Each Android MCP tool is **target-free** (takes `path` directly; do **not** call `open_binary` first):

1. `inspect_android_package` `{"path": "<abs>/witness.apk", "detail": "summary"}`
   - Page the returned `evidence_id` with `inspect_analysis_view` (e.g., `manifest` facet) rather than dumping full output.
2. `search_android_classes` `{"path": "<abs>/witness.apk", "query": "TheWitnessNativeActivity"}`
3. `inspect_android_class` `{"path": "<abs>/witness.apk", "class_name": "com.nvidia.thekla.witness.TheWitnessNativeActivity"}`
   - Records exact method names and `overload_index` values.
4. `inspect_android_method` `{"path": "<abs>/witness.apk", "class_name": "...", "method_name": "JavaCallback_hasJoystickTriggers", "overload_index": 0}`
5. `trace_android_references` (incoming callers) & `inspect_android_jni_bindings` (links DEX `native` methods such as `NativeCallback_sendNoJoystickEvent` to `.so` exports).
6. Resources / manifest XML: `decode_android_resources` (uses `REA_APKTOOL_COMMAND`).

**CLI equivalents:**

```bash
rea inspect-android-package /path/to/witness.apk --detail summary --json
rea search-android-classes /path/to/witness.apk --query "TheWitness" --json
rea inspect-android-class /path/to/witness.apk --class-name com.nvidia.thekla.witness.TheWitnessNativeActivity --json
rea inspect-android-jni-bindings /path/to/witness.apk --json
rea decode-android-resources /path/to/witness.apk --output-dir /tmp/witness_dec --json
```

### C. Using `rea-hub` from Windows

When connected through `rea-hub` (`C:\tools\rea-hub`), pass `"target"` at the **top level** (`"win"`, `"linux"`, or `"phone"`):
- Hot tools (`open_binary`, `procedure_pseudo_code`, `search_procedures`, `capture_adb_screen`, etc.) accept `"target"` directly.
- Non-hot tools (`inspect_android_package`, `search_android_classes`, `inspect_android_class`, `inspect_android_method`, `read_adb_logcat`) are invoked via `hub_call`:
  `hub_call {"target": "win", "tool": "inspect_android_package", "arguments": {"path": "...", "detail": "summary"}}`.
- Run `hub_status` before starting, `hub_warm {"target": "linux"}` when preparing ELF analysis, and **never omit `target`** outside a `phone`-default profile.

---

## 3. Phase 2 Targets — Full OpenSL ES Audio Restoration

### Current Temporary Mute Patches (`src/pack_stack.py`)

Both audio patches currently keep the game silent to prevent an immediate `SIGSEGV` while rendering was brought up:

| Patch | Symbol | ELF VA | Ghidra VA | Original Bytes | Patched Bytes | Reason Currently Applied |
|---|---|---|---|---|---|---|
| `C1` | `Sound_Handler::count_buffered_bytes()` | `0x2bf9b4` | `0x3bf9b4` | `1f1000b9 00008052 c0035fd6` (`str wzr,[x0,#0x10]; mov w0,#0; ret`) | `e0031f2a 00008052 c0035fd6` (`mov w0,wzr; ...`) | Error path after OpenSL failure passed a null/garbage `Sound_Handler*` in `x0` |
| `C2` | `Sound_Player::update_from_async_thread(bool)` | `0x2c5a68` | `0x3c5a68` | `ff4304d1` (`sub sp, sp, #0x110`) | `c0035fd6` (`ret`) | Silences async refill thread so it does not dereference an uninitialized/freed `Sound_Handler*` |

### Verified OpenSL ES Symbol Map (`libwitness_android64F.so`)

| Symbol | ELF VA | Ghidra VA | Size | Observed Role |
|---|---|---|---|---|
| `Sound_Handler::Sound_Handler()` | `0x2bf4e0` | `0x3bf4e0` | `0x3c` | Constructor (`0x90`-byte struct) |
| `Sound_Handler::init()` | `0x2bf51c` | `0x3bf51c` | `0x318` | `slCreateEngine(+0x50)` -> `SL_IID_ENGINE(+0x58)` -> `OutputMix(+0x60)` -> sets `[this+0x14]=2` ch, `SLDataLocator_AndroidSimpleBufferQueue` (`0x800007bd`, `numBuffers=3`), `SLDataFormat_PCM` (`formatType=2`, `2 ch`, `48000000` mHz, `16-bit`, `channelMask=3`, `endianness=2`) -> `CreateAudioPlayer(+0x68)` with `SL_IID_BUFFERQUEUE`/`PLAY`/`VOLUME` -> `SL_IID_BUFFERQUEUE(+0x78)` |
| `player_callback(SLAndroidSimpleBufferQueueItf_ const* const*, void*)` | `0x2bf4d0` | `0x3bf4d0` | `0x10` | BufferQueue callback |
| `Sound_Handler::shutdown()` | `0x2bf834` | `0x3bf834` | — | Teardown |
| `Sound_Handler::play()` | `0x2bf90c` | `0x3bf90c` | — | Starts OpenSL playback / initial buffer enqueue |
| `Sound_Handler::send_buffer()` | `0x2bf9e0` | `0x3bf9e0` | `0x78` | Enqueues PCM buffers to `SLAndroidSimpleBufferQueueItf` |
| `Sound_Handler::get_fill_regions(int, Fill_Region_Result*)` | `0x2bfa58` | `0x3bfa58` | `0x7c` | Computes writable ring slices |
| `Sound_Handler::release_fill_regions(Fill_Region_Result*)` | `0x2bf9c0` | `0x3bf9c0` | `0x20` | Commits/releases filled buffers |
| `Sound_Player::init()` | `0x2c03fc` | `0x3c03fc` | `0x35c` | Initializes mutexes (`"sound"`, `"sound_streams"`), decode queue, `Sound_Handler`, channel vectors (`2/6/8`), calls `Sound_Handler::play()`, spawns `"Sound_Player"` thread (`async_audio_update`) |
| `Sound_Player::fill_sample_buffer(void*, int)` | `0x2c55ac` | `0x3c55ac` | `0x4a0` | Mixes decoded streams into sample buffer |
| `Sound_Player::update_from_async_thread(bool)` | `0x2c5a68` | `0x3c5a68` | `0x8a0` | Calls `count_buffered_bytes`, `get_fill_regions`, `get_streams_to_accumulate`, `release_fill_regions` |

### Root Failure & Phase 2 Diagnostic Checklist

1. **Error observed before C1/C2:** `libOpenSLES: Leaving BufferQueue::Enqueue (SL_RESULT_PARAMETER_INVALID)` followed by `SIGSEGV` in `Sound_Handler::count_buffered_bytes` (`0x2bf9b4`).
2. **Static REA checks to run (on `linux` target):**
   - Decompile the full body of `Sound_Handler::init` (`0x3bf51c`), `Sound_Handler::play` (`0x3bf90c`), and `Sound_Handler::send_buffer` (`0x3bf9e0`) via `procedure_pseudo_code` + `inspect_analysis_view`.
   - Inspect `SLresult` return checking in `Sound_Handler::init()` and the exact arguments passed to `(*bqItf)->RegisterCallback` and `(*bqItf)->Enqueue` (`pBuffer` non-null, `size > 0` and multiple of frame size `4` bytes for 16-bit stereo).
   - Inspect `async_audio_update` and `Sound_Player::init` (`0x3c03fc`): notice `Thread::start(this_01, (void *)0x0)` and check how `Sound_Player::update_from_async_thread(bool)` obtains its `this` (`Sound_Player*`) vs `Sound_Handler*` (`*(this + 0x38)`).
3. **Runtime validation:**
   - Attach Frida (`instrument_with_frida`) or add an `SLresult` / `Enqueue` trace probe on a test build without `C1`/`C2`, verify valid `Enqueue` buffer pointers and clean `SL_RESULT_SUCCESS`, confirm zero `SIGSEGV` / leaks on audio thread shutdown, then remove `C1` & `C2` from `src/pack_stack.py`.

---

## 4. Phase 4 Targets — Input Pipeline, Controller Auto-Hide & Touch Editor

### Native Input Targets (`libwitness_android64F.so`)

| Symbol | ELF VA | Ghidra VA | Details |
|---|---|---|---|
| `Engine::handleInputThunk(android_app*, AInputEvent*)` | `0x13cbb8` | `0x23cbb8` | Entry callback registered by `registerNativeCallbacks` (`0x13d9e0`) |
| `Engine::handleInput(AInputEvent*)` | `0x13c290` | `0x23c290` | Size `0x928`; dispatches on `AInputEvent_getSource`: joystick (`0x1000010`), touchscreen (`0x1002`), mouse (`0x2002`). Polls trigger axes `22` (`0x16`) & `23` (`0x17`) via `AMotionEvent_getAxisValue`; key/button jump table at `0x13c8f8..0x13c958` queues into `[x2 + 0x84c]` |
| `Input_Devices_Android::update()` | `0x41ad58` | `0x51ad58` | Size `0x654`; `gInput_Devices_Android` @ `0x26ad9b0`, vtable @ `0x7c2620` |
| `Input_Devices_Android::{get_cursor_position,get_mouse_rel_coords,reset_keys,get_keyboard_button_state}` | `0x41b3bc`..`0x41b5e0` | `0x51b3bc`..`0x51b5e0` | Cursor/mouse/keyboard state consumed by puzzle solving & camera |
| `init_gamepad()` / `update_gamepad()` | `0x3dc22c` / `0x3dc240` | `0x4dc22c` / `0x4dc240` | Gamepad initialization & per-frame poll |
| `get_gamepad_aim_deadzone()` / `get_gamepad_move_deadzone()` / `get_gamepad_aim_scale_3d()` | `0x29df2c` / `0x29df74` / `0x2a46a0` | `0x39df2c` / `0x39df74` / `0x3a46a0` | Deadzone/scaling variables (`user_gamepad_aim_deadzone` @ `0x7e1964`, `user_gamepad_move_deadzone` @ `0x7e1960`, `user_gamepad_aim_sensitivity` @ `0x7cd3ac`) |
| `Engine::enableJoystickCheck()` / `Engine::hasJoystickTriggers(int)` | `0x13c16c` / `0x13c228` | `0x23c16c` / `0x23c228` | JNI bridges calling into `TheWitnessNativeActivity` |
| `NativeCallback_sendNoJoystickEvent` | `0x13d9b0` | `0x23d9b0` | Sets `gGotNoJoystickEvent` (`0x7dde04`) |
| `NvGestureAddInput` / `NvGestureSetInputType` | `0x542a70` / `0x54330c` | `0x642a70` / `0x64330c` | NVIDIA `NvGesture` / `NvUI*` touch & menu handling |

**Existing GOT hooks in `src/egl_mesa_shim.c` (`install_input_got_hooks`):**
Currently hooks `AInputEvent_getSource`, `AMotionEvent_getButtonState`, `AMotionEvent_getX`, `AMotionEvent_getY`, and `ANativeWindow_setBuffersGeometry` (scales touch coordinates between window pixels and scaled render resolution, and optionally maps touchscreen `0x1002` to mouse `0x2002` when `WITNESS_MOUSE_TOUCH` is set).

### Java/DEX Targets (`classes.dex` via JADX MCP)

Inspect `com.nvidia.thekla.witness.TheWitnessNativeActivity` and `TheWitnessNativeActivity$Joystick` using `inspect_android_class` / `inspect_android_method`:

- Device & trigger probing: `checkCurrentJoystickDevices()`, `checkIfNewJoystickDevice(int, boolean)`, `checkNewInputDevice(int)`, `checkChangedInputDevice(int)`, `checkRemovedInputDevice(int)`, `isJoystickDevice(int)`, `getGamepadAxes(InputDevice)` (checks `SOURCE_JOYSTICK` `0x10`), `hasGamepadKeys(InputDevice, int...)`, `createJoystick(int)`.
- JNI callbacks: `JavaCallback_enableJoystickCheck()`, `JavaCallback_hasJoystickTriggers(int)`, `NativeCallback_sendNoJoystickEvent()`, `updateNoJoystickDialogState()`, `createNoJoystickDialog()`.
- Note: `TheWitnessDownloaderActivity` handles Google Play licensing checks (`LicenseChecker`); launching `TheWitnessNativeActivity` directly bypasses that launcher-activity timeout.

### Phase 4 Implementation Plan Notes

1. Trace `Engine::handleInput` (`0x23c290`) and `Input_Devices_Android::update` (`0x51ad58`) in Ghidra to confirm every keycode/axis slot (`L1`/`R1` bumpers, `L2`/`R2` triggers, `X`/`Y`/`Z`/`RZ` sticks, `D-pad` hat) and how touch-solve vs gamepad-cursor states switch.
2. When building the configurable touch-button overlay & auto-hide logic:
   - Auto-hide touch controls upon live `SOURCE_JOYSTICK` / `SOURCE_GAMEPAD` / `InputDevice` connection events (and restore on touch interaction or disconnect).
   - Inject virtual touch/button events cleanly into `AInputEvent` / `Input_Devices_Android` without breaking coordinate scaling in `hook_AMotionEvent_getX` / `getY`.
   - If modifying `classes.dex` / smali, decode and rebuild on the **x64 host** (never on the phone container) and assert `smali_file_count == 6180` (`class_defs_size`).

---

## 5. `rea-phone` & `rea-hub` Architecture & Field Lessons

*(Synthesized from verified setups and sessions `local-bbf3519f80e7` and `local-fac4fb44e69f`.)*

### Architecture Overview

```text
Windows Host (Antigravity / Hermes)
  └─ C:\tools\rea-hub\index.mjs  (1 MCP catalog, adds top-level `target`)
       ├─ target="win"   ──> C:\tools\node-v24.22.3-win-x64\node.exe + C:\tools\rea-mcp
       ├─ target="linux" ──> wsl.exe -d Ubuntu-24.04 -u root bash /root/rea-mcp-run.sh
       └─ target="phone" ──> C:\tools\rea-phone\rea-phone.ps1
                               ├─ Leg 2: SSH :2222 -> Droidspaces `rea24` (Ubuntu 24.04 arm64, shared netns)
                               │            └─ /usr/local/bin/rea-phone-mcp.sh (adb connect 127.0.0.1:5555)
                               ├─ Leg 1: SSH :2223 -> Android Host (VD-Dropbear v1.08 KSU module, root shell)
                               │            └─ manages /data/misc/adb/adb_keys, adbd, container, /sdcard
                               └─ Leg 3: ADB :5555 -> adbd TCP (loopback 127.0.0.1:5555 inside container; LAN/USB from PC)
```

### Why Both SSH Endpoints (`2222` + `2223`) Are Needed

- **Droidspaces `rea24` uses `host` network mode:** inside the container, `127.0.0.1:5555` connects directly to Android's `adbd`, and container `sshd` (`2222`) is reachable on the phone's IP with no port forward.
- **Container isolation hides `/data` and `/sdcard`:** `rea24` has no `/data` mount, so it cannot read/edit `/data/misc/adb/adb_keys` or restart `adbd`. Whenever `adbd` restarted or lacked the key, REA's Android tools failed with `127.0.0.1:5555 unauthorized`.
- **Android-side root SSH (`VD-Dropbear v1.08` on port `2223`) closes that loop:**
  - Uses port `2223` (avoiding collision with container `sshd` on `2222`), `PUBKEY_AUTH=1`, `PASSWORD_AUTH=0`, `START_IN_BFU=0` (container lives on CE storage anyway, so BFU weakens key storage without enabling container boot).
  - Boot script `/data/adb/service.d/99-rea-adb.sh` appends the container's ADB pubkey to `/data/misc/adb/adb_keys` and re-arms `adbd` on TCP `5555` cleanly.
  - Preflight check before any remote run: `powershell -NoProfile -ExecutionPolicy Bypass -File C:\tools\rea-phone\rea-doctor.ps1` (verifies all three legs: container `2222`, Android `2223`, and `adb` `device` state).
  - Discovery order in `rea-phone.ps1`: `REA_PHONE_HOST` override -> **USB tethering (`192.168.42.129`)** -> Tailscale -> cached `last_ip.txt` -> DNS -> parallel `/24` port-`2222` scan -> fallback `adb forward tcp:2222 tcp:2222` over USB.

### Non-Negotiable Operational Rules & Traps

1. **NEVER run `stop adbd; start adbd` in a KernelSU root shell or `service.d` script:**
   - `stop adbd` succeeds and `start adbd` silently fails in KSU context, killing both USB and TCP ADB.
   - Always guard and issue an atomic init restart:
     `if ! ss -tln 2>/dev/null | grep -q ':5555 '; then setprop service.adb.tcp.port 5555; setprop ctl.restart adbd; fi`
   - Note: `adbd` reads `/data/misc/adb/adb_keys` only on startup/restart, and the container's `adb` server forgets `127.0.0.1:5555` after every container restart (`adb connect 127.0.0.1:5555` re-establishes it).
2. **NEVER write `/sys/devices/system/cpu/*/cpufreq/*` on the `GoRhanHee` kernel:**
   - Writing `scaling_governor` or `scaling_min_freq` triggers a `KERNEL PANIC` (NULL dereference in `cpufreq_walt_get_adaptive_freq <- cflm_freq_decision <- set_freq_limit`). Keep the default `walt` governor untouched.
3. **Node & package update traps (`rea-agents 6.9.0`):**
   - `rea@6.9.0` refuses Node `<22.23.4` / `<24.22.1` / `<26.12.1` (`win` uses portable `node-v24.22.3-win-x64`; `phone` uses `/opt/node-v24.22.3-linux-arm64`).
   - On the phone container, always install with `npm install -g --prefix /usr/local rea-agents@6.9.0` (plain `-g` installs under `/opt/node-*/lib` and breaks `/usr/local/bin/rea-phone-mcp.sh`).
   - If `frida` reports `Cannot find package 'frida'`, run `node scripts/install.js` inside `rea-agents`'s `node_modules/frida` directory (`allowScripts` blocks it on default npm installs).
4. **Phone container memory, thermal & filesystem bounds (`rea24`):**
   - Cap Droidspaces at `4 GiB` (`memory_limit=4294967296` bytes in `container.config`, swap off) to prevent zram thrashing / GMS kills, keep container `GHIDRA_MAXMEM=2G`–`4G`, pin CPU affinity to `taskset -c 3-7`, and serialize Ghidra imports (two concurrent imports OOM).
   - **2-minute rule:** single-core bursts (<2 min) tie desktop (`2059` vs `2095`), whereas sustained phone workloads throttle to `60–73%`; run heavy JADX/Ghidra batch jobs on PC/Fedora/WSL.
   - Avoid `/sdcard` (FUSE is `10–100x` slower) and never stage persistent files in `/tmp` over SSH (`PrivateTmp` isolates `/tmp` per SSH session — store working files under `/root/`).
5. **MCP vs Direct SSH / Host Tooling (`local-fac4fb44e69f`):**
   - Use **MCP (`hub_call` / REA tools)** for structured `evidence_id`-tracked lookups (`detail="summary"` + `inspect_analysis_view`, never `expose=all` outside dedicated RE profiles: `all` costs `~27k` tokens vs `~4k` for `core`).
   - Use **direct SSH** (`ssh -p 2222` / `2223`) or **host CLI** for bulk scripts, full JADX trees, and Python post-processing.
   - **NEVER run `apktool b` inside the arm64 phone container:** `apktool.jar` embeds an `x86_64` `aapt` binary (`Syntax error: "(" unexpected`). Always rebuild and sign APKs on the x64 host with Android SDK `aapt2`.
   - **Always verify smali count vs DEX `class_defs_size`:** container `apktool d` once silently dropped classes (`3,083` of `4,461`), causing runtime `ClassNotFoundException`. Verify extracted `.smali` file count against `class_defs_size` (`6,180` for The Witness) before rebuilding.
   - **Beware Windows NTFS case-folding:** if decompiling obfuscated/case-distinct DEX packages (e.g. `S/` vs `s/`), NTFS merges folders; verify declared `package ...;` headers or run bulk Java/smali trees on Linux/WSL `ext4`.
6. **Security hygiene:**
   - Never commit SSH private/public keys, Tailscale node IDs, real LAN IPs, or personal keystore passwords into repo docs, templates, or scripts.
