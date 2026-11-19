"""Build the Mesa-in-APK test build.

- renames Mesa's libEGL/libGLESv2 to libEGX/libGLESvX (Android reserves the real names)
- patches libwitness_android64F.so DT_NEEDED to point at those names
- ships the gallium driver + drm + zlib + libc++_shared + the nvsi stub

usage: python3 build_mesa_apk.py <src.apk> <out.apk>
"""
import sys, os, zipfile

SRC, OUT = sys.argv[1], sys.argv[2]
ROOT = "C:/Users/A/Projects/witness-android"
LIB = "lib/arm64-v8a/"
WITNESS = LIB + "libwitness_android64F.so"

RENAMES = [  # (source .so, shipped name, old soname, new soname)
    (ROOT + "/build-mesa/src/egl/libEGL.so", "libEGX.so", b"libEGL.so", b"libEGX.so"),
    (ROOT + "/build-mesa/src/mesa/glapi/es2api/libGLESv2.so", "libGLESvX.so",
     b"libGLESv2.so", b"libGLESvX.so"),
]
SHIP = [  # plain copies
    (ROOT + "/build-mesa/src/gallium/targets/dri/libgallium_dri.so", "libgallium_dri.so"),
    (ROOT + "/build-drm/libdrm.so", "libdrm.so"),
    (ROOT + "/build-drm/freedreno/libdrm_freedreno.so", "libdrm_freedreno.so"),
    (ROOT + "/build-zlib/libz.so", "libz.so"),
    ("C:/Users/A/AppData/Local/Android/Sdk/ndk/26.1.10909125/toolchains/llvm/prebuilt/"
     "windows-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so", "libc++_shared.so"),
    ("libhardware.so", "libhardware.so"),  # real /system/lib64 copy: app namespaces can't see it
    ("libnvsi.so", "libnvsi.so"),  # stub from the cwd
]


def patch_soname(blob, old, new):
    assert len(old) == len(new)
    pat = old + b"\0"
    assert blob.count(pat) >= 1, (old, blob.count(pat))
    return blob.replace(pat, new + b"\0")


extras = {}
for src, name, old, new in RENAMES:
    blob = open(src, "rb").read()
    blob = patch_soname(blob, old, new)
    extras[LIB + name] = blob
    print(f"  {name} <- {os.path.basename(src)} ({len(blob)} bytes, soname {new.decode()})")

for src, name in SHIP:
    extras[LIB + name] = open(src, "rb").read()
    print(f"  {name} ({os.path.getsize(src)} bytes)")

zin = zipfile.ZipFile(SRC)
orig = zin.read(WITNESS)
patched = orig
for old, new in ((b"libEGL.so", b"libEGX.so"), (b"libGLESv3.so", b"libGLESvX.so")):
    pat = old + b"\0"
    assert patched.count(pat) >= 1, (old, patched.count(pat))
    patched = patched.replace(pat, new + b"\0")
assert len(patched) == len(orig)

swaps = {WITNESS: patched}

with zipfile.ZipFile(OUT, "w") as zout:
    written = set()

    def emit(name, blob, like):
        if name in written:
            return
        written.add(name)
        zi = zipfile.ZipInfo(name, like.date_time)
        zi.compress_type = zipfile.ZIP_DEFLATED if (name in extras) else like.compress_type
        zi.external_attr = like.external_attr
        zout.writestr(zi, blob)

    for info in zin.infolist():
        if info.filename in written:     # already emitted with our copy
            continue
        if info.filename in extras:
            extras.pop(info.filename)
            continue
        if info.filename == WITNESS:
            emit(WITNESS, patched, info)
            for name, blob in list(extras.items()):
                emit(name, blob, info)
                extras.pop(name)
            continue
        emit(info.filename, zin.read(info.filename), info)

    for name, blob in list(extras.items()):  # anything left
        zi = zipfile.ZipInfo(name, (2017, 5, 7, 0, 0, 0))
        zi.compress_type = zipfile.ZIP_DEFLATED
        zout.writestr(zi, blob)
        extras.pop(name)

print(f"wrote {OUT} ({os.path.getsize(OUT)} bytes)")
zin.close()
