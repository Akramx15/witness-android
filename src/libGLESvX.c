/*
 * libGLESvX.so - GL entry points for The Witness, dispatched into Mesa (zink).
 * Prototypes come from the NDK's GLES3/gl32.h.
 */
#include <GLES3/gl32.h>
#include <dlfcn.h>
#include <android/log.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdatomic.h>

static int wdbg(void) {
    static int c = -1;
    if (__builtin_expect(c < 0, 0)) {
        const char *e = getenv("WITNESS_DEBUG");
        c = (e && e[0] && e[0] != '0') ? 1 : 0;
    }
    return c;
}
#define LOG(...) do { if (__builtin_expect(wdbg(), 0)) __android_log_print(ANDROID_LOG_INFO, "WitnessGLX", __VA_ARGS__); } while (0)

static atomic_long g_gen_buffers_calls = 0;
static atomic_long g_gen_buffers_ids = 0;
static atomic_long g_del_buffers_ids = 0;
static atomic_long g_gen_textures_calls = 0;
static atomic_long g_gen_textures_ids = 0;
static atomic_long g_del_textures_ids = 0;

#include <stdarg.h>
#include <stdio.h>
#include <pthread.h>

static atomic_int g_trace = 0;
static atomic_int g_trace_lines = 0;
static pthread_mutex_t g_tlog_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_sh_mtx = PTHREAD_MUTEX_INITIALIZER;

#define MAX_TRACK_SHADERS 16384
#define MAX_TRACK_PROGS   8192
#define MAX_TRACK_TEXS    65536

static char *g_sh_src[MAX_TRACK_SHADERS];
static GLenum g_sh_type[MAX_TRACK_SHADERS];
static GLuint g_prog_sh[MAX_TRACK_PROGS][4];
static unsigned char g_prog_dumped[MAX_TRACK_PROGS];

static _Thread_local unsigned int g_active_unit = 0;
static GLuint g_bound_tex2d[64];
static GLint g_tex_fmt[MAX_TRACK_TEXS];
static GLsizei g_tex_w[MAX_TRACK_TEXS];
static GLsizei g_tex_h[MAX_TRACK_TEXS];

static void tlog_file(const char *path, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void tlog_file(const char *path, const char *fmt, ...) {
    if (!wdbg()) return;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    pthread_mutex_lock(&g_tlog_mtx);
    FILE *f = fopen(path, "a");
    if (f) { fprintf(f, "%s\n", buf); fclose(f); }
    pthread_mutex_unlock(&g_tlog_mtx);
}

static void tlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void tlog(const char *fmt, ...) {
    if (!atomic_load(&g_trace)) return;
    int c = atomic_fetch_add(&g_trace_lines, 1);
    if (c >= 50000) return;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    pthread_mutex_lock(&g_tlog_mtx);
    FILE *f = fopen("/sdcard/Android/data/com.nvidia.thekla.witness/files/frame_trace.txt", "a");
    if (f) { fprintf(f, "%s\n", buf); fclose(f); }
    pthread_mutex_unlock(&g_tlog_mtx);
}

static void dump_program_shaders(GLuint program) {
    if (program == 0 || program >= MAX_TRACK_PROGS) return;
    GLuint sh[4] = {0, 0, 0, 0};
    const char *src[4] = {0, 0, 0, 0};
    GLenum ty[4] = {0, 0, 0, 0};
    pthread_mutex_lock(&g_sh_mtx);
    if (g_prog_dumped[program]) {
        pthread_mutex_unlock(&g_sh_mtx);
        return;
    }
    g_prog_dumped[program] = 1;
    for (int i = 0; i < 4; i++) {
        GLuint s = g_prog_sh[program][i];
        sh[i] = s;
        if (s > 0 && s < MAX_TRACK_SHADERS) {
            src[i] = g_sh_src[s];
            ty[i] = g_sh_type[s];
        }
    }
    pthread_mutex_unlock(&g_sh_mtx);

    pthread_mutex_lock(&g_tlog_mtx);
    FILE *f = fopen("/sdcard/Android/data/com.nvidia.thekla.witness/files/frame_shaders.txt", "a");
    if (f) {
        fprintf(f, "=== PROGRAM %u ===\n", program);
        for (int i = 0; i < 4; i++) {
            if (!sh[i]) continue;
            fprintf(f, "--- SHADER %u (type=0x%x) ---\n%s\n",
                    sh[i], ty[i], src[i] ? src[i] : "<missing source>");
        }
        fclose(f);
    }
    pthread_mutex_unlock(&g_tlog_mtx);
}

void witness_gl_set_trace(int on) {
    if (on) {
        pthread_mutex_lock(&g_sh_mtx);
        memset(g_prog_dumped, 0, sizeof(g_prog_dumped));
        pthread_mutex_unlock(&g_sh_mtx);
        pthread_mutex_lock(&g_tlog_mtx);
        FILE *f = fopen("/sdcard/Android/data/com.nvidia.thekla.witness/files/frame_trace.txt", "w");
        if (f) fclose(f);
        FILE *fs = fopen("/sdcard/Android/data/com.nvidia.thekla.witness/files/frame_shaders.txt", "w");
        if (fs) fclose(fs);
        pthread_mutex_unlock(&g_tlog_mtx);
        atomic_store(&g_trace_lines, 0);
    }
    atomic_store(&g_trace, on ? 1 : 0);
}

void witness_gl_get_stats(long *out6) {
    if (!out6) return;
    out6[0] = atomic_load(&g_gen_buffers_calls);
    out6[1] = atomic_load(&g_gen_buffers_ids);
    out6[2] = atomic_load(&g_del_buffers_ids);
    out6[3] = atomic_load(&g_gen_textures_calls);
    out6[4] = atomic_load(&g_gen_textures_ids);
    out6[5] = atomic_load(&g_del_textures_ids);
}

#define ALWAYSLOG(...) __android_log_print(ANDROID_LOG_INFO, "WitnessGLX", __VA_ARGS__)

static atomic_long g_frame_seq = 0;
static atomic_int g_opt_ubo_ring = -1;
static atomic_int g_opt_query_mode = -1;
static atomic_int g_opt_fix_stipple = -1;
static atomic_int g_opt_sgsr = -1;
static atomic_int g_opt_sgsr_sharp_milli = -1;
static atomic_int g_opt_aniso = -1;

static int read_env_int(const char *k, int defval) {
    const char *e = getenv(k);
    return (e && e[0]) ? atoi(e) : defval;
}

static int opt_ubo_ring(void) {
    int v = atomic_load(&g_opt_ubo_ring);
    if (__builtin_expect(v < 0, 0)) {
        v = read_env_int("WITNESS_UBO_RING", 1) ? 1 : 0;
        atomic_store(&g_opt_ubo_ring, v);
    }
    return v;
}

static int opt_query_mode(void) {
    int v = atomic_load(&g_opt_query_mode);
    if (__builtin_expect(v < 0, 0)) {
        v = read_env_int("WITNESS_QUERY_MODE", 0);
        if (v < 0 || v > 3) v = 0;
        atomic_store(&g_opt_query_mode, v);
    }
    return v;
}

static int opt_fix_stipple(void) {
    int v = atomic_load(&g_opt_fix_stipple);
    if (__builtin_expect(v < 0, 0)) {
        v = read_env_int("WITNESS_FIX_STIPPLE", 1) ? 1 : 0;
        atomic_store(&g_opt_fix_stipple, v);
    }
    return v;
}

static int opt_sgsr(void) {
    int v = atomic_load(&g_opt_sgsr);
    if (__builtin_expect(v < 0, 0)) {
        v = read_env_int("WITNESS_SGSR", 1) ? 1 : 0;
        atomic_store(&g_opt_sgsr, v);
    }
    return v;
}

static float opt_sgsr_sharpness(void) {
    int m = atomic_load(&g_opt_sgsr_sharp_milli);
    if (__builtin_expect(m < 0, 0)) {
        const char *e = getenv("WITNESS_SGSR_SHARP");
        double f = (e && e[0]) ? atof(e) : 1.35;
        if (f < 0.0) f = 0.0;
        if (f > 2.5) f = 2.5;
        m = (int)(f * 1000.0 + 0.5);
        atomic_store(&g_opt_sgsr_sharp_milli, m);
    }
    return (float)m * 0.001f;
}

static int opt_aniso(void) {
    int v = atomic_load(&g_opt_aniso);
    if (__builtin_expect(v < 0, 0)) {
        v = read_env_int("WITNESS_ANISO", 0);
        if (v < 0) v = 0;
        if (v > 16) v = 16;
        atomic_store(&g_opt_aniso, v);
    }
    return v;
}

static void ubo_ring_on_swap(void);

void witness_gl_on_swap(void) {
    atomic_fetch_add(&g_frame_seq, 1);
    ubo_ring_on_swap();
}

void witness_gl_set_sgsr_sharpness(float sharp) {
    if (sharp < 0.0f) sharp = 0.0f;
    if (sharp > 2.5f) sharp = 2.5f;
    atomic_store(&g_opt_sgsr_sharp_milli, (int)(sharp * 1000.0f + 0.5f));
}

void witness_gl_set_sgsr_enabled(int en) {
    atomic_store(&g_opt_sgsr, en ? 1 : 0);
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

static GLenum (*p_glGetError_tr)(void);
static void check_trace_err(const char *where) {
    if (!atomic_load(&g_trace)) return;
    if (!p_glGetError_tr) p_glGetError_tr = (GLenum (*)(void))resolve("glGetError");
    if (!p_glGetError_tr) return;
    GLenum e = p_glGetError_tr();
    if (e) tlog("  -> GL_ERROR 0x%x at %s", e, where);
}

static void nv_pre_draw(const void **indices_inout) {
    static void (*nva)(void);
    static unsigned long (*io)(void);
    static int init;
    if (!init) {
        init = 1;
        nva = (void (*)(void))dlsym(RTLD_DEFAULT, "nv_apply_before_draw");
        io = (unsigned long (*)(void))dlsym(RTLD_DEFAULT, "nv_index_offset");
        LOG("nv hooks resolved: apply=%p idx_off=%p", (void *)nva, (void *)io);
    }
    if (nva) nva();
    if (indices_inout && io)
        *indices_inout = (const void *)((const char *)(*indices_inout) + io());
}

__attribute__((constructor)) static void glx_init(void) {
    LOG("libGLESvX loaded (pid %d)", (int)getpid());
}

static void (*p_glActiveTexture)(GLenum texture);
void glActiveTexture(GLenum texture) {
    if (!p_glActiveTexture) p_glActiveTexture = (void (*)(GLenum texture))resolve("glActiveTexture");
    if (!p_glActiveTexture) { LOG("missing %s", "glActiveTexture"); return (void)0; }
    if (texture >= 0x84C0 && texture < 0x84C0 + 64) g_active_unit = texture - 0x84C0;
    if (atomic_load(&g_trace)) tlog("glActiveTexture(u%u / 0x%x)", texture >= 0x84C0 ? texture - 0x84C0 : 999, texture);
    return p_glActiveTexture(texture);
}

/* --- w218: UBO persistent ring, query cache, stipple fix & SGSR v1 companion --- */
#define MAX_TRACK_BUFS    65536
#define MAX_UBO_SHADOW    262144
#define RING_QUADS        4
#define RING_QUAD_BYTES   (8 * 1024 * 1024)
#define RING_TOTAL_BYTES  (RING_QUADS * RING_QUAD_BYTES)
#define MAX_UBO_SLOTS     16
#define MAX_TRACK_QUERIES 4096

enum { SH_ROLE_NONE = 0, SH_ROLE_BLIT_VS = 1, SH_ROLE_BLIT_PS = 2 };

typedef struct {
    unsigned char *shadow;
    GLsizeiptr size;
    size_t ring_off;
    uint64_t ring_seq;
    int8_t ring_quad;
    unsigned char is_ubo;
    unsigned char overflow;
} TrackBuf;

typedef struct {
    GLuint orig_buf;
    GLintptr base_off;
    GLsizeiptr range_sz;
    uint64_t bound_seq;
    unsigned char used;
} UboSlotState;

static TrackBuf g_bufs[MAX_TRACK_BUFS];
static UboSlotState g_ubo_slot[MAX_UBO_SLOTS];
static uint16_t g_slots_need_rebind = 0;
static GLuint g_app_generic_ubo = 0;
static GLuint g_mesa_generic_ubo = 0;

static struct {
    int tried;
    int ready;
    int cur_quad;
    int quad_overflow_warned;
    int has_tid;
    pthread_t tid;
    GLuint buf;
    unsigned char *ptr;
    size_t align;
    size_t cursor;
    uint64_t seq;
    uint64_t quad_epoch[RING_QUADS];
    GLsync fence[RING_QUADS];
} g_ring;

static void (*u_glGetIntegerv)(GLenum, GLint *);
static GLenum (*u_glGetError)(void);
static void (*u_glGenBuffers)(GLsizei, GLuint *);
static void (*u_glBindBuffer)(GLenum, GLuint);
static void (*u_glBindBufferBase)(GLenum, GLuint, GLuint);
static void (*u_glBindBufferRange)(GLenum, GLuint, GLuint, GLintptr, GLsizeiptr);
static void (*u_glBufferStorage)(GLenum, GLsizeiptr, const void *, GLbitfield);
static void *(*u_glMapBufferRange)(GLenum, GLintptr, GLsizeiptr, GLbitfield);
static GLsync (*u_glFenceSync)(GLenum, GLbitfield);
static GLenum (*u_glClientWaitSync)(GLsync, GLbitfield, GLuint64);
static void (*u_glDeleteSync)(GLsync);
static void (*u_glNamedBufferData)(GLuint, GLsizeiptr, const void *, GLenum);
static void (*u_glNamedBufferSubData)(GLuint, GLintptr, GLsizeiptr, const void *);
static void (*u_glNamedBufferStorage)(GLuint, GLsizeiptr, const void *, GLbitfield);

static void ubo_resolve_gl(void) {
    static int resolved = 0;
    if (resolved) return;
    resolved = 1;
    u_glGetIntegerv        = (void (*)(GLenum, GLint *))resolve("glGetIntegerv");
    u_glGetError           = (GLenum (*)(void))resolve("glGetError");
    u_glGenBuffers         = (void (*)(GLsizei, GLuint *))resolve("glGenBuffers");
    u_glBindBuffer         = (void (*)(GLenum, GLuint))resolve("glBindBuffer");
    u_glBindBufferBase     = (void (*)(GLenum, GLuint, GLuint))resolve("glBindBufferBase");
    u_glBindBufferRange    = (void (*)(GLenum, GLuint, GLuint, GLintptr, GLsizeiptr))resolve("glBindBufferRange");
    u_glBufferStorage      = (void (*)(GLenum, GLsizeiptr, const void *, GLbitfield))resolve("glBufferStorage");
    if (!u_glBufferStorage)
        u_glBufferStorage  = (void (*)(GLenum, GLsizeiptr, const void *, GLbitfield))resolve("glBufferStorageEXT");
    u_glMapBufferRange     = (void *(*)(GLenum, GLintptr, GLsizeiptr, GLbitfield))resolve("glMapBufferRange");
    u_glFenceSync          = (GLsync (*)(GLenum, GLbitfield))resolve("glFenceSync");
    u_glClientWaitSync     = (GLenum (*)(GLsync, GLbitfield, GLuint64))resolve("glClientWaitSync");
    u_glDeleteSync         = (void (*)(GLsync))resolve("glDeleteSync");
    u_glNamedBufferData    = (void (*)(GLuint, GLsizeiptr, const void *, GLenum))resolve("glNamedBufferData");
    u_glNamedBufferSubData = (void (*)(GLuint, GLintptr, GLsizeiptr, const void *))resolve("glNamedBufferSubData");
    u_glNamedBufferStorage = (void (*)(GLuint, GLsizeiptr, const void *, GLbitfield))resolve("glNamedBufferStorage");
}

static void ubo_ring_init(void) {
    if (g_ring.tried) return;
    g_ring.tried = 1;
    if (!opt_ubo_ring()) {
        ALWAYSLOG("UBO_RING: disabled by WITNESS_UBO_RING=0");
        return;
    }
    ubo_resolve_gl();
    if (!u_glGetIntegerv || !u_glGenBuffers || !u_glBindBuffer || !u_glBindBufferRange ||
        !u_glBufferStorage || !u_glMapBufferRange) {
        ALWAYSLOG("UBO_RING: missing GL storage/map entry points (bs=%p mgr=%p)",
                  (void *)u_glBufferStorage, (void *)u_glMapBufferRange);
        return;
    }
    GLint al = 256, prev_ubo = 0;
    u_glGetIntegerv(0x8A34 /* GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT */, &al);
    u_glGetIntegerv(0x8A28 /* GL_UNIFORM_BUFFER_BINDING */, &prev_ubo);
    size_t align = 256;
    while (align < (size_t)al && align < 4096) align <<= 1;
    if (u_glGetError) while (u_glGetError() != 0) {}

    GLuint rbuf = 0;
    u_glGenBuffers(1, &rbuf);
    if (!rbuf) { ALWAYSLOG("UBO_RING: glGenBuffers returned 0"); return; }
    u_glBindBuffer(0x8A11, rbuf);
    /* GL_MAP_WRITE_BIT (0x2) | GL_MAP_PERSISTENT_BIT (0x40) | GL_MAP_COHERENT_BIT (0x80) */
    u_glBufferStorage(0x8A11, RING_TOTAL_BYTES, NULL, 0x00C2);
    unsigned char *ptr = (unsigned char *)u_glMapBufferRange(0x8A11, 0, RING_TOTAL_BYTES, 0x00C2);
    u_glBindBuffer(0x8A11, (GLuint)prev_ubo);
    g_mesa_generic_ubo = (GLuint)prev_ubo;
    GLenum err = u_glGetError ? u_glGetError() : 0;
    if (!ptr || err != 0) {
        ALWAYSLOG("UBO_RING: init failed ptr=%p err=0x%x (fallback to passthrough)", (void *)ptr, err);
        return;
    }
    g_ring.buf = rbuf;
    g_ring.ptr = ptr;
    g_ring.align = align;
    g_ring.cur_quad = 0;
    g_ring.cursor = 0;
    g_ring.seq = 1;
    g_ring.quad_epoch[0] = 1;
    g_ring.tid = pthread_self();
    g_ring.has_tid = 1;
    g_ring.ready = 1;
    ALWAYSLOG("UBO_RING: 32MB (4x8MB) persistent-coherent ring ready buf=%u ptr=%p align=%zu",
              rbuf, (void *)ptr, align);
}

static void ubo_ring_sync_generic_binding(void) {
    if (g_ring.ready && g_mesa_generic_ubo != g_app_generic_ubo) {
        ubo_resolve_gl();
        if (u_glBindBuffer) u_glBindBuffer(0x8A11, g_app_generic_ubo);
        g_mesa_generic_ubo = g_app_generic_ubo;
    }
}

static int ubo_ring_upload_locked(GLuint buf) {
    TrackBuf *b = &g_bufs[buf];
    if (!b->shadow || b->size <= 0 || b->size > MAX_UBO_SHADOW) return 0;
    size_t aligned = ((size_t)b->size + g_ring.align - 1) & ~(g_ring.align - 1);
    if (g_ring.cursor + aligned > RING_QUAD_BYTES) {
        if (!g_ring.quad_overflow_warned) {
            g_ring.quad_overflow_warned = 1;
            ALWAYSLOG("UBO_RING: quad %d full (%zu + %zu > %d), frame fallback",
                      g_ring.cur_quad, g_ring.cursor, aligned, RING_QUAD_BYTES);
        }
        return 0;
    }
    size_t off = (size_t)g_ring.cur_quad * (size_t)RING_QUAD_BYTES + g_ring.cursor;
    g_ring.cursor += aligned;
    memcpy(g_ring.ptr + off, b->shadow, (size_t)b->size);
    __asm__ volatile("dmb oshst" ::: "memory");
    uint64_t cur_seq = g_ring.quad_epoch[g_ring.cur_quad];
    b->ring_quad = (int8_t)g_ring.cur_quad;
    b->ring_off = off;
    b->ring_seq = cur_seq;
    for (int s = 0; s < MAX_UBO_SLOTS; s++) {
        if (g_ubo_slot[s].used && g_ubo_slot[s].orig_buf == buf) {
            GLsizeiptr rsz = g_ubo_slot[s].range_sz > 0 ? g_ubo_slot[s].range_sz : (b->size - g_ubo_slot[s].base_off);
            if (rsz > 0 && g_ubo_slot[s].base_off + rsz <= b->size) {
                u_glBindBufferRange(0x8A11, (GLuint)s, g_ring.buf,
                                    (GLintptr)(off + (size_t)g_ubo_slot[s].base_off), rsz);
                g_ubo_slot[s].bound_seq = cur_seq;
                g_slots_need_rebind &= (uint16_t)~(1u << s);
                g_mesa_generic_ubo = g_ring.buf;
            }
        }
    }
    return 1;
}

static void ubo_fallback_sync_orig(GLuint buf) {
    TrackBuf *b = &g_bufs[buf];
    ubo_resolve_gl();
    if (b->shadow && b->size > 0 && u_glNamedBufferSubData) {
        u_glNamedBufferSubData(buf, 0, b->size, b->shadow);
    }
    b->ring_seq = 0;
    b->ring_quad = -1;
    for (int s = 0; s < MAX_UBO_SLOTS; s++) {
        if (g_ubo_slot[s].used && g_ubo_slot[s].orig_buf == buf) {
            if (g_ubo_slot[s].range_sz > 0)
                u_glBindBufferRange(0x8A11, (GLuint)s, buf, g_ubo_slot[s].base_off, g_ubo_slot[s].range_sz);
            else if (u_glBindBufferBase)
                u_glBindBufferBase(0x8A11, (GLuint)s, buf);
            g_ubo_slot[s].bound_seq = 0;
            g_slots_need_rebind &= (uint16_t)~(1u << s);
            g_mesa_generic_ubo = buf;
        }
    }
}

static void ubo_ring_on_swap(void) {
    if (!g_ring.ready) return;
    if (g_ring.has_tid && !pthread_equal(pthread_self(), g_ring.tid)) return;
    int prev_q = g_ring.cur_quad;
    if (u_glFenceSync) {
        if (g_ring.fence[prev_q] && u_glDeleteSync) u_glDeleteSync(g_ring.fence[prev_q]);
        g_ring.fence[prev_q] = u_glFenceSync(0x9117 /* GL_SYNC_GPU_COMMANDS_COMPLETE */, 0);
    }
    int next_q = (prev_q + 1) % RING_QUADS;
    if (g_ring.fence[next_q] && u_glClientWaitSync) {
        GLenum wr = u_glClientWaitSync(g_ring.fence[next_q], 0x0001 /* GL_SYNC_FLUSH_COMMANDS_BIT */, 1000000000ULL);
        if (wr == 0x911B || wr == 0x911D) {
            ALWAYSLOG("UBO_RING: fence wait status=0x%x quad=%d", wr, next_q);
        }
        if (u_glDeleteSync) u_glDeleteSync(g_ring.fence[next_q]);
        g_ring.fence[next_q] = 0;
    }
    uint64_t retiring_epoch = g_ring.quad_epoch[next_q];
    if (retiring_epoch != 0) {
        for (int s = 0; s < MAX_UBO_SLOTS; s++) {
            if (g_ubo_slot[s].used && g_ubo_slot[s].bound_seq == retiring_epoch) {
                g_slots_need_rebind |= (uint16_t)(1u << s);
            }
        }
    }
    g_ring.cur_quad = next_q;
    g_ring.cursor = 0;
    g_ring.quad_overflow_warned = 0;
    g_ring.quad_epoch[next_q] = ++g_ring.seq;
}

static void ubo_ring_flush_stale_slots(void) {
    if (__builtin_expect(!g_slots_need_rebind, 1)) return;
    if (!g_ring.ready || !g_ring.has_tid || !pthread_equal(pthread_self(), g_ring.tid)) return;
    for (int s = 0; s < MAX_UBO_SLOTS; s++) {
        if (!(g_slots_need_rebind & (1u << s))) continue;
        g_slots_need_rebind &= (uint16_t)~(1u << s);
        GLuint buf = g_ubo_slot[s].orig_buf;
        if (buf > 0 && buf < MAX_TRACK_BUFS) {
            TrackBuf *b = &g_bufs[buf];
            if (b->is_ubo && !b->overflow && b->shadow && b->size > 0) {
                if (!ubo_ring_upload_locked(buf)) {
                    ubo_fallback_sync_orig(buf);
                }
            }
        }
    }
}

static void ubo_track_alloc(GLuint buf, GLsizeiptr sz, const void *data, int is_ubo_hint) {
    if (buf == 0 || buf >= MAX_TRACK_BUFS) return;
    TrackBuf *b = &g_bufs[buf];
    b->ring_seq = 0;
    b->ring_quad = -1;
    if (is_ubo_hint) b->is_ubo = 1;
    if (sz <= 0 || sz > MAX_UBO_SHADOW) {
        b->overflow = 1;
        b->size = sz;
        return;
    }
    b->overflow = 0;
    if (b->is_ubo) {
        if (!b->shadow || b->size < sz) {
            unsigned char *ns = (unsigned char *)realloc(b->shadow, (size_t)sz);
            if (!ns) { b->overflow = 1; return; }
            b->shadow = ns;
        }
        if (data) memcpy(b->shadow, data, (size_t)sz);
        else memset(b->shadow, 0, (size_t)sz);
    } else if (b->shadow) {
        free(b->shadow);
        b->shadow = NULL;
    }
    b->size = sz;
}

static int ubo_try_subdata(GLuint buf, GLintptr off, GLsizeiptr sz, const void *data) {
    if (buf == 0 || buf >= MAX_TRACK_BUFS || !data || sz <= 0 || off < 0) return 0;
    TrackBuf *b = &g_bufs[buf];
    if (!b->is_ubo || b->overflow || b->size <= 0 || b->size > MAX_UBO_SHADOW || off + sz > b->size) return 0;
    if (!g_ring.tried) ubo_ring_init();
    if (!g_ring.ready || (g_ring.has_tid && !pthread_equal(pthread_self(), g_ring.tid))) return 0;
    if (!b->shadow) {
        b->shadow = (unsigned char *)calloc(1, (size_t)b->size);
        if (!b->shadow) { b->overflow = 1; return 0; }
    }
    memcpy(b->shadow + off, data, (size_t)sz);
    if (!ubo_ring_upload_locked(buf)) {
        ubo_fallback_sync_orig(buf);
    }
    return 1;
}

static int ubo_try_bind_indexed(GLuint idx, GLuint buf, GLintptr off, GLsizeiptr sz, int is_range) {
    if (idx >= MAX_UBO_SLOTS) return 0;
    ubo_resolve_gl();
    g_app_generic_ubo = buf;
    g_mesa_generic_ubo = buf;
    g_slots_need_rebind &= (uint16_t)~(1u << idx);
    if (buf == 0 || buf >= MAX_TRACK_BUFS) {
        g_ubo_slot[idx].used = 0;
        g_ubo_slot[idx].orig_buf = 0;
        g_ubo_slot[idx].bound_seq = 0;
        return 0;
    }
    TrackBuf *b = &g_bufs[buf];
    b->is_ubo = 1;
    if (b->size > 0 && b->size <= MAX_UBO_SHADOW && !b->shadow) {
        b->shadow = (unsigned char *)calloc(1, (size_t)b->size);
    }
    g_ubo_slot[idx].used = 1;
    g_ubo_slot[idx].orig_buf = buf;
    g_ubo_slot[idx].base_off = is_range ? off : 0;
    g_ubo_slot[idx].range_sz = is_range ? sz : 0;
    g_ubo_slot[idx].bound_seq = 0;
    if (!g_ring.ready || b->overflow || b->ring_seq == 0 || !g_ring.has_tid || !pthread_equal(pthread_self(), g_ring.tid)) {
        return 0;
    }
    if (b->ring_quad >= 0 && b->ring_seq == g_ring.quad_epoch[b->ring_quad]) {
        GLsizeiptr rsz = is_range ? sz : (b->size - off);
        if (rsz > 0 && off >= 0 && off + rsz <= b->size && u_glBindBufferRange) {
            u_glBindBufferRange(0x8A11, idx, g_ring.buf, (GLintptr)(b->ring_off + (size_t)off), rsz);
            g_ubo_slot[idx].bound_seq = b->ring_seq;
            g_mesa_generic_ubo = g_ring.buf;
            return 1;
        }
    }
    if (b->shadow && ubo_ring_upload_locked(buf)) {
        return 1;
    }
    ubo_fallback_sync_orig(buf);
    return 1;
}

typedef struct {
    long frame_val;
    GLuint val;
    long frame_avail;
    GLuint avail;
    GLuint last_val;
    unsigned char has_last;
} QueryCacheEntry;
static QueryCacheEntry g_q_cache[MAX_TRACK_QUERIES];

static GLuint g_cur_draw_fbo = 0;
static GLsizei g_cur_vp_w = 0;
static GLsizei g_cur_vp_h = 0;

static unsigned char g_sh_role[MAX_TRACK_SHADERS];
static char *g_blit_vs_src[MAX_TRACK_SHADERS];
static GLuint g_prog_vs_sh[MAX_TRACK_PROGS];
static GLuint g_prog_ps_sh[MAX_TRACK_PROGS];
static unsigned char g_is_blit_prog[MAX_TRACK_PROGS];
static GLuint g_sgsr_companion[MAX_TRACK_PROGS];
static GLint g_sgsr_sharp_loc[MAX_TRACK_PROGS];
static float g_sgsr_last_sharp[MAX_TRACK_PROGS];
static unsigned char g_sgsr_ubo_dirty[MAX_TRACK_PROGS];
static GLuint g_sgsr_ps_shader = 0;
static int g_sgsr_failed = 0;

static GLuint (*s_glCreateShader)(GLenum);
static void (*s_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
static void (*s_glCompileShader)(GLuint);
static void (*s_glGetShaderiv)(GLuint, GLenum, GLint *);
static void (*s_glGetShaderInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
static void (*s_glDeleteShader)(GLuint);
static GLuint (*s_glCreateProgram)(void);
static void (*s_glAttachShader)(GLuint, GLuint);
static void (*s_glBindAttribLocation)(GLuint, GLuint, const GLchar *);
static GLint (*s_glGetAttribLocation)(GLuint, const GLchar *);
static void (*s_glLinkProgram)(GLuint);
static void (*s_glGetProgramiv)(GLuint, GLenum, GLint *);
static void (*s_glGetProgramInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
static void (*s_glDeleteProgram)(GLuint);
static GLuint (*s_glGetUniformBlockIndex)(GLuint, const GLchar *);
static void (*s_glGetActiveUniformBlockiv)(GLuint, GLuint, GLenum, GLint *);
static void (*s_glUniformBlockBinding)(GLuint, GLuint, GLuint);
static GLint (*s_glGetUniformLocation)(GLuint, const GLchar *);
static void (*s_glUniform1f)(GLint, GLfloat);
static void (*s_glUseProgram)(GLuint);

static const char *k_sgsr1_blit_ps =
"#version 150\n"
"#extension GL_ARB_bindless_texture : require\n"
"#extension GL_ARB_gpu_shader5 : require\n"
"\n"
"#define SGSR_EDGE_THRESHOLD (8.0 / 255.0)\n"
"\n"
"layout (std140) uniform ps_all_per_item {\n"
"    vec4 ps_uv_scale;\n"
"    sampler2D ps_input_texture; vec2 ps_all_per_item_pad0;\n"
"} ps_all_per_item_data;\n"
"\n"
"uniform float u_sgsr_sharpness;\n"
"in vec2 xlv_TEXCOORD0;\n"
"out vec4 o_FragColor;\n"
"\n"
"float fastLanczos2(float x) {\n"
"    float wA = x - 4.0;\n"
"    float wB = x * wA - wA;\n"
"    wA *= wA;\n"
"    return wB * wA;\n"
"}\n"
"\n"
"vec2 edgeDirection(vec4 left, vec4 right) {\n"
"    vec2 delta;\n"
"    delta.x = (right.x - left.z) + (right.w - left.y);\n"
"    delta.y = (right.x - left.z) - (right.w - left.y);\n"
"    return delta * inversesqrt(dot(delta, delta) + 3.075740e-05);\n"
"}\n"
"\n"
"vec2 weightY(float dx, float dy, float c, vec3 data) {\n"
"    float std = data.x;\n"
"    vec2 dir = data.yz;\n"
"    float edgeDis = (dx * dir.y) + (dy * dir.x);\n"
"    float x = fma(edgeDis * edgeDis, (clamp(c * c * std, 0.0, 1.0) * 0.7 - 1.0), (dx * dx + dy * dy));\n"
"    float w = fastLanczos2(x);\n"
"    return vec2(w, w * c);\n"
"}\n"
"\n"
"void main() {\n"
"    vec4 uv_scale = ps_all_per_item_data.ps_uv_scale;\n"
"    if (uv_scale.z <= 1.01 && uv_scale.w <= 1.01) {\n"
"        vec2 uv = min(xlv_TEXCOORD0 * uv_scale.xy, uv_scale.zw);\n"
"        o_FragColor = texture(ps_all_per_item_data.ps_input_texture, uv);\n"
"        return;\n"
"    }\n"
"    vec2 texSize = max(floor(uv_scale.zw / max(uv_scale.xy, vec2(1.0e-5)) + vec2(1.0)), vec2(1.0));\n"
"    vec2 invTexSize = 1.0 / texSize;\n"
"    vec2 maxUV = uv_scale.zw * invTexSize;\n"
"    vec2 uv = min(xlv_TEXCOORD0 * uv_scale.xy, maxUV);\n"
"    vec4 pix = texture(ps_all_per_item_data.ps_input_texture, uv);\n"
"\n"
"    if (abs(dFdx(xlv_TEXCOORD0.x * uv_scale.x)) * texSize.x >= 0.98 ||\n"
"        abs(dFdy(xlv_TEXCOORD0.y * uv_scale.y)) * texSize.y >= 0.98) {\n"
"        o_FragColor = pix;\n"
"        return;\n"
"    }\n"
"\n"
"    vec2 maxG = max(maxUV - 0.55 * invTexSize, vec2(0.0));\n"
"    #define SGSR_G(p) textureGather(ps_all_per_item_data.ps_input_texture, clamp((p), vec2(0.0), maxG), 1)\n"
"\n"
"    vec2 imgCoord = uv * texSize + vec2(-0.5, 0.5);\n"
"    vec2 imgCoordPixel = floor(imgCoord);\n"
"    vec2 coord = imgCoordPixel * invTexSize;\n"
"    vec2 pl = imgCoord - imgCoordPixel;\n"
"\n"
"    vec4 left = SGSR_G(coord);\n"
"    float edgeVote = abs(left.z - left.y) + abs(pix.g - left.y) + abs(pix.g - left.z);\n"
"\n"
"    if (edgeVote > SGSR_EDGE_THRESHOLD) {\n"
"        coord.x += invTexSize.x;\n"
"        vec4 right = SGSR_G(coord + vec2(invTexSize.x, 0.0));\n"
"        vec4 upDown;\n"
"        upDown.xy = SGSR_G(coord + vec2(0.0, -invTexSize.y)).wz;\n"
"        upDown.zw = SGSR_G(coord + vec2(0.0,  invTexSize.y)).yx;\n"
"\n"
"        float mean = (left.y + left.z + right.x + right.w) * 0.25;\n"
"        left   -= vec4(mean);\n"
"        right  -= vec4(mean);\n"
"        upDown -= vec4(mean);\n"
"        float pixY = pix.g - mean;\n"
"\n"
"        float sum = dot(abs(left) + abs(right) + abs(upDown), vec4(1.0));\n"
"        float sumMean = 1.014185e+01 / max(sum, 1.0e-5);\n"
"        float std = sumMean * sumMean;\n"
"        vec3 data = vec3(std, edgeDirection(left, right));\n"
"\n"
"        vec2 aWY = weightY(pl.x,       pl.y + 1.0, upDown.x, data);\n"
"        aWY     += weightY(pl.x - 1.0, pl.y + 1.0, upDown.y, data);\n"
"        aWY     += weightY(pl.x - 1.0, pl.y - 2.0, upDown.z, data);\n"
"        aWY     += weightY(pl.x,       pl.y - 2.0, upDown.w, data);\n"
"        aWY     += weightY(pl.x + 1.0, pl.y - 1.0, left.x,   data);\n"
"        aWY     += weightY(pl.x,       pl.y - 1.0, left.y,   data);\n"
"        aWY     += weightY(pl.x,       pl.y,       left.z,   data);\n"
"        aWY     += weightY(pl.x + 1.0, pl.y,       left.w,   data);\n"
"        aWY     += weightY(pl.x - 1.0, pl.y - 1.0, right.x,  data);\n"
"        aWY     += weightY(pl.x - 2.0, pl.y - 1.0, right.y,  data);\n"
"        aWY     += weightY(pl.x - 2.0, pl.y,       right.z,  data);\n"
"        aWY     += weightY(pl.x - 1.0, pl.y,       right.w,  data);\n"
"\n"
"        float finalY = (abs(aWY.x) > 1.0e-5) ? (aWY.y / aWY.x) : pixY;\n"
"        float max4 = max(max(left.y, left.z), max(right.x, right.w));\n"
"        float min4 = min(min(left.y, left.z), min(right.x, right.w));\n"
"        finalY = clamp(u_sgsr_sharpness * finalY, min4, max4);\n"
"        float deltaY = finalY - pixY;\n"
"        pix.rgb = clamp(pix.rgb + vec3(deltaY), 0.0, 1.0);\n"
"    }\n"
"    #undef SGSR_G\n"
"    o_FragColor = pix;\n"
"}\n";

static void sgsr_resolve_gl(void) {
    static int resolved = 0;
    if (resolved) return;
    resolved = 1;
    s_glCreateShader           = (GLuint (*)(GLenum))resolve("glCreateShader");
    s_glShaderSource           = (void (*)(GLuint, GLsizei, const GLchar *const *, const GLint *))resolve("glShaderSource");
    s_glCompileShader          = (void (*)(GLuint))resolve("glCompileShader");
    s_glGetShaderiv            = (void (*)(GLuint, GLenum, GLint *))resolve("glGetShaderiv");
    s_glGetShaderInfoLog       = (void (*)(GLuint, GLsizei, GLsizei *, GLchar *))resolve("glGetShaderInfoLog");
    s_glDeleteShader           = (void (*)(GLuint))resolve("glDeleteShader");
    s_glCreateProgram          = (GLuint (*)(void))resolve("glCreateProgram");
    s_glAttachShader           = (void (*)(GLuint, GLuint))resolve("glAttachShader");
    s_glBindAttribLocation     = (void (*)(GLuint, GLuint, const GLchar *))resolve("glBindAttribLocation");
    s_glGetAttribLocation      = (GLint (*)(GLuint, const GLchar *))resolve("glGetAttribLocation");
    s_glLinkProgram            = (void (*)(GLuint))resolve("glLinkProgram");
    s_glGetProgramiv           = (void (*)(GLuint, GLenum, GLint *))resolve("glGetProgramiv");
    s_glGetProgramInfoLog      = (void (*)(GLuint, GLsizei, GLsizei *, GLchar *))resolve("glGetProgramInfoLog");
    s_glDeleteProgram          = (void (*)(GLuint))resolve("glDeleteProgram");
    s_glGetUniformBlockIndex   = (GLuint (*)(GLuint, const GLchar *))resolve("glGetUniformBlockIndex");
    s_glGetActiveUniformBlockiv = (void (*)(GLuint, GLuint, GLenum, GLint *))resolve("glGetActiveUniformBlockiv");
    s_glUniformBlockBinding    = (void (*)(GLuint, GLuint, GLuint))resolve("glUniformBlockBinding");
    s_glGetUniformLocation     = (GLint (*)(GLuint, const GLchar *))resolve("glGetUniformLocation");
    s_glUniform1f              = (void (*)(GLint, GLfloat))resolve("glUniform1f");
    s_glUseProgram             = (void (*)(GLuint))resolve("glUseProgram");
}

static void sgsr_sync_ubos(GLuint orig_prog, GLuint sp) {
    static const char *names[2] = { "vs_all_per_item", "ps_all_per_item" };
    for (int i = 0; i < 2; i++) {
        GLuint oidx = s_glGetUniformBlockIndex(orig_prog, names[i]);
        GLuint sidx = s_glGetUniformBlockIndex(sp, names[i]);
        if (oidx != 0xFFFFFFFFu && sidx != 0xFFFFFFFFu) {
            GLint bind = 0;
            s_glGetActiveUniformBlockiv(orig_prog, oidx, 0x8A3F /* GL_UNIFORM_BLOCK_BINDING */, &bind);
            s_glUniformBlockBinding(sp, sidx, (GLuint)bind);
        }
    }
    g_sgsr_ubo_dirty[orig_prog] = 0;
}

static GLuint sgsr_ensure_prog(GLuint orig_prog) {
    if (g_sgsr_failed || orig_prog == 0 || orig_prog >= MAX_TRACK_PROGS) return 0;
    if (g_sgsr_companion[orig_prog]) return g_sgsr_companion[orig_prog];
    sgsr_resolve_gl();
    if (!s_glCreateShader || !s_glShaderSource || !s_glCompileShader || !s_glGetShaderiv ||
        !s_glCreateProgram || !s_glAttachShader || !s_glLinkProgram || !s_glGetProgramiv ||
        !s_glGetUniformBlockIndex || !s_glGetActiveUniformBlockiv || !s_glUniformBlockBinding ||
        !s_glUseProgram) {
        g_sgsr_failed = 1;
        return 0;
    }
    if (!g_sgsr_ps_shader) {
        GLuint ps = s_glCreateShader(0x8B30 /* GL_FRAGMENT_SHADER */);
        const GLchar *src = k_sgsr1_blit_ps;
        s_glShaderSource(ps, 1, &src, NULL);
        s_glCompileShader(ps);
        GLint ok = 0;
        s_glGetShaderiv(ps, 0x8B81 /* GL_COMPILE_STATUS */, &ok);
        if (!ok) {
            char ilog[512] = {0};
            if (s_glGetShaderInfoLog) s_glGetShaderInfoLog(ps, sizeof(ilog) - 1, NULL, ilog);
            ALWAYSLOG("SGSR: fragment shader compile FAILED: %s", ilog);
            if (s_glDeleteShader) s_glDeleteShader(ps);
            g_sgsr_failed = 1;
            return 0;
        }
        g_sgsr_ps_shader = ps;
    }
    GLuint vs_orig = g_prog_vs_sh[orig_prog];
    GLuint vs_new = 0;
    const char *vs_src = (vs_orig > 0 && vs_orig < MAX_TRACK_SHADERS) ? g_blit_vs_src[vs_orig] : NULL;
    if (vs_src) {
        vs_new = s_glCreateShader(0x8B31 /* GL_VERTEX_SHADER */);
        const GLchar *src = vs_src;
        s_glShaderSource(vs_new, 1, &src, NULL);
        s_glCompileShader(vs_new);
        GLint ok = 0;
        s_glGetShaderiv(vs_new, 0x8B81, &ok);
        if (!ok) {
            if (s_glDeleteShader) s_glDeleteShader(vs_new);
            vs_new = 0;
        }
    }
    GLuint vs_use = vs_new ? vs_new : vs_orig;
    if (!vs_use) { g_sgsr_failed = 1; return 0; }

    GLuint sp = s_glCreateProgram();
    s_glAttachShader(sp, vs_use);
    s_glAttachShader(sp, g_sgsr_ps_shader);
    if (s_glGetAttribLocation && s_glBindAttribLocation) {
        GLint aloc = s_glGetAttribLocation(orig_prog, "attr_position");
        if (aloc >= 0) s_glBindAttribLocation(sp, (GLuint)aloc, "attr_position");
    }
    s_glLinkProgram(sp);
    if (vs_new && s_glDeleteShader) s_glDeleteShader(vs_new);

    GLint lok = 0;
    s_glGetProgramiv(sp, 0x8B82 /* GL_LINK_STATUS */, &lok);
    if (!lok) {
        char ilog[512] = {0};
        if (s_glGetProgramInfoLog) s_glGetProgramInfoLog(sp, sizeof(ilog) - 1, NULL, ilog);
        ALWAYSLOG("SGSR: program link FAILED (orig=%u): %s", orig_prog, ilog);
        if (s_glDeleteProgram) s_glDeleteProgram(sp);
        g_sgsr_failed = 1;
        return 0;
    }
    sgsr_sync_ubos(orig_prog, sp);
    g_sgsr_sharp_loc[orig_prog] = s_glGetUniformLocation ? s_glGetUniformLocation(sp, "u_sgsr_sharpness") : -1;
    g_sgsr_last_sharp[orig_prog] = -1.0f;
    g_sgsr_companion[orig_prog] = sp;
    ALWAYSLOG("SGSR: active companion prog=%u for orig=%u (sharp=%.2f loc=%d)",
              sp, orig_prog, opt_sgsr_sharpness(), g_sgsr_sharp_loc[orig_prog]);
    return sp;
}

static GLuint sgsr_pre_draw(GLuint cur_prog) {
    if (__builtin_expect(!opt_sgsr() || g_sgsr_failed || cur_prog == 0 || cur_prog >= MAX_TRACK_PROGS ||
                         !g_is_blit_prog[cur_prog] || g_cur_draw_fbo != 0 ||
                         g_cur_vp_w < 800 || g_cur_vp_h < 450, 1)) {
        return 0;
    }
    GLuint sp = sgsr_ensure_prog(cur_prog);
    if (!sp) return 0;
    if (g_sgsr_ubo_dirty[cur_prog]) sgsr_sync_ubos(cur_prog, sp);
    s_glUseProgram(sp);
    if (g_sgsr_sharp_loc[cur_prog] >= 0 && s_glUniform1f) {
        float sh = opt_sgsr_sharpness();
        if (sh != g_sgsr_last_sharp[cur_prog]) {
            s_glUniform1f(g_sgsr_sharp_loc[cur_prog], sh);
            g_sgsr_last_sharp[cur_prog] = sh;
        }
    }
    return cur_prog;
}

static void sgsr_post_draw(GLuint orig_prog) {
    if (orig_prog && s_glUseProgram) s_glUseProgram(orig_prog);
}
/* --- end w218 core --- */

static unsigned char g_is_panel_prog[MAX_TRACK_PROGS];
static GLuint g_cur_prog = 0;

static void (*p_glAttachShader)(GLuint program, GLuint shader);
void glAttachShader(GLuint program, GLuint shader) {
    if (!p_glAttachShader) p_glAttachShader = (void (*)(GLuint program, GLuint shader))resolve("glAttachShader");
    if (!p_glAttachShader) { LOG("missing %s", "glAttachShader"); return (void)0; }
    if (program > 0 && program < MAX_TRACK_PROGS && shader > 0 && shader < MAX_TRACK_SHADERS) {
        if (g_sh_role[shader] == SH_ROLE_BLIT_VS || g_sh_type[shader] == 0x8B31) g_prog_vs_sh[program] = shader;
        if (g_sh_role[shader] == SH_ROLE_BLIT_PS || g_sh_type[shader] == 0x8B30) g_prog_ps_sh[program] = shader;
        if (g_prog_vs_sh[program] && g_prog_ps_sh[program] &&
            g_sh_role[g_prog_vs_sh[program]] == SH_ROLE_BLIT_VS &&
            g_sh_role[g_prog_ps_sh[program]] == SH_ROLE_BLIT_PS) {
            g_is_blit_prog[program] = 1;
        }
    }
    if (__builtin_expect(wdbg(), 0) && program > 0 && program < MAX_TRACK_PROGS && shader > 0) {
        pthread_mutex_lock(&g_sh_mtx);
        for (int i = 0; i < 4; i++) {
            if (g_prog_sh[program][i] == shader) break;
            if (g_prog_sh[program][i] == 0) { g_prog_sh[program][i] = shader; break; }
        }
        if (shader < MAX_TRACK_SHADERS && g_sh_src[shader] &&
            (strstr(g_sh_src[shader], "panel_effects_data") || strstr(g_sh_src[shader], "scanlines_texture"))) {
            g_is_panel_prog[program] = 1;
            LOG("PANEL: detected panel_face program=%u (shader=%u)", program, shader);
        }
        pthread_mutex_unlock(&g_sh_mtx);
    }
    return p_glAttachShader(program, shader);
}

static void (*p_glBeginQuery)(GLenum target, GLuint id);
void glBeginQuery(GLenum target, GLuint id) {
    if (opt_query_mode() == 2 && (target == 0x8914 || target == 0x8C2F || target == 0x8D6A)) return;
    if (id > 0 && id < MAX_TRACK_QUERIES) {
        g_q_cache[id].frame_avail = 0;
        g_q_cache[id].frame_val = 0;
    }
    if (!p_glBeginQuery) p_glBeginQuery = (void (*)(GLenum target, GLuint id))resolve("glBeginQuery");
    if (!p_glBeginQuery) { LOG("missing %s", "glBeginQuery"); return (void)0; }
    return p_glBeginQuery(target, id);
}

static void (*p_glBindAttribLocation)(GLuint program, GLuint index, const GLchar *name);
void glBindAttribLocation(GLuint program, GLuint index, const GLchar *name) {
    if (!p_glBindAttribLocation) p_glBindAttribLocation = (void (*)(GLuint program, GLuint index, const GLchar *name))resolve("glBindAttribLocation");
    if (!p_glBindAttribLocation) { LOG("missing %s", "glBindAttribLocation"); return (void)0; }
    return p_glBindAttribLocation(program, index, name);
}

static void (*p_glBindBuffer)(GLenum target, GLuint buffer);
void glBindBuffer(GLenum target, GLuint buffer) {
    if (!p_glBindBuffer) p_glBindBuffer = (void (*)(GLenum target, GLuint buffer))resolve("glBindBuffer");
    if (!p_glBindBuffer) { LOG("missing %s", "glBindBuffer"); return (void)0; }
    if (target == 0x8A11) {
        g_app_generic_ubo = buffer;
        g_mesa_generic_ubo = buffer;
        if (buffer > 0 && buffer < MAX_TRACK_BUFS) g_bufs[buffer].is_ubo = 1;
    } else if (target != 0x8F36 && target != 0x8F37 && buffer > 0 && buffer < MAX_TRACK_BUFS) {
        g_bufs[buffer].overflow = 1;
        g_bufs[buffer].is_ubo = 0;
    }
    return p_glBindBuffer(target, buffer);
}

static void (*p_glBindBufferBase)(GLenum target, GLuint index, GLuint buffer);
void glBindBufferBase(GLenum target, GLuint index, GLuint buffer) {
    if (!p_glBindBufferBase) p_glBindBufferBase = (void (*)(GLenum target, GLuint index, GLuint buffer))resolve("glBindBufferBase");
    if (!p_glBindBufferBase) { LOG("missing %s", "glBindBufferBase"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glBindBufferBase(tgt=0x%x idx=%u buf=%u)", target, index, buffer);
    if (target == 0x8A11 && ubo_try_bind_indexed(index, buffer, 0, 0, 0)) return;
    return p_glBindBufferBase(target, index, buffer);
}

static void (*p_glBindBufferRange)(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size);
void glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size) {
    if (!p_glBindBufferRange) p_glBindBufferRange = (void (*)(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size))resolve("glBindBufferRange");
    if (!p_glBindBufferRange) { LOG("missing %s", "glBindBufferRange"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glBindBufferRange(tgt=0x%x idx=%u buf=%u off=%ld sz=%ld)", target, index, buffer, (long)offset, (long)size);
    if (target == 0x8A11 && ubo_try_bind_indexed(index, buffer, offset, size, 1)) return;
    return p_glBindBufferRange(target, index, buffer, offset, size);
}

static void (*p_glBindFramebuffer)(GLenum target, GLuint framebuffer);
static void (*p_glReadPixels_tr)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *);
static void (*p_glGetIntegerv_tr)(GLenum, GLint *);
static GLenum (*p_glCheckFramebufferStatus_tr)(GLenum);

void glBindFramebuffer(GLenum target, GLuint framebuffer) {
    if (!p_glBindFramebuffer) p_glBindFramebuffer = (void (*)(GLenum target, GLuint framebuffer))resolve("glBindFramebuffer");
    if (!p_glBindFramebuffer) { LOG("missing %s", "glBindFramebuffer"); return (void)0; }
    if (atomic_load(&g_trace) && (target == 0x8D40 || target == 0x8CA9)) {
        if (!p_glReadPixels_tr) p_glReadPixels_tr = (void (*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *))resolve("glReadPixels");
        if (!p_glGetIntegerv_tr) p_glGetIntegerv_tr = (void (*)(GLenum, GLint *))resolve("glGetIntegerv");
        if (!p_glCheckFramebufferStatus_tr) p_glCheckFramebufferStatus_tr = (GLenum (*)(GLenum))resolve("glCheckFramebufferStatus");
        if (!p_glGetError_tr) p_glGetError_tr = (GLenum (*)(void))resolve("glGetError");
        GLenum err_in = p_glGetError_tr ? p_glGetError_tr() : 0;
        int prev = -1, prev_rd = -1, vp[4] = {0, 0, 1, 1};
        unsigned char p0[4] = {0}, pm[4] = {0};
        if (p_glGetIntegerv_tr) {
            p_glGetIntegerv_tr(0x8CA6, &prev);
            p_glGetIntegerv_tr(0x8CAA, &prev_rd);
            p_glGetIntegerv_tr(0x0BA2, vp);
        }
        if (prev >= 0 && prev != prev_rd) p_glBindFramebuffer(0x8CA8, (GLuint)prev);
        unsigned st = p_glCheckFramebufferStatus_tr ? p_glCheckFramebufferStatus_tr(0x8CA8) : 0;
        if (p_glReadPixels_tr && st == 0x8CD5) {
            int mx = vp[0] + vp[2] / 2, my = vp[1] + vp[3] / 2;
            p_glReadPixels_tr(0, 0, 1, 1, 0x1908, 0x1401, p0);
            p_glReadPixels_tr(mx > 0 ? mx : 0, my > 0 ? my : 0, 1, 1, 0x1908, 0x1401, pm);
        }
        if (prev >= 0 && prev != prev_rd) p_glBindFramebuffer(0x8CA8, (GLuint)prev_rd);
        GLenum err_rp = p_glGetError_tr ? p_glGetError_tr() : 0;
        if (p_glGetError_tr) while (p_glGetError_tr() != 0) {}
        tlog("FBO switch(target=0x%x): prev=%d(rd=%d,stat=0x%x,err=0x%x,rperr=0x%x,p0=%02x%02x%02x%02x,mid=%02x%02x%02x%02x) -> next=%u",
             target, prev, prev_rd, st, err_in, err_rp,
             p0[0], p0[1], p0[2], p0[3], pm[0], pm[1], pm[2], pm[3], framebuffer);
    }
    if (target == 0x8D40 || target == 0x8CA9) g_cur_draw_fbo = framebuffer;
    return p_glBindFramebuffer(target, framebuffer);
}

static void (*p_glBindImageTexture)(GLuint unit, GLuint texture, GLint level, GLboolean layered, GLint layer, GLenum access, GLenum format);
void glBindImageTexture(GLuint unit, GLuint texture, GLint level, GLboolean layered, GLint layer, GLenum access, GLenum format) {
    if (!p_glBindImageTexture) p_glBindImageTexture = (void (*)(GLuint unit, GLuint texture, GLint level, GLboolean layered, GLint layer, GLenum access, GLenum format))resolve("glBindImageTexture");
    if (!p_glBindImageTexture) { LOG("missing %s", "glBindImageTexture"); return (void)0; }
    return p_glBindImageTexture(unit, texture, level, layered, layer, access, format);
}

static void (*p_glBindSampler)(GLuint unit, GLuint sampler);
void glBindSampler(GLuint unit, GLuint sampler) {
    if (!p_glBindSampler) p_glBindSampler = (void (*)(GLuint unit, GLuint sampler))resolve("glBindSampler");
    if (!p_glBindSampler) { LOG("missing %s", "glBindSampler"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glBindSampler(u%u samp=%u)", unit, sampler);
    return p_glBindSampler(unit, sampler);
}

static void (*p_glBindTexture)(GLenum target, GLuint texture);
void glBindTexture(GLenum target, GLuint texture) {
    if (!p_glBindTexture) p_glBindTexture = (void (*)(GLenum target, GLuint texture))resolve("glBindTexture");
    if (!p_glBindTexture) { LOG("missing %s", "glBindTexture"); return (void)0; }
    if (target == 0x0DE1 && g_active_unit < 64) g_bound_tex2d[g_active_unit] = texture;
    if (atomic_load(&g_trace)) tlog("glBindTexture(u%u tgt=0x%x tex=%u)", g_active_unit, target, texture);
    return p_glBindTexture(target, texture);
}

static void (*p_glBlendEquation)(GLenum mode);
void glBlendEquation(GLenum mode) {
    if (!p_glBlendEquation) p_glBlendEquation = (void (*)(GLenum mode))resolve("glBlendEquation");
    if (!p_glBlendEquation) { LOG("missing %s", "glBlendEquation"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glBlendEquation(0x%x)", mode);
    return p_glBlendEquation(mode);
}

static void (*p_glBlendFunc)(GLenum sfactor, GLenum dfactor);
void glBlendFunc(GLenum sfactor, GLenum dfactor) {
    if (!p_glBlendFunc) p_glBlendFunc = (void (*)(GLenum sfactor, GLenum dfactor))resolve("glBlendFunc");
    if (!p_glBlendFunc) { LOG("missing %s", "glBlendFunc"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glBlendFunc(0x%x, 0x%x)", sfactor, dfactor);
    return p_glBlendFunc(sfactor, dfactor);
}

static void (*p_glBlendFuncSeparate)(GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha);
void glBlendFuncSeparate(GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha) {
    if (!p_glBlendFuncSeparate) p_glBlendFuncSeparate = (void (*)(GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha))resolve("glBlendFuncSeparate");
    if (!p_glBlendFuncSeparate) { LOG("missing %s", "glBlendFuncSeparate"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glBlendFuncSeparate(0x%x,0x%x, 0x%x,0x%x)", sfactorRGB, dfactorRGB, sfactorAlpha, dfactorAlpha);
    return p_glBlendFuncSeparate(sfactorRGB, dfactorRGB, sfactorAlpha, dfactorAlpha);
}

static unsigned char g_glx_512[MAX_TRACK_TEXS];

static void (*p_glBlitFramebuffer)(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter);
void glBlitFramebuffer(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter) {
    if (!p_glBlitFramebuffer) p_glBlitFramebuffer = (void (*)(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter))resolve("glBlitFramebuffer");
    if (!p_glBlitFramebuffer) { LOG("missing %s", "glBlitFramebuffer"); return (void)0; }
    if (atomic_load(&g_trace))
        tlog("glBlitFramebuffer(%d,%d-%d,%d -> %d,%d-%d,%d mask=0x%x filter=0x%x)",
             srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, mask, filter);
    p_glBlitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, mask, filter);
    if (__builtin_expect(wdbg(), 0)) {
        static int pc;
        if (pc < 30 || (pc < 80 && (srcX1 == 512 || dstX1 == 512))) {
            pc++;
            if (!p_glReadPixels_tr) p_glReadPixels_tr = (void (*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *))resolve("glReadPixels");
            if (!p_glGetIntegerv_tr) p_glGetIntegerv_tr = (void (*)(GLenum, GLint *))resolve("glGetIntegerv");
            unsigned char px[4] = {0}; int rfbo = -1, dfbo = -1;
            if (p_glGetIntegerv_tr) { p_glGetIntegerv_tr(0x8CAA, &rfbo); p_glGetIntegerv_tr(0x8CA6, &dfbo); }
            if (p_glReadPixels_tr && dstX1 >= 256 && dstY1 >= 256 && p_glBindFramebuffer) {
                p_glBindFramebuffer(0x8CA8, (GLuint)dfbo);
                p_glReadPixels_tr((dstX0 + dstX1) / 2, (dstY0 + dstY1) / 2, 1, 1, 0x1908, 0x1401, px);
                p_glBindFramebuffer(0x8CA8, (GLuint)rfbo);
            }
            LOG("PANEL glBlitFB #%d r=%d->d=%d (%d,%d-%d,%d -> %d,%d-%d,%d m=0x%x f=0x%x) mid=%02x%02x%02x%02x",
                pc, rfbo, dfbo, srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, mask, filter, px[0], px[1], px[2], px[3]);
        }
    }
}

static void (*p_glBufferData)(GLenum, GLsizeiptr, const void *, GLenum);
void glBufferData(GLenum t, GLsizeiptr sz, const void *d, GLenum usage) {
    if (!p_glBufferData) p_glBufferData = (void (*)(GLenum, GLsizeiptr, const void *, GLenum))resolve("glBufferData");
    static int bad;
    if (!p_glBufferData) { if (bad++ < 5) LOG("missing glBufferData"); return; }
    if (t == 0x8A11) {
        ubo_ring_sync_generic_binding();
        ubo_track_alloc(g_app_generic_ubo, sz, d, 1);
    }
    p_glBufferData(t, sz, d, usage);
    if (bad < 1 && (sz > 8 * 1024 * 1024 || d == 0)) { bad++; LOG("glBufferData(t=0x%x size=%ld data=%p)", t, (long)sz, d); }
}

static void (*p_glBufferSubData)(GLenum target, GLintptr offset, GLsizeiptr size, const void *data);
void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data) {
    if (!p_glBufferSubData) p_glBufferSubData = (void (*)(GLenum target, GLintptr offset, GLsizeiptr size, const void *data))resolve("glBufferSubData");
    if (!p_glBufferSubData) { LOG("missing %s", "glBufferSubData"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glBufferSubData(tgt=0x%x off=%ld sz=%ld)", target, (long)offset, (long)size);
    if (target == 0x8A11) {
        if (ubo_try_subdata(g_app_generic_ubo, offset, size, data)) return;
        ubo_ring_sync_generic_binding();
    }
    return p_glBufferSubData(target, offset, size, data);
}

static void (*p_glClear)(GLbitfield mask);
void glClear(GLbitfield mask) {
    if (!p_glClear) p_glClear = (void (*)(GLbitfield mask))resolve("glClear");
    if (!p_glClear) { LOG("missing %s", "glClear"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glClear(0x%x)", mask);
    return p_glClear(mask);
}

static void (*p_glClearColor)(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha);
void glClearColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha) {
    if (!p_glClearColor) p_glClearColor = (void (*)(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha))resolve("glClearColor");
    if (!p_glClearColor) { LOG("missing %s", "glClearColor"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glClearColor(%.3f,%.3f,%.3f,%.3f)", red, green, blue, alpha);
    return p_glClearColor(red, green, blue, alpha);
}

static void (*p_glClearDepthf)(GLfloat d);
void glClearDepthf(GLfloat d) {
    if (!p_glClearDepthf) p_glClearDepthf = (void (*)(GLfloat d))resolve("glClearDepthf");
    if (!p_glClearDepthf) { LOG("missing %s", "glClearDepthf"); return (void)0; }
    return p_glClearDepthf(d);
}

static void (*p_glClearStencil)(GLint s);
void glClearStencil(GLint s) {
    if (!p_glClearStencil) p_glClearStencil = (void (*)(GLint s))resolve("glClearStencil");
    if (!p_glClearStencil) { LOG("missing %s", "glClearStencil"); return (void)0; }
    return p_glClearStencil(s);
}

static GLenum (*p_glClientWaitSync)(GLsync sync, GLbitfield flags, GLuint64 timeout);
GLenum glClientWaitSync(GLsync sync, GLbitfield flags, GLuint64 timeout) {
    if (!p_glClientWaitSync) p_glClientWaitSync = (GLenum (*)(GLsync sync, GLbitfield flags, GLuint64 timeout))resolve("glClientWaitSync");
    if (!p_glClientWaitSync) { LOG("missing %s", "glClientWaitSync"); return (GLenum)0; }
    return p_glClientWaitSync(sync, flags, timeout);
}

static void (*p_glColorMask)(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha);
void glColorMask(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha) {
    if (!p_glColorMask) p_glColorMask = (void (*)(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha))resolve("glColorMask");
    if (!p_glColorMask) { LOG("missing %s", "glColorMask"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glColorMask(%d,%d,%d,%d)", red, green, blue, alpha);
    return p_glColorMask(red, green, blue, alpha);
}

static void (*p_glCompileShader)(GLuint shader);
void glCompileShader(GLuint shader) {
    if (!p_glCompileShader) p_glCompileShader = (void (*)(GLuint shader))resolve("glCompileShader");
    if (!p_glCompileShader) { LOG("missing %s", "glCompileShader"); return (void)0; }
    return p_glCompileShader(shader);
}

static void (*p_glCompressedTexImage2D)(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLint border, GLsizei imageSize, const void *data);
void glCompressedTexImage2D(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLint border, GLsizei imageSize, const void *data) {
    if (!p_glCompressedTexImage2D) p_glCompressedTexImage2D = (void (*)(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLint border, GLsizei imageSize, const void *data))resolve("glCompressedTexImage2D");
    if (!p_glCompressedTexImage2D) { LOG("missing %s", "glCompressedTexImage2D"); return (void)0; }
    return p_glCompressedTexImage2D(target, level, internalformat, width, height, border, imageSize, data);
}

static void (*p_glCompressedTexImage3D)(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLsizei imageSize, const void *data);
void glCompressedTexImage3D(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLsizei imageSize, const void *data) {
    if (!p_glCompressedTexImage3D) p_glCompressedTexImage3D = (void (*)(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLsizei imageSize, const void *data))resolve("glCompressedTexImage3D");
    if (!p_glCompressedTexImage3D) { LOG("missing %s", "glCompressedTexImage3D"); return (void)0; }
    return p_glCompressedTexImage3D(target, level, internalformat, width, height, depth, border, imageSize, data);
}

static void (*p_glCopyTexSubImage2D)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height);
void glCopyTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height) {
    if (!p_glCopyTexSubImage2D) p_glCopyTexSubImage2D = (void (*)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint x, GLint y, GLsizei width, GLsizei height))resolve("glCopyTexSubImage2D");
    if (!p_glCopyTexSubImage2D) { LOG("missing %s", "glCopyTexSubImage2D"); return (void)0; }
    return p_glCopyTexSubImage2D(target, level, xoffset, yoffset, x, y, width, height);
}

static void (*p_glCopyTexSubImage3D)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLint x, GLint y, GLsizei width, GLsizei height);
void glCopyTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLint x, GLint y, GLsizei width, GLsizei height) {
    if (!p_glCopyTexSubImage3D) p_glCopyTexSubImage3D = (void (*)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLint x, GLint y, GLsizei width, GLsizei height))resolve("glCopyTexSubImage3D");
    if (!p_glCopyTexSubImage3D) { LOG("missing %s", "glCopyTexSubImage3D"); return (void)0; }
    return p_glCopyTexSubImage3D(target, level, xoffset, yoffset, zoffset, x, y, width, height);
}

static GLuint (*p_glCreateProgram)(void);
GLuint glCreateProgram(void) {
    if (!p_glCreateProgram) p_glCreateProgram = (GLuint (*)(void))resolve("glCreateProgram");
    GLuint r = p_glCreateProgram ? p_glCreateProgram() : 0;
    LOG("glCreateProgram() = %u", r);
    return r;
}

static GLuint (*p_glCreateShader)(GLenum);
GLuint glCreateShader(GLenum type) {
    if (!p_glCreateShader) p_glCreateShader = (GLuint (*)(GLenum))resolve("glCreateShader");
    GLuint r = p_glCreateShader ? p_glCreateShader(type) : 0;
    if (r > 0 && r < MAX_TRACK_SHADERS) {
        g_sh_type[r] = type;
        g_sh_role[r] = SH_ROLE_NONE;
    }
    LOG("glCreateShader(0x%x) = %u", type, r);
    return r;
}

static GLuint (*p_glCreateShaderProgramv)(GLenum type, GLsizei count, const GLchar *const*strings);
GLuint glCreateShaderProgramv(GLenum type, GLsizei count, const GLchar *const*strings) {
    if (!p_glCreateShaderProgramv) p_glCreateShaderProgramv = (GLuint (*)(GLenum type, GLsizei count, const GLchar *const*strings))resolve("glCreateShaderProgramv");
    if (!p_glCreateShaderProgramv) { LOG("missing %s", "glCreateShaderProgramv"); return (GLuint)0; }
    return p_glCreateShaderProgramv(type, count, strings);
}

static void (*p_glCullFace)(GLenum mode);
void glCullFace(GLenum mode) {
    if (!p_glCullFace) p_glCullFace = (void (*)(GLenum mode))resolve("glCullFace");
    if (!p_glCullFace) { LOG("missing %s", "glCullFace"); return (void)0; }
    return p_glCullFace(mode);
}

static void (*p_glDeleteBuffers)(GLsizei, const GLuint *);
void glDeleteBuffers(GLsizei n, const GLuint *buffers) {
    if (!p_glDeleteBuffers) p_glDeleteBuffers = (void (*)(GLsizei, const GLuint *))resolve("glDeleteBuffers");
    if (!p_glDeleteBuffers) { LOG("missing glDeleteBuffers"); return; }
    if (buffers && n > 0) {
        for (GLsizei i = 0; i < n; i++) {
            GLuint id = buffers[i];
            if (id > 0 && id < MAX_TRACK_BUFS) {
                if (g_bufs[id].shadow) free(g_bufs[id].shadow);
                memset(&g_bufs[id], 0, sizeof(TrackBuf));
                g_bufs[id].ring_quad = -1;
            }
            if (id == g_app_generic_ubo) g_app_generic_ubo = 0;
            if (id == g_mesa_generic_ubo) g_mesa_generic_ubo = 0;
            for (int s = 0; s < MAX_UBO_SLOTS; s++) {
                if (g_ubo_slot[s].used && g_ubo_slot[s].orig_buf == id) {
                    g_ubo_slot[s].used = 0;
                    g_ubo_slot[s].orig_buf = 0;
                    g_ubo_slot[s].bound_seq = 0;
                    g_slots_need_rebind &= (uint16_t)~(1u << s);
                }
            }
        }
    }
    p_glDeleteBuffers(n, buffers);
    if (__builtin_expect(wdbg(), 0)) {
        long tot = atomic_fetch_add(&g_del_buffers_ids, (long)n) + (long)n;
        static atomic_long c = 0;
        long k = atomic_fetch_add(&c, 1) + 1;
        if (k <= 10 || (k % 256 == 0)) LOG("glDeleteBuffers(%d) (#%ld tot_del=%ld)", n, k, tot);
    }
}

static void (*p_glDeleteProgram)(GLuint program);
void glDeleteProgram(GLuint program) {
    if (!p_glDeleteProgram) p_glDeleteProgram = (void (*)(GLuint program))resolve("glDeleteProgram");
    if (!p_glDeleteProgram) { LOG("missing %s", "glDeleteProgram"); return (void)0; }
    if (program > 0 && program < MAX_TRACK_PROGS) {
        if (g_sgsr_companion[program]) {
            p_glDeleteProgram(g_sgsr_companion[program]);
            g_sgsr_companion[program] = 0;
        }
        g_prog_vs_sh[program] = 0;
        g_prog_ps_sh[program] = 0;
        g_is_blit_prog[program] = 0;
        g_sgsr_ubo_dirty[program] = 0;
    }
    return p_glDeleteProgram(program);
}

static void (*p_glDeleteQueries)(GLsizei n, const GLuint *ids);
void glDeleteQueries(GLsizei n, const GLuint *ids) {
    if (ids && n > 0) {
        for (GLsizei i = 0; i < n; i++) {
            GLuint id = ids[i];
            if (id > 0 && id < MAX_TRACK_QUERIES) {
                memset(&g_q_cache[id], 0, sizeof(g_q_cache[id]));
            }
        }
    }
    if (!p_glDeleteQueries) p_glDeleteQueries = (void (*)(GLsizei n, const GLuint *ids))resolve("glDeleteQueries");
    if (!p_glDeleteQueries) { LOG("missing %s", "glDeleteQueries"); return (void)0; }
    return p_glDeleteQueries(n, ids);
}

static void (*p_glDeleteRenderbuffers)(GLsizei n, const GLuint *renderbuffers);
void glDeleteRenderbuffers(GLsizei n, const GLuint *renderbuffers) {
    if (!p_glDeleteRenderbuffers) p_glDeleteRenderbuffers = (void (*)(GLsizei n, const GLuint *renderbuffers))resolve("glDeleteRenderbuffers");
    if (!p_glDeleteRenderbuffers) { LOG("missing %s", "glDeleteRenderbuffers"); return (void)0; }
    return p_glDeleteRenderbuffers(n, renderbuffers);
}

static void (*p_glDeleteSamplers)(GLsizei count, const GLuint *samplers);
void glDeleteSamplers(GLsizei count, const GLuint *samplers) {
    if (!p_glDeleteSamplers) p_glDeleteSamplers = (void (*)(GLsizei count, const GLuint *samplers))resolve("glDeleteSamplers");
    if (!p_glDeleteSamplers) { LOG("missing %s", "glDeleteSamplers"); return (void)0; }
    return p_glDeleteSamplers(count, samplers);
}

static void (*p_glDeleteShader)(GLuint shader);
void glDeleteShader(GLuint shader) {
    if (!p_glDeleteShader) p_glDeleteShader = (void (*)(GLuint shader))resolve("glDeleteShader");
    if (!p_glDeleteShader) { LOG("missing %s", "glDeleteShader"); return (void)0; }
    return p_glDeleteShader(shader);
}

static void (*p_glDeleteSync)(GLsync sync);
void glDeleteSync(GLsync sync) {
    if (!p_glDeleteSync) p_glDeleteSync = (void (*)(GLsync sync))resolve("glDeleteSync");
    if (!p_glDeleteSync) { LOG("missing %s", "glDeleteSync"); return (void)0; }
    return p_glDeleteSync(sync);
}

static void (*p_glDeleteTextures)(GLsizei, const GLuint *);
void glDeleteTextures(GLsizei n, const GLuint *textures) {
    if (!p_glDeleteTextures) p_glDeleteTextures = (void (*)(GLsizei, const GLuint *))resolve("glDeleteTextures");
    if (!p_glDeleteTextures) { LOG("missing glDeleteTextures"); return; }
    p_glDeleteTextures(n, textures);
    if (__builtin_expect(wdbg(), 0)) {
        long tot = atomic_fetch_add(&g_del_textures_ids, (long)n) + (long)n;
        static atomic_long c = 0;
        long k = atomic_fetch_add(&c, 1) + 1;
        if (k <= 20 || (k % 256 == 0)) LOG("glDeleteTextures(%d) (#%ld tot_del=%ld)", n, k, tot);
    }
}

static void (*p_glDepthFunc)(GLenum func);
void glDepthFunc(GLenum func) {
    if (!p_glDepthFunc) p_glDepthFunc = (void (*)(GLenum func))resolve("glDepthFunc");
    if (!p_glDepthFunc) { LOG("missing %s", "glDepthFunc"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glDepthFunc(0x%x)", func);
    return p_glDepthFunc(func);
}

static void (*p_glDepthMask)(GLboolean flag);
void glDepthMask(GLboolean flag) {
    if (!p_glDepthMask) p_glDepthMask = (void (*)(GLboolean flag))resolve("glDepthMask");
    if (!p_glDepthMask) { LOG("missing %s", "glDepthMask"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glDepthMask(%d)", flag);
    return p_glDepthMask(flag);
}

static void (*p_glDepthRangef)(GLfloat n, GLfloat f);
void glDepthRangef(GLfloat n, GLfloat f) {
    if (!p_glDepthRangef) p_glDepthRangef = (void (*)(GLfloat n, GLfloat f))resolve("glDepthRangef");
    if (!p_glDepthRangef) { LOG("missing %s", "glDepthRangef"); return (void)0; }
    return p_glDepthRangef(n, f);
}

static void (*p_glDetachShader)(GLuint program, GLuint shader);
void glDetachShader(GLuint program, GLuint shader) {
    if (!p_glDetachShader) p_glDetachShader = (void (*)(GLuint program, GLuint shader))resolve("glDetachShader");
    if (!p_glDetachShader) { LOG("missing %s", "glDetachShader"); return (void)0; }
    return p_glDetachShader(program, shader);
}

static void (*p_glDisable)(GLenum cap);
void glDisable(GLenum cap) {
    if (!p_glDisable) p_glDisable = (void (*)(GLenum cap))resolve("glDisable");
    if (!p_glDisable) { LOG("missing %s", "glDisable"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glDisable(0x%x)", cap);
    return p_glDisable(cap);
}

static void (*p_glDisableVertexAttribArray)(GLuint index);
void glDisableVertexAttribArray(GLuint index) {
    if (!p_glDisableVertexAttribArray) p_glDisableVertexAttribArray = (void (*)(GLuint index))resolve("glDisableVertexAttribArray");
    if (!p_glDisableVertexAttribArray) { LOG("missing %s", "glDisableVertexAttribArray"); return (void)0; }
    return p_glDisableVertexAttribArray(index);
}

static void (*p_glDispatchCompute)(GLuint num_groups_x, GLuint num_groups_y, GLuint num_groups_z);
void glDispatchCompute(GLuint num_groups_x, GLuint num_groups_y, GLuint num_groups_z) {
    if (!p_glDispatchCompute) p_glDispatchCompute = (void (*)(GLuint num_groups_x, GLuint num_groups_y, GLuint num_groups_z))resolve("glDispatchCompute");
    if (!p_glDispatchCompute) { LOG("missing %s", "glDispatchCompute"); return (void)0; }
    return p_glDispatchCompute(num_groups_x, num_groups_y, num_groups_z);
}

static void (*p_glDrawArrays)(GLenum, GLint, GLsizei);
void glDrawArrays(GLenum mode, GLint first, GLsizei count) {
    if (!p_glDrawArrays) p_glDrawArrays = (void (*)(GLenum, GLint, GLsizei))resolve("glDrawArrays");
    static int n; if (n++ < 12) LOG("glDrawArrays(mode=0x%x first=%d count=%d) #%d", mode, first, count, n);
    if (atomic_load(&g_trace)) tlog("glDrawArrays(mode=0x%x first=%d count=%d)", mode, first, count);
    nv_pre_draw(0);
    ubo_ring_flush_stale_slots();
    GLuint sgsr_orig = sgsr_pre_draw(g_cur_prog);
    if (p_glDrawArrays) p_glDrawArrays(mode, first, count);
    if (sgsr_orig) sgsr_post_draw(sgsr_orig);
    check_trace_err("glDrawArrays");
}

static void (*p_glDrawBuffers)(GLsizei, const GLenum *);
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
    if (atomic_load(&g_trace)) tlog("glDrawBuffers(fbo=%d n=%d b0=0x%x->0x%x)", fbo, n, bufs[0], tmp[0]);
    if (fbo == 0) return; /* default framebuffer: GL_BACK is already the draw buffer, and
                             calling it again makes Mesa reject the enum and stop drawing */
    p_glDrawBuffers(n, tmp);
}

static void panel_dump_draw_ubo(const char *who, GLsizei count, GLsizei ic) {
    if (g_cur_prog == 0 || g_cur_prog >= MAX_TRACK_PROGS || !g_is_panel_prog[g_cur_prog]) return;
    static int dumped = 0;
    if (dumped >= 8) return;
    dumped++;

    static void (*p_giiv)(GLenum, GLuint, GLint *);
    static void (*p_gi64iv)(GLenum, GLuint, int64_t *);
    static GLuint (*p_gubi)(GLuint, const char *);
    static void (*p_gaubi)(GLuint, GLuint, GLenum, GLint *);
    static void (*p_bb)(GLenum, GLuint);
    static void *(*p_mbr)(GLenum, GLintptr, GLsizeiptr, GLbitfield);
    static GLboolean (*p_ub)(GLenum);
    static void (*p_probe_h)(const char *, unsigned long long);
    if (!p_giiv) {
        p_giiv = (void (*)(GLenum, GLuint, GLint *))resolve("glGetIntegeri_v");
        p_gi64iv = (void (*)(GLenum, GLuint, int64_t *))resolve("glGetInteger64i_v");
        p_gubi = (GLuint (*)(GLuint, const char *))resolve("glGetUniformBlockIndex");
        p_gaubi = (void (*)(GLuint, GLuint, GLenum, GLint *))resolve("glGetActiveUniformBlockiv");
        p_bb = (void (*)(GLenum, GLuint))resolve("glBindBuffer");
        p_mbr = (void *(*)(GLenum, GLintptr, GLsizeiptr, GLbitfield))resolve("glMapBufferRange");
        p_ub = (GLboolean (*)(GLenum))resolve("glUnmapBuffer");
        void *egx = dlopen("libEGX.so", RTLD_LAZY | RTLD_NOLOAD);
        if (egx) p_probe_h = (void (*)(const char *, unsigned long long))dlsym(egx, "witness_probe_bindless_handle");
    }
    if (!p_glGetIntegerv_tr) p_glGetIntegerv_tr = (void (*)(GLenum, GLint *))resolve("glGetIntegerv");
    GLint bind_idx = 1;
    if (p_gubi && p_gaubi) {
        GLuint blk = p_gubi(g_cur_prog, "ps_all_per_item");
        if (blk != 0xFFFFFFFFu) p_gaubi(g_cur_prog, blk, 0x8A3Fu, &bind_idx);
    }
    GLint ubo_buf = 0, prev_cr = 0, fbo = -1;
    int64_t ubo_off = 0, ubo_sz = 0;
    if (p_glGetIntegerv_tr) { p_glGetIntegerv_tr(0x8F36, &prev_cr); p_glGetIntegerv_tr(0x8CA6, &fbo); }
    if (p_giiv) p_giiv(0x8A28, (GLuint)bind_idx, &ubo_buf);
    if (p_gi64iv) {
        p_gi64iv(0x8A29, (GLuint)bind_idx, &ubo_off);
        p_gi64iv(0x8A2A, (GLuint)bind_idx, &ubo_sz);
    }
    LOG("PANEL DRAW #%d (%s prog=%u fbo=%d cnt=%d ic=%d blkBind=%d ubo=%d off=%ld sz=%ld)",
        dumped, who, g_cur_prog, fbo, count, ic, bind_idx, ubo_buf, (long)ubo_off, (long)ubo_sz);
    if (ubo_buf > 0 && p_bb && p_mbr && p_ub) {
        p_bb(0x8F36, (GLuint)ubo_buf);
        const uint8_t *m = (const uint8_t *)p_mbr(0x8F36, (GLintptr)ubo_off, 320, 0x0001);
        if (m) {
            const float *f = (const float *)m;
            const uint64_t *h = (const uint64_t *)(m + 176);
            LOG("PANEL UBO fx=(%.3f,%.3f,%.3f,%.3f) col=(%.3f,%.3f,%.3f,%.3f) spec=(%.3f,%.3f,%.3f,%.3f)",
                f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11], f[12], f[13], f[14], f[15]);
            LOG("PANEL UBO H: lm=(0x%llx,0x%llx) tex=0x%llx norm=0x%llx env=0x%llx cyc=0x%llx ovl=0x%llx scan=0x%llx off=0x%llx",
                (unsigned long long)h[0], (unsigned long long)h[2], (unsigned long long)h[4],
                (unsigned long long)h[6], (unsigned long long)h[8], (unsigned long long)h[10],
                (unsigned long long)h[12], (unsigned long long)h[14], (unsigned long long)h[16]);
            if (p_probe_h && dumped <= 3) {
                p_probe_h("ps_texture_map", (unsigned long long)h[4]);
                p_probe_h("ps_overlay", (unsigned long long)h[12]);
                p_probe_h("ps_scanlines", (unsigned long long)h[14]);
                p_probe_h("ps_off_tex", (unsigned long long)h[16]);
            }
            p_ub(0x8F36);
        }
        p_bb(0x8F36, (GLuint)prev_cr);
    }
}

static void (*p_glDrawElements)(GLenum, GLsizei, GLenum, const void *);
void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices) {
    if (!p_glDrawElements) p_glDrawElements = (void (*)(GLenum, GLsizei, GLenum, const void *))resolve("glDrawElements");
    if (__builtin_expect(wdbg(), 0)) {
        static int n; if (n++ < 12) LOG("glDrawElements(mode=0x%x count=%d type=0x%x) #%d", mode, count, type, n);
        if (atomic_load(&g_trace)) tlog("glDrawElements(mode=0x%x count=%d type=0x%x off=%p)", mode, count, type, indices);
        panel_dump_draw_ubo("glDrawElements", count, 1);
    }
    nv_pre_draw(&indices);
    ubo_ring_flush_stale_slots();
    GLuint sgsr_orig = sgsr_pre_draw(g_cur_prog);
    if (p_glDrawElements) p_glDrawElements(mode, count, type, indices);
    if (sgsr_orig) sgsr_post_draw(sgsr_orig);
    check_trace_err("glDrawElements");
}

static void (*p_glDrawElementsInstanced)(GLenum mode, GLsizei count, GLenum type, const void *indices, GLsizei instancecount);
void glDrawElementsInstanced(GLenum mode, GLsizei count, GLenum type, const void *indices, GLsizei instancecount) {
    if (!p_glDrawElementsInstanced) p_glDrawElementsInstanced = (void (*)(GLenum mode, GLsizei count, GLenum type, const void *indices, GLsizei instancecount))resolve("glDrawElementsInstanced");
    if (!p_glDrawElementsInstanced) { LOG("missing %s", "glDrawElementsInstanced"); return (void)0; }
    if (__builtin_expect(wdbg(), 0)) {
        static int n; if (n++ < 12) LOG("glDrawElementsInstanced(mode=0x%x count=%d ic=%d) #%d", mode, count, instancecount, n);
        if (atomic_load(&g_trace)) tlog("glDrawElementsInstanced(mode=0x%x count=%d ic=%d)", mode, count, instancecount);
        panel_dump_draw_ubo("glDrawElementsInstanced", count, instancecount);
    }
    nv_pre_draw(&indices);
    ubo_ring_flush_stale_slots();
    GLuint sgsr_orig = sgsr_pre_draw(g_cur_prog);
    p_glDrawElementsInstanced(mode, count, type, indices, instancecount);
    if (sgsr_orig) sgsr_post_draw(sgsr_orig);
    check_trace_err("glDrawElementsInstanced");
}

static void (*p_glEnable)(GLenum cap);
void glEnable(GLenum cap) {
    if (!p_glEnable) p_glEnable = (void (*)(GLenum cap))resolve("glEnable");
    if (!p_glEnable) { LOG("missing %s", "glEnable"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glEnable(0x%x)", cap);
    return p_glEnable(cap);
}

static void (*p_glEnableVertexAttribArray)(GLuint index);
void glEnableVertexAttribArray(GLuint index) {
    if (!p_glEnableVertexAttribArray) p_glEnableVertexAttribArray = (void (*)(GLuint index))resolve("glEnableVertexAttribArray");
    if (!p_glEnableVertexAttribArray) { LOG("missing %s", "glEnableVertexAttribArray"); return (void)0; }
    return p_glEnableVertexAttribArray(index);
}

static void (*p_glEndQuery)(GLenum target);
void glEndQuery(GLenum target) {
    if (opt_query_mode() == 2 && (target == 0x8914 || target == 0x8C2F || target == 0x8D6A)) return;
    if (!p_glEndQuery) p_glEndQuery = (void (*)(GLenum target))resolve("glEndQuery");
    if (!p_glEndQuery) { LOG("missing %s", "glEndQuery"); return (void)0; }
    return p_glEndQuery(target);
}

static GLsync (*p_glFenceSync)(GLenum condition, GLbitfield flags);
GLsync glFenceSync(GLenum condition, GLbitfield flags) {
    if (!p_glFenceSync) p_glFenceSync = (GLsync (*)(GLenum condition, GLbitfield flags))resolve("glFenceSync");
    if (!p_glFenceSync) { LOG("missing %s", "glFenceSync"); return (GLsync)0; }
    return p_glFenceSync(condition, flags);
}

static void (*p_glFinish)(void);
void glFinish(void) {
    if (!p_glFinish) p_glFinish = (void (*)(void))resolve("glFinish");
    if (!p_glFinish) { LOG("missing %s", "glFinish"); return (void)0; }
    return p_glFinish();
}

static void (*p_glFlush)(void);
void glFlush(void) {
    if (!p_glFlush) p_glFlush = (void (*)(void))resolve("glFlush");
    if (!p_glFlush) { LOG("missing %s", "glFlush"); return (void)0; }
    return p_glFlush();
}

static void (*p_glFlushMappedBufferRange)(GLenum target, GLintptr offset, GLsizeiptr length);
void glFlushMappedBufferRange(GLenum target, GLintptr offset, GLsizeiptr length) {
    if (!p_glFlushMappedBufferRange) p_glFlushMappedBufferRange = (void (*)(GLenum target, GLintptr offset, GLsizeiptr length))resolve("glFlushMappedBufferRange");
    if (!p_glFlushMappedBufferRange) { LOG("missing %s", "glFlushMappedBufferRange"); return (void)0; }
    return p_glFlushMappedBufferRange(target, offset, length);
}

static void (*p_glFramebufferRenderbuffer)(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer);
void glFramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer) {
    if (!p_glFramebufferRenderbuffer) p_glFramebufferRenderbuffer = (void (*)(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer))resolve("glFramebufferRenderbuffer");
    if (!p_glFramebufferRenderbuffer) { LOG("missing %s", "glFramebufferRenderbuffer"); return (void)0; }
    return p_glFramebufferRenderbuffer(target, attachment, renderbuffertarget, renderbuffer);
}

static void (*p_glFramebufferTexture2D)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level);
void glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level) {
    if (!p_glFramebufferTexture2D) p_glFramebufferTexture2D = (void (*)(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level))resolve("glFramebufferTexture2D");
    if (!p_glFramebufferTexture2D) { LOG("missing %s", "glFramebufferTexture2D"); return (void)0; }
    if (!__builtin_expect(wdbg(), 0)) {
        p_glFramebufferTexture2D(target, attachment, textarget, texture, level);
        return;
    }
    GLint fmt = (texture < MAX_TRACK_TEXS) ? g_tex_fmt[texture] : 0;
    GLsizei w = (texture < MAX_TRACK_TEXS) ? g_tex_w[texture] : 0;
    GLsizei h = (texture < MAX_TRACK_TEXS) ? g_tex_h[texture] : 0;
    if (atomic_load(&g_trace)) {
        tlog("glFramebufferTexture2D(tgt=0x%x att=0x%x tex=%u lv=%d fmt=0x%x %dx%d)",
             target, attachment, texture, level, fmt, w, h);
    }
    p_glFramebufferTexture2D(target, attachment, textarget, texture, level);
    static int pc;
    if (pc < 60 && texture > 0 && ((texture < MAX_TRACK_TEXS && g_glx_512[texture]) || (w == 512 && h == 512) || (texture >= 120 && texture <= 200))) {
        pc++;
        if (!p_glCheckFramebufferStatus_tr) p_glCheckFramebufferStatus_tr = (GLenum (*)(GLenum))resolve("glCheckFramebufferStatus");
        unsigned st = p_glCheckFramebufferStatus_tr ? p_glCheckFramebufferStatus_tr(target) : 0;
        LOG("PANEL fbTex2D #%d(tgt=0x%x att=0x%x txtgt=0x%x tex=%u lv=%d fmt=0x%x %dx%d status=0x%x)",
            pc, target, attachment, textarget, texture, level, fmt, w, h, st);
    }
}

static void (*p_glGenBuffers)(GLsizei, GLuint *);
void glGenBuffers(GLsizei n, GLuint *buffers) {
    if (!p_glGenBuffers) p_glGenBuffers = (void (*)(GLsizei, GLuint *))resolve("glGenBuffers");
    if (!p_glGenBuffers) { LOG("missing glGenBuffers"); static int z; if (z++ < 3) for (GLsizei i = 0; i < n; i++) buffers[i] = 0; return; }
    p_glGenBuffers(n, buffers);
    if (buffers && n > 0) {
        for (GLsizei i = 0; i < n; i++) {
            GLuint id = buffers[i];
            if (id > 0 && id < MAX_TRACK_BUFS) {
                if (g_bufs[id].shadow) free(g_bufs[id].shadow);
                memset(&g_bufs[id], 0, sizeof(TrackBuf));
                g_bufs[id].ring_quad = -1;
            }
        }
    }
    if (__builtin_expect(wdbg(), 0)) {
        long c = atomic_fetch_add(&g_gen_buffers_calls, 1) + 1;
        long tot = atomic_fetch_add(&g_gen_buffers_ids, (long)n) + (long)n;
        if (n && buffers[0] == 0) LOG("glGenBuffers(%d) -> ZERO name (#%ld tot=%ld)", n, c, tot);
        else if (c <= 10 || (c % 16 == 0)) LOG("glGenBuffers(%d) -> %u.. (#%ld tot=%ld)", n, n ? buffers[0] : 0, c, tot);
    }
}

static void (*p_glGenFramebuffers)(GLsizei n, GLuint *framebuffers);
void glGenFramebuffers(GLsizei n, GLuint *framebuffers) {
    if (!p_glGenFramebuffers) p_glGenFramebuffers = (void (*)(GLsizei n, GLuint *framebuffers))resolve("glGenFramebuffers");
    if (!p_glGenFramebuffers) { LOG("missing %s", "glGenFramebuffers"); return (void)0; }
    return p_glGenFramebuffers(n, framebuffers);
}

static void (*p_glGenQueries)(GLsizei n, GLuint *ids);
void glGenQueries(GLsizei n, GLuint *ids) {
    if (!p_glGenQueries) p_glGenQueries = (void (*)(GLsizei n, GLuint *ids))resolve("glGenQueries");
    if (!p_glGenQueries) { LOG("missing %s", "glGenQueries"); return (void)0; }
    return p_glGenQueries(n, ids);
}

static void (*p_glGenSamplers)(GLsizei count, GLuint *samplers);
void glGenSamplers(GLsizei count, GLuint *samplers) {
    if (!p_glGenSamplers) p_glGenSamplers = (void (*)(GLsizei count, GLuint *samplers))resolve("glGenSamplers");
    if (!p_glGenSamplers) { LOG("missing %s", "glGenSamplers"); return (void)0; }
    return p_glGenSamplers(count, samplers);
}

static void (*p_glGenTextures)(GLsizei, GLuint *);
void glGenTextures(GLsizei n, GLuint *textures) {
    if (!p_glGenTextures) p_glGenTextures = (void (*)(GLsizei, GLuint *))resolve("glGenTextures");
    if (!p_glGenTextures) { LOG("missing glGenTextures"); for (GLsizei i = 0; i < n; i++) textures[i] = 0; return; }
    p_glGenTextures(n, textures);
    if (__builtin_expect(wdbg(), 0)) {
        long c = atomic_fetch_add(&g_gen_textures_calls, 1) + 1;
        long tot = atomic_fetch_add(&g_gen_textures_ids, (long)n) + (long)n;
        if (n && textures[0] == 0) LOG("glGenTextures(%d) -> ZERO name (#%ld tot=%ld)", n, c, tot);
        else if (c <= 20 || (c % 16 == 0)) LOG("glGenTextures(%d) -> %u.. (#%ld tot=%ld)", n, n ? textures[0] : 0, c, tot);
    }
}

static void (*p_glGenerateMipmap)(GLenum target);
void glGenerateMipmap(GLenum target) {
    if (!p_glGenerateMipmap) p_glGenerateMipmap = (void (*)(GLenum target))resolve("glGenerateMipmap");
    if (!p_glGenerateMipmap) { LOG("missing %s", "glGenerateMipmap"); return (void)0; }
    p_glGenerateMipmap(target);
    if (__builtin_expect(wdbg(), 0)) {
        static int pc;
        GLuint tid = (g_active_unit < 64) ? g_bound_tex2d[g_active_unit] : 0;
        if (pc < 40 && tid > 0 && tid < MAX_TRACK_TEXS && (g_glx_512[tid] || pc < 12)) {
            pc++;
            LOG("PANEL glGenerateMipmap #%d(tgt=0x%x u=%u tex=%u fmt=0x%x %dx%d)",
                pc, target, g_active_unit, tid, g_tex_fmt[tid], g_tex_w[tid], g_tex_h[tid]);
        }
    }
}

static void (*p_glGetActiveUniformsiv)(GLuint program, GLsizei uniformCount, const GLuint *uniformIndices, GLenum pname, GLint *params);
void glGetActiveUniformsiv(GLuint program, GLsizei uniformCount, const GLuint *uniformIndices, GLenum pname, GLint *params) {
    if (!p_glGetActiveUniformsiv) p_glGetActiveUniformsiv = (void (*)(GLuint program, GLsizei uniformCount, const GLuint *uniformIndices, GLenum pname, GLint *params))resolve("glGetActiveUniformsiv");
    if (!p_glGetActiveUniformsiv) { LOG("missing %s", "glGetActiveUniformsiv"); return (void)0; }
    return p_glGetActiveUniformsiv(program, uniformCount, uniformIndices, pname, params);
}

static GLint (*p_glGetAttribLocation)(GLuint program, const GLchar *name);
GLint glGetAttribLocation(GLuint program, const GLchar *name) {
    if (!p_glGetAttribLocation) p_glGetAttribLocation = (GLint (*)(GLuint program, const GLchar *name))resolve("glGetAttribLocation");
    if (!p_glGetAttribLocation) { LOG("missing %s", "glGetAttribLocation"); return (GLint)0; }
    return p_glGetAttribLocation(program, name);
}

static GLenum (*p_glGetError)(void);
GLenum glGetError(void) {
    if (!p_glGetError) p_glGetError = (GLenum (*)(void))resolve("glGetError");
    if (!p_glGetError) { LOG("missing %s", "glGetError"); return (GLenum)0; }
    return p_glGetError();
}

static void (*p_glGetFloatv)(GLenum pname, GLfloat *data);
void glGetFloatv(GLenum pname, GLfloat *data) {
    if (!p_glGetFloatv) p_glGetFloatv = (void (*)(GLenum pname, GLfloat *data))resolve("glGetFloatv");
    if (!p_glGetFloatv) { LOG("missing %s", "glGetFloatv"); return (void)0; }
    return p_glGetFloatv(pname, data);
}

static pthread_mutex_t g_ext_mtx = PTHREAD_MUTEX_INITIALIZER;
static GLint g_real_num_ext = -1;
static char *g_ext_str = NULL;

static void (*p_glGetIntegerv)(GLenum, GLint *);
void glGetIntegerv(GLenum pname, GLint *data) {
    if (!p_glGetIntegerv) p_glGetIntegerv = (void (*)(GLenum, GLint *))resolve("glGetIntegerv");
    if (!p_glGetIntegerv) { if (data) *data = 0; return; }
    p_glGetIntegerv(pname, data);
    if (!data) return;
    if (pname == 0x821D && *data > 0) { /* GL_NUM_EXTENSIONS: include GL_NV_bindless_texture */
        g_real_num_ext = *data;
        *data = g_real_num_ext + 1;
    }
    /* The engine sizes its asset cache from these ATI memory-info queries (see
       Device::init_extensions: 0x87FB VBO, 0x87FC texture, 0x87FD renderbuffer) and then
       loads the entire world into RAM+VRAM (RSS 3.7 GB -> lmkd kill). Clamp the budget. */
    if (pname == 0x87FB || pname == 0x87FC || pname == 0x87FD || pname == 0x87FE ||
        pname == 0x9047 || pname == 0x9048 || pname == 0x9049) {
        static int c, cap;
        if (!cap) {
            const char *e = getenv("TEX_MEM_KB");
            if (!e) e = getenv("TEXT_MEM_KB");
            cap = e ? atoi(e) : 262144;
            if (cap <= 0) cap = 262144;
        }
        if (c++ < 3) LOG("meminfo pname=0x%x raw=%d,%d,%d,%d cap=%d", pname, data[0], data[1], data[2], data[3], cap);
        for (int k = 0; k < 4; k++) if (data[k] > cap) data[k] = cap;
    }
}

static void (*p_glGetProgramInfoLog)(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog);
void glGetProgramInfoLog(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog) {
    if (!p_glGetProgramInfoLog) p_glGetProgramInfoLog = (void (*)(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog))resolve("glGetProgramInfoLog");
    if (!p_glGetProgramInfoLog) { LOG("missing %s", "glGetProgramInfoLog"); return (void)0; }
    return p_glGetProgramInfoLog(program, bufSize, length, infoLog);
}

static void (*p_glGetProgramiv)(GLuint, GLenum, GLint *);
void glGetProgramiv(GLuint program, GLenum pname, GLint *params) {
    if (!p_glGetProgramiv) p_glGetProgramiv = (void (*)(GLuint, GLenum, GLint *))resolve("glGetProgramiv");
    if (!p_glGetProgramiv) { LOG("missing %s", "glGetProgramiv"); return; }
    p_glGetProgramiv(program, pname, params);
    static int c;
    if (c++ < 10 || (pname == 0x8B82 && params && *params == 0)) {
        LOG("glGetProgramiv(pr=%u, 0x%x) = %d", program, pname, params ? (int)*params : -1);
        if (pname == 0x8B82 && params && *params == 0) {
            char ilog[512] = {0}; GLsizei l = 0;
            glGetProgramInfoLog(program, sizeof(ilog) - 1, &l, ilog);
            tlog_file("/sdcard/Android/data/com.nvidia.thekla.witness/files/egl_diag.txt",
                      "PROG_LINK_FAIL pr=%u: %s", program, ilog);
        }
    }
}

static void (*p_glGetQueryObjectuiv)(GLuint id, GLenum pname, GLuint *params);
void glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint *params) {
    int qm = opt_query_mode();
    if (qm == 2) {
        if (params) *params = (pname == 0x8867) ? 1u : 5u;
        return;
    }
    if ((qm == 1 || qm == 3) && params && id > 0 && id < MAX_TRACK_QUERIES) {
        long f = atomic_load(&g_frame_seq) + 1;
        if (pname == 0x8867 && g_q_cache[id].frame_avail == f) {
            *params = g_q_cache[id].avail;
            return;
        }
        if (pname == 0x8866 && g_q_cache[id].frame_val == f) {
            *params = g_q_cache[id].val;
            return;
        }
    }
    if (!p_glGetQueryObjectuiv) p_glGetQueryObjectuiv = (void (*)(GLuint id, GLenum pname, GLuint *params))resolve("glGetQueryObjectuiv");
    if (!p_glGetQueryObjectuiv) { LOG("missing %s", "glGetQueryObjectuiv"); return (void)0; }
    if (qm == 3 && pname == 0x8866 && params && id > 0 && id < MAX_TRACK_QUERIES) {
        long f = atomic_load(&g_frame_seq) + 1;
        GLuint av = 0;
        if (g_q_cache[id].frame_avail == f) {
            av = g_q_cache[id].avail;
        } else {
            p_glGetQueryObjectuiv(id, 0x8867, &av);
            g_q_cache[id].avail = av;
            g_q_cache[id].frame_avail = f;
        }
        if (!av) {
            *params = g_q_cache[id].has_last ? g_q_cache[id].last_val : 5u;
            return;
        }
    }
    p_glGetQueryObjectuiv(id, pname, params);
    if ((qm == 1 || qm == 3) && params && id > 0 && id < MAX_TRACK_QUERIES) {
        long f = atomic_load(&g_frame_seq) + 1;
        if (pname == 0x8867) { g_q_cache[id].avail = *params; g_q_cache[id].frame_avail = f; }
        else if (pname == 0x8866) {
            g_q_cache[id].val = *params;
            g_q_cache[id].frame_val = f;
            g_q_cache[id].last_val = *params;
            g_q_cache[id].has_last = 1;
        }
    }
}

static void (*p_glGetShaderInfoLog)(GLuint, GLsizei, GLsizei *, GLchar *);
void glGetShaderInfoLog(GLuint shader, GLsizei maxLength, GLsizei *length, GLchar *infoLog) {
    if (!p_glGetShaderInfoLog) p_glGetShaderInfoLog = (void (*)(GLuint, GLsizei, GLsizei *, GLchar *))resolve("glGetShaderInfoLog");
    if (!p_glGetShaderInfoLog) return;
    p_glGetShaderInfoLog(shader, maxLength, length, infoLog);
    LOG("shader %u log: %s", shader, infoLog ? infoLog : "");
}

static void (*p_glGetShaderiv)(GLuint, GLenum, GLint *);
void glGetShaderiv(GLuint shader, GLenum pname, GLint *params) {
    if (!p_glGetShaderiv) p_glGetShaderiv = (void (*)(GLuint, GLenum, GLint *))resolve("glGetShaderiv");
    if (!p_glGetShaderiv) { LOG("missing %s", "glGetShaderiv"); return; }
    p_glGetShaderiv(shader, pname, params);
    static int c;
    if (c++ < 10 || (pname == 0x8B81 && params && *params == 0)) {
        LOG("glGetShaderiv(sh=%u, 0x%x) = %d", shader, pname, params ? (int)*params : -1);
        if (pname == 0x8B81 && params && *params == 0) {
            char ilog[512] = {0}; GLsizei l = 0;
            glGetShaderInfoLog(shader, sizeof(ilog) - 1, &l, ilog);
            tlog_file("/sdcard/Android/data/com.nvidia.thekla.witness/files/egl_diag.txt",
                      "SHADER_FAIL sh=%u: %s", shader, ilog);
        }
    }
}

static GLuint (*p_glGetUniformBlockIndex)(GLuint program, const GLchar *uniformBlockName);
GLuint glGetUniformBlockIndex(GLuint program, const GLchar *uniformBlockName) {
    if (!p_glGetUniformBlockIndex) p_glGetUniformBlockIndex = (GLuint (*)(GLuint program, const GLchar *uniformBlockName))resolve("glGetUniformBlockIndex");
    if (!p_glGetUniformBlockIndex) { LOG("missing %s", "glGetUniformBlockIndex"); return (GLuint)0; }
    return p_glGetUniformBlockIndex(program, uniformBlockName);
}

static void (*p_glGetUniformIndices)(GLuint program, GLsizei uniformCount, const GLchar *const*uniformNames, GLuint *uniformIndices);
void glGetUniformIndices(GLuint program, GLsizei uniformCount, const GLchar *const*uniformNames, GLuint *uniformIndices) {
    if (!p_glGetUniformIndices) p_glGetUniformIndices = (void (*)(GLuint program, GLsizei uniformCount, const GLchar *const*uniformNames, GLuint *uniformIndices))resolve("glGetUniformIndices");
    if (!p_glGetUniformIndices) { LOG("missing %s", "glGetUniformIndices"); return (void)0; }
    return p_glGetUniformIndices(program, uniformCount, uniformNames, uniformIndices);
}

static GLint (*p_glGetUniformLocation)(GLuint program, const GLchar *name);
GLint glGetUniformLocation(GLuint program, const GLchar *name) {
    if (!p_glGetUniformLocation) p_glGetUniformLocation = (GLint (*)(GLuint program, const GLchar *name))resolve("glGetUniformLocation");
    if (!p_glGetUniformLocation) { LOG("missing %s", "glGetUniformLocation"); return (GLint)0; }
    return p_glGetUniformLocation(program, name);
}

static void (*p_glLinkProgram)(GLuint program);
void glLinkProgram(GLuint program) {
    if (!p_glLinkProgram) p_glLinkProgram = (void (*)(GLuint program))resolve("glLinkProgram");
    if (!p_glLinkProgram) { LOG("missing %s", "glLinkProgram"); return (void)0; }
    return p_glLinkProgram(program);
}

static void (*p_glMemoryBarrier)(GLbitfield barriers);
void glMemoryBarrier(GLbitfield barriers) {
    if (!p_glMemoryBarrier) p_glMemoryBarrier = (void (*)(GLbitfield barriers))resolve("glMemoryBarrier");
    if (!p_glMemoryBarrier) { LOG("missing %s", "glMemoryBarrier"); return (void)0; }
    return p_glMemoryBarrier(barriers);
}

static void (*p_glPixelStorei)(GLenum pname, GLint param);
void glPixelStorei(GLenum pname, GLint param) {
    if (!p_glPixelStorei) p_glPixelStorei = (void (*)(GLenum pname, GLint param))resolve("glPixelStorei");
    if (!p_glPixelStorei) { LOG("missing %s", "glPixelStorei"); return (void)0; }
    return p_glPixelStorei(pname, param);
}

static void (*p_glPolygonOffset)(GLfloat factor, GLfloat units);
void glPolygonOffset(GLfloat factor, GLfloat units) {
    if (!p_glPolygonOffset) p_glPolygonOffset = (void (*)(GLfloat factor, GLfloat units))resolve("glPolygonOffset");
    if (!p_glPolygonOffset) { LOG("missing %s", "glPolygonOffset"); return (void)0; }
    return p_glPolygonOffset(factor, units);
}

static void (*p_glReadBuffer)(GLenum src);
void glReadBuffer(GLenum src) {
    if (!p_glReadBuffer) p_glReadBuffer = (void (*)(GLenum src))resolve("glReadBuffer");
    if (!p_glReadBuffer) { LOG("missing %s", "glReadBuffer"); return (void)0; }
    return p_glReadBuffer(src);
}

static void (*p_glReadPixels)(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels);
void glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels) {
    if (!p_glReadPixels) p_glReadPixels = (void (*)(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels))resolve("glReadPixels");
    if (!p_glReadPixels) { LOG("missing %s", "glReadPixels"); return (void)0; }
    return p_glReadPixels(x, y, width, height, format, type, pixels);
}

static void (*p_glSamplerParameterf)(GLuint sampler, GLenum pname, GLfloat param);
void glSamplerParameterf(GLuint sampler, GLenum pname, GLfloat param) {
    if (!p_glSamplerParameterf) p_glSamplerParameterf = (void (*)(GLuint sampler, GLenum pname, GLfloat param))resolve("glSamplerParameterf");
    if (!p_glSamplerParameterf) { LOG("missing %s", "glSamplerParameterf"); return (void)0; }
    int aniso = opt_aniso();
    if (aniso > 1 && pname == 0x84FE && param < (GLfloat)aniso) param = (GLfloat)aniso;
    return p_glSamplerParameterf(sampler, pname, param);
}

static void (*p_glSamplerParameteri)(GLuint sampler, GLenum pname, GLint param);
void glSamplerParameteri(GLuint sampler, GLenum pname, GLint param) {
    if (!p_glSamplerParameteri) p_glSamplerParameteri = (void (*)(GLuint sampler, GLenum pname, GLint param))resolve("glSamplerParameteri");
    if (!p_glSamplerParameteri) { LOG("missing %s", "glSamplerParameteri"); return (void)0; }
    p_glSamplerParameteri(sampler, pname, param);
    int aniso = opt_aniso();
    if (aniso > 1 && pname == 0x2801 && (param == 0x2701 || param == 0x2703)) {
        if (!p_glSamplerParameterf) p_glSamplerParameterf = (void (*)(GLuint, GLenum, GLfloat))resolve("glSamplerParameterf");
        if (p_glSamplerParameterf) p_glSamplerParameterf(sampler, 0x84FE, (GLfloat)aniso);
    }
}

static void (*p_glScissor)(GLint x, GLint y, GLsizei width, GLsizei height);
void glScissor(GLint x, GLint y, GLsizei width, GLsizei height) {
    if (!p_glScissor) p_glScissor = (void (*)(GLint x, GLint y, GLsizei width, GLsizei height))resolve("glScissor");
    if (!p_glScissor) { LOG("missing %s", "glScissor"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glScissor(%d,%d,%d,%d)", x, y, width, height);
    return p_glScissor(x, y, width, height);
}

static void (*p_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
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
    if (opt_fix_stipple() && strstr(src, "discard") && strstr(src, "int(") &&
        strstr(src, "gl_FragCoord.x") && strstr(src, "gl_FragCoord.y")) {
        int hits = 0;
        char *cur = src;
        while ((cur = strstr(cur, "gl_FragCoord.")) != NULL) {
            char axis = cur[13], next = cur[14];
            if ((axis == 'x' || axis == 'y') &&
                next != 'y' && next != 'z' && next != 'w') {
                memcpy(cur, axis == 'x' ? "          1.0 " : "          0.0 ", 14);
                hits++;
            }
            cur += 14;
        }
        static int stipple_logged;
        if (hits > 0 && stipple_logged++ < 12) {
            ALWAYSLOG("STIPPLE: bypassed %d stipple coords in shader %u", hits, shader);
        }
    }
    if (shader > 0 && shader < MAX_TRACK_SHADERS) {
        size_t slen = strlen(src);
        if (slen < 1600 && strstr(src, "vs_all_per_item") && strstr(src, "vs_uv_offset") &&
            strstr(src, "attr_position") && strstr(src, "xlv_TEXCOORD0")) {
            char *vscopy = strdup(src);
            pthread_mutex_lock(&g_sh_mtx);
            g_sh_role[shader] = SH_ROLE_BLIT_VS;
            if (g_blit_vs_src[shader]) free(g_blit_vs_src[shader]);
            g_blit_vs_src[shader] = vscopy;
            pthread_mutex_unlock(&g_sh_mtx);
            ALWAYSLOG("SGSR: detected blit VS shader=%u (%zu bytes)", shader, slen);
        } else if (slen < 1600 && strstr(src, "ps_all_per_item") && strstr(src, "ps_uv_scale") &&
                   strstr(src, "ps_input_texture") && strstr(src, "gl_FragData")) {
            g_sh_role[shader] = SH_ROLE_BLIT_PS;
            ALWAYSLOG("SGSR: detected blit PS shader=%u (%zu bytes)", shader, slen);
        } else {
            g_sh_role[shader] = SH_ROLE_NONE;
        }
    }
    if (__builtin_expect(wdbg(), 0) && shader > 0 && shader < MAX_TRACK_SHADERS) {
        char *copy = strdup(src);
        pthread_mutex_lock(&g_sh_mtx);
        if (g_sh_src[shader]) free(g_sh_src[shader]);
        g_sh_src[shader] = copy;
        pthread_mutex_unlock(&g_sh_mtx);
    }
    const GLchar *one = src;
    p_glShaderSource(shader, 1, &one, NULL);
    free(src);
}

static void (*p_glStencilFunc)(GLenum func, GLint ref, GLuint mask);
void glStencilFunc(GLenum func, GLint ref, GLuint mask) {
    if (!p_glStencilFunc) p_glStencilFunc = (void (*)(GLenum func, GLint ref, GLuint mask))resolve("glStencilFunc");
    if (!p_glStencilFunc) { LOG("missing %s", "glStencilFunc"); return (void)0; }
    return p_glStencilFunc(func, ref, mask);
}

static void (*p_glStencilMask)(GLuint mask);
void glStencilMask(GLuint mask) {
    if (!p_glStencilMask) p_glStencilMask = (void (*)(GLuint mask))resolve("glStencilMask");
    if (!p_glStencilMask) { LOG("missing %s", "glStencilMask"); return (void)0; }
    return p_glStencilMask(mask);
}

static void (*p_glStencilOp)(GLenum fail, GLenum zfail, GLenum zpass);
void glStencilOp(GLenum fail, GLenum zfail, GLenum zpass) {
    if (!p_glStencilOp) p_glStencilOp = (void (*)(GLenum fail, GLenum zfail, GLenum zpass))resolve("glStencilOp");
    if (!p_glStencilOp) { LOG("missing %s", "glStencilOp"); return (void)0; }
    return p_glStencilOp(fail, zfail, zpass);
}

static void (*p_glTexImage2D)(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void *pixels);
void glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void *pixels) {
    if (!p_glTexImage2D) p_glTexImage2D = (void (*)(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void *pixels))resolve("glTexImage2D");
    if (!p_glTexImage2D) { LOG("missing %s", "glTexImage2D"); return (void)0; }
    if (__builtin_expect(wdbg(), 0) && target == 0x0DE1 && level == 0 && g_active_unit < 64) {
        GLuint tid = g_bound_tex2d[g_active_unit];
        if (tid > 0 && tid < MAX_TRACK_TEXS) {
            g_tex_fmt[tid] = internalformat; g_tex_w[tid] = width; g_tex_h[tid] = height;
            if (width == 512 && height == 512) {
                g_glx_512[tid] = 1;
                static int pc;
                if (pc++ < 40) LOG("PANEL glTexImage2D #%d(tex=%u ifmt=0x%x %dx%d fmt=0x%x ty=0x%x px=%p)",
                                   pc, tid, internalformat, width, height, format, type, pixels);
            }
        }
    }
    return p_glTexImage2D(target, level, internalformat, width, height, border, format, type, pixels);
}

static void (*p_glTexImage3D)(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLenum format, GLenum type, const void *pixels);
void glTexImage3D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLenum format, GLenum type, const void *pixels) {
    if (!p_glTexImage3D) p_glTexImage3D = (void (*)(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLenum format, GLenum type, const void *pixels))resolve("glTexImage3D");
    if (!p_glTexImage3D) { LOG("missing %s", "glTexImage3D"); return (void)0; }
    return p_glTexImage3D(target, level, internalformat, width, height, depth, border, format, type, pixels);
}

static void (*p_glTexParameterf)(GLenum target, GLenum pname, GLfloat param);
void glTexParameterf(GLenum target, GLenum pname, GLfloat param) {
    if (!p_glTexParameterf) p_glTexParameterf = (void (*)(GLenum target, GLenum pname, GLfloat param))resolve("glTexParameterf");
    if (!p_glTexParameterf) { LOG("missing %s", "glTexParameterf"); return (void)0; }
    return p_glTexParameterf(target, pname, param);
}

static void (*p_glTexParameteri)(GLenum target, GLenum pname, GLint param);
void glTexParameteri(GLenum target, GLenum pname, GLint param) {
    if (!p_glTexParameteri) p_glTexParameteri = (void (*)(GLenum target, GLenum pname, GLint param))resolve("glTexParameteri");
    if (!p_glTexParameteri) { LOG("missing %s", "glTexParameteri"); return (void)0; }
    return p_glTexParameteri(target, pname, param);
}

static void (*p_glTexStorage2D)(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height);
void glTexStorage2D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height) {
    if (!p_glTexStorage2D) p_glTexStorage2D = (void (*)(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height))resolve("glTexStorage2D");
    if (!p_glTexStorage2D) { LOG("missing %s", "glTexStorage2D"); return (void)0; }
    if (__builtin_expect(wdbg(), 0) && target == 0x0DE1 && g_active_unit < 64) {
        GLuint tid = g_bound_tex2d[g_active_unit];
        if (tid > 0 && tid < MAX_TRACK_TEXS) {
            g_tex_fmt[tid] = (GLint)internalformat; g_tex_w[tid] = width; g_tex_h[tid] = height;
            if (width == 512 && height == 512) {
                g_glx_512[tid] = 2;
                static int pc;
                if (pc++ < 40) LOG("PANEL glTexStorage2D #%d(tex=%u lv=%d ifmt=0x%x %dx%d)",
                                   pc, tid, levels, internalformat, width, height);
            }
        }
    }
    return p_glTexStorage2D(target, levels, internalformat, width, height);
}

static void (*p_glTexStorage3D)(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth);
void glTexStorage3D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth) {
    if (!p_glTexStorage3D) p_glTexStorage3D = (void (*)(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth))resolve("glTexStorage3D");
    if (!p_glTexStorage3D) { LOG("missing %s", "glTexStorage3D"); return (void)0; }
    return p_glTexStorage3D(target, levels, internalformat, width, height, depth);
}

static void (*p_glTexSubImage2D)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels);
void glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels) {
    if (!p_glTexSubImage2D) p_glTexSubImage2D = (void (*)(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels))resolve("glTexSubImage2D");
    if (!p_glTexSubImage2D) { LOG("missing %s", "glTexSubImage2D"); return (void)0; }
    return p_glTexSubImage2D(target, level, xoffset, yoffset, width, height, format, type, pixels);
}

static void (*p_glUniform1f)(GLint location, GLfloat v0);
void glUniform1f(GLint location, GLfloat v0) {
    if (!p_glUniform1f) p_glUniform1f = (void (*)(GLint location, GLfloat v0))resolve("glUniform1f");
    if (!p_glUniform1f) { LOG("missing %s", "glUniform1f"); return (void)0; }
    return p_glUniform1f(location, v0);
}

static void (*p_glUniform1i)(GLint location, GLint v0);
void glUniform1i(GLint location, GLint v0) {
    if (!p_glUniform1i) p_glUniform1i = (void (*)(GLint location, GLint v0))resolve("glUniform1i");
    if (!p_glUniform1i) { LOG("missing %s", "glUniform1i"); return (void)0; }
    if (atomic_load(&g_trace)) tlog("glUniform1i(loc=%d v=%d)", location, v0);
    return p_glUniform1i(location, v0);
}

static void (*p_glUniform2f)(GLint location, GLfloat v0, GLfloat v1);
void glUniform2f(GLint location, GLfloat v0, GLfloat v1) {
    if (!p_glUniform2f) p_glUniform2f = (void (*)(GLint location, GLfloat v0, GLfloat v1))resolve("glUniform2f");
    if (!p_glUniform2f) { LOG("missing %s", "glUniform2f"); return (void)0; }
    return p_glUniform2f(location, v0, v1);
}

static void (*p_glUniform2i)(GLint location, GLint v0, GLint v1);
void glUniform2i(GLint location, GLint v0, GLint v1) {
    if (!p_glUniform2i) p_glUniform2i = (void (*)(GLint location, GLint v0, GLint v1))resolve("glUniform2i");
    if (!p_glUniform2i) { LOG("missing %s", "glUniform2i"); return (void)0; }
    return p_glUniform2i(location, v0, v1);
}

static void (*p_glUniform3f)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2);
void glUniform3f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2) {
    if (!p_glUniform3f) p_glUniform3f = (void (*)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2))resolve("glUniform3f");
    if (!p_glUniform3f) { LOG("missing %s", "glUniform3f"); return (void)0; }
    return p_glUniform3f(location, v0, v1, v2);
}

static void (*p_glUniform3fv)(GLint location, GLsizei count, const GLfloat *value);
void glUniform3fv(GLint location, GLsizei count, const GLfloat *value) {
    if (!p_glUniform3fv) p_glUniform3fv = (void (*)(GLint location, GLsizei count, const GLfloat *value))resolve("glUniform3fv");
    if (!p_glUniform3fv) { LOG("missing %s", "glUniform3fv"); return (void)0; }
    return p_glUniform3fv(location, count, value);
}

static void (*p_glUniform3i)(GLint location, GLint v0, GLint v1, GLint v2);
void glUniform3i(GLint location, GLint v0, GLint v1, GLint v2) {
    if (!p_glUniform3i) p_glUniform3i = (void (*)(GLint location, GLint v0, GLint v1, GLint v2))resolve("glUniform3i");
    if (!p_glUniform3i) { LOG("missing %s", "glUniform3i"); return (void)0; }
    return p_glUniform3i(location, v0, v1, v2);
}

static void (*p_glUniform4f)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3);
void glUniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3) {
    if (!p_glUniform4f) p_glUniform4f = (void (*)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3))resolve("glUniform4f");
    if (!p_glUniform4f) { LOG("missing %s", "glUniform4f"); return (void)0; }
    return p_glUniform4f(location, v0, v1, v2, v3);
}

static void (*p_glUniform4fv)(GLint location, GLsizei count, const GLfloat *value);
void glUniform4fv(GLint location, GLsizei count, const GLfloat *value) {
    if (!p_glUniform4fv) p_glUniform4fv = (void (*)(GLint location, GLsizei count, const GLfloat *value))resolve("glUniform4fv");
    if (!p_glUniform4fv) { LOG("missing %s", "glUniform4fv"); return (void)0; }
    return p_glUniform4fv(location, count, value);
}

static void (*p_glUniformBlockBinding)(GLuint program, GLuint uniformBlockIndex, GLuint uniformBlockBinding);
void glUniformBlockBinding(GLuint program, GLuint uniformBlockIndex, GLuint uniformBlockBinding) {
    if (!p_glUniformBlockBinding) p_glUniformBlockBinding = (void (*)(GLuint program, GLuint uniformBlockIndex, GLuint uniformBlockBinding))resolve("glUniformBlockBinding");
    if (!p_glUniformBlockBinding) { LOG("missing %s", "glUniformBlockBinding"); return (void)0; }
    if (program > 0 && program < MAX_TRACK_PROGS && g_is_blit_prog[program]) g_sgsr_ubo_dirty[program] = 1;
    if (atomic_load(&g_trace)) tlog("glUniformBlockBinding(pr=%u blk=%u bind=%u)", program, uniformBlockIndex, uniformBlockBinding);
    return p_glUniformBlockBinding(program, uniformBlockIndex, uniformBlockBinding);
}

static void (*p_glUniformMatrix4fv)(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value);
void glUniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value) {
    if (!p_glUniformMatrix4fv) p_glUniformMatrix4fv = (void (*)(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value))resolve("glUniformMatrix4fv");
    if (!p_glUniformMatrix4fv) { LOG("missing %s", "glUniformMatrix4fv"); return (void)0; }
    return p_glUniformMatrix4fv(location, count, transpose, value);
}

static GLboolean (*p_glUnmapBuffer)(GLenum target);
GLboolean glUnmapBuffer(GLenum target) {
    if (!p_glUnmapBuffer) p_glUnmapBuffer = (GLboolean (*)(GLenum target))resolve("glUnmapBuffer");
    if (!p_glUnmapBuffer) { LOG("missing %s", "glUnmapBuffer"); return (GLboolean)0; }
    return p_glUnmapBuffer(target);
}

static void (*p_glUseProgram)(GLuint program);
void glUseProgram(GLuint program) {
    if (!p_glUseProgram) p_glUseProgram = (void (*)(GLuint program))resolve("glUseProgram");
    if (!p_glUseProgram) { LOG("missing %s", "glUseProgram"); return (void)0; }
    g_cur_prog = program;
    if (atomic_load(&g_trace)) {
        tlog("glUseProgram(%u)", program);
        dump_program_shaders(program);
    }
    return p_glUseProgram(program);
}

static void (*p_glVertexAttribPointer)(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer);
void glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer) {
    if (!p_glVertexAttribPointer) p_glVertexAttribPointer = (void (*)(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer))resolve("glVertexAttribPointer");
    if (!p_glVertexAttribPointer) { LOG("missing %s", "glVertexAttribPointer"); return (void)0; }
    return p_glVertexAttribPointer(index, size, type, normalized, stride, pointer);
}

static void (*p_glViewport)(GLint x, GLint y, GLsizei width, GLsizei height);
void glViewport(GLint x, GLint y, GLsizei width, GLsizei height) {
    if (!p_glViewport) p_glViewport = (void (*)(GLint x, GLint y, GLsizei width, GLsizei height))resolve("glViewport");
    if (!p_glViewport) { LOG("missing %s", "glViewport"); return (void)0; }
    g_cur_vp_w = width;
    g_cur_vp_h = height;
    if (atomic_load(&g_trace)) tlog("glViewport(%d,%d,%d,%d)", x, y, width, height);
    return p_glViewport(x, y, width, height);
}


/* declarations the regex skips; signatures straight from the spec */
static const GLubyte *(*p_glGetString)(GLenum);
const GLubyte *glGetString(GLenum name) {
    if (!p_glGetString) p_glGetString = (const GLubyte *(*)(GLenum))resolve("glGetString");
    const GLubyte *r = p_glGetString ? p_glGetString(name) : 0;
    if (name == 0x1F03 && r) {   /* GL_EXTENSIONS: expose GL_NV_bindless_texture (backed by ARB_bindless_texture) */
        const char *s = (const char *)r;
        if (__builtin_expect(wdbg(), 0)) {
            int has_s3tc = strstr(s, "S3TC") != 0 || strstr(s, "s3tc") != 0;
            int has_arb_bindless = strstr(s, "GL_ARB_bindless_texture") != 0;
            static int logged;
            if (!logged) {
                logged = 1;
                FILE *f = fopen("/sdcard/Android/data/com.nvidia.thekla.witness/files/ext.txt", "a");
                if (f) {
                    fprintf(f, "len=%zu s3tc=%d atc=%d etc2=%d astc=%d bptc=%d arb_bindless=%d dsa=%d\n",
                            strlen(s), has_s3tc, strstr(s, "ATC") != 0,
                            strstr(s, "ETC2") != 0 || strstr(s, "etc2") != 0,
                            strstr(s, "ASTC") != 0, strstr(s, "BPTC") != 0,
                            has_arb_bindless, strstr(s, "GL_ARB_direct_state_access") != 0);
                    fclose(f);
                }
                LOG("EXT: len=%zu s3tc=%d arb_bindless=%d", strlen(s), has_s3tc, has_arb_bindless);
            }
        }
        if (strstr(s, "GL_NV_bindless_texture") == 0) {
            pthread_mutex_lock(&g_ext_mtx);
            if (!g_ext_str) {
                const char *add = " GL_NV_bindless_texture";
                size_t l = strlen(s);
                size_t al = strlen(add);
                char *buf = (char *)malloc(l + al + 1);
                if (buf) {
                    memcpy(buf, s, l);
                    memcpy(buf + l, add, al + 1);
                    g_ext_str = buf;
                }
            }
            const GLubyte *out = g_ext_str ? (const GLubyte *)g_ext_str : r;
            pthread_mutex_unlock(&g_ext_mtx);
            return out;
        }
    }
    return r;
}
static const GLubyte *(*p_glGetStringi)(GLenum, GLuint);
const GLubyte *glGetStringi(GLenum name, GLuint index) {
    if (name == 0x1F03 && g_real_num_ext > 0 && index == (GLuint)g_real_num_ext)
        return (const GLubyte *)"GL_NV_bindless_texture";
    if (!p_glGetStringi) p_glGetStringi = (const GLubyte *(*)(GLenum, GLuint))resolve("glGetStringi");
    return p_glGetStringi ? p_glGetStringi(name, index) : 0;
}
static void *(*p_glMapBufferRange)(GLenum, GLintptr, GLsizeiptr, GLbitfield);
void *glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access) {
    if (!p_glMapBufferRange) p_glMapBufferRange = (void *(*)(GLenum, GLintptr, GLsizeiptr, GLbitfield))resolve("glMapBufferRange");
    if (target == 0x8A11) {
        ubo_ring_sync_generic_binding();
        if (g_app_generic_ubo > 0 && g_app_generic_ubo < MAX_TRACK_BUFS) {
            g_bufs[g_app_generic_ubo].overflow = 1;
        }
    }
    void *r = p_glMapBufferRange ? p_glMapBufferRange(target, offset, length, access) : 0;
    static int n; if (n++ < 10 || !r) LOG("glMapBufferRange(target=0x%x len=%d access=0x%x) -> %p", target, (int)length, access, r);
    return r;
}

static void (*p_glBufferStorage)(GLenum, GLsizeiptr, const void *, GLbitfield);
void glBufferStorage(GLenum target, GLsizeiptr size, const void *data, GLbitfield flags) {
    if (!p_glBufferStorage) p_glBufferStorage = (void (*)(GLenum, GLsizeiptr, const void *, GLbitfield))resolve("glBufferStorage");
    if (!p_glBufferStorage) p_glBufferStorage = (void (*)(GLenum, GLsizeiptr, const void *, GLbitfield))resolve("glBufferStorageEXT");
    if (!p_glBufferStorage) { LOG("missing glBufferStorage"); return; }
    if (target == 0x8A11) {
        ubo_ring_sync_generic_binding();
        if (flags & 0x0040) {
            if (g_app_generic_ubo > 0 && g_app_generic_ubo < MAX_TRACK_BUFS) g_bufs[g_app_generic_ubo].overflow = 1;
        } else {
            ubo_track_alloc(g_app_generic_ubo, size, data, 1);
        }
    }
    p_glBufferStorage(target, size, data, flags);
}

static void (*p_glBufferStorageEXT)(GLenum, GLsizeiptr, const void *, GLbitfield);
void glBufferStorageEXT(GLenum target, GLsizeiptr size, const void *data, GLbitfield flags) {
    if (!p_glBufferStorageEXT) p_glBufferStorageEXT = (void (*)(GLenum, GLsizeiptr, const void *, GLbitfield))resolve("glBufferStorageEXT");
    if (!p_glBufferStorageEXT) { glBufferStorage(target, size, data, flags); return; }
    if (target == 0x8A11) {
        ubo_ring_sync_generic_binding();
        if (flags & 0x0040) {
            if (g_app_generic_ubo > 0 && g_app_generic_ubo < MAX_TRACK_BUFS) g_bufs[g_app_generic_ubo].overflow = 1;
        } else {
            ubo_track_alloc(g_app_generic_ubo, size, data, 1);
        }
    }
    p_glBufferStorageEXT(target, size, data, flags);
}

static void (*p_glNamedBufferData)(GLuint, GLsizeiptr, const void *, GLenum);
void glNamedBufferData(GLuint buffer, GLsizeiptr size, const void *data, GLenum usage) {
    if (!p_glNamedBufferData) p_glNamedBufferData = (void (*)(GLuint, GLsizeiptr, const void *, GLenum))resolve("glNamedBufferData");
    if (!p_glNamedBufferData) { LOG("missing glNamedBufferData"); return; }
    ubo_track_alloc(buffer, size, data, 0);
    p_glNamedBufferData(buffer, size, data, usage);
}

static void (*p_glNamedBufferStorage)(GLuint, GLsizeiptr, const void *, GLbitfield);
void glNamedBufferStorage(GLuint buffer, GLsizeiptr size, const void *data, GLbitfield flags) {
    if (!p_glNamedBufferStorage) p_glNamedBufferStorage = (void (*)(GLuint, GLsizeiptr, const void *, GLbitfield))resolve("glNamedBufferStorage");
    if (!p_glNamedBufferStorage) { LOG("missing glNamedBufferStorage"); return; }
    if (flags & 0x0040) {
        if (buffer > 0 && buffer < MAX_TRACK_BUFS) g_bufs[buffer].overflow = 1;
    } else {
        ubo_track_alloc(buffer, size, data, 0);
    }
    p_glNamedBufferStorage(buffer, size, data, flags);
}

static void (*p_glNamedBufferSubData)(GLuint, GLintptr, GLsizeiptr, const void *);
void glNamedBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr size, const void *data) {
    if (ubo_try_subdata(buffer, offset, size, data)) return;
    if (!p_glNamedBufferSubData) p_glNamedBufferSubData = (void (*)(GLuint, GLintptr, GLsizeiptr, const void *))resolve("glNamedBufferSubData");
    if (!p_glNamedBufferSubData) { LOG("missing glNamedBufferSubData"); return; }
    if (atomic_load(&g_trace)) tlog("glNamedBufferSubData(buf=%u off=%ld sz=%ld)", buffer, (long)offset, (long)size);
    p_glNamedBufferSubData(buffer, offset, size, data);
}
