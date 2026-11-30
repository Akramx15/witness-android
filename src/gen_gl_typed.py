#!/usr/bin/env python3
"""Generate baseline typed GL forwarders from the NDK's GLES3/gl32.h prototypes.

IMPORTANT: src/libGLESvX.c is the authoritative hand-maintained w221 source
(containing the 32 MB UBO ring, SGSR v1 companion pass, stipple bypass, query
cache, and WITNESS_ANISO). By default this generator writes to
build-shim/libGLESvX.gen.c so it NEVER clobbers src/libGLESvX.c; pass
--overwrite-src only if intentionally regenerating a clean baseline.
"""
from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import witness_env  # noqa: E402

HEADER = '''/*
 * libGLESvX.so - GL entry points for The Witness, dispatched into Mesa (zink).
 * Prototypes come from the NDK's GLES3/gl32.h.
 */
#include <GLES3/gl32.h>
#include <dlfcn.h>
#include <android/log.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "WitnessGLX", __VA_ARGS__)

static atomic_long g_gen_buffers_calls = 0;
static atomic_long g_gen_buffers_ids = 0;
static atomic_long g_del_buffers_ids = 0;
static atomic_long g_gen_textures_calls = 0;
static atomic_long g_gen_textures_ids = 0;
static atomic_long g_del_textures_ids = 0;

void witness_gl_get_stats(long *out6) {
    if (!out6) return;
    out6[0] = atomic_load(&g_gen_buffers_calls);
    out6[1] = atomic_load(&g_gen_buffers_ids);
    out6[2] = atomic_load(&g_del_buffers_ids);
    out6[3] = atomic_load(&g_gen_textures_calls);
    out6[4] = atomic_load(&g_gen_textures_ids);
    out6[5] = atomic_load(&g_del_textures_ids);
}

static void *(*g_gpa)(const char *);
static void *resolve(const char *name) {
    if (!g_gpa) {
        void *h = dlopen("libEGL_mesa.so", RTLD_NOW | RTLD_GLOBAL);
        if (h) *(void **)&g_gpa = dlsym(h, "eglGetProcAddress");
        LOG("eglGetProcAddress -> %p", (void *)g_gpa);
    }
    return g_gpa ? (void *)g_gpa(name) : 0;
}

__attribute__((constructor)) static void glx_init(void) {
    LOG("libGLESvX loaded (pid %d)", (int)getpid());
}
'''

SPECIAL_BODIES = {
    "glShaderSource": r'''static void (*p_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
static char *fix_shader(const GLchar *const *src, const GLint *len, GLsizei n, int *repl) {
    size_t total = 1;
    for (GLsizei i = 0; i < n; i++)
        total += (len && len[i] >= 0) ? (size_t)len[i] : strlen(src[i]);
    char *in = (char *)malloc(total);
    char *o = in;
    for (GLsizei i = 0; i < n; i++) {
        size_t l = (len && len[i] >= 0) ? (size_t)len[i] : strlen(src[i]);
        memcpy(o, src[i], l); o += l;
    }
    *o = 0;
    char *out = (char *)malloc(total * 2 + 512);
    char *w = out;
    const char *p = in;
    int did = 0;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t l = nl ? (size_t)(nl - p) : strlen(p);
        if (l && memchr(p, '#', l)) {
            char line[512];
            size_t k = l < sizeof(line) - 1 ? l : sizeof(line) - 1;
            memcpy(line, p, k); line[k] = 0;
            if (strstr(line, "#version")) {
                memcpy(w, p, l); w += l; *w++ = '\n';
                p = nl ? nl + 1 : p + l;
                continue;
            }
            if (strstr(line, "#extension GL_NV_gpu_shader5")) {
                const char *rep = "#extension GL_ARB_bindless_texture : require\n";
                memcpy(w, rep, strlen(rep)); w += strlen(rep);
                did++;
                p = nl ? nl + 1 : p + l;
                continue;
            }
            if (strstr(line, "#extension GL_NV_bindless_texture")) {
                const char *rep = "// NV_bindless_texture folded into ARB\n";
                memcpy(w, rep, strlen(rep)); w += strlen(rep);
                did++;
                p = nl ? nl + 1 : p + l;
                continue;
            }
        }
        memcpy(w, p, l); w += l;
        if (nl) { *w++ = '\n'; p = nl + 1; } else p += l;
    }
    *w = 0;
    free(in);
    *repl = did;
    return out;
}
static char *hoist_extensions(const char *in) {
    size_t n = strlen(in);
    const char *q = in; int total = 0;
    while (*q) { if (*q == '\n') total++; q++; }
    total += 2;
    const char **lines = (const char **)malloc(sizeof(char *) * (size_t)total);
    size_t *lens = (size_t *)malloc(sizeof(size_t) * (size_t)total);
    char *out = (char *)malloc(n + 512);
    if (!lines || !lens || !out) { free(lines); free(lens); free(out); return NULL; }
    int nl = 0; q = in;
    while (*q && nl < total) {
        const char *e = strchr(q, '\n');
        size_t len = e ? (size_t)(e - q + 1) : strlen(q);
        lines[nl] = q; lens[nl] = len; nl++;
        if (!e) break;
        q = e + 1;
    }
    int vi = -1;
    for (int i = 0; i < nl; i++) if (strncmp(lines[i], "#version", 8) == 0) { vi = i; break; }
    if (vi < 0) { free(lines); free(lens); free(out); return NULL; }
    size_t o = 0;
    for (int i = 0; i <= vi; i++) { memcpy(out + o, lines[i], lens[i]); o += lens[i]; }
    for (int i = 0; i < nl; i++)
        if (i != vi && strncmp(lines[i], "#extension", 10) == 0) { memcpy(out + o, lines[i], lens[i]); o += lens[i]; }
    for (int i = vi + 1; i < nl; i++) {
        if (strncmp(lines[i], "#extension", 10) == 0) continue;
        memcpy(out + o, lines[i], lens[i]); o += lens[i];
    }
    out[o] = 0;
    free(lines); free(lens);
    return out;
}
void glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length) {
    if (!p_glShaderSource) p_glShaderSource = (void (*)(GLuint, GLsizei, const GLchar *const *, const GLint *))resolve("glShaderSource");
    if (!p_glShaderSource) return;
    int repl = 0;
    char *src = fix_shader(string, length, count, &repl);
    if (repl) LOG("glShaderSource(%u): NV->ARB bindless on %d lines", shader, repl);
    char *hoisted = hoist_extensions(src);
    if (hoisted) { free(src); src = hoisted; }
    const GLchar *one = src;
    p_glShaderSource(shader, 1, &one, NULL);
    free(src);
}
''',
}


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
    ap = argparse.ArgumentParser(description="Generate baseline GL forwarders from NDK gl32.h")
    ap.add_argument("--out", type=Path, default=None, help="Output .c path (default: build-shim/libGLESvX.gen.c)")
    ap.add_argument("--overwrite-src", action="store_true", help="Explicitly overwrite src/libGLESvX.c (discouraged)")
    args = ap.parse_args()

    root = witness_env.repo_root()
    pre = witness_env.ndk_host_prebuilt()
    nm = witness_env.find_ndk_bin("llvm-nm")
    if not pre or not nm:
        raise SystemExit("Android NDK not found (set ANDROID_NDK)")
    hdr = pre / "sysroot/usr/include/GLES3/gl32.h"
    if not hdr.is_file():
        raise SystemExit(f"missing {hdr}")

    decls = {}
    for line in hdr.read_text(encoding="utf-8", errors="ignore").splitlines():
        m = re.match(r"GL_APICALL\s+([\w\s\*]+?)\s+GL_APIENTRY\s+(gl\w+)\s*\((.*)\);", line.strip())
        if m:
            decls[m.group(2)] = (m.group(1).strip(), m.group(3).strip())

    so_path, td = _resolve_witness_so(root)
    try:
        out = subprocess.run([str(nm), "-D", "--undefined-only", str(so_path)], capture_output=True, text=True, check=True).stdout
    finally:
        if td:
            td.cleanup()

    syms = [p[1].split("@")[0] for p in (l.split() for l in out.splitlines()) if len(p) >= 2 and p[0] == "U"]
    want = sorted({s for s in syms if s.startswith("gl")})
    have = [n for n in want if n in decls]
    missing = [n for n in want if n not in decls]

    chunks = [HEADER]
    for n in have:
        if n in SPECIAL_BODIES:
            chunks.append(SPECIAL_BODIES[n])
            continue
        ret, params = decls[n]
        if params.strip() in ("void", ""):
            plist, pargs = "void", ""
        else:
            plist = params
            names = []
            for p in params.split(","):
                m = re.search(r"(\w+)\s*(\[\])?$", p.strip())
                names.append(m.group(1) if m else "")
            pargs = ", ".join(x for x in names if x)
        chunks.append(
            f"static {ret} (*p_{n})({plist});\n"
            f"{ret} {n}({plist}) {{\n"
            f"    if (!p_{n}) p_{n} = ({ret} (*)({plist}))resolve(\"{n}\");\n"
            f"    if (!p_{n}) {{ LOG(\"missing %s\", \"{n}\"); return ({ret})0; }}\n"
            f"    return p_{n}({pargs});\n"
            f"}}\n"
        )

    if args.overwrite_src:
        dest = root / "src/libGLESvX.c"
    elif args.out:
        dest = args.out
    else:
        dest = witness_env.build_shim_dir(root) / "libGLESvX.gen.c"
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_text("\n".join(chunks), encoding="utf-8", newline="\n")
    print(f"typed forwarders: {len(have)}  missing prototypes: {len(missing)} -> {dest}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
