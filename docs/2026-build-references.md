# 2026 build references — The Witness (SHIELD) on non-NVIDIA Android

Merged from four research passes (2026-11-11). Every line below was read from the source
unless marked UNVERIFIED. Keep this file current; it is the one we code against.

## 0. Decisions that changed

| Old idea | 2026 fact | Decision |
|---|---|---|
| Build Mesa 26.3 from main for newer zink | `egl_dri2.c:561` (main): `kopper = ... && disp->Platform != _EGL_PLATFORM_ANDROID` — kopper is **compiled out for Android**; upstream zink on Android is swrast/pbuffer only, presents nothing. Relnote: "Zink on Android: failed to create dri2 screen" (25.2.8, 26.0.0) | **Never build upstream main.** The fork `Swung0x48/mesa` branch `25.0-kopper-android` (Mesa 25.0.7) stays the base. voxy `findings.md` §5: porting the patches forward died on a fourth patch that "was a whole subsystem. Don't." |
| Swap in a newer prebuilt | Nothing newer than **25.0.7** ships kopper: zalith `kopper-zink26-plugin` = 25.0.7 (name is branding), nerion pins `9ea0decb…` = 25.0.7, Pojav discloses nothing | Stay on 25.0.7 + our shim |
| Tune env vars to fix black | Six variants measured 2026-11-11 (baseline / `FD_GRALLOC_FORCE_LINEAR` / `ZINK_DEBUG=norp` / both / `LIBGL_KOPPER_DISABLE` / `FD_DEV_FEATURES=enable_tp_ubwc_flag_hint`) → all die at ~30 draws, `exit(-1)` | Env is ruled out; the blocker is in the engine's buffer/vertex path |

`LIBGL_KOPPER_DISABLE` is dead on Android (the check is `&& disp->Platform != _EGL_PLATFORM_ANDROID`), which is why variant 5 changed nothing.

## 1. NV_vertex_buffer_unified_memory — the real work

Mesa lists it `n/a` (`docs/features.txt`), so `address = (bufferName << 32) | byteOffset` is **our own encoding**, not parity. Constraints that do bind us: token ≠ 0, stable until delete/respecify, and the low 32 bits must behave as a byte offset because apps do `address + offset` arithmetic.

### 1.1 Entry points and their emulation duty

| Function | Emulation |
|---|---|
| `glEnableClientState(GL_VERTEX_ATTRIB_ARRAY_UNIFIED_NV)` (0x8F1E) / `GL_ELEMENT_ARRAY_UNIFIED_NV` (0x8F1F) | VAO flag; on disable restore classic bindings. Removed from core profile, must export |
| `glBufferAddressRangeNV(pname, index, address, length)` | store `(address,length)` per attrib/UBO index; **no GL call** |
| `glVertexAttribFormatNV(index,size,type,normalized,stride)` | `glVertexAttribFormat(index,size,type,normalized,0)` + stash stride |
| `glVertexAttribIFormatNV(index,size,type,stride)` | `glVertexAttribIFormat(...,0)` + stride |
| `glVertexFormatNV/NormalFormatNV/ColorFormatNV/IndexFormatNV/TexCoordFormatNV/EdgeFlagFormatNV/SecondaryColorFormatNV/FogCoordFormatNV` | legacy aliases onto fixed-function slots |
| `glGetIntegerui64i_vNV(pname,index,out)` | return the stored token / length |
| `NV_uniform_buffer_unified_memory`: same `glBufferAddressRangeNV` with `GL_UNIFORM_BUFFER_ADDRESS_NV` (0x936F) | `glBindBufferRange(GL_UNIFORM_BUFFER, index, buf, off, len)` before draw |

`NV_shader_buffer_load` residency calls (`glMakeNamedBufferResidentNV`, `glIsNamedBufferResidentNV`, `glGetNamedBufferParameterui64vNV(GL_BUFFER_GPU_ADDRESS_NV)`) → residency always TRUE, getter returns the token. `glUniformui64NV` must really upload 64 bits (or split to `uvec2`).

### 1.2 The draw-time sequence that replaces a NV vertex pull

Per enabled attrib `i` with token `A`, stride `s`:

```c
GLuint buf = (GLuint)(A >> 32), off = (GLuint)(A & 0xffffffffu);
glVertexAttribFormat(i, size, type, norm, 0);   // relativeoffset 0
glVertexAttribBinding(i, i);                    // one binding per attrib
glBindVertexBuffer(i, buf, (intptr_t)off, s);   // offset must be >= 0
glVertexBindingDivisor(i, attribDivisor[i]);    // ARB moved divisor to the binding
glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibuf);
glDrawElements(mode, n, type, (void *)ioff);
```

Run it **at draw time**, not when `glBufferAddressRangeNV` arrives (apps set addresses before binding VAO/program). Cache `(buf,off,stride)` per binding.

### 1.3 Reference implementations

- `pelicanmapping/osgearth` @`f861d49`, `src/osgEarth/Chonk.cpp` L2292-2370 — same VAO record drives both the NV and the ARB path.
- `MCRcortex/nvidium` @`6d52e19`, `RenderPipeline.java` L329-334 — canonical enable → `glBufferAddressRangeNV(GL_UNIFORM_BUFFER_ADDRESS_NV,0,addr,size)` → draws → disable.
- `nvpro-pipeline/pipeline` `RenderEngineGLBindlessVAO.cpp` L90-130 — `glVertexAttribFormatNV` then `glBufferAddressRangeNV(..., address+offset, size-offset)`; the address already carries `format.m_offset`.
- Specs: `registry.khronos.org/OpenGL/extensions/` → `NV_vertex_buffer_unified_memory.txt`, `NV_shader_buffer_load.txt`, `NV_uniform_buffer_unified_memory.txt`, `ARB_vertex_attrib_binding.txt`.

### 1.4 What cannot be emulated

`NV_shader_buffer_load`'s GLSL side: pointer types (`uniform vec4 *p; p->x`) and their 64-bit loads. GLSL 4.60 has no pointer construct; `GL_EXT_buffer_reference` is Vulkan/`SPV_EXT_physical_storage_buffer` only. Any shader that pulls vertices through addresses must be hand-rewritten to SSBO/`gl_VertexID` indexing.

## 2. Mesa / driver stack (2026)

- Base: `Swung0x48/mesa` `25.0-kopper-android` — Mesa **25.0.7**. Newest kopper-capable Mesa in existence.
- Cross file: NDK **30.0.14904198**, `aarch64-linux-android30-clang`, `c_ld='lld'`, `llvm-config='/dev/null'`. Do **not** add `-fvisibility=hidden` (breaks `android_stub`).
- Recipe (`LXK-98/zalith-voxy/docs/building.md` L128-180):

```sh
meson setup build-android --cross-file cross-android-aarch64.ini \
  -Dplatforms=android -Dplatform-sdk-version=30 -Dandroid-stub=true \
  -Dxlib-lease=disabled -Degl=enabled -Dgbm=disabled -Dglx=disabled \
  -Dllvm=disabled -Dopengl=true -Dvulkan-drivers= -Dgallium-drivers=zink \
  -Dzstd=disabled -Dglvnd=false -Degl-lib-suffix=_mesa \
  -Dbuildtype=release -Dstrip=true -Db_lto=false
ninja -C build-android src/egl/libEGL_mesa.so src/gallium/targets/dri/libgallium_dri.so
```
Then `patchelf --set-rpath '$ORIGIN'` both, and ship `libcutils.so`, `libglxshim.so`, and a `libhardware.so` stub that returns **-1** (Mesa's own stub returns success with an unset pointer).
- Deltas vs 2025: `meson_options.txt` → `meson.options`; `platform-sdk-version` default 35 (min 25); libdrm still must be built static for the fork.
- Turnip: `-Dvulkan-drivers=freedreno -Dfreedreno-kmds=kgsl -Degl=disabled`; upstream 26.1.6 + gralloc patch ships in the same zalith release.
- `TU_DEBUG` flags documented at `docs.mesa3d.org/envvars.html`; `ZINK_DEBUG=norp` disables renderpass tracking (the `threaded_context_get_renderpass_info` SIGSEGV on this Mesa).

## 3. Toolchain (2026)

| Tool | Status | Use |
|---|---|---|
| NDK r30 `30.0.16248370` | current (2026-09-08) | builds; r28+ emits 16 KB-aligned libs by default |
| ShadowHook v2.0.1 | maintained (push 2026-11-10), MIT | inline hooks (replace hand-rolled B+island) |
| ByteHook v1.1.2 | maintained (2026-06-16), MIT | GOT/PLT hooks, late-loaded libs |
| Dobby | stale (2025-01-26) | only for x86_64 inline |
| And64InlineHook / Substrate | dead | don't |
| LIEF 1.0.0 | active (2026-07-12) | on-disk ELF edits |
| patchelf 0.19.3 | active, but avoid on Android | rewrites segments, can lose 16 KB alignment |
| zipalign / apkanalyzer / llvm-readelf | build-tools 35+ | packaging + alignment proof |

Build/link flags, packaging and verification:

```sh
CFLAGS="-fPIC -O2 -mbranch-protection=standard"
LDFLAGS="-shared -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 -Wl,-z,relro,-z,now"
llvm-readelf -Wl libEGX.so | grep -E 'LOAD|RELRO'    # LOAD align must be 0x4000
zipalign -v -c -P 16 4 app.apk
```

**Repack trap:** any zip pass that re-compresses `lib/*/*.so` destroys page alignment. Store natives uncompressed (`ZIP_STORED`), `zipalign -P 16 4`, sign after aligning. Our `pack_stack.py` currently writes the added libs with `ZIP_DEFLATED` — **fix this**.

Bionic has no lazy binding (`-z now` everywhere), so runtime GOT patching needs `mprotect` over `getpagesize()`-aligned ranges; hook `__loader_android_dlopen_ext` (which takes `caller_addr`) rather than the public thunk.

## 4. Engine facts (The Witness / Thekla)

- Asset container (`widberg/the-witness-research`, `includes/witness_portable.hexpat`): 12-byte header → `u32 AssetType` (0 TEXTURE, 1 LIGHTMAP, 2 BITMAP, 3 SHADER, 4 MESH, 5 RAW, 6 WORLD, 7 GRASS, 8 ANIMATION, 9 PROC_MESH, 0xA PROC_TEXTURE, 0xB SOUND, 0xC LUT), `u16 CompressionMethod` (0 NONE, 1 LZ4), `u16 revision`, `u32 uncompressed_size`.
- Asset list grammar (`ClementSparrow/TheWitnessExplorer`, `read_raw_list.py`): header `int file_type (5|12)`, `int list_content_type` — **3 = shader list, 4 = long/global asset_map, 6 = short/per-package `*_asset_list`, 7 = deps** — `int32 count`. Short item = `byte type, string res_id, short mask, int version`. Long item = `int type, string res_id, string filename, string_list, short mask, short, int 1`. Shader item = `string, int32, int32, int32, short 511, short 4`. Mesh vertex bitmask: pos 0x2/0x4, UV 0x10/0x50, normal 0x1000/0x5000, tangent 0x10000/0x50000, color 0x100000, animation 0x3800000.
- Mesh pattern: `Mesh → num_groups`, `Group → num_geometries`, `Geometry{material_index, flags, stride, num_vertices, num_indices, indices, vertices}`; most meshes have 2 groups (visible + occluder). Strides 8/12/24/36.
- LZ4 payloads are **raw LZ4 blocks** (`witness_lz4d_stream.py`: skip 8 bytes, `u32` out-len, block), not LZ4 frame.
- Lightmaps: PC = **DXT5-RGBM**, mobile re-encoded to **ETC2-RGBM** + per-vertex lightmaps, resolution cut (Castaño, ludicon.com, 2017-10-05). So PC lightmaps are the wrong format and over budget — meshes/textures may substitute after a revision check, lightmaps need transcoding/rebake.
- The engine already had an **OpenGL backend** (HLSLParser + HLSL2GLSL, the-witness.net 2014) — the Android build is a GL target, not a GLES rewrite.

## 5. Prior art (2026-11-11)

No one has run this APK past engine init on a non-NVIDIA GPU. Recorded attempts: r/TheWitness 2018 (opening screen then crash), r/retroid 2025 (Adreno 650, "failed"), r/AndroidGaming (2019, "not possible"), r/OdinHandheld 2024. No port project, patch, or writeup exists; both Witness research repos are PC-only. Nothing to copy.
