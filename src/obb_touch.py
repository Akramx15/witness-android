#!/usr/bin/env python3
"""Which OBB bytes has The Witness actually touched?

The engine mmaps both OBBs read-only (r--s) and reads zip entries straight out of
the mapping, so no file-level hook can see it. Root can read /proc/<pid>/pagemap,
so we decode the present bits for the mapped range and intersect them with the
zip central directory.

usage: python obb_touch.py [pid] [obb_index.json]
"""
from __future__ import annotations

import collections
import json
import os
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import witness_env  # noqa: E402

PKG = "com.nvidia.thekla.witness"
OBB_NAME = "main.60.com.nvidia.thekla.witness.obb"


def sh(adb_bin: str, cmd: str) -> str:
    return subprocess.run([adb_bin, "shell", cmd], capture_output=True, text=True).stdout


def main() -> int:
    root = witness_env.repo_root()
    adb_bin = witness_env.find_adb() or "adb"
    pid = sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].endswith(".json") else sh(adb_bin, f"pidof {PKG}").strip()
    if not pid:
        raise SystemExit("app not running")

    default_idx = Path(os.environ.get("OBB_INDEX_JSON") or (witness_env.prebuilt_dir(root) / "obbprobe/obb_index.json"))
    idx_path = Path(sys.argv[2]) if len(sys.argv) > 2 else (
        Path(sys.argv[1]) if len(sys.argv) > 1 and sys.argv[1].endswith(".json") else default_idx
    )
    if not idx_path.is_file():
        raise SystemExit(f"obb_index.json not found at {idx_path}; pass path or set OBB_INDEX_JSON")

    smaps = sh(adb_bin, f"su -c 'cat /proc/{pid}/smaps'")
    start = size = None
    cur = None
    for line in smaps.splitlines():
        if OBB_NAME in line:
            rng = line.split()[0]
            start = int(rng.split("-")[0], 16)
            cur = "size"
            continue
        if cur == "size" and line.startswith("Size:"):
            size = int(line.split()[1]) * 1024
            cur = None
    if start is None or size is None:
        raise SystemExit(f"OBB mapping not found in /proc/{pid}/smaps")
    npages = size // 4096
    vpn = start // 4096
    print(f"mapping {hex(start)} size={size/1e6:.0f} MB pages={npages} vpn={hex(vpn)}")

    out = subprocess.run(
        [adb_bin, "exec-out", f"su -c 'dd if=/proc/{pid}/pagemap bs=8 skip={vpn} count={npages} 2>/dev/null'"],
        capture_output=True,
    ).stdout
    if len(out) < npages * 8:
        raise SystemExit(f"short pagemap read: {len(out)} of {npages*8}")
    present = []
    for i in range(npages):
        e = struct.unpack_from("<Q", out, i * 8)[0]
        if e >> 63:
            present.append(i)
    print(f"resident pages={len(present)} ({(len(present)*4096)/1e6:.0f} MB)")

    idx = json.loads(idx_path.read_text(encoding="utf-8"))
    touched: dict[str, int] = collections.defaultdict(int)
    touched_bytes = 0
    hits = []
    for name, (_off, csz, _usz) in idx.items():
        if csz <= 0:
            continue
        end = _off + csz
        minp, maxp = _off // 4096, (end - 1) // 4096
        n = sum(1 for p in present if minp <= p <= maxp)
        if n:
            touched[name.rsplit(".", 1)[-1].lower()] += 1
            touched_bytes += csz
            hits.append((name, csz, n, maxp - minp + 1))

    print("entries with resident pages by extension:", dict(sorted(touched.items(), key=lambda kv: -kv[1])))
    print(f"touched entries={len(hits)} bytes={touched_bytes/1e6:.0f} MB")
    hits.sort(key=lambda h: -h[1])
    for name, csz, n, total in hits[:25]:
        print(f"  {name:55s} {csz/1e6:8.2f} MB  pages {n}/{total}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
