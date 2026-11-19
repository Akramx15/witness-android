"""Build a test APK: patched DT_NEEDED (libEGL.so -> libEGX.so) + shim libs.

usage: build_shim_apk.py SRC.apk OUT.apk
Reads libnvsi.so / libEGX.so from the current directory.
"""
import sys, os, zipfile

SRC, OUT = sys.argv[1], sys.argv[2]
WITNESS = "lib/arm64-v8a/libwitness_android64F.so"
NVSI = "lib/arm64-v8a/libnvsi.so"
SHIM_NAME = "libEGX.so"
SHIM_ENTRY = "lib/arm64-v8a/" + SHIM_NAME

zin = zipfile.ZipFile(SRC)
orig = zin.read(WITNESS)

# same-length rename so .dynstr offsets stay valid
assert orig.count(b"libEGL.so\x00") == 1, orig.count(b"libEGL.so\x00")
patched = orig.replace(b"libEGL.so\x00", b"libEGX.so\x00")
assert len(patched) == len(orig)

swaps = {
    WITNESS: patched,
    NVSI: open("libnvsi.so", "rb").read(),
}
adds = {SHIM_ENTRY: open(SHIM_NAME, "rb").read()}

with zipfile.ZipFile(OUT, "w") as zout:
    for info in zin.infolist():
        data = swaps.get(info.filename)
        if data is None:
            data = zin.read(info.filename)
        zi = zipfile.ZipInfo(info.filename, info.date_time)
        zi.compress_type = info.compress_type
        zi.external_attr = info.external_attr
        zout.writestr(zi, data)
        if info.filename == WITNESS:
            for name, d in adds.items():
                zi = zipfile.ZipInfo(name, info.date_time)
                zi.compress_type = zipfile.ZIP_DEFLATED
                zout.writestr(zi, d)

print(f"wrote {OUT} ({os.path.getsize(OUT)} bytes, {len(zin.infolist()) + len(adds)} entries)")
print(f"  {WITNESS} patched: libEGL.so -> libEGX.so")
for k, v in adds.items():
    print(f"  {k} {len(v)} bytes")
zin.close()
