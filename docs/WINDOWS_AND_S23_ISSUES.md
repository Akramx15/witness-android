# Windows Environment, Galaxy S23 Ultra & Hermes Forensics

This document consolidates the empirically verified device forensics (Galaxy S23 Ultra `SM-S918B` / `dm3q`), driver and kernel failure modes, recovery playbooks, and Windows/Hermes project history affecting `witness-android`.

Sources audited (strictly read-only):
- Antigravity S23 Ultra forensic session `afdce813-4e56-42d0-b975-3d3e27c381e8` (604 steps) and subagent/swarm audits (`c07bcb26`, `gpu-storage-forensics`, `threesixty-auditor`, `bootloop-forensics`, `skeptical-verifier`, `changes-guard-auditor`), 2026-11-28 to 2026-11-29.
- Hermes SQLite databases (`C:\Users\A\AppData\Local\hermes\profiles\re\state.db` sessions `local-c086414c85bb%`, `local-678c17570767%`; `C:\Users\A\AppData\Local\hermes\state.db` sessions `local-5cf6eca86d40%`, `local-df0bfe02081763`) and `scratch-prune.log`.
- `C:\Users\A\AI_Brain` notes (`wiki/projects/s23-gaming/`, `wiki/projects/2026-11-13_witness-antigravity.md`, `wiki/projects/sony-360ra-camera-hal-crash-s23.md`, `wiki/projects/s23-ultra-root-roms-history.md`, `Clips/2026-11-{11,14,28}.md`, `raw/chats/codex/Android_Projects/2026-08-30_*`).

---

## 1. Galaxy S23 Ultra Target Baseline (`SM-S918B` / `dm3q`)

Measured live on serial `R5CX21APY1D` during `afdce813` (2026-11-28 to 2026-11-29):

| Component | Observed Value |
|---|---|
| Model / Board | Samsung Galaxy S23 Ultra `SM-S918B` (`dm3q`, Snapdragon 8 Gen 2 / Kalama) |
| ROM | `EvolutionX-16.0-20260810-dm3q-11.10-Vanilla-Official` (Android 16, SDK 36.1, `BP4A.251205.006` / `ZP11.260618.005`, vendor `S918BXXS8EZA1`) + microG `0.3.18` |
| Kernel | `5.15.220-android13-8-GoRhanHee-Kernel-AOSP-ab` (`GoRhanHee/android_kernel_samsung_sm8550` @ `75d3028`, Clang `23.0.1` r614150, built `2026-11-01` initially, `2026-11-17` build observed on device during bootloop forensics) |
| Kernel Features | `CONFIG_KSU=y`, `CONFIG_NOMOUNT=y`, `CONFIG_NTSYNC=y` (`/dev/ntsync`), `CONFIG_BBG=y`, BBRv3, WALT scheduler, **no SUSFS** |
| Root / Metamodule | `KernelSU Next` (`ksud 3.4.2-199-gaa235b99`; kernel `3.4.2-97-gcefb048b`), metamodule `NoMount` (`v2.3.0` -> `v2.3.1`, replacing earlier `magic_mount_rs`), `Zygisk Next 1.5.2`, `Vector v2.2` |
| GPU Hardware | `Adreno740v2`, 10 `kgsl-3d0` power levels up to `719 MHz` (`msm-adreno-tz`) |
| Stock Vulkan HAL | `/vendor/lib64/hw/vulkan.adreno.so` (`3,291,272 B`, Qualcomm `0762.40`, Build Date `07/16/25`, `BuildId: 271b6e93ef146f68867cabb20e01024c`, SHA-256 `0e2ae23874d4421ecfa2e95c28bfc9560b5251d6a2445337093dfef7f1374bb1`) |
| Android Render Props | `debug.hwui.renderer=skiavk`, `debug.renderengine.backend=skiavkthreaded`, `ro.hwui.use_vulkan=true`, `ro.hardware.vulkan=adreno`, `ro.hardware.egl=adreno`, `debug.sf.gpu_freq_index=7` |

---

## 2. System-Wide Turnip Crashes (`surfaceflinger` / `AHB` / `YUV`) vs. APK-Bundled Turnip

### 2.1 Why System-Wide `/vendor/lib64/hw/vulkan.adreno.so` Turnip Broke Evolution X 16

Because Evolution X 16 runs Skia's Vulkan backend globally for both HWUI and SurfaceFlinger (`debug.hwui.renderer=skiavk`, `debug.renderengine.backend=skiavkthreaded`), replacing `/vendor/lib64/hw/vulkan.adreno.so` via a KernelSU module affects the system compositor and camera stack, not just games.

1. **Module History on Device:**
   - `/data/adb/modules/turnip-mesa` (`id=turnip-mesa`, `version=v26.2.3`, `versionCode=20260919`, author `V3KT0R-87`, installed `2026-11-10 22:45`) originally placed Turnip `v26.2.3` (`14,345,489 B` copy left behind in `/data/adb/turnip/vulkan.adreno.so`, mtime `2026-11-10 22:06`), and was later overwritten with Banners-Turnip `v27.0.0-20261110-r3` (`8,371,768 B`, `BuildId: fdb8182bcd66ea3d47e42b451d4faab67497c779`, MD5 prefix `264aa6d6`).
   - Early `src/cycle.sh` runs also bind-mounted `/data/adb/turnip/vulkan.adreno.so` (`14.3 MB`) over `/vendor/lib64/hw/vulkan.adreno.so` per test run (`local-c086414c85bbd7`, 2026-11-11).
2. **12 `surfaceflinger` `SIGABRT` Crashes (2026-11-11 17:10 to 2026-11-15 13:16):**
   - Recorded tombstones: `tombstone_13`, `14`, `16`, `18`, `20`, `21`, `22`, `23`, `24`, `25`, `26`, `27`.
   - `tombstone_22` confirmed Turnip (`BuildId: fdb8182bcd66ea3d47e42b451d4faab67497c779`) mapped in `/system/bin/surfaceflinger` (`RenderEngine`), aborting inside Skia `GaneshBackendTexture`:
     ```text
     Abort message: 'Failed to create a valid texture. ... format:2141391878'
     ```
   - `2141391878` (`0x7FA30C06`) is Qualcomm Venus NV12 UBWC. Tombstones also recorded `2141391881`, `34` (`HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED`), and `842094169` (`0x32315659` / `YV12`).
   - Whenever video playback, camera preview, or YUV buffers fell back from HWC to GPU composition, Turnip failed to import Qualcomm UBWC/YUV `AHardwareBuffer`s, hitting `LOG_ALWAYS_FATAL` -> compositor freeze / black flash / soft reboot, and taking down `vendor.samsung.hardware.camera.provider-service_64` ~0.5 s later (`tombstone_28` at `2026-11-11 20:26:02`, `tombstone_15` at `2026-11-14 14:36:28`).
   - [PLAN.md](../PLAN.md) also observed 161 `kgsl CP: AHB bus error` kernel faults in 3 minutes under system Turnip vs. 0 on stock Adreno.

### 2.2 Stale Shader Caches After Disabling Instead of Uninstalling (`2026-11-15` -> `2026-11-28`)

- Touching `/data/adb/modules/turnip-mesa/disable` (`2026-11-15 16:26`) restored stock Adreno `0762.40` on reboot, **but prevented `turnip-mesa/uninstall.sh` from executing**.
- Unpurged Turnip-era caches (`com.android.skia.shaders_cache` up to `4.0–4.2 MB` in `com.android.systemui`, plus Brave `GPUCache`/`DawnGraphiteCache`/`GrShaderCache` ~`12.2 MB`) remained on disk and caused:
  - `tombstone_11` (`2026-11-16 04:00:34`): `surfaceflinger` `SIGABRT` on stock Adreno (`BuildId: 271b6e93ef146f68867cabb20e01024c`) with `VK_ERROR_DEVICE_LOST (non-protected, 40 address info ...)` (`GrVkGpu::checkVkResult` -> `VulkanInterface::onVkDeviceFault`).
  - `AdrenoVK-0: Shader compilation failed for shaderType: 0` / `Pipeline create failed` in `logcat` (`2026-11-28`, `com.rifsxd.ksunext`).
- Resolved on `2026-11-28` by backing up and uninstalling `/data/adb/modules/turnip-mesa`, removing `/data/adb/turnip`, and purging **82** `com.android.{skia,opengl}.shaders_cache` files + **8** Brave GPU cache directories while **explicitly preserving** `/data/user/0/com.nvidia.thekla.witness/cache/mesa_shader_cache`.

### 2.3 Why APK-Bundled Turnip (`w216+`) Eliminates System Risk

From `w216` onward, the port stopped depending on system `/vendor/lib64/hw/vulkan.adreno.so`. Verification of the installed `com.nvidia.thekla.witness` package on `2026-11-28` confirmed:
- The APK ships self-contained Mesa Zink + Turnip libraries in `lib/arm64/` (14 libraries, including `libEGL_mesa.so` `597,440 B`, `libgallium_dri.so` `17.97 MB`, `libvulkan_freedreno.so` `8.38 MB`, `libwitness_android64F.so` `8.13 MB`).
- `/sdcard/Android/data/com.nvidia.thekla.witness/files/egl_diag.txt` verified isolated per-process loading (`dlopen libEGL_mesa.so` + isolated linker namespace `vk_ns`):
  ```text
  GL VENDOR='Mesa' RENDERER='zink Vulkan 1.4(Turnip Adreno (TM) 740 (MESA_TURNIP))' VERSION='4.6 (Compatibility Profile) Mesa 25.0.7 (git-0258c8e57c)'
  ```
- Because `vulkan.adreno.so` stays stock Qualcomm `0762.40` for the OS (`snapshot/faultcount=0`), SurfaceFlinger, HWUI, and CamX never see Turnip, eliminating system UBWC/YUV freezes and cross-driver shader-cache corruption.
- **Turnip S23U Flicker Toggle (`AI_Brain/wiki/projects/s23-gaming/gpu-emulation.md`):** On Adreno 740, `8G2-OneUI` vs `Standard` Turnip variants differ on `TPL1_DBG_ECO_CNTL1.TP_UBWC_FLAG_HINT`; if geometric/UBWC flicker appears in Turnip, A/B test with `FD_DEV_FEATURES=enable_tp_ubwc_flag_hint=1` per-app.

---

## 3. `ADSP` (`glink_channel_migration.c:678`), Sensor/Audio Interactions & Bootloops

Two separate ADSP events occurred during `2026-11-28` and `2026-11-29`. Forensic agents `bootloop-forensics` (`#33`) and `skeptical-verifier` (`#34`) corrected the initial oversimplified theory ("Bit 8 BL vs Bit 9 ADSP causes a 65s bootloop").

### 3.1 Event A — Offline-Charger Thermal Panic (`2026-11-28 16:51–16:53`)

- USB-PD fast charging under heavy media/camera load heated the battery to `47.9°C`; after power-off and re-plugging, offline charger mode drove `3950 mA` (`CHG_THM_MAX: 63.5°C`), triggering:
  ```text
  Kernel panic - not syncing: Panicking, remoteproc 3000000.remoteproc-adsp crashed
  ```
  (`glink_channel_migration.c:678`, `restart_reason=0x776655ee`, recorded in `/proc/last_kmsg`).
- **Side effect on ADB:** `/vendor/etc/init/hw/init.qcom.rc:710` (`on charger`) sets `persist.sys.usb.config=mass_storage`. Entering offline charging strips `adb` from `persist.sys.usb.config`, causing AOSP `AdbService.systemReady()` to flip `adb_enabled` to `0` (`package="android"`) on the subsequent normal boot.

### 3.2 Event B — Intermittent Cold-Boot `65s` `SensorService` Watchdog Bootloop (`2026-11-29`, 24 Watchdog Kills)

1. **Actual Firmware / Partition Layout (Correction to Bit-8/Bit-9 Theory):**
   - Only `abl` (`/dev/block/sde3`) is Bit 8 (`S918BXXS8DYI4`, `ro.boot.rp=8`).
   - Every other checked bootloader/TZ/HLOS firmware partition (`xbl` `sdb1`, `aop` `sde2`, `shrm` `sde41`, `hyp` `sde32`, `devcfg` `sde18`, `cpucp` `sde38`, `qupfw` `sde21`, `keymaster` `sde9`, `tz_kg` `sde35`) plus `apnhlos` (`/vendor/firmware_mnt`, `ADSP.HT.5.8-01168-KAILUA-1.48892.24`, `2026-02-13`) and `modem` (`S918BXXS9EZB6`) are **already Bit 9**.
   - Meanwhile Evolution X `/vendor` is `S918BXXS8EZA1`, `/vendor/dsp/adsp` (`/dev/block/sda17`) contains `2023-11-30` binaries (`fastrpc_shell_0`, `libsns_*_skel.so`) + `2025-08-29` `lc3_*`, and the kernel is GoRhanHee `5.15.220` (`2026-11-17` build).
   - Historical logs in `/data/local/rea-diag/dmesg-20261117-220809.log` proved `glink_channel_migration.c:678` had already occurred 12 days earlier (`2026-11-17`), and occurred on **both** the `17:55` failing boot (`dmesg.old.log` `[9.247953]`) and the `18:28` working Safe Mode boot (`dmesg.log` `[9.864111]`), while clean boots on the exact same firmware (`220702`, `20261119-023629`, `04:28`, `04:44`) did not crash.
2. **Actual Two-Stage Crash & Bootloop Mechanism:**
   - **Stage 1 (Kernel `adsp_sleepmon` / GLINK cold-boot race):** `glink_channel_migration.c:678` triggers when `qcom,msm_adspsleepmon_rpmsg` probes twice with SMEM stats missing (`-2` / `rpmsg_dev_probe: failed: -517`) followed by `3000000.remoteproc-adsp:glink-edge: no intent found for channel sleepmonglink-apps-adsp intent 1`, crashing ADSP `42–43 ms` later:
     ```text
     qcom_q6v5_pas 3000000.remoteproc-adsp: fatal error received: glink_channel_migration.c:678:Assertion status == GLINK_STATUS_SUCCESS failed
     ```
     This drops `msm/adsp/audio_pd` and `msm/adsp/sensor_pd`.
   - **Stage 2 (`65s` `SensorService` Watchdog hang):**
     - `sensors.ssc.so` times out after `~8s` (zeroing all 36 SSC sensors if ADSP is not yet restored, leaving only 5 non-ADSP sensors); `audio_pd` loss stalls `android.hardware.audio.service` (`libagm.so device_init`).
     - A boot survives if ADSP SSR recovers `sensor_pd`/`audio_pd` quickly enough for `android.hardware.sensors-service.samsung-multihal` to register `android.hardware.sensors.ISensors/default` (e.g., `18:28` Safe Mode recovered at `[31.37s]`, unblocking `SensorService.onBootPhase` after `14,820 ms`).
     - If SSR wedges (`tid=2` disconnects `14 ms` after `now up`, PDR `txn wait failed: -110`), `ISensors/default` never registers and `SensorService.onBootPhase(93)` blocks `system_server`'s main thread until Android `Watchdog` kills `system_server` at `65s` (~`88s` per loop cycle; 24 kills across `04:16–04:23` and `17:29–17:57`).
3. **Critical Anti-Rollback (ARB) & Script Warnings:**
   - **NEVER blindly downgrade Bit 9 partitions (`xbl/aop/hyp/keymaster/tz_kg` `S918BXXS9EZB6`) to Bit 8** — Samsung ARB fuse mismatch risks a hard brick, and Bit 8 `abl` keeps bootloader unlock behavior intact.
   - Safe remediation: align Evolution X `/vendor` + `/vendor/dsp` and GoRhanHee kernel (pre-`2026-11-17` or a Bit-9-matched ROM/kernel build checking upstream `adsp_sleepmon` / `qcom_glink`).
   - Do **not** keep `/data/adb/service.d/05-adsp-boot-guard.sh` as originally written (`2026-11-29 18:37`): it had a `38s -> 58s` restart collision window, checked `r_rec=enabled` while ignoring `$r_state=running` on `/sys/kernel/boot_adsp/ssr`, and lacked TOCTOU re-checks.

### 3.3 Audio Driver / `ThreeSixtyRA` Camera HAL Clearance

- `ThreeSixtyRA` (`v0.9`, Sony 360 Reality Audio Upmix) originally placed `libupmix-lib.so` (`337,952 B`, SHA-256 `e95ac60a432561fdc5e103ce68900739488a6d7a5d2d5ae83a6df3bd4f23e217`) directly inside `system/vendor/lib64/`.
- Mounting a new file directly inside `/vendor/lib64/` forced `Magic Mount-rs` / OverlayFS to replace `/vendor/lib64/` directory entries, changing `opendir`/`readdir` order. Because Qualcomm's `com.qti.chi.override.so` uses substring matching for `linearmapper`, it picked `com.qualcomm.mcx.nonlinearmapper.so` first -> `__cfi_check_fail+44` `SIGABRT` on every camera open.
- **Verified fix (`2026-10-29`, cleared 100% by `threesixty-auditor` `#31`):** Move `libupmix-lib.so` into `system/vendor/lib64/hw/` (note: never leave a symlink in `vendor/lib64/`, and re-apply after module updates):
  ```sh
  mkdir -p /data/adb/modules/ThreeSixtyRA/system/vendor/lib64/hw
  mv /data/adb/modules/ThreeSixtyRA/system/vendor/lib64/libupmix-lib.so \
     /data/adb/modules/ThreeSixtyRA/system/vendor/lib64/hw/libupmix-lib.so
  chown 0:2000 /data/adb/modules/ThreeSixtyRA/system/vendor/lib64/hw
  chmod 0755 /data/adb/modules/ThreeSixtyRA/system/vendor/lib64/hw
  chcon u:object_r:vendor_file:s0 /data/adb/modules/ThreeSixtyRA/system/vendor/lib64/hw
  ```
  `soundfx/libtsrupmix.so` (`126,952 B`) resolves `DT_NEEDED: libupmix-lib.so` via `/vendor/${LIB}/hw` in `[vendor]` `ld.config.txt`, while `/vendor/lib64/` stays unmasked. `ThreeSixtyRA` did **not** cause `glink_channel_migration.c:678` or the bootloops.

---

## 4. KernelSU Safe Mode, Module Recovery & S23 Device Hazards

### 4.1 Hardware Entry Into KernelSU Safe Mode

Evolution X Recovery does not decrypt `/data` for ADB. During a boot-animation loop (when `adbd` is already live if `adb_keys` + `persist.sys.usb.config=adb` are set) or when stuck in module bootloop:
1. Force-reboot by holding **`Volume Down + Power`** (~7 s) until the screen cuts out.
2. Immediately at the Samsung splash / early boot animation, press **`Volume Down` repeatedly (5–10 quick taps)**.
3. KernelSU Next enters **Safe Mode**, temporarily disabling all modules and `service.d` scripts while keeping `su` root and ADB active without wiping data.

### 4.2 `NoMount` Auto-Bootloop Disable Trap

`/data/adb/modules/nomount/common.sh:72-78` (`bootloop_check()`) automatically creates `/data/adb/nomount/disable` after failed boots, causing `post-fs-data.sh` and `metamount.sh` to `exit 0` and skip all module `system/` mounts (which silently drops `microg_installer_revived_again` `GsfProxy.apk`, overlays, and `acc/system/bin` on the next normal boot). Before rebooting back into normal mode after recovery:
```sh
su -c 'rm -f /data/adb/nomount/disable /data/adb/nomount/.booting'
```

### 4.3 Turnip Uninstall, Shader Cache Purge & Targeted Fixes (`su`)

```sh
# 1. Disable or properly uninstall a broken KernelSU module
su -c 'touch /data/adb/modules/<module_id>/disable'
su -c 'ksud module uninstall <module_id>'

# 2. Safe system GPU shader purge (explicitly preserves com.nvidia.thekla.witness mesa_shader_cache)
su -c 'rm -rf /data/adb/modules/turnip-mesa /data/adb/turnip'
su -c 'find /data/user /data/user_de /data/data -maxdepth 4 \( -iname "*shader*" -o -iname "*graphitecache*" -o -iname "*gpucache*" -o -iname "DawnGraphiteCache" \) -not -path "*com.nvidia.thekla.witness*" -exec rm -rf {} +'

# 3. Restore Power Menu if overridden by package="root" (id=1386, value=2 -> 1)
su -c 'settings put global power_button_long_press 1'   # or: settings delete global power_button_long_press

# 4. Fix USB Debugging turning OFF on reboot (tradeinmode.rc:7 stops adbd when =-1)
su -c 'setprop persist.adb.tradeinmode ""; setprop persist.sys.usb.config adb'
```

### 4.4 Additional Verified S23 Hazards Observed in `afdce813`

- **`/dev/null` unlinked by `vddropbear -P /dev/null`:** Passing `-P /dev/null` as a PID file caused `vddropbear` to unlink `/dev/null` on exit, triggering a `zygote64` USAP crash-loop (`Failed to open /dev/null: Permission denied`, `tombstone_30`, `+110 audit_lost/s`, `89.6°C`). Fix atomically without breaking processes:
  ```sh
  mknod -m 0666 /dev/null.new c 1 3 && chown root:root /dev/null.new && chcon u:object_r:null_device:s0 /dev/null.new && mv -f /dev/null.new /dev/null
  ```
- **GoRhanHee `cpufreq_walt_get_adaptive_freq` panic:** Keep cpufreq governors on `walt`; writing arbitrary cpufreq sysfs values on GoRhanHee `5.15.220` can trigger a NULL dereference panic.
- **`sys.usb.controller` = `dummy_udc.0`:** Because `dummy_hcd` is enabled in kernel config, `sys.usb.controller` resolves to `dummy_udc.0` while real hardware USB gadget binds `/config/usb_gadget/g1/UDC` -> `vendor.usb.controller` (`a600000.dwc3`).
- **`frida_memfd_policy`:** Created locally `2026-10-17` for Frida 17.7.3 debugging; contains global `allow domain domain process execmem` SELinux relaxation — keep disabled when not actively instrumenting.
- **DroidSpaces `rea24.sh` / `rea-perf.sh` & `rea-adb.sh`:** `rea24.sh` polled `droidspaces` every 2 s (heavy SELinux audit spam), `rea-perf.sh on` force-stopped background apps and forced `vm.swappiness=10`, and `rea-rea.sh` vs `99-rea-adb.sh` both restarted `adbd` 65 ms apart at `t=8s`, putting `adbd` into `FUNCTIONFS_BIND` retry loops. Reset/removed during `2026-11-28` cleanup.

---

## 5. Early Witness Port Milestones & Hermes Scratch Pruning Forensics

### 5.1 Hermes Sessions Audited

- **`local-c086414c85bb%` (`local-c086414c85bbd7`, 2026-11-10 to 2026-11-14):** Early port milestone tracking `w59` -> `w212`:
  - Stubbed `libnvsi.so` (`76,377 B` -> `6,544 B`, [src/nvsi_stub.c](../src/nvsi_stub.c)) and `libcutils.so`, built `libEGX.so` / `libGLESvX.so` shims, bypassed Google Play LicenseChecker hang on `TheWitnessDownloaderActivity` by launching `TheWitnessNativeActivity` directly.
  - Replaced Mesa 23.0.4 AAR (`Swung0x48/mesa` `9ea0decb31`) with Mesa 25.0.7 (`LXK-98/zalith-voxy` `prebuilt-libs`, `kopper-zink-arm64-v8a.tar.gz`), patched `Sound_Handler::count_buffered_bytes` (`0x2bf9b4`, OpenSL `SL_RESULT_PARAMETER_INVALID` error path), clamped `glGetIntegerv(0x87FB)` from 8.4 GB -> 1.5 GB, and fixed hook trampoline bugs (mutex guard against dual-thread hooking causing `__emutls_get_address` `NULL+0x10` faults; removing trampolines over PC-relative `adrp` instructions such as `are_async_operations_enabled`).
  - Solved `Names_Pool<512,32768>` `0x7fff` exhaustion at 41,985 objects (raising the bound broke the fixed-capacity pool at 37 lines, while `frame_marker()` pacing + `warmup_data` 3,144-pose throttling stabilized rendering; see [DIAGNOSIS_AND_FIX.md](../DIAGNOSIS_AND_FIX.md)).
  - Rebuilt/unbundled `main.60` OBB ([ROOT_CAUSE_2026-11-14.md](../ROOT_CAUSE_2026-11-14.md), [src/build_clean_obb.py](../src/build_clean_obb.py)): `main.60.com.nvidia.thekla.witness.obb` shipped 5 `.pkg` archives (`globals_0`, `shaders_0`, `save_common_0/1`, `save_shared_0`) alongside flat root assets + 215/241 `save_*_0.pkg_asset_list.raw` indexes whose `.pkg` payloads were omitted; unbundling cut missing asset errors from `717` to `0`, reaching full 3D corridor + panel rendering (`w212`, Nov 13).
  - **2026-11-14 NVSI frame-by-frame RE (`local-c086414c85bbd7`):** Disassembly of `update_camera()` (`0x2a5438`–`0x2a55ac`) showed `nvsiLock` -> `nvsiCheckStatus` -> `nvsiGetSharedSegment` -> `nvsiRunSnippet` runs **every frame**, writing `0` to `[player + 0x3c8]` when unlicensed (`nvsi_stub.c` returning `0`), which swaps 512x512 puzzle panel textures (`tex=134..160`) to 64x64 noise (`tex=104`), early-returns UI hint functions (`0x27943c`, `0x2a0a5c`), and is also queried in `save_campaign`/`load_campaign` (`0x2266fc`, `0x225c9c`).
- **`local-678c17570767%` (`local-678c175707673c`, 12 msgs):** Investigated community reports/workarounds around SHIELD `nvsi` removal and authored the local `witness-android-port` skill.
- **`local-5cf6eca86d40%` (`local-5cf6eca86d40b1`, 2026-11-19):** Consolidated code and docs from `cache\scratch\witness-p0` into `C:\Users\A\Projects\witness-android` (`051204c`, `ab8e932` fixing `_Atomic = NULL` initializers on Clang 17, `3d134ae`), attempting a Windows Mesa 26.3.0 Freedreno/KGSL cross-build ([BUILD_STATUS.md](../BUILD_STATUS.md)).
- **`local-df0bfe020817%` (`local-df0bfe02081763`):** **Out of scope for the Android SHIELD port** — deals exclusively with the **Windows PC Steam version** (`witness64_d3d11.exe` v1.070M, Steam AppID `210970`, `TommoDotCommo/witness-coop` `v0.3.0-beta.1` `dsound.dll` co-op mod, and copying `ar.mo` Arabic localization).

### 5.2 Exact Proof Why `witness-p0` Vanished (`README.md:55` Correction)

> [!CAUTION]
> [README.md](../README.md) (written 2026-11-19) incorrectly stated that *"Hermes auto-prune retention is 90 days, not 24 h; `cache/scratch/witness-p0` is intact"*. That claim confused SQLite session retention (`"retention_days": 90` in `C:\Users\A\AppData\Local\hermes\profiles\re\.auto_prune_estimate.json`, `db_bytes: 156741632`) with filesystem scratch pruning.

Verified directly in Hermes source code (`C:\Users\A\AppData\Local\hermes\installs\2d2fb5af0a51e5e7\environments\687db94ebf584c21b5d4dc9ce6c42630\workspace\hermes_constants.py`, lines 836–840 and 1060–1070):
- `SCRATCH_MAX_IDLE_HOURS = 24` (`_SCRATCH_PRUNE_INTERVAL_SECONDS = 3600`, stamped via `.last_prune`).
- `prune_scratch_dir` deletes any top-level entry in `cache/scratch` with no write inside its subtree for **24 hours**.

Verified directly in `C:\Users\A\AppData\Local\hermes\profiles\re\logs\scratch-prune.log`:
```text
2026-11-11 15:44:01,386 scratch prune: removed 'C:\Users\A\AppData\Local\hermes\profiles\re\cache\scratch\libwitness_android64F.so' (8133528 bytes)
2026-11-12 15:55:14,583 scratch prune: removed 'C:\Users\A\AppData\Local\hermes\profiles\re\cache\scratch\witness.apk' (7864889 bytes)
2026-11-13 16:43:57,777 scratch prune: removed 'C:\Users\A\AppData\Local\hermes\profiles\re\cache\scratch\witness' (200878399 bytes)
2026-11-20 21:50:59,384 scratch prune: removed 'C:\Users\A\AppData\Local\hermes\profiles\re\cache\scratch\witness-p0' (6422308345 bytes)
```
Roughly 25 hours after the Nov 19 consolidation (`local-5cf6eca86d40b1`), Hermes pruned all **6,422,308,345 bytes (~6.42 GB)** of `witness-p0` (leaving `.last_prune` mtime `2026-11-20 21:49:37`). Only what was copied to `C:\Users\A\Projects\witness-android` (or downloaded in `C:\Users\A\Downloads`, or currently installed on the S23 Ultra) survived on Windows.

### 5.3 Workspace Hygiene Rules Going Forward

1. **Never keep durable build state in agent scratch caches:** Do not store source trees, Mesa/Turnip prebuilts, patched/unbundled OBBs, disassembly dumps, or output APKs inside `%LOCALAPPDATA%\hermes\...\cache\scratch\`, `%TEMP%`, or `/tmp`. Keep prebuilts in `C:\Users\A\Projects\witness-android\deps-*\` or external storage, and track source scripts in Git.
2. **Eliminate hardcoded `witness-p0` paths before running Windows scripts:** Note that [src/pack_stack.py](../src/pack_stack.py) and [src/cycle.sh](../src/cycle.sh) still reference the deleted `C:/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0/` path (`P0`). Point `MESA_DIR` / working paths at repo-local directories before invoking them.
3. **Verify clean base APK:** Use the clean SHIELD APK rather than third-party site repacks that bundle adware blobs and re-signed manifests (see [ASSET_MANIFEST.md](ASSET_MANIFEST.md)).
4. **Windows Mesa cross-compile note:** [build.sh](../build.sh) + [BUILD_STATUS.md](../BUILD_STATUS.md) build **Mesa 26.3.0 Freedreno/KGSL**, NOT Mesa 25.0.7 Kopper/Zink (upstream Mesa 26.3 compiles out Kopper on Android; live `w216+` uses `Swung0x48/mesa` `25.0-kopper-android`).

---

## 6. Relevant `C:\Users\A\AI_Brain` Notes Summary

- **`wiki/projects/2026-11-13_witness-antigravity.md` & `Clips/2026-11-14.md`:** Capture the Nov 13–14 engine diagnosis (`Names_Pool<512,32768>` cap, `warmup_data` 3,144 poses, `frame_marker()` pacing, and `update_camera` `nvsi` frame-by-frame check).
- **`wiki/projects/s23-gaming/gpu-emulation.md`:** Documents S23 Ultra Evolution X 16 GPU architecture, Turnip Adreno 740 `TP_UBWC_FLAG_HINT` (`FD_DEV_FEATURES=enable_tp_ubwc_flag_hint=1`), and Windows-on-Android alternatives (GameNative v1.4.0 vs DroidDeck vs Winlator).
- **`wiki/projects/s23-gaming/kernel.md` & `tweaks.md`:** Full sysfs/config audit of GoRhanHee `5.15.220` (`NTSYNC`, `WALT`, `BBRv3`, `zram` 4 GiB, `swappiness=130`, `display-fps` cooling, safe vs unsafe sysfs tunables).
- **`wiki/projects/sony-360ra-camera-hal-crash-s23.md`:** Primary bug report detailing why `ThreeSixtyRA` must place `libupmix-lib.so` under `system/vendor/lib64/hw/`.
- **`wiki/projects/s23-ultra-root-roms-history.md` & `Clips/2026-11-28.md`:** Bootloader `U8` ARB history (`S918BXXS8DYG2`), `0x603` Watchdog analysis, and Nov 28 system diagnostics.
- **`raw/chats/codex/Android_Projects/2026-08-30_ابحث_عن_نقل_The_Witness_للجوال__01a05045-dcb6.md`:** Early pre-port research cataloging NVIDIA's 29-slide GDC 2017 SHIELD engineering talk, `noclip.website`'s open-source The Witness scene loader, and why stock SHIELD APK binaries depend on proprietary NVIDIA GL extensions and `libnvsi`.
