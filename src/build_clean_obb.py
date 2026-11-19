"""Assemble an OBB whose bundles are complete and non-duplicated.

Problem: the shipped OBB has 241 `save_<id>_0.pkg_asset_list.raw` indexes but only 5 real
`.pkg` files (save_common_0/1, save_shared_0, shaders_0, globals_0). The level assets exist
as flat files (`save_44164_00.lightmap`), so the engine logs
`opening bundle file save_58377_0.pkg` (23x) and never streams.

Packing the flat files into the missing pkgs (build_pkgs.py) fixed that but left the flats in
place -> 43,946 `Duplicate bundled asset` errors, and the engine stalled again.

So: pack every index into a pkg, and DROP the flat member each pkg now covers (including the
flats already covered by the 5 shipped pkgs). One asset, one home.

usage: python3 build_clean_obb.py SRC.obb OUT.obb
"""
import io
import re
import sys
import zipfile

SRC, OUT = sys.argv[1], sys.argv[2]
RES_EXT = (".grass", ".mesh", ".texture", ".sound", ".resource", ".block", ".data")
IDX_SUFFIX = "_asset_list.raw"


def index_paths(blob):
    return [p.decode() for p in re.findall(rb"save/[ -~]+?(?=\x00)", blob)]


def resolve(path, names):
    """index/member path -> flat members at the OBB root (member names are already flat)"""
    if path in names:
        return [path]
    leaf = path.split("/")[-1].rsplit(".", 1)[0]
    return sorted(n for n in names
                  if n.rsplit(".", 1)[0] in (leaf, f"save_{leaf}") and "/" not in n)


def build_pkg(order, blobs):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as z:
        for name in order:
            z.writestr(name, blobs[name])
    return buf.getvalue()


def main():
    src = zipfile.ZipFile(SRC)
    names = set(src.namelist())
    by_name = {i.filename: i for i in src.infolist()}
    flat_names = names  # resolution happens against every member (flat or not)

    drop = set()          # flat files a pkg now covers
    claimed = set()       # flats already packed, so no asset lands in two bundles
    new_pkgs = {}         # pkg name -> bytes
    problems = []

    for idx in sorted(n for n in names if n.endswith(IDX_SUFFIX)):
        pkg = idx[: -len(IDX_SUFFIX)]
        wanted = index_paths(src.read(idx))

        if pkg not in names:                      # missing bundle -> build it
            members = [(p, f) for p in wanted for f in resolve(p, flat_names) if f not in claimed]
            if not members:
                problems.append(f"{pkg}: no assets")
                continue
            body = io.BytesIO()
            with zipfile.ZipFile(body, "w", zipfile.ZIP_STORED) as z:
                for path, flat in members:
                    z.writestr(path, src.read(flat))
            new_pkgs[pkg] = body.getvalue()
            drop.update(flat for _, flat in members)
            claimed.update(flat for _, flat in members)
        else:                                      # shipped pkg -> its flats are duplicates
            with zipfile.ZipFile(io.BytesIO(src.read(pkg))) as inner:
                for path in inner.namelist():
                    found = resolve(path, flat_names)
                    drop.update(found)
                    claimed.update(found)

    # Shipped pkgs have no _asset_list.raw index, so the loop above never sees them.
    # Their members are the flats extracted by our unbundle -> walk them explicitly.
    for pkg in [n for n in names if n.endswith(".pkg") and n not in new_pkgs]:
        try:
            inner = zipfile.ZipFile(io.BytesIO(src.read(pkg)))
        except zipfile.BadZipFile:
            continue
        for path in inner.namelist():
            found = resolve(path, names)
            drop.update(found)
            claimed.update(found)

    # never drop an index pkg or something a pkg cannot replace
    drop = {d for d in drop if not d.endswith((".pkg", ".raw"))}

    # self-check: nothing may exist both as a flat and inside a pkg
    leftovers = 0
    for pkg in [n for n in names if n.endswith(".pkg")]:
        try:
            inner = zipfile.ZipFile(io.BytesIO(src.read(pkg)))
        except zipfile.BadZipFile:
            continue
        for m in inner.namelist():
            if resolve(m, names) and m in names and m not in drop:
                leftovers += 1
    print(f"self-check: {leftovers} pkg members still present as flats")

    total = 0
    with zipfile.ZipFile(OUT, "w", zipfile.ZIP_STORED, allowZip64=True) as out:
        for item in src.infolist():
            if item.filename in drop:
                continue
            out.writestr(item, src.read(item.filename))
            total += item.file_size
        for pkg, data in new_pkgs.items():
            out.writestr(pkg, data)
            total += len(data)

    print(f"built {len(new_pkgs)} bundles, dropped {len(drop)} duplicate flats, problems {len(problems)}")
    for p in problems[:10]:
        print("  !", p)
    print(f"-> {OUT} ({total} bytes uncompressed)")


if __name__ == "__main__":
    main()
