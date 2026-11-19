"""Generate typed GL forwarders from the NDK's GLES3/gl32.h prototypes.

K&R forwarders silently corrupt arguments (the compiler may clobber x0-x7 around
a call whose prototype declares no parameters), so every symbol gets the real
prototype the game was linked against. Shader/program health calls are logged.
"""
import re, subprocess

NDK = "C:/Users/A/AppData/Local/Android/Sdk/ndk/26.1.10909125"
HDR = NDK + "/toolchains/llvm/prebuilt/windows-x86_64/sysroot/usr/include/GLES3/gl32.h"
NM = NDK + "/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-nm.exe"
SO = "C:/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0/libs/libwitness_android64F.so"

decls = {}
for line in open(HDR, encoding="utf-8", errors="ignore"):
    m = re.match(r"GL_APICALL\s+([\w\s\*]+?)\s+GL_APIENTRY\s+(gl\w+)\s*\((.*)\);", line.strip())
    if m:
        decls[m.group(2)] = (m.group(1).strip(), m.group(3).strip())

out = subprocess.run([NM, "-D", "--undefined-only", SO], capture_output=True, text=True).stdout
syms = [p[1].split("@")[0] for p in (l.split() for l in out.splitlines()) if len(p) >= 2 and p[0] == "U"]
want = sorted({s for s in syms if s.startswith("gl")})
have = [n for n in want if n in decls]
missing = [n for n in want if n not in decls]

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
/* Merge the source, then respell the NVIDIA bindless extensions as ARB bindless.
   Same feature (opaque handles allowed in blocks); Mesa implements ARB, never NV. */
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
    /* GLSL requires every #extension before any non-preprocessor token; the engine
       emits them mid-file, which Mesa rejects ("directive not allowed in the middle"). */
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
    static int dumped;
    if (repl) {
        LOG("glShaderSource(%u): NV->ARB bindless on %d lines", shader, repl);
        if (!dumped) {
            dumped = 1;
            size_t L = strlen(src);
            for (size_t q = 0; q < L && q < 2400; q += 800)
                LOG("SRC|%.*s", 800, src + q);
        }
    }
    char *hoisted = hoist_extensions(src);
    if (hoisted) { free(src); src = hoisted; }
    const GLchar *one = src;
    p_glShaderSource(shader, 1, &one, NULL);
    free(src);
}
''',

    "glGetShaderInfoLog": '''static void (*p_glGetShaderInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
void glGetShaderInfoLog(GLuint shader, GLsizei maxLength, GLsizei *length, GLchar *infoLog) {
    if (!p_glGetShaderInfoLog) p_glGetShaderInfoLog = (void (*)(GLuint, GLsizei, GLsizei *, GLchar *))resolve("glGetShaderInfoLog");
    if (!p_glGetShaderInfoLog) return;
    p_glGetShaderInfoLog(shader, maxLength, length, infoLog);
    LOG("shader %u log: %s", shader, infoLog ? infoLog : "");
}
''',

    "glDrawBuffers": '''static void (*p_glDrawBuffers)(GLsizei, const GLenum *);
static void (*p_glGetIntegerv_dbuf)(GLenum, GLint *);
void glDrawBuffers(GLsizei n, const GLenum *bufs) {
    if (!p_glDrawBuffers) p_glDrawBuffers = (void (*)(GLsizei, const GLenum *))resolve("glDrawBuffers");
    if (!p_glGetIntegerv_dbuf) p_glGetIntegerv_dbuf = (void (*)(GLenum, GLint *))resolve("glGetIntegerv");
    if (!p_glDrawBuffers || n <= 0 || n > 16) return;
    GLint fbo = -1;
    if (p_glGetIntegerv_dbuf) p_glGetIntegerv_dbuf(0x8CA6, &fbo); /* GL_DRAW_FRAMEBUFFER_BINDING */
    GLenum tmp[16];
    for (GLsizei i = 0; i < n; i++) {
        /* GL_BACK on a user FBO is what the engine sends; NVIDIA's driver tolerated it */
        tmp[i] = (bufs[i] == 0x0405 && fbo != 0) ? 0x8CE0 : bufs[i];
    }
    if (fbo == 0) return; /* default framebuffer: GL_BACK is already the draw buffer, and
                             calling it again makes Mesa reject the enum and stop drawing */
    p_glDrawBuffers(n, tmp);
}
''',
    "glCreateShader": '''static GLuint (*p_glCreateShader)(GLenum);
GLuint glCreateShader(GLenum type) {
    if (!p_glCreateShader) p_glCreateShader = (GLuint (*)(GLenum))resolve("glCreateShader");
    GLuint r = p_glCreateShader ? p_glCreateShader(type) : 0;
    LOG("glCreateShader(0x%x) = %u", type, r);
    return r;
}
''',
    "glCreateProgram": '''static GLuint (*p_glCreateProgram)(void);
GLuint glCreateProgram(void) {
    if (!p_glCreateProgram) p_glCreateProgram = (GLuint (*)(void))resolve("glCreateProgram");
    GLuint r = p_glCreateProgram ? p_glCreateProgram() : 0;
    LOG("glCreateProgram() = %u", r);
    return r;
}
''',
    "glGetShaderiv": '''static void (*p_glGetShaderiv)(GLuint, GLenum, GLint *);
void glGetShaderiv(GLuint shader, GLenum pname, GLint *params) {
    if (!p_glGetShaderiv) p_glGetShaderiv = (void (*)(GLuint, GLenum, GLint *))resolve("glGetShaderiv");
    if (!p_glGetShaderiv) { LOG("missing %s", "glGetShaderiv"); return; }
    p_glGetShaderiv(shader, pname, params);
    LOG("glGetShaderiv(sh=%u, 0x%x) = %d", shader, pname, params ? (int)*params : -1);
}
''',
    "glGetProgramiv": '''static void (*p_glGetProgramiv)(GLuint, GLenum, GLint *);
void glGetProgramiv(GLuint program, GLenum pname, GLint *params) {
    if (!p_glGetProgramiv) p_glGetProgramiv = (void (*)(GLuint, GLenum, GLint *))resolve("glGetProgramiv");
    if (!p_glGetProgramiv) { LOG("missing %s", "glGetProgramiv"); return; }
    p_glGetProgramiv(program, pname, params);
    LOG("glGetProgramiv(pr=%u, 0x%x) = %d", program, pname, params ? (int)*params : -1);
}
''',
}

SPECIAL_BODIES["glGetIntegerv"] = """static void (*p_glGetIntegerv)(GLenum, GLint *);
void glGetIntegerv(GLenum pname, GLint *data) {
    if (!p_glGetIntegerv) p_glGetIntegerv = (void (*)(GLenum, GLint *))resolve("glGetIntegerv");
    if (!p_glGetIntegerv) { if (data) *data = 0; return; }
    p_glGetIntegerv(pname, data);
    if (!data) return;
    /* The engine sizes its asset cache from these ATI memory-info queries (see
       Device::init_extensions: 0x87FB VBO, 0x87FC texture, 0x87FD renderbuffer) and then
       loads the entire world into RAM+VRAM (RSS 3.7 GB -> lmkd kill). Clamp the budget. */
    if (pname == 0x87FB || pname == 0x87FC || pname == 0x87FD || pname == 0x87FE ||
        pname == 0x9047 || pname == 0x9048 || pname == 0x9049) {
        static int c, cap;
        if (!cap) { const char *e = getenv("TEX_MEM_KB"); cap = e ? atoi(e) : 1500000; if (cap <= 0) cap = 1500000; }
        if (c++ < 3) LOG("meminfo pname=0x%x raw=%d,%d,%d,%d cap=%d", pname, data[0], data[1], data[2], data[3], cap);
        for (int k = 0; k < 4; k++) if (data[k] > cap) data[k] = cap;
    }
}
"""

SPECIAL_BODIES["glGenBuffers"] = """static void (*p_glGenBuffers)(GLsizei, GLuint *);
void glGenBuffers(GLsizei n, GLuint *buffers) {
    if (!p_glGenBuffers) p_glGenBuffers = (void (*)(GLsizei, GLuint *))resolve("glGenBuffers");
    if (!p_glGenBuffers) { LOG("missing glGenBuffers"); static int z; if (z++ < 3) for (GLsizei i = 0; i < n; i++) buffers[i] = 0; return; }
    p_glGenBuffers(n, buffers);
    long c = atomic_fetch_add(&g_gen_buffers_calls, 1) + 1;
    long tot = atomic_fetch_add(&g_gen_buffers_ids, (long)n) + (long)n;
    if (n && buffers[0] == 0) LOG("glGenBuffers(%d) -> ZERO name (#%ld tot=%ld)", n, c, tot);
    else if (c <= 10 || (c % 16 == 0)) LOG("glGenBuffers(%d) -> %u.. (#%ld tot=%ld)", n, n ? buffers[0] : 0, c, tot);
}
"""

SPECIAL_BODIES["glDeleteBuffers"] = """static void (*p_glDeleteBuffers)(GLsizei, const GLuint *);
void glDeleteBuffers(GLsizei n, const GLuint *buffers) {
    if (!p_glDeleteBuffers) p_glDeleteBuffers = (void (*)(GLsizei, const GLuint *))resolve("glDeleteBuffers");
    if (!p_glDeleteBuffers) { LOG("missing glDeleteBuffers"); return; }
    p_glDeleteBuffers(n, buffers);
    long tot = atomic_fetch_add(&g_del_buffers_ids, (long)n) + (long)n;
    static atomic_long c = 0;
    long k = atomic_fetch_add(&c, 1) + 1;
    if (k <= 10 || (k % 256 == 0)) LOG("glDeleteBuffers(%d) (#%ld tot_del=%ld)", n, k, tot);
}
"""

SPECIAL_BODIES["glGenTextures"] = """static void (*p_glGenTextures)(GLsizei, GLuint *);
void glGenTextures(GLsizei n, GLuint *textures) {
    if (!p_glGenTextures) p_glGenTextures = (void (*)(GLsizei, GLuint *))resolve("glGenTextures");
    if (!p_glGenTextures) { LOG("missing glGenTextures"); for (GLsizei i = 0; i < n; i++) textures[i] = 0; return; }
    p_glGenTextures(n, textures);
    long c = atomic_fetch_add(&g_gen_textures_calls, 1) + 1;
    long tot = atomic_fetch_add(&g_gen_textures_ids, (long)n) + (long)n;
    if (n && textures[0] == 0) LOG("glGenTextures(%d) -> ZERO name (#%ld tot=%ld)", n, c, tot);
    else if (c <= 20 || (c % 16 == 0)) LOG("glGenTextures(%d) -> %u.. (#%ld tot=%ld)", n, n ? textures[0] : 0, c, tot);
}
"""

SPECIAL_BODIES["glDeleteTextures"] = """static void (*p_glDeleteTextures)(GLsizei, const GLuint *);
void glDeleteTextures(GLsizei n, const GLuint *textures) {
    if (!p_glDeleteTextures) p_glDeleteTextures = (void (*)(GLsizei, const GLuint *))resolve("glDeleteTextures");
    if (!p_glDeleteTextures) { LOG("missing glDeleteTextures"); return; }
    p_glDeleteTextures(n, textures);
    long tot = atomic_fetch_add(&g_del_textures_ids, (long)n) + (long)n;
    static atomic_long c = 0;
    long k = atomic_fetch_add(&c, 1) + 1;
    if (k <= 20 || (k % 256 == 0)) LOG("glDeleteTextures(%d) (#%ld tot_del=%ld)", n, k, tot);
}
"""

SPECIAL_BODIES["glBufferData"] = """static void (*p_glBufferData)(GLenum, GLsizeiptr, const void *, GLenum);
void glBufferData(GLenum t, GLsizeiptr sz, const void *d, GLenum usage) {
    if (!p_glBufferData) p_glBufferData = (void (*)(GLenum, GLsizeiptr, const void *, GLenum))resolve("glBufferData");
    static int c, bad;
    if (!p_glBufferData) { if (bad++ < 5) LOG("missing glBufferData"); return; }
    p_glBufferData(t, sz, d, usage);
    if (bad < 1 && (sz > 8 * 1024 * 1024 || d == 0)) { bad++; LOG("glBufferData(t=0x%x size=%ld data=%p)", t, (long)sz, d); }
    c++;
}
"""

SPECIAL_BODIES["glDrawElements"] = '''static void (*p_glDrawElements)(GLenum, GLsizei, GLenum, const void *);
void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices) {
    if (!p_glDrawElements) p_glDrawElements = (void (*)(GLenum, GLsizei, GLenum, const void *))resolve("glDrawElements");
    static int n; if (n++ < 12 || n % 200 == 0) LOG("glDrawElements(mode=0x%x count=%d type=0x%x) #%d", mode, count, type, n);
    { static void (*nva)(void); static int t; if (!t) { t = 1; nva = (void (*)(void))dlsym(RTLD_DEFAULT, "nv_apply_before_draw"); } if (nva) nva(); }
    { static unsigned long (*io)(void); static int t2; if (!t2) { t2 = 1; io = (unsigned long (*)(void))dlsym(RTLD_DEFAULT, "nv_index_offset"); }
      if (io) indices = (const void *)((const char *)indices + io()); }
    if (p_glDrawElements) p_glDrawElements(mode, count, type, indices);
}
'''
SPECIAL_BODIES["glDrawArrays"] = '''static void (*p_glDrawArrays)(GLenum, GLint, GLsizei);
void glDrawArrays(GLenum mode, GLint first, GLsizei count) {
    if (!p_glDrawArrays) p_glDrawArrays = (void (*)(GLenum, GLint, GLsizei))resolve("glDrawArrays");
    static int n; if (n++ < 12 || n % 200 == 0) LOG("glDrawArrays(mode=0x%x first=%d count=%d) #%d", mode, first, count, n);
    { static void (*nva)(void); static int t; if (!t) { t = 1; nva = (void (*)(void))dlsym(RTLD_DEFAULT, "nv_apply_before_draw"); } if (nva) nva(); }

    if (p_glDrawArrays) p_glDrawArrays(mode, first, count);
}
'''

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
            p = p.strip()
            m = re.search(r"(\w+)\s*(\[\])?$", p)
            names.append(m.group(1) if m else "")
        pargs = ", ".join(x for x in names if x)
    chunks.append(f"""static {ret} (*p_{n})({plist});
{ret} {n}({plist}) {{
    if (!p_{n}) p_{n} = ({ret} (*)({plist}))resolve("{n}");
    if (!p_{n}) {{ LOG("missing %s", "{n}"); return ({ret})0; }}
    return p_{n}({pargs});
}}
""")

chunks.append('''
/* declarations the regex skips; signatures straight from the spec */
static const GLubyte *(*p_glGetString)(GLenum);
const GLubyte *glGetString(GLenum name) {
    if (!p_glGetString) p_glGetString = (const GLubyte *(*)(GLenum))resolve("glGetString");
    const GLubyte *r = p_glGetString ? p_glGetString(name) : 0;
    if (name == 0x1F03 && r) {   /* GL_EXTENSIONS: the engine picks texture formats from this */
        const char *s = (const char *)r;
        int has_s3tc = strstr(s, "S3TC") != 0 || strstr(s, "s3tc") != 0;
        /* logd is not up this early, so record it in a file too */
        FILE *f = fopen("/sdcard/Android/data/com.nvidia.thekla.witness/files/ext.txt", "a");
        if (f) {
            fprintf(f, "len=%zu s3tc=%d atc=%d etc2=%d astc=%d bptc=%d",
                    strlen(s), has_s3tc, strstr(s, "ATC") != 0,
                    strstr(s, "ETC2") != 0 || strstr(s, "etc2") != 0,
                    strstr(s, "ASTC") != 0, strstr(s, "BPTC") != 0);
            putc(10, f);
            fclose(f);
        }
        LOG("EXT: len=%zu s3tc=%d", strlen(s), has_s3tc);
    }
    return r;
}
static const GLubyte *(*p_glGetStringi)(GLenum, GLuint);
const GLubyte *glGetStringi(GLenum name, GLuint index) {
    if (!p_glGetStringi) p_glGetStringi = (const GLubyte *(*)(GLenum, GLuint))resolve("glGetStringi");
    return p_glGetStringi ? p_glGetStringi(name, index) : 0;
}
static void *(*p_glMapBufferRange)(GLenum, GLintptr, GLsizeiptr, GLbitfield);
void *glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access) {
    if (!p_glMapBufferRange) p_glMapBufferRange = (void *(*)(GLenum, GLintptr, GLsizeiptr, GLbitfield))resolve("glMapBufferRange");
    void *r = p_glMapBufferRange ? p_glMapBufferRange(target, offset, length, access) : 0;
    static int n; if (n++ < 10 || !r) LOG("glMapBufferRange(target=0x%x len=%d access=0x%x) -> %p", target, (int)length, access, r);
    return r;
}
''')

open("libGLESvX.c", "w").write("\n".join(chunks))
print(f"typed forwarders: {len(have)}  specials: {len(SPECIAL_BODIES)}  missing prototypes: {len(missing)}")
print("missing:", ", ".join(missing) if missing else "none")
