#!/usr/bin/env python3
"""Which OBB bytes has The Witness actually touched?

The engine mmaps both OBBs read-only (r--s) and reads zip entries straight out of
the mapping, so no file-level hook can see it. Root can read /proc/<pid>/pagemap,
so we decode the present bits for the mapped range and intersect them with the
zip central directory. Fault-around maps 16 pages (64 KB) at a time, so treat
residency as 64 KB granular.

usage: python obb_touch.py [pid]
"""
import json, os, struct, subprocess, sys, collections

PKG = "com.nvidia.thekla.witness"
OBB_NAME = "main.60.com.nvidia.thekla.witness.obb"
INDEX = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "obbprobe", "obb_index.json")


def sh(cmd):
    return subprocess.run(["adb", "shell", cmd], capture_output=True, text=True).stdout


def main():
    pid = sys.argv[1] if len(sys.argv) > 1 else sh(f"pidof {PKG}").strip()
    if not pid:
        sys.exit("app not running")

    smaps = sh(f"su -c 'cat /proc/{pid}/smaps'")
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
    if start is None:
        sys.exit("OBB mapping not found in /proc/%s/smaps" % pid)
    npages = size // 4096
    vpn = start // 4096
    print(f"mapping {hex(start)} size={size/1e6:.0f} MB pages={npages} vpn={hex(vpn)}")

    out = subprocess.run(
        ["adb", "exec-out", f"su -c 'dd if=/proc/{pid}/pagemap bs=8 skip={vpn} count={npages} 2>/dev/null'"],
        capture_output=True).stdout
    if len(out) < npages * 8:
        sys.exit(f"short pagemap read: {len(out)} of {npages*8}")
    present = []
    for i in range(0, npages):
        e = struct.unpack_from("<Q", out, i * 8)[0]
        if e >> 63:
            present.append(i)
    print(f"resident pages={len(present)} ({(len(present)*4096)/1e6:.0f} MB)")

    idx = json.load(open(INDEX))
    touched = collections.defaultdict(int)
    touched_bytes = 0
    hits = []
    for name, (off, csz, usz) in idx.items():
        if csz <= 0:
            continue
        end = off + csz
        minp, maxp = off // 4096, (end - 1) // 4096
        n = 0
        for p in present:
            if minp <= p <= maxp:
                n += 1
        if n:
            touched[name.rsplit(".", 1)[-1].lower()] += 1
            touched_bytes += csz
            hits.append((name, csz, n, maxp - minp + 1))

    print("entries with resident pages by extension:", dict(sorted(touched.items(), key=lambda kv: -kv[1])))
    print(f"touched entries={len(hits)} bytes={touched_bytes/1e6:.0f} MB")
    hits.sort(key=lambda h: -h[1])
    for name, csz, n, total in hits[:25]:
        print(f"  {name:55s} {csz/1e6:8.2f} MB  pages {n}/{total}")


if __name__ == "__main__":
    main()
