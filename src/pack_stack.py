"""Package the native stack into the Witness APK.

Patches libwitness DT_NEEDED (libEGL.so -> libEGX.so, libGLESv3.so -> libGLESvX.so)
and ships: EGL wrapper, Mesa (kopper/zink), GL forwarders, stubs, Turnip + Vulkan loader.

usage: python3 pack_stack.py SRC.apk OUT.apk [--keep-gles]
"""
import sys, os, zipfile

SRC, OUT = sys.argv[1], sys.argv[2]
LIB = "lib/arm64-v8a/"
WITNESS = LIB + "libwitness_android64F.so"
P0 = "C:/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0/"
LOADER = "C:/Users/A/Projects/witness-android/build-loader/loader/libvulkan.so"
NUL = bytes([0])

MESA = os.environ.get("MESA_DIR") or (P0 + "mesa_aar/arm64/")
_m = lambda n: MESA + n

SHIP = {
    "libEGX.so": P0 + "libEGX.so",
    "libGLESvX.so": P0 + "libGLESvX.so",
    "libEGL_mesa.so": _m("libEGL_mesa.so"),
    "libgallium_dri.so": _m("libgallium_dri.so") if os.path.exists(_m("libgallium_dri.so")) else _m("libzink_dri.so"),
    "libglxshim.so": _m("libglxshim.so"),
    "libcutils.so": _m("libcutils.so") if os.path.exists(_m("libcutils.so")) else P0 + "libcutils.so",
    "libnvsi.so": P0 + "libnvsi.so",
}
for _n in ("libzink_dri.so", "libglapi.so", "libhardware.so"):
    if os.path.exists(_m(_n)):
        SHIP[_n] = _m(_n)

zin = zipfile.ZipFile(SRC)
orig = zin.read(WITNESS)
# replace only the .dynstr entry: a later copy of the name lives in an absolute
# path in .rodata and must stay intact
patched = orig.replace(b"libEGL.so" + NUL, b"libEGX.so" + NUL, 1)
assert len(patched) == len(orig) and patched != orig
if "--keep-gles" not in sys.argv:
    before = patched
    patched = patched.replace(b"libGLESv3.so" + NUL, b"libGLESvX.so" + NUL, 1)
    assert len(patched) == len(orig) and patched != before

# OpenSL rejects the game's buffer (SL_RESULT_PARAMETER_INVALID); the audio error
# path then reaches Sound_Handler::count_buffered_bytes with a garbage handler
# pointer, and `str wzr,[x0,#0x10]` is the SIGSEGV. Drop the store (mov w0,wzr).
SOUND_BUG = bytes.fromhex("1f1000b9" "00008052" "c0035fd6")   # str wzr,[x0,#0x10]; mov w0,#0; ret
SOUND_FIX = bytes.fromhex("e0031f2a" "00008052" "c0035fd6")   # mov w0,wzr; ...
assert patched.count(SOUND_BUG) == 1, patched.count(SOUND_BUG)
patched = patched.replace(SOUND_BUG, SOUND_FIX)
print("  sound-handler null-store removed")

# The async audio thread dereferences the Sound_Handler it was handed (garbage /
# freed pointer once OpenSL refuses the buffer), so make the update a no-op: it
# only refills audio, and silence beats a SIGSEGV while we test rendering.
def _vaddr_to_off(blob, vaddr):
    import struct
    phoff = struct.unpack_from("<Q", blob, 0x20)[0]
    phes, phnum = struct.unpack_from("<HH", blob, 0x36)
    for i in range(phnum):
        o = phoff + i * phes
        if struct.unpack_from("<I", blob, o)[0] != 1:      # PT_LOAD
            continue
        p_off, p_va, _, p_fsz = struct.unpack_from("<QQQQ", blob, o + 8)
        if p_va <= vaddr < p_va + p_fsz:
            return p_off + (vaddr - p_va)
    raise SystemExit("audio vaddr not mapped")

_off = _vaddr_to_off(patched, 0x2C5A68)                    # Sound_Player::update_from_async_thread
assert patched[_off:_off + 4] == bytes.fromhex("ff4304d1"), patched[_off:_off + 4].hex()
patched = patched[:_off] + bytes.fromhex("c0035fd6") + patched[_off + 4:]   # ret
print("  audio async-thread disabled")

# generic one-shot binary patch, driven by the loop: PATCH_VADDR=0x... PATCH_BYTES=hex
_pv = os.environ.get("PATCH_VADDR")
if _pv:
    import struct as _st
    _ph = _st.unpack_from("<Q", patched, 0x20)[0]
    _phes, _phnum = _st.unpack_from("<HH", patched, 0x36)
    _va = int(_pv, 16)
    _off = None
    for _i in range(_phnum):
        _o = _ph + _i * _phes
        if _st.unpack_from("<I", patched, _o)[0] != 1:
            continue
        _po, _pva, _, _pf = _st.unpack_from("<QQQQ", patched, _o + 8)
        if _pva <= _va < _pva + _pf:
            _off = _po + (_va - _pva); break
    if _off is None:
        raise SystemExit(f"PATCH_VADDR {_pv} not mapped")
    _nb = bytes.fromhex(os.environ.get("PATCH_BYTES", ""))
    print(f"  patch {_pv}: {patched[_off:_off+len(_nb)].hex()} -> {_nb.hex()}")
    patched = patched[:_off] + _nb + patched[_off + len(_nb):]


def _apply_patch(blob, vaddr, nb):
    import struct as _st
    _ph = _st.unpack_from("<Q", blob, 0x20)[0]
    _phes, _phnum = _st.unpack_from("<HH", blob, 0x36)
    _off = None
    for _i in range(_phnum):
        _o = _ph + _i * _phes
        if _st.unpack_from("<I", blob, _o)[0] != 1:
            continue
        _po, _pva, _, _pf = _st.unpack_from("<QQQQ", blob, _o + 8)
        if _pva <= vaddr < _pva + _pf:
            _off = _po + (vaddr - _pva); break
    if _off is None:
        raise SystemExit(f"patch vaddr {vaddr:#x} not mapped")
    print(f"  patch {vaddr:#x}: {blob[_off:_off+len(nb)].hex()} -> {nb.hex()}")
    return blob[:_off] + nb + blob[_off + len(nb):]

for _spec in filter(None, os.environ.get("PATCH_EXTRA", "").split(",")):
    _a, _h = _spec.split(":")
    patched = _apply_patch(patched, int(_a, 16), bytes.fromhex(_h))


if os.environ.get("NOP_EXITS") == "1":
    # every `bl 0x1127b0` is a call into exit(); neutralise all of them so the engine
    # reports the underlying failure instead of dying at the first one.
    import struct as _st
    _ph = _st.unpack_from("<Q", patched, 0x20)[0]
    _phes, _phnum = _st.unpack_from("<HH", patched, 0x36)
    _segs = []
    for _i in range(_phnum):
        _o = _ph + _i * _phes
        if _st.unpack_from("<I", patched, _o)[0] != 1:
            continue
        _po, _pva, _, _pf = _st.unpack_from("<QQQQ", patched, _o + 8)
        _segs.append((_po, _pva, _pf))
    def _f2v(_off):
        for _po, _pva, _pf in _segs:
            if _po <= _off < _po + _pf: return _pva + (_off - _po)
    def _v2f(_va):
        for _po, _pva, _pf in _segs:
            if _pva <= _va < _pva + _pf: return _po + (_va - _pva)
    _n = 0
    for _off in range(0, len(patched) - 4, 4):
        _w = _st.unpack_from("<I", patched, _off)[0]
        if (_w >> 26) != 0x25: continue
        _imm = _w & 0x03ffffff
        if _imm & 0x02000000: _imm -= 0x04000000
        _va = _f2v(_off)
        if _va is None: continue
        if _va + _imm * 4 == 0x1127B0:
            _f = _v2f(_va)
            patched = patched[:_f] + bytes.fromhex("d503201f") + patched[_f+4:]
            _n += 1
    print(f"  NOP_EXITS: neutralised {_n} exit() call sites")

extras = {}
for name, path in SHIP.items():
    blob = open(path, "rb").read()
    # note: libzink_dri.so and libgallium_dri.so are the same bytes under two
    # names because Mesa resolves the SONAME; they must both be present.
    extras[LIB + name] = blob
    print(f"  {name} ({len(blob)} bytes)")

with zipfile.ZipFile(OUT, "w") as zout:
    written = set()

    def emit(name, blob, like):
        if name in written:
            return
        written.add(name)
        zi = zipfile.ZipInfo(name, like.date_time)
        zi.compress_type = zipfile.ZIP_STORED if name in extras else like.compress_type  # page alignment
        zi.external_attr = like.external_attr
        zout.writestr(zi, blob)

    for info in zin.infolist():
        if info.filename in written or info.filename in extras:
            continue
        if info.filename == WITNESS:
            emit(WITNESS, patched, info)
            for name, blob in list(extras.items()):
                emit(name, blob, info)
            continue
        emit(info.filename, zin.read(info.filename), info)

print(f"wrote {OUT} ({os.path.getsize(OUT)} bytes)")
zin.close()
