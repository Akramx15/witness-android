"""Build the level-content .pkg bundles the engine keeps asking for.

The OBB ships 5 pkgs (save_common_0/1, save_shared_0, shaders_0, globals_0) plus every
asset of the level bundles as *flat* files (save_<id>.lightmap, save_<id>.grass, ...).
Each missing bundle still has its index, save_<id>_0.pkg_asset_list.raw, listing the
paths it must contain (save/lightmaps/64/44164_00, save/resources/183269).

So: ZIP per requested name, member = index path, body = the flat file it maps to.

usage: python3 build_pkgs.py SRC.obb OUT.obb
"""
import io, re, sys, zipfile

SRC, OUT = sys.argv[1], sys.argv[2]

# names the engine logged as missing (error : opening bundle file X)
WANTED = """save_58009_0 save_58091_0 save_58140_0 save_58141_0 save_58154_0 save_58159_0
save_58172_0 save_58344_0 save_58359_0 save_58362_0 save_58377_0 save_58382_0 save_58382_1
save_58395_0 save_58418_0 save_58420_0 save_58425_0 save_58441_0 save_58443_0 save_58443_1
save_58455_0 save_58482_0 save_58482_1""".split()

RES_EXT = (".grass", ".mesh", ".texture", ".sound", ".resource", ".block", ".data")


def index_paths(blob):
    return [p.decode() for p in re.findall(rb"save/[ -~]+?(?=\x00)", blob)]


def resolve(path, names):
    """index path -> flat member names at the OBB root (a resource may hold several)"""
    parts = path.split("/")
    leaf = parts[-1]
    if parts[1] == "lightmaps":
        cand = f"save_{leaf}.lightmap"
        return [cand] if cand in names else []
    return sorted(n for n in names if n.startswith(f"save_{leaf}.")
                  and n.rsplit(".", 1)[-1] in [e[1:] for e in RES_EXT])


def main():
    z = zipfile.ZipFile(SRC)
    names = set(z.namelist())
    built, skipped = {}, {}
    for want in WANTED:
        idx = f"{want}.pkg_asset_list.raw"
        if idx not in names:
            skipped[want] = "no index"
            continue
        raw_index = z.read(idx)
        paths = index_paths(raw_index)
        buf = io.BytesIO()
        packed = missing = 0
        with zipfile.ZipFile(buf, "w", zipfile.ZIP_STORED) as inner:
            inner.writestr(idx, raw_index)          # entry 1 is the index itself
            for p in paths:
                srcs = resolve(p, names)            # e.g. save_44164_00.lightmap
                if not srcs:
                    missing += 1
                    continue
                for src in srcs:
                    if src == idx:
                        continue
                    inner.writestr(src, z.read(src))   # loose bytes carry the 12-byte header
                    packed += 1
        built[want] = buf.getvalue()
        print(f"  {want}: {packed}/{len(paths)} assets, {missing} unresolved, "
              f"{len(built[want])} bytes", flush=True)

    print(f"built {len(built)} bundles, skipped {len(skipped)}: {skipped}", flush=True)
    if not built:
        raise SystemExit("nothing to pack")

    with zipfile.ZipFile(OUT, "w", zipfile.ZIP_STORED, allowZip64=True) as out:
        for info in z.infolist():
            zi = zipfile.ZipInfo(info.filename, info.date_time)
            zi.compress_type = info.compress_type
            zi.external_attr = info.external_attr
            out.writestr(zi, z.read(info.filename))
        for want, blob in built.items():
            name = f"{want}.pkg"
            if name in names:
                print(f"  {name} already present, not overwritten")
                continue
            out.writestr(zipfile.ZipInfo(name, (2017, 2, 10, 17, 6, 0)), blob)
            print(f"  + {name}", flush=True)

    import os
    print(f"done -> {OUT} ({os.path.getsize(OUT)} bytes)")


if __name__ == "__main__":
    main()
