# Change audit — The Witness (`com.nvidia.thekla.witness`)

Baseline: stock APK `sha256 1df5611f…f0f3`, 327 entries, 3 native libs, `AndroidManifest.xml` `d03b46ef…`, 6 532 B.
Audited artifact: `out/w127-signed.apk`, 335 entries. Every claim below was read from the binaries and scripts; nothing is inferred from logs.

## 1. APK-level changes

**B-1 `libEGL.so` → `libEGX.so`** — `libwitness_android64F.so` @ `0xde156` (`.dynstr`, DT_NEEDED #1), one byte `4C`→`58`. Routes the engine's EGL into our shim; Android owns the `libEGL.so` soname.
**B-2 `libGLESv3.so` → `libGLESvX.so`** — @ `0xde163` (`.dynstr`, DT_NEEDED #2), `33`→`58`.
**B-3 `/system/lib64/libGLESv3.so` → …`libGLESvX.so`** — @ `0x640e66` (`.rodata`). Not intentional: `pack_stack.py:37` replaces every occurrence in the file, and this second one is an absolute path the engine can `dlopen`.
Those 3 bytes are the *entire* binary delta — the patch is length-preserving, so every other ELF offset stays valid.

**F-1 `libnvsi.so` replaced** — 76 377 B NVIDIA DRM/licensing lib → 6 544 B stub (`nvsi_stub.c`); all 11 symbols return 0, `nvsiGetSharedSegment` returns a zeroed 256 KiB BSS buffer.
**F-2 eight libs added**: libEGX 77 352, libGLESvX 65 656, libEGL_mesa 302 520, libgallium_dri 12 506 640, libzink_dri 12 506 640 (**byte-identical duplicate of the previous entry**), libglapi 404 344, libglxshim 261 600, libcutils 6 840.
**S-1 re-signed**: v1 `WITNESST.SF/.RSA`, v3 `CN=Witness Test` (`tools/keys/witnesstest.keystore`, pass `android`). **S-2** `zipalign -p 4`.

Unchanged: manifest (byte-identical), dex, assets, package id, versionCode 62, min/target SDK 23.

## 2. Runtime behaviour (`libEGX.so`, `libGLESvX.so`)

**Env**, set at the first EGL call, all with overwrite: `LIBGL_DRIVERS_PATH`, `MESA_LOADER_DRIVER_OVERRIDE=zink`, `MESA_DEBUG=1`, `LIBGL_DEBUG=verbose`, `GALLIUM_DRIVER=zink`, `VK_ICD_FILENAMES=<app>/files/witness_icd.json` (file rewritten every launch), `VK_LOADER_DEBUG=all`.
**Interposed**: 17 `egl*`; `eglGetProcAddress` (redirects every GL name to libGLESvX, retries `*NV`→`*ARB`, returns NULL for `NV_command_list`, fabricates stubs for anything unresolved); `open` + 5 `AAsset*` (io_probe2 block, 813-852).
**Code patches**: `patch_hook()` — mprotect text RWX, relocate the first instruction, write a 4-byte `B`; `force_signin_branch()` — NOP `bl getSignedInState` at `pt_app_initial_load+0xB0`, force `b +0xc88` at `+0xB4`; `use_only_bundled_assets = 1`; `getSignedInState()` → 1.
**GL rewrites**: `glShaderSource` NV→ARB bindless + `#extension` hoist; `glDrawBuffers` remap/skip; 117 typed forwarders with logging.
**Active diagnostics**: SIGSEGV/ABRT/BUS handler → log → `_exit(139)`; launch gate polling a `GATE` file for up to 60 s; red clear + readback at swap #120/#140/#300.
**Disabled / dead**: catalogue hooks (`if (0 && !qdone)`), `install_pkg_hook`, `install_asset_hook`, `driver_hooks`, `pack_stack.py`'s vulkan rename (`if False`).

## 3. Risks, ranked

1. **Critical — blind fixed-offset patch.** `unsigned char *at = base + 0xB4;` … `*(uint32_t *)at = 0x14000322u;` — no check that the original instruction is still `cbnz`. Any rebuild of the engine branches into garbage. Same block NOPs a live `bl`.
2. **Critical — one-instruction trampoline.** `((uint32_t *)tr)[0] = insn;` copies exactly one instruction; a PC-relative first insn (`adrp`, literal `ldr`, `b`) executes at the wrong address. Leaves engine text permanently `PROT_WRITE|PROT_EXEC`.
3. **High — `open()` interposition.** `if (!x_open) x_open = …real_from("libc.so","open"…)` and `real_from` calls `dlopen`: the first `open` re-enters the loader with `x_open` still NULL (recursion/deadlock if the linker routes through `open`). Applies to every library in the global group, not just the engine.
4. **High — crash handler seizes signals.** `sigaction(SIGSEGV, &sa, NULL)` without saving the previous handler, `_exit(139)` inside it: debuggerd never writes a tombstone, and `__android_log_print` is not async-signal-safe.
5. **High — sign-in bypass.** `return 1;` unconditional plus the branch patch disables Play/licence state machine checks; entitlement/save paths then run with no account to validate against.
6. **High — shader rewrite is global.** `#extension GL_NV_gpu_shader5` becomes `ARB_bindless_texture : require`; if Mesa does not expose it for that stage the shader fails to compile. `hoist_extensions` also renumbers lines, so compile-error line numbers lie.
7. **Medium — process-global env.** `setenv(k,v,1)`: `MESA_DEBUG=1` turns on Mesa error checks everywhere, `VK_LOADER_DEBUG=all` floods logcat, and `VK_ICD_FILENAMES` points at `libvulkan_freedreno.so`, which this APK does not ship — a dead ICD path left in the environment.
8. **Medium — non-NULL stubs.** `r = …stubs[i];` makes the engine's "supported?" probe answer yes for all 32; the 33rd distinct miss reuses `stub_31` and logs the wrong name.
9. **Medium — `.rodata` rewrite (B-3).** `dlopen("/system/lib64/libGLESvX.so")` can only fail; if that was the engine's fallback loader, it is now silently broken.
10. **Medium — red clear at swap 120** destroys a frame and forces a GPU sync (`glReadPixels`).
11. **Medium — `glDrawBuffers` early return** on the default FBO (`if (fbo == 0) return;`) drops legitimate calls.
12. **Low** — gate stalls launch 60 s if `…/files/GATE` survives; test-key signature cannot update over the Play install and `adb uninstall` wipes saves; 12.5 MB duplicate lib.

## 4. Layout and manifest

```
witness-android/
  CHANGES.json            # generated manifest (33 entries)
  docs/CHANGE-AUDIT.md
  stock/                  # untouched APK + sha256, never written
  src/
    shim/egl_mesa_shim.c
    shim/io_probe.inc     # split out, off by default
    gl/libGLESvX.c        # generated, do not edit
    stubs/{cutils,nvsi,hw}.c  vulkan_adapter.c
  gen/gen_gl_typed.py
  tools/{pack_stack.py,sign.sh,gen_changes.py}
  build/{out,logs}/       # tagged, pruned
```

Each entry: `id, layer, target, kind, status, location{file_offset|source_line, section, symbol}, before, after, purpose, revert{command, restore, verify}, risk, evidence`. `index.by_status` / `by_risk` make "what is live right now" a lookup. All 15 runnable `revert.command`s were executed against a sandbox copy and return 0; the three byte reverts round-trip to the stock `sha256`.

Skipped: no decompilation of dex/assets (manifest proves untouched); reverted state was not rebuilt into an APK, only the file-level reverts were exercised.
