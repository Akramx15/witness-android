#!/usr/bin/env python3
"""Replace lib/arm64-v8a/libnvsi.so inside an APK and optionally add one more .so.

usage: repack.py SRC.apk STUB.so OUT.apk [EXTRA.so]

Rewrites every entry in original order with its original compression method
(STORED stays STORED, DEFLATED stays DEFLATED) and changes nothing else in the
archive; signature files are left for apksigner to strip and re-create.
stdlib only.
"""
import hashlib
import os
import shutil
import sys
import tempfile
import zipfile

TARGET = "lib/arm64-v8a/libnvsi.so"
LIBDIR = "lib/arm64-v8a/"


def die(msg):
    sys.exit("repack: " + msg)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read(path):
    with open(path, "rb") as f:
        return f.read()


def main():
    if len(sys.argv) not in (4, 5):
        die("usage: repack.py SRC.apk STUB.so OUT.apk [EXTRA.so]")
    src, stub, out = sys.argv[1:4]
    extra = sys.argv[4] if len(sys.argv) == 5 else None

    for p in [p for p in (src, stub, extra) if p]:
        if not os.path.isfile(p):
            die("missing input: " + p)
    if not stub.lower().endswith(".so"):
        die("not a .so: " + stub)
    if extra and not extra.lower().endswith(".so"):
        die("not a .so: " + extra)

    stub_data = read(stub)
    extra_name = LIBDIR + os.path.basename(extra) if extra else None
    extra_data = read(extra) if extra else None

    tmpdir = tempfile.mkdtemp(prefix="repack-")
    partial = out + ".part"
    try:
        work = os.path.join(tmpdir, "in.apk")
        shutil.copyfile(src, work)  # original is never opened for writing

        with zipfile.ZipFile(work) as zin:
            infos = zin.infolist()
            names = [i.filename for i in infos]
            if TARGET not in names:
                die("entry not found: " + TARGET)
            if extra_name and extra_name in names:
                die("entry already exists: " + extra_name)

            with zipfile.ZipFile(partial, "w") as zout:
                for info in infos:
                    zout.writestr(info, stub_data if info.filename == TARGET else zin.read(info))
                if extra_name:
                    zi = zipfile.ZipInfo(extra_name, infos[0].date_time)
                    zi.compress_type = zipfile.ZIP_DEFLATED
                    zi.external_attr = 0o100644 << 16
                    zout.writestr(zi, extra_data)

        want = names + ([extra_name] if extra_name else [])
        with zipfile.ZipFile(partial) as z:
            got = z.namelist()
            if got != want:
                die("entry order/count changed")
            if [i.compress_type for i in z.infolist()] != [i.compress_type for i in infos] + \
                    ([zipfile.ZIP_DEFLATED] if extra_name else []):
                die("compression method changed")
            if z.read(TARGET) != stub_data:
                die("target bytes not written")
        os.replace(partial, out)
    finally:
        if os.path.exists(partial):
            os.remove(partial)
        shutil.rmtree(tmpdir, ignore_errors=True)

    print(f"wrote {out} ({os.path.getsize(out)} bytes, {len(want)} entries)")
    print(f"  {TARGET} sha256={sha(stub_data)}")
    if extra_name:
        print(f"  {extra_name} sha256={sha(extra_data)}")
    print("  signatures untouched (re-sign required)")


if __name__ == "__main__":
    main()
