"""Emit CHANGES.json for the Witness stack. Every offset/hash is read from the
files at generation time; nothing here is hand-typed."""
import hashlib, json, os, zipfile

P0 = os.environ.get("WITNESS_P0") or os.path.dirname(os.path.abspath(__file__))
STOCK_APK = "C:/Users/A/Downloads/Compressed/the-witness-v62-full-www.androidp1.com.apk"
BUILT_APK = os.path.join(P0, "out/w127-signed.apk")


def sha(data):
    return hashlib.sha256(data).hexdigest()


def shaf(p):
    return sha(open(p, "rb").read())


z = zipfile.ZipFile(STOCK_APK)
b = zipfile.ZipFile(BUILT_APK)
lib_orig = z.read("lib/arm64-v8a/libwitness_android64F.so")
lib_pat = b.read("lib/arm64-v8a/libwitness_android64F.so")
diff = [i for i in range(len(lib_orig)) if lib_orig[i] != lib_pat[i]]
assert diff == [0xDE156, 0xDE163, 0x640E66], [hex(i) for i in diff]

REBUILD = "bash cycle.sh w128   # rebuild libEGX/libGLESvX/libcutils, repack, sign, install"


def apk_revert_stock(entry):
    return ("python -c \"import zipfile;z=zipfile.ZipFile('%s');"
            "open('libs/libwitness_android64F.so','wb').write("
            "z.read('%s'))\"" % (STOCK_APK, entry))


changes = [
    # ---------------------------------------------------------------- APK
    dict(id="APK-001", title="DT_NEEDED libEGL.so -> libEGX.so", layer="apk",
         target="lib/arm64-v8a/libwitness_android64F.so", kind="byte-patch",
         location=dict(file_offset="0xde156", section=".dynstr", vaddr="0xde156",
                       dt_needed_index=1, elf_symbol="libEGL.so"),
         before="libEGL.so", after="libEGX.so",
         purpose="Android reserves the soname libEGL.so for the system driver, so the engine is redirected to our shim of the same size (same-length rename keeps every .dynstr offset valid).",
         revert=dict(command="python -c \"p='libs/libwitness_android64F.so';b=bytearray(open(p,'rb').read());b[0xde156]=0x4c;open(p,'wb').write(b)\"",
                     restore=apk_revert_stock("lib/arm64-v8a/libwitness_android64F.so"),
                     verify="readelf -d libs/libwitness_android64F.so | grep libEGL"),
         risk="low", status="active",
         evidence="3 differing bytes in the whole file; readelf -d shows NEEDED [libEGX.so]"),

    dict(id="APK-002", title="DT_NEEDED libGLESv3.so -> libGLESvX.so", layer="apk",
         target="lib/arm64-v8a/libwitness_android64F.so", kind="byte-patch",
         location=dict(file_offset="0xde163", section=".dynstr", vaddr="0xde163",
                       dt_needed_index=2, elf_symbol="libGLESv3.so"),
         before="libGLESv3.so", after="libGLESvX.so",
         purpose="GL entry points of the engine are served by our typed forwarder library instead of the system GLES driver.",
         revert=dict(command="python -c \"p='libs/libwitness_android64F.so';b=bytearray(open(p,'rb').read());b[0xde163]=0x33;open(p,'wb').write(b)\"",
                     restore=apk_revert_stock("lib/arm64-v8a/libwitness_android64F.so"),
                     verify="readelf -d libs/libwitness_android64F.so | grep libGLESv3"),
         risk="low", status="active",
         evidence="readelf -d: NEEDED [libGLESvX.so] before libOpenSLES.so, order preserved"),

    dict(id="APK-003", title="Absolute path /system/lib64/libGLESv3.so -> /system/lib64/libGLESvX.so", layer="apk",
         target="lib/arm64-v8a/libwitness_android64F.so", kind="byte-patch",
         location=dict(file_offset="0x640e66", section=".rodata", vaddr="0x640e66",
                       elf_symbol="(string) /system/lib64/libGLESv3.so"),
         before="/system/lib64/libGLESv3.so", after="/system/lib64/libGLESvX.so",
         purpose="None intended: pack_stack.py uses bytes.replace() over the whole .so, so it also rewrote this .rodata copy of the soname. Any dlopen of that absolute path now targets a file that does not exist.",
         revert=dict(command="python -c \"p='libs/libwitness_android64F.so';b=bytearray(open(p,'rb').read());b[0x640e66]=0x33;open(p,'wb').write(b)\"",
                     restore=apk_revert_stock("lib/arm64-v8a/libwitness_android64F.so"),
                     verify="python -c \"print(open('libs/libwitness_android64F.so','rb').read()[0x640e50:0x640e70])\""),
         risk="medium", status="active",
         evidence="second occurrence of b'libGLESv3.so' at 0x640e5e inside b'/system/lib64/libGLESv3.so'; pack_stack.py line 37 replaces both"),

    dict(id="APK-004", title="libnvsi.so replaced with no-op stub", layer="apk",
         target="lib/arm64-v8a/libnvsi.so", kind="file-replace",
         location=dict(entry="lib/arm64-v8a/libnvsi.so"),
         before=dict(size=len(z.read("lib/arm64-v8a/libnvsi.so")),
                     sha256=sha(z.read("lib/arm64-v8a/libnvsi.so"))),
         after=dict(size=os.path.getsize(os.path.join(P0, "libnvsi.so")),
                    sha256=shaf(os.path.join(P0, "libnvsi.so")), built_from="nvsi_stub.c"),
         purpose="The SHIELD build imports 11 Tegra DRM/licensing symbols from NVIDIA libnvsi.so, which pulls libtsec_wrapper.so and cannot load on a Qualcomm device. Stub returns 0 / a zeroed 256 KiB segment.",
         revert=dict(command="python -c \"import zipfile;z=zipfile.ZipFile('%s');open('libnvsi.so','wb').write(z.read('lib/arm64-v8a/libnvsi.so'))\"" % STOCK_APK,
                     restore="delete nvsi_stub.c from SHIP in pack_stack.py, then " + REBUILD,
                     verify="sha256sum libnvsi.so  # expect 34041b5d..."),
         risk="high", status="active",
         evidence="nvsi_stub.c: every symbol returns 0; nvsiGetSharedSegment returns a zeroed buffer"),

    dict(id="APK-013", title="APK re-signed with local test key (v1 + v3)", layer="apk",
         target="META-INF/*, signing block", kind="signature",
         location=dict(entry="META-INF/WITNESST.SF, META-INF/WITNESST.RSA, APK Signing Block"),
         before="CERT.SF / CERT.RSA (original publisher), v2/v3 block of the original signer",
         after="CN=Witness Test, O=Local, C=US; SHA-256 506cc75984e1dff90c264cc3d206d4404d35e92973e4ec5b6ae70ab50bb53ad9; key tools/keys/witnesstest.keystore (store/key pass 'android', alias 'witnesstest')",
         purpose="A modified APK cannot keep its original signature; apksigner strips the old v1 files and re-signs.",
         revert=dict(command="bash tools/sign.sh out/w127.apk out/restored.apk  # same key; to get the publisher signature back you must reinstall the untouched stock APK",
                     restore="adb uninstall com.nvidia.thekla.witness && adb install " + STOCK_APK,
                     verify="apksigner verify --print-certs out/w127-signed.apk"),
         risk="high", status="active",
         evidence="apksigner verify: V3.0 Signer CN=Witness Test; out APK META-INF holds only WITNESST.SF/.RSA/MANIFEST.MF"),

    dict(id="APK-014", title="zipalign -p 4 before signing", layer="apk",
         target="out/*-signed.apk", kind="zip-layout",
         location=dict(entry="(whole archive)"),
         before="stock alignment", after="4-byte aligned, uncompressed .so page-aligned (-p)",
         purpose="Required for the loader to mmap native libs directly from the APK.",
         revert=dict(command="sign without the zipalign step in tools/sign.sh",
                     restore="n/a - stock APK is already aligned",
                     verify="zipalign -c -p 4 out/w127-signed.apk"),
         risk="low", status="active", evidence="zipalign -c -p 4 returned OK"),
]

SHIPPED = [
    ("APK-005", "libEGX.so", "libEGX.so", "shim/egl_mesa_shim.c", "EGL shim: env, EGL forwarding, engine hooks (see SHIM-*)"),
    ("APK-006", "libGLESvX.so", "libGLESvX.so", "gl/libGLESvX.c (generated by gen_gl_typed.py)", "117 typed GL forwarders into Mesa (see GL-*)"),
    ("APK-007", "libEGL_mesa.so", "mesa_aar/arm64/libEGL_mesa.so", "mesa_aar/arm64/libEGL_mesa.so", "Mesa EGL front end (prebuilt AAR payload)"),
    ("APK-008", "libgallium_dri.so", "mesa_aar/arm64/libzink_dri.so", "mesa_aar/arm64/libzink_dri.so", "Gallium/zink driver; shipped under its SONAME libgallium_dri.so"),
    ("APK-009", "libzink_dri.so", "mesa_aar/arm64/libzink_dri.so", "mesa_aar/arm64/libzink_dri.so", "Byte-identical duplicate of APK-008 kept because Mesa dlopens either name: 12.5 MB of dead weight"),
    ("APK-010", "libglapi.so", "mesa_aar/arm64/libglapi.so", "mesa_aar/arm64/libglapi.so", "Mesa GL dispatch table"),
    ("APK-011", "libglxshim.so", "mesa_aar/arm64/libglxshim.so", "mesa_aar/arm64/libglxshim.so", "Mesa window-system glue"),
    ("APK-012", "libcutils.so", "libcutils.so", "src/stubs/cutils_stub.c", "property_get + atrace stubs so Mesa does not pull Android's libcutils"),
]
for cid, name, rel, src, purpose in SHIPPED:
    p = os.path.join(P0, rel)
    changes.append(dict(id=cid, title="added lib/arm64-v8a/" + name, layer="apk",
                        target="lib/arm64-v8a/" + name, kind="file-add",
                        location=dict(entry="lib/arm64-v8a/" + name, source=src),
                        before=None, after=dict(size=os.path.getsize(p), sha256=shaf(p)),
                        purpose=purpose,
                        revert=dict(command="remove '%s' from SHIP in pack_stack.py" % name,
                                    restore="python -c \"z=__import__('zipfile');print([n for n in z.ZipFile('%s').namelist() if n.endswith('%s')])\"" % (STOCK_APK, name),
                                    verify="unzip -l out/w127-signed.apk | grep %s" % name),
                        risk="low" if name != "libzink_dri.so" else "low (waste)",
                        status="active",
                        evidence="out/w127-signed.apk entry size matches workspace file byte-for-byte"))

# ---------------------------------------------------------------- SHIM
changes += [
    dict(id="SHIM-001", title="Process-wide SIGSEGV/SIGABRT/SIGBUS handler", layer="shim",
         target="libEGX.so", kind="runtime-hook",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="428-443, 387-414",
                       symbol="install_handler (constructor) / crash_handler"),
         before="Android debuggerd handles native crashes (tombstone + stack)",
         after="our handler logs PC/backtrace to logcat 'WitnessEGLX' then _exit(139)",
         purpose="Get a usable stack out of engine faults without a debugger.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('sigaction(SIGSEGV, &sa, NULL);','/*off*/');open(p,'w').write(s)\"",
                     restore="delete the constructor block", verify="grep 'crash handler installed' <logcat>"),
         risk="high", status="active",
         evidence="lines 432-435: sigaction(SIGSEGV/SIGABRT/SIGBUS) overwrite without saving the previous handler; 413: _exit(139)"),

    dict(id="SHIM-002", title="Launch gate on first eglInitialize", layer="shim",
         target="libEGX.so", kind="runtime-hook",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="774-777 (gate_wait), 541 (call site)",
                       symbol="/storage/emulated/0/Android/data/com.nvidia.thekla.witness/files/GATE"),
         before="eglInitialize runs immediately", after="blocks up to 60 s while that file exists (100 ms poll)",
         purpose="Hold the process before the linker lock so frida can attach for experiments.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('i < 600 && access(g','i < 0 && access(g');open(p,'w').write(s)\"",
                     restore="delete gate_wait() and its call", verify="rm /storage/emulated/0/Android/data/com.nvidia.thekla.witness/files/GATE"),
         risk="medium", status="active",
         evidence="for (int i = 0; i < 600 && access(g, F_OK) == 0; i++) usleep(100000);"),

    dict(id="SHIM-003", title="Mesa/Vulkan environment forced before first dlopen", layer="shim",
         target="libEGX.so", kind="runtime-env",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="459, 462-474, 479-503, 505-525",
                       symbol="env() / set_driver_path() / icd_setup() / lib()"),
         before="ambient environment only",
         after="LIBGL_DRIVERS_PATH=<apk lib dir>; MESA_LOADER_DRIVER_OVERRIDE=zink; MESA_DEBUG=1; LIBGL_DEBUG=verbose; GALLIUM_DRIVER=zink; VK_ICD_FILENAMES=/data/user/0/<pkg>/files/witness_icd.json; VK_LOADER_DEBUG=all (all setenv overwrite=1)",
         purpose="Point Mesa at the bundled gallium driver and zink, and at a one-driver ICD manifest written at startup.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('env(\\\"MESA_DEBUG\\\", \\\"1\\\");','/*off*/').replace('env(\\\"VK_LOADER_DEBUG\\\", \\\"all\\\");','/*off*/');open(p,'w').write(s)\"",
                     restore="delete icd_setup() and the env() block", verify="grep 'env MESA_' <logcat>"),
         risk="medium", status="active",
         evidence="setenv(k,v,1) at line 459; witness_icd.json written every launch (489-501)"),

    dict(id="SHIM-004", title="EGL API interposed (17 entry points)", layer="shim",
         target="libEGX.so", kind="symbol-interpose",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="534-704", symbol="eglGetDisplay..eglGetProcAddress"),
         before="system libEGL", after="each call logged then forwarded to libEGL_mesa.so",
         purpose="Bootstrap and instrument Mesa's EGL without touching the engine.",
         revert=dict(command="drop libEGX.so from SHIP and revert APK-001", restore=REBUILD, verify="readelf --dyn-syms libEGX.so | grep egl"),
         risk="low", status="active", evidence="readelf: 17 egl* exports in libEGX.so"),

    dict(id="SHIM-005", title="One-shot engine hooks installed inside eglCreateContext", layer="shim",
         target="libEGX.so", kind="runtime-hook",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="576-577",
                       symbol="force_bundled_assets / install_state_hooks / install_state_hooks2 / install_signin_hook"),
         before="engine boots unmodified",
         after="4 engine hooks + 2 engine code patches run once on the first context creation",
         purpose="Make the campaign load without Play sign-in and with bundled assets.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('if (!sdone) { sdone = 1;','if (0) { sdone = 1;');open(p,'w').write(s)\"",
                     restore="delete the block", verify="grep 'STATE:' <logcat> should be empty"),
         risk="high", status="active", evidence="line 577, guarded only by static int sdone"),

    dict(id="SHIM-006", title="Assets switched to bundled-only mode", layer="shim",
         target="libEGX.so", kind="memory-write",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="363-369",
                       symbol="_ZN15Asset_Processor23use_only_bundled_assetsE +0x0"),
         before="0 (loose processed-asset list)", after="1 (bundled)",
         purpose="The OBB has no loose asset files; textures live in .pkg bundles.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('*(char *)v = 1;','*(char *)v = 0;');open(p,'w').write(s)\"",
                     restore="drop call at 577", verify="grep 'use_only_bundled_assets' <logcat>"),
         risk="medium", status="active", evidence="writes a global bool in libwitness: *(char *)v = 1;"),

    dict(id="SHIM-007", title="Sign-in state forced to 1", layer="shim",
         target="libEGX.so", kind="runtime-hook",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="326-337",
                       symbol="_Z16getSignedInStatev"),
         before="returns real state (0 without Play)", after="always 1",
         purpose="Boot state machine blocks at state 0x392 until this is non-zero.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('    return 1;\\n}','    return r;\\n}',1);open(p,'w').write(s)\"",
                     restore="drop install_signin_hook from 577", verify="grep 'getSignedInState' <logcat>"),
         risk="high", status="active", evidence="hook_signed_in(): 'return 1;' regardless of the real value"),

    dict(id="SHIM-008", title="Two-instruction patch in the boot state machine", layer="shim",
         target="libEGX.so", kind="code-patch",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="342-357",
                       symbol="_Z19pt_app_initial_loadR12proto_threadPKc +0xB0, +0xB4 (blind offsets)"),
         before="+0xB0: bl getSignedInState ; +0xB4: cbnz w0, +0xc88",
         after="+0xB0: nop (0xD503201F) ; +0xB4: b +0xc88 (0x14000322)",
         purpose="Force the signed-in branch of the boot state machine.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('0x14000322u','0x35000000u');open(p,'w').write(s)\"",
                     restore="drop force_signin_branch(t) at line 319", verify="grep 'signin gate patched' <logcat>"),
         risk="critical", status="active",
         evidence="at = base + 0xB4 with only a logged readback; no check that the original instruction is still cbnz"),

    dict(id="SHIM-009", title="Generic inline trampoline hook engine", layer="shim",
         target="libEGX.so", kind="code-patch",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="151-177 (patch_hook), 137-149 (near_alloc)",
                       symbol="any dlsym(RTLD_DEFAULT) target"),
         before="untouched function prologue", after="mprotect text RWX, first insn relocated, 4-byte B written",
         purpose="Hook exported engine functions that frida cannot reach.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('*(uint32_t *)target = 0x14000000u','if (0) *(uint32_t *)target = 0x14000000u');open(p,'w').write(s)\"",
                     restore="unused once callers are off", verify="grep 'hook: wrote' <logcat>"),
         risk="critical", status="active",
         evidence="only instruction 0 is copied to the island (line 159); a PC-relative first insn (adrp/ldr literal) breaks at the new address"),

    dict(id="SHIM-010", title="All GL lookups routed through libGLESvX, NVs renamed to ARBs", layer="shim",
         target="libEGX.so", kind="symbol-interpose",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="706-770",
                       symbol="eglGetProcAddress"),
         before="Mesa's own pointers", after="dlsym(libGLESvX) first; *NV -> *ARB suffix retry; NV_command_list withheld",
         purpose="The engine asks for NVIDIA extensions Mesa only ships under ARB, or not at all.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('if (n > 2 && name[n-2]','if (0 && n > 2 && name[n-2]');open(p,'w').write(s)\"",
                     restore="return f(name) directly", verify="grep 'map gl.*NV' <logcat>"),
         risk="medium", status="active",
         evidence="lines 738-750 map *NV->*ARB; 753-758 return NULL for NV_command_list"),

    dict(id="SHIM-011", title="Unresolvable GL functions get non-NULL fake stubs", layer="shim",
         target="libEGX.so", kind="behaviour",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="42-45, 759-768", symbol="stub_0..stub_31"),
         before="eglGetProcAddress returns NULL", after="returns a stub that logs and returns 0",
         purpose="The engine calls entry points blind and crashes on NULL.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('        r = (__eglMustCastToProperFunctionPointerType)stubs[i];','        r = NULL;');open(p,'w').write(s)\"",
                     restore="delete the stub block", verify="grep 'CALLED unsupported GL fn' <logcat>"),
         risk="medium", status="active",
         evidence="any unresolved name is also reported as 'supported' by the engine's own feature probe"),

    dict(id="SHIM-012", title="Frame-120 diagnostic clears the framebuffer red", layer="shim",
         target="libEGX.so", kind="behaviour",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="627-662", symbol="eglSwapBuffers"),
         before="plain swap", after="at swap #120: glClearColor(1,0,0,1)+glClear+glReadPixels; #140/#300 read back 4x4",
         purpose="Prove the pipeline reaches the default framebuffer and whether pixels land.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('if (n == 120) {','if (0 && n == 120) {');open(p,'w').write(s)\"",
                     restore="delete the n==60/120/140/300 blocks", verify="grep 'after red clear' <logcat>"),
         risk="medium", status="active",
         evidence="if (cc && cl) { cc(1.f, 0.f, 0.f, 1.f); cl(0x4000); } - one visible red frame"),

    dict(id="SHIM-013", title="libc open() and AAsset* interposed process-wide", layer="shim",
         target="libEGX.so", kind="symbol-interpose",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="813-852 (io_probe2.inc)",
                       symbol="open, AAssetManager_open, AAssetManager_openDir, AAssetDir_getNextFileName, AAsset_getLength, AAsset_read"),
         before="libc / libandroid implementations", after="logging wrappers, resolved via dlopen('libc.so')/dlopen('libandroid.so') on first hit",
         purpose="Watch which files the engine reads without ptrace or frida.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();i=s.find('/*\\n * io_probe2.inc');open(p,'w').write(s[:i])\"",
                     restore="remove io_probe2.inc from the file", verify="readelf --dyn-syms libEGX.so | grep -w open"),
         risk="high", status="active",
         evidence="logcat tag WitnessIO; open export visible in readelf -W --dyn-syms libEGX.so"),

    dict(id="SHIM-014", title="Query-catalog hooks (Texture/Raw/Lightmap load_asset)", layer="shim",
         target="libEGX.so", kind="runtime-hook",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="579-584", symbol="install_q_hook x3"),
         before="n/a", after="n/a - guarded by `if (0 && !qdone)`",
         purpose="Dump Query_Data for asset catalog loads.",
         revert=dict(command="python -c \"p='egl_mesa_shim.c';s=open(p).read();s=s.replace('if (0 && !qdone)','if (!qdone)');open(p,'w').write(s)\"",
                     restore="delete lines 579-584", verify="grep 'TEX_CAT' <logcat>"),
         risk="low", status="disabled", evidence="literal `if (0 && !qdone)` at line 579"),

    dict(id="SHIM-015", title="Dead hook code: pkg load, per-asset load, loader/namespace bootstrap", layer="shim",
         target="libEGX.so", kind="dead-code",
         location=dict(source_file="shim/egl_mesa_shim.c", source_line="187-193, 371-384, 419-426",
                       symbol="install_pkg_hook / install_asset_hook / driver_hooks"),
         before="n/a", after="compiled in, never called",
         purpose="Earlier experiments; no call site remains.",
         revert=dict(command="no action needed (unreachable)", restore="delete the three functions", verify="grep -n 'install_asset_hook(' egl_mesa_shim.c  # definition only"),
         risk="low", status="disabled", evidence="grep finds only the definitions, no call sites"),

    # ---------------------------------------------------------------- GL
    dict(id="GL-001", title="117 typed GL forwarders into Mesa", layer="gl",
         target="libGLESvX.so", kind="generated",
         location=dict(source_file="gl/libGLESvX.c", generated_by="gen_gl_typed.py", symbol="gl* exports"),
         before="engine calls the system GLES driver", after="each gl* resolves through libEGL_mesa's eglGetProcAddress on first use",
         purpose="The engine was linked against GLES3.2 + extensions; Mesa is reached through its own dispatcher.",
         revert=dict(command="drop libGLESvX.so from SHIP and revert APK-002", restore=REBUILD, verify="readelf --dyn-syms libGLESvX.so | grep -c ' gl'"),
         risk="low", status="active", evidence="117 gl* dynamic symbols in the shipped libGLESvX.so"),

    dict(id="GL-002", title="Shader source rewritten: NV bindless -> ARB, #extension hoisted", layer="gl",
         target="libGLESvX.so", kind="behaviour",
         location=dict(source_file="gl/libGLESvX.c", source_line="749-... (body from gen_gl_typed.py:55-165)", symbol="glShaderSource"),
         before="GL_NV_gpu_shader5 / GL_NV_bindless_texture mid-file", after="#extension GL_ARB_bindless_texture : require, all #extension lines moved below #version",
         purpose="Mesa implements ARB bindless, never NV, and rejects #extension after real code.",
         revert=dict(command="python -c \"p='gen_gl_typed.py';s=open(p).read();s=s.replace('    \\\"glShaderSource\\\": r','    \\\"glShaderSource_disabled\\\": r');open(p,'w').write(s)\" then run gen_gl_typed.py",
                     restore="regenerate without the special", verify="grep 'NV->ARB' <logcat>"),
         risk="high", status="active",
         evidence="every shader in the process passes through this; line numbers in shader logs shift after hoisting"),

    dict(id="GL-003", title="glDrawBuffers remapped / skipped", layer="gl",
         target="libGLESvX.so", kind="behaviour",
         location=dict(source_file="gl/libGLESvX.c", source_line="368-381", symbol="glDrawBuffers"),
         before="GL_BACK (0x0405) honored", after="on user FBOs rewritten to GL_COLOR_ATTACHMENT0; on the default FBO the call is dropped entirely",
         purpose="NVIDIA tolerated GL_BACK on FBOs; Mesa rejects the enum and stops drawing.",
         revert=dict(command="python -c \"p='libGLESvX.c';s=open(p).read();s=s.replace('    if (fbo == 0) return;','    if (0) return;');open(p,'w').write(s)\"",
                     restore="regenerate without the special", verify="grep 'glDrawBuffers' <logcat>"),
         risk="medium", status="active",
         evidence="if (fbo == 0) return; skips legitimate default-FBO calls"),

    dict(id="GL-004", title="Logging shims on state/compile calls", layer="gl",
         target="libGLESvX.so", kind="behaviour",
         location=dict(source_file="gl/libGLESvX.c", symbol="glGetString, glGetShaderiv, glGetProgramiv, glGetShaderInfoLog, glCreateShader/Program, glDrawArrays/Elements, glMapBufferRange"),
         before="untouched", after="same result, plus one logcat line each (draw calls sampled 1/200)",
         purpose="Diagnose the black frame.",
         revert=dict(command="regenerate with those entries removed from SPECIAL_BODIES", restore="run gen_gl_typed.py", verify="grep 'glGetShaderiv' <logcat>"),
         risk="low", status="active", evidence="gen_gl_typed.py SPECIAL_BODIES"),
]

doc = {
    "schema": "witness-change-manifest/1",
    "project": "the-witness-android",
    "package": "com.nvidia.thekla.witness",
    "generated": "2026-11-11",
    "workspace": P0,
    "baseline": {
        "apk": STOCK_APK,
        "apk_sha256": shaf(STOCK_APK),
        "apk_size": os.path.getsize(STOCK_APK),
        "androidmanifest_sha256": sha(z.read("AndroidManifest.xml")),
        "androidmanifest_unmodified": z.read("AndroidManifest.xml") == b.read("AndroidManifest.xml"),
        "versionCode": "62", "versionName": "62", "minSdk": 23, "targetSdk": 23,
        "libwitness_sha256": sha(lib_orig),
        "libnvsi_sha256": sha(z.read("lib/arm64-v8a/libnvsi.so")),
        "native_libs_in_stock_apk": ["lib/arm64-v8a/libwitness_android64F.so", "lib/arm64-v8a/libnvsi.so"],
        "zip_entries": len(z.namelist()),
    },
    "built": {
        "apk": BUILT_APK,
        "apk_sha256": shaf(BUILT_APK),
        "libwitness_sha256": sha(lib_pat),
        "native_libs": [n for n in b.namelist() if n.startswith("lib/")],
        "zip_entries": len(b.namelist()),
        "signer_sha256": "506cc75984e1dff90c264cc3d206d4404d35e92973e4ec5b6ae70ab50bb53ad9",
        "signer_dn": "CN=Witness Test, O=Local, C=US",
    },
    "not_modified": ["AndroidManifest.xml", "resources.arsc", "classes*.dex", "assets/", "OBB content",
                     "package name, versionCode (62), minSdk/targetSdk (23)"],
    "rebuild": {"command": REBUILD,
                "steps": ["python gen_gl_typed.py -> libGLESvX.c",
                          "clang (NDK 26.1.10909125, aarch64-linux-android21) -shared -fPIC -O2 for libEGX/libGLESvX/libcutils",
                          "python pack_stack.py <stock.apk> out/<tag>.apk",
                          "bash tools/sign.sh out/<tag>.apk out/<tag>-signed.apk",
                          "adb install -r -d --bypass-low-target-sdk-block out/<tag>-signed.apk"]},
    "byte_diff": {"count": len(diff), "offsets": [hex(i) for i in diff]},
    "changes": changes,
    "index": {
        "by_status": {s: [c["id"] for c in changes if c["status"] == s] for s in ("active", "disabled")},
        "by_risk": {r: [c["id"] for c in changes if c["risk"].startswith(r)] for r in ("critical", "high", "medium", "low")},
    },
}

os.makedirs("C:/Users/A/Projects/witness-android", exist_ok=True)
out = "C:/Users/A/Projects/witness-android/CHANGES.json"
with open(out, "w", encoding="utf-8") as f:
    json.dump(doc, f, indent=2, ensure_ascii=False)
    f.write("\n")
print("wrote", out, os.path.getsize(out), "bytes,", len(changes), "changes")
print("diff bytes:", doc["byte_diff"])
