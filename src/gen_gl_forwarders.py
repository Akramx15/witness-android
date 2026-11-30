#!/usr/bin/env python3
"""Legacy prototype: generate untyped K&R forwarders for gl* symbols in libwitness_android64F.so.

NOTE: Kept for reference only; superseded by src/libGLESvX.c (w221 typed forwarders +
UBO ring + SGSR v1 + stipple bypass). Writes to build-shim/libGLESvX.untyped.c by default.
"""
from __future__ import annotations

import os
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import witness_env  # noqa: E402


def _resolve_witness_so(root: Path) -> tuple[Path, tempfile.TemporaryDirectory | None]:
    env_so = os.environ.get("WITNESS_SO")
    if env_so and Path(env_so).is_file():
        return Path(env_so), None
    apk = witness_env.find_witness_apk(root)
    if not apk:
        raise SystemExit("set WITNESS_SO or WITNESS_APK to inspect libwitness_android64F.so")
    td = tempfile.TemporaryDirectory(prefix="witness-so-")
    out = Path(td.name) / "libwitness_android64F.so"
    with zipfile.ZipFile(apk, "r") as z:
        out.write_bytes(z.read("lib/arm64-v8a/libwitness_android64F.so"))
    return out, td


def main() -> int:
    root = witness_env.repo_root()
    nm = witness_env.find_ndk_bin("llvm-nm")
    if not nm:
        raise SystemExit("llvm-nm not found; set ANDROID_NDK")
    so_path, td = _resolve_witness_so(root)
    try:
        out = subprocess.run([str(nm), "-D", "--undefined-only", str(so_path)], capture_output=True, text=True, check=True).stdout
    finally:
        if td:
            td.cleanup()
    syms = [p[1].split("@")[0] for p in (l.split() for l in out.splitlines()) if len(p) >= 2 and p[0] == "U"]
    allnames = sorted({s for s in syms if s.startswith("gl")})
    assert len(allnames) > 100, allnames

    body = ['''/*
 * Prototype untyped forwarders (superseded by src/libGLESvX.c).
 */
#include <dlfcn.h>
#include <android/log.h>

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "WitnessGLX", __VA_ARGS__)

static void *(*g_gpa)(const char *);
static void *resolve(const char *name) {
    if (!g_gpa) {
        void *h = dlopen("libEGL_mesa.so", RTLD_NOW | RTLD_GLOBAL);
        if (h) *(void **)&g_gpa = dlsym(h, "eglGetProcAddress");
        LOG("eglGetProcAddress -> %p", (void *)g_gpa);
    }
    return g_gpa ? (void *)g_gpa(name) : 0;
}
''']
    for n in allnames:
        body.append(
            f"static void *p_{n};\n"
            f"void *{n}(void) {{\n"
            f"    if (!p_{n}) p_{n} = resolve(\"{n}\");\n"
            f"    if (!p_{n}) {{ LOG(\"missing %s\", \"{n}\"); return 0; }}\n"
            f"    return ((void *(*)(void))p_{n})();\n"
            f"}}\n"
        )
    out_dir = witness_env.build_shim_dir(root)
    out_dir.mkdir(parents=True, exist_ok=True)
    dest = out_dir / "libGLESvX.untyped.c"
    dest.write_text("\n".join(body), encoding="utf-8", newline="\n")
    print(f"generated {len(allnames)} forwarders -> {dest}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
