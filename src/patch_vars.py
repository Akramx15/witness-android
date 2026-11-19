"""Rewrite assets/data/android.variables inside a built APK with tighter load distances.

The Shield_ATV profile ships cluster_distance 64 / lod_distance 48, which makes the engine keep
the whole visible world resident (285k scudo allocations, 28 GB VM, 14 GB swap on a 12 GB phone).
Shrinking the distances cuts what is ever loaded.

usage: python3 patch_vars.py IN.apk OUT.apk
"""
import re
import shutil
import sys
import zipfile

SRC, OUT = sys.argv[1], sys.argv[2]
TARGET = "assets/data/android.variables"
REPL = {
    "cluster_distance": "16",
    "lod_distance": "12",
    "detail_fade_begin": "10",
    "detail_fade_end": "20",
    "grass_fade_begin": "8",
    "grass_fade_end": "18",
    "panel_fade_begin": "5.0",
    "panel_fade_end": "10.0",
}

src = zipfile.ZipFile(SRC)
old = src.read(TARGET).decode("latin-1")
new_text = old
for key, val in REPL.items():
    # replace only the value, keep every line ending and comment byte-identical
    new_text, n = re.subn(rf"(?m)^({key})[ \t]+\S+", rf"\1 {val}", new_text)
    if not n:
        print(f"  ! {key} not found")
new = new_text.encode("latin-1")

with zipfile.ZipFile(OUT, "w", allowZip64=True) as out:
    for item in src.infolist():
        data = new if item.filename == TARGET else src.read(item.filename)
        # keep each entry's original storage method and metadata; Android rejects a repacked
        # APK whose native libs/entries changed compression or lost their alignment
        out.writestr(item, data)

print(f"patched {len(REPL)} vars in {TARGET} ({len(old)} -> {len(new)} bytes) -> {OUT}")
