# Mesa aarch64-Android cross-build — status

**Verdict: configure AND compile both succeed.** A real aarch64 Android EGL + gallium
freedreno (KGSL) driver was produced and verified as ELF64 AArch64. Verified by a
clean-room run of `build.sh all` (all build dirs and the dep sysroot deleted first).

| | |
|---|---|
| Mesa | 26.3.0 (branch `26.3`, shallow clone) |
| libdrm | 2.4.134 (`libdrm-2.4.134` tag, freedreno only) |
| zlib | 1.3.1 (cmake, NDK toolchain file) |
| NDK | 26.1.10909125, clang 17.0.2, target `aarch64-linux-android26` |
| Host tools | meson 1.12.1 (venv), ninja 1.13.2, mingw gcc 16.2.0 (native), winflexbison 2.5.25 |
| Clean build | 1214/1214 targets, exit 0, **2m41s** (19:28:06 → 19:30:47), 0 retries |
| Total iteration | ~35 min, dominated by 6 distinct Windows/cross blockers (below) |

## Reproduce

```sh
cd C:/Users/A/Projects/witness-android
sh build.sh all          # zlib -> libdrm -> mesa configure -> compile
# individual steps: sh build.sh [zlib|drm|mesa|libs]
```

Prerequisites already in place: `.venv` (meson + mako/pyyaml), `.tools` (winflexbison),
`mesa/`, `libdrm/` sources. `build.sh` is guarded so `zlib`/`drm` steps are idempotent.

## Configure summary (mesa)

```
platforms        : android          egl      : enabled
gallium-drivers  : freedreno       gles2    : enabled
freedreno-kmds   : kgsl             opengl   : true   (desktop GL)
vulkan-drivers   :                  glx      : disabled
llvm             : disabled         gbm      : disabled
zlib             : enabled          shader-cache : disabled (needs zstd)
```

## Artifacts (all verified `ELF64`, `Machine: AArch64`)

| file | bytes | SONAME |
|---|---:|---|
| `build-mesa/src/gallium/targets/dri/libgallium_dri.so` | 22,038,024 | libgallium_dri.so |
| `build-mesa/src/egl/libEGL.so` | 378,768 | libEGL.so |
| `build-mesa/src/mesa/glapi/es2api/libGLESv2.so` | 88,448 | libGLESv2.so |
| `deps-android-arm64/usr/lib/libz.so` | 341,544 | libz.so |
| `deps-android-arm64/usr/lib/libdrm.so` | 99,960 | libdrm.so |
| `deps-android-arm64/usr/lib/libdrm_freedreno.so` | 39,432 | libdrm_freedreno.so |
| `build-mesa/src/android_stub/libnativewindow.so` | 7,968 | libnativewindow.so |
| `build-mesa/src/android_stub/libhardware.so` | 5,144 | libhardware.so |
| `build-mesa/src/android_stub/libsync.so` | 5,584 | libsync.so |
| `build-mesa/src/android_stub/liblog.so` | 5,344 | liblog.so |

Symbol evidence (not just "it linked"):
- `libEGL.so` exports `eglGetDisplay`, `eglCreateContext`, `eglGetProcAddress`; imports
  `driCreateNewScreen3` / `driCreateContextAttribs` / `driDestroy*` from `libgallium_dri.so`
  (`DT_NEEDED`). Mesa 26.3 links these directly — the old `__driDriverGetExtensions` dlsym
  is gone from the tree (only its version-script stanza remains), so do not look for it.
- `libgallium_dri.so` exports `_mesa_glapi_get_proc_address` and contains desktop-GL stubs
  (`glBegin`, `glVertex3f`, `glMatrixMode`, `glEnd`), the `kgsl` backend string, and 412
  `kgsl|a6xx|fd6` strings.
- `libEGL.so` `DT_NEEDED`: libgallium_dri, libhardware, liblog, libnativewindow, libsync,
  libdrm, libm, libdl, libc. `libgallium_dri.so` also needs **libc++_shared.so**.

## Blockers hit and how they were fixed (all now encoded in build.sh)

1. **`.cmd`/bash NDK wrappers unusable** — meson spawns compilers via CreateProcess, which
   cannot exec a batch or shebang script. Fixed by using `clang.exe --target=aarch64-linux-android26`
   (the driver infers the NDK sysroot from its own path).
2. **meson rejects a `C:/` prefix in cross builds** — used `prefix=/usr` + `--destdir` for
   deps and `sys_root` in the cross file, so pkg-config's `/usr` paths get rewritten.
3. **meson.exe ignores forward-slash PATH entries** — `C:/.../mingw64` style entries are
   skipped, so `flex` and `python3` probes failed even though bash found them. Fixed by
   prepending via `cygpath -w` (backslashes) and exporting `PYTHONPATH`.
4. **`libcutils`/`libhardware` are AOSP-only** — used `-Dandroid-stub=true`, mesa's supported
   "no AOSP tree" mode.
5. **Two genuine mesa 26.3 Windows bugs** (carried as `patches/*.patch`, applied by build.sh):
   - `freedreno/tests/check_xml_includes.awk` compares forward-slash paths but Windows gives
     `FILENAME` with backslashes → every own header reported as a violation.
   - `meson.build` adds `win_flex --wincompat` whenever the **build** machine is Windows; that
     emits `#include <io.h>` into every generated lexer, which cannot compile for Android.
     Patched to key off `host_machine.system()` instead.
6. **zlib is a hard dep** — `freedreno_rd_output.c` calls `gzopen`/`gzwrite` with no
   `HAVE_ZLIB` guard and no declared dep, so `-Dzlib=disabled` fails at link with
   `undefined symbol: gzopen`. Cross-built zlib and enabled it.
7. **win_flex races on its fixed `%TEMP%` output name** under parallel generation and once
   wrote the *program* lexer into `ir3_lexer.c` (79 foreign `_mesa_program_lexer` symbols),
   which ninja then treated as up to date. `build.sh libs` retries: pass 1 parallel, then
   purge generated scanners and run serially.
8. Windows git checks out mesa's symlinks as text files → `android_stub/sync/sync.h`
   contained the string `../android/sync.h`. build.sh materialises it.

## Not verified / must know before shipping

- **Nothing was run on a device.** No claim that `EGL_OPENGL_API` + a 3.2 compatibility
  context actually comes up on Adreno 740 — that needs an on-device test.
- **Do not ship the four `android_stub/*.so` stubs.** They exist only to satisfy the link.
  At runtime the device's `/system/lib64/libhardware.so`, `libsync.so`, `libnativewindow.so`,
  `liblog.so` must satisfy those `DT_NEEDED` entries (same SONAMEs); shipping the stubs would
  shadow the real gralloc/log implementations.
- **`libc++_shared.so` must be shipped** (from
  `$NDK/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so`).
- **No `libGL.so` was built** (that target is gated behind `glx`). Desktop GL is reachable via
  `eglGetProcAddress`/`_mesa_glapi_get_proc_address`, but a game that `dlopen("libGL.so")`
  will not find one. If the game needs that, the next step is a GLX-less GL entry-point shim
  or building `src/gallium/targets/glx` with a fake platform.
- **zink was not enabled**, contrary to the original step list: zink is a Vulkan driver and
  this config builds no Vulkan (`-Dvulkan-drivers=`). Enabling it means also building
  `libvulkan_freedreno.so` and would roughly double the work.
- Shader cache is off (needs zstd) → slower first-run shader compile.
- `platform-sdk-version` is mesa's default (35), so `ANDROID_API_LEVEL=35` defines are used
  while the toolchain targets API 26. Irrelevant with `android-stub`, but relevant if you
  switch to real AOSP gralloc headers.

## Files

- `android-aarch64-cross.txt` — meson cross file (used for libdrm and mesa)
- `build.sh` — `zlib|drm|mesa|libs|all`
- `patches/mesa-windows-awk-path.patch`, `patches/mesa-wincompat-target-only.patch`
- `clean-build.log` — full log of the verified clean-room run
- `mesa/`, `libdrm/`, `zlib/` — sources; `deps-android-arm64/usr` — cross-built dep sysroot
