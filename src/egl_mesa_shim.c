/*
 * libEGX.so - desktop-GL EGL bootstrap for The Witness (SHA-256 personal test build).
 *
 * Android reserves the name libEGL.so for the system library, so the game's
 * DT_NEEDED was rewritten to libEGX.so and this file is what gets loaded.
 * It sets the Mesa/zink environment, then forwards every EGL entry point to
 * the bundled Mesa libEGL_mesa.so.
 */
#include <dlfcn.h>
#include <elf.h>
#include <link.h>
#include <android/log.h>
#include <android/native_window.h>
#define VK_NO_PROTOTYPES 1
#include <vulkan/vulkan_core.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <unistd.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/stat.h>
#include <time.h>
#include <unwind.h>

struct bt_state { void **buf; int n; int max; };
static _Unwind_Reason_Code bt_cb(struct _Unwind_Context *ctx, void *arg) {
    struct bt_state *s = (struct bt_state *)arg;
    uintptr_t pc = _Unwind_GetIP(ctx);
    if (pc && s->n < s->max) s->buf[s->n++] = (void *)pc;
    return _URC_NO_REASON;
}
static int my_backtrace(void **buf, int max) {
    struct bt_state s = {buf, 0, max};
    _Unwind_Backtrace(bt_cb, &s);
    return s.n;
}

#include <fcntl.h>
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "WitnessEGLX", __VA_ARGS__)

static atomic_int g_env_loaded = 0;
static atomic_int g_wdbg_cache = -1;

static int wdbg_enabled(void) {
    if (__builtin_expect(!atomic_load(&g_env_loaded), 0)) {
        const char *e = getenv("WITNESS_DEBUG");
        return (e && e[0] && e[0] != '0') ? 1 : 0;
    }
    int v = atomic_load(&g_wdbg_cache);
    if (__builtin_expect(v < 0, 0)) {
        const char *e = getenv("WITNESS_DEBUG");
        v = (e && e[0] && e[0] != '0') ? 1 : 0;
        atomic_store(&g_wdbg_cache, v);
    }
    return v;
}

static pthread_mutex_t g_dlog_mtx = PTHREAD_MUTEX_INITIALIZER;
static void dlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void dlog(const char *fmt, ...) {
    if (!wdbg_enabled()) return;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, "WitnessEGLX", "%s", buf);
    pthread_mutex_lock(&g_dlog_mtx);
    static int init, lines;
    if (!init) {
        init = 1;
        FILE *f0 = fopen("/sdcard/Android/data/com.nvidia.thekla.witness/files/egl_diag.txt", "w");
        if (f0) fclose(f0);
    }
    if (lines < 800) {
        lines++;
        FILE *f = fopen("/sdcard/Android/data/com.nvidia.thekla.witness/files/egl_diag.txt", "a");
        if (f) { fprintf(f, "%s\n", buf); fclose(f); }
    }
    pthread_mutex_unlock(&g_dlog_mtx);
}

static void *stderr_reader(void *arg) {
    int fd = (int)(intptr_t)arg;
    char buf[1024];
    ssize_t n;
    while ((n = read(fd, buf, sizeof(buf) - 1)) > 0) {
        buf[n] = 0;
        char *p = buf;
        while (*p) {
            char *nl = strchr(p, '\n');
            if (nl) *nl = 0;
            if (*p) {
                __android_log_print(ANDROID_LOG_WARN, "WitnessMesa", "%s", p);
                dlog("MESA: %s", p);
            }
            if (!nl) break;
            p = nl + 1;
        }
    }
    close(fd);
    return NULL;
}

static void start_stderr_capture(void) {
    static int started;
    if (started) return;
    started = 1;
    int pfd[2];
    if (pipe(pfd) != 0) return;
    dup2(pfd[1], 2);
    dup2(pfd[1], 1);
    close(pfd[1]);
    pthread_t th;
    if (pthread_create(&th, NULL, stderr_reader, (void *)(intptr_t)pfd[0]) == 0)
        pthread_detach(th);
}

/* The engine quits itself with status 255 after the first level load; log who asked
   so the exit path stops being a guess. Interposes libc's exit for this process. */
void exit(int code) {
    void *bt[16];
    int n = my_backtrace(bt, 16);
    LOG("EXIT(%d) called, %d frames", code, n);
    for (int i = 0; i < n && i < 10; i++) {
        Dl_info di;
        if (dladdr(bt[i], &di) && di.dli_fname) {
            const char *b = strrchr(di.dli_fname, '/');
            LOG("  exit#%02d %s+0x%lx", i, b ? b + 1 : di.dli_fname,
                (unsigned long)((char *)bt[i] - (char *)di.dli_fbase));
        } else LOG("  exit#%02d %p", i, bt[i]);
    }
    /* debugging hook: /sdcard/Android/data/<pkg>/files/exit_ignore turns the engine's
       own fatal exit into a return, so the next failure surfaces instead of the exit */
    static int ignore = -1;
    if (ignore < 0) ignore = (access("/sdcard/Android/data/com.nvidia.thekla.witness/files/exit_ignore", F_OK) == 0);
    if (ignore && code != 0) { LOG("EXIT(%d) suppressed", code); return; }
    _exit(code);
}
static void gate_wait(void);   /* launch gate, see bottom of file */

/* Unresolvable GL entry points must not become NULL: the engine calls them blind.
   Each missing function gets a stub that logs its slot and returns 0. */
#define NSTUB 32
static const char *g_stub_name[NSTUB];
static int g_stub_n;
static void stub_hit(int i) {
    static int c[NSTUB];
    if (c[i]++ < 5) dlog("CALLED unsupported GL fn: %s", g_stub_name[i]);
}
static void *stub_0(void){ stub_hit(0); return 0; }
static void *stub_1(void){ stub_hit(1); return 0; }
static void *stub_2(void){ stub_hit(2); return 0; }
static void *stub_3(void){ stub_hit(3); return 0; }
static void *stub_4(void){ stub_hit(4); return 0; }
static void *stub_5(void){ stub_hit(5); return 0; }
static void *stub_6(void){ stub_hit(6); return 0; }
static void *stub_7(void){ stub_hit(7); return 0; }
static void *stub_8(void){ stub_hit(8); return 0; }
static void *stub_9(void){ stub_hit(9); return 0; }
static void *stub_10(void){ stub_hit(10); return 0; }
static void *stub_11(void){ stub_hit(11); return 0; }
static void *stub_12(void){ stub_hit(12); return 0; }
static void *stub_13(void){ stub_hit(13); return 0; }
static void *stub_14(void){ stub_hit(14); return 0; }
static void *stub_15(void){ stub_hit(15); return 0; }
static void *stub_16(void){ stub_hit(16); return 0; }
static void *stub_17(void){ stub_hit(17); return 0; }
static void *stub_18(void){ stub_hit(18); return 0; }
static void *stub_19(void){ stub_hit(19); return 0; }
static void *stub_20(void){ stub_hit(20); return 0; }
static void *stub_21(void){ stub_hit(21); return 0; }
static void *stub_22(void){ stub_hit(22); return 0; }
static void *stub_23(void){ stub_hit(23); return 0; }
static void *stub_24(void){ stub_hit(24); return 0; }
static void *stub_25(void){ stub_hit(25); return 0; }
static void *stub_26(void){ stub_hit(26); return 0; }
static void *stub_27(void){ stub_hit(27); return 0; }
static void *stub_28(void){ stub_hit(28); return 0; }
static void *stub_29(void){ stub_hit(29); return 0; }
static void *stub_30(void){ stub_hit(30); return 0; }
static void *stub_31(void){ stub_hit(31); return 0; }


/* bindless handle tracing: a zero handle means zink binds a null descriptor and the
   shader's texture() returns vec4(0), which is exactly the all-zero frame we see. */
static unsigned long long (*r_get_tex)(unsigned);
static unsigned long long (*r_get_tex_samp)(unsigned, unsigned);
static void (*r_make_tex_res)(unsigned long long);
static void (*r_uniform_h)(int, unsigned long long);
static void (*r_uniform_hv)(int, int, const unsigned long long *);
static void (*r_prog_uniform_h)(unsigned, int, unsigned long long);
static void (*r_prog_uniform_hv)(unsigned, int, int, const unsigned long long *);

static void *real(const char *name);
static unsigned char g_512_tex[65536];
static unsigned (*g_gl_get_err)(void);

static unsigned gl_err_peek(void) {
    if (!g_gl_get_err) {
        void *(*pa)(const char *) = (void *(*)(const char *))real("eglGetProcAddress");
        if (pa) g_gl_get_err = (unsigned (*)(void))pa("glGetError");
    }
    return g_gl_get_err ? g_gl_get_err() : 0;
}

static void panel_probe_tex(const char *tag, unsigned tex, unsigned target, int lv) {
    static int init_done;
    static void (*p_get_tlp)(unsigned, int, unsigned, int *);
    static void (*p_get_tsub)(unsigned, int, int, int, int, int, int, int, unsigned, unsigned, int, void *);
    if (!init_done) {
        init_done = 1;
        void *(*p_gpa)(const char *) = (void *(*)(const char *))real("eglGetProcAddress");
        if (p_gpa) {
            if (!g_gl_get_err) g_gl_get_err = (unsigned (*)(void))p_gpa("glGetError");
            p_get_tlp = (void (*)(unsigned, int, unsigned, int *))p_gpa("glGetTextureLevelParameteriv");
            p_get_tsub = (void (*)(unsigned, int, int, int, int, int, int, int, unsigned, unsigned, int, void *))p_gpa("glGetTextureSubImage");
        }
    }
    int w = -1, h = -1, fmt = 0, samp = -1;
    if (p_get_tlp && target != 0x8D41u) {
        p_get_tlp(tex, lv, 0x1000u, &w);
        p_get_tlp(tex, lv, 0x1001u, &h);
        p_get_tlp(tex, lv, 0x1003u, &fmt);
        p_get_tlp(tex, lv, 0x9106u, &samp);
        if (g_gl_get_err) while (g_gl_get_err() != 0) {}
    }
    if (p_get_tsub && target == 0x0DE1u && w >= 16 && h >= 16 && samp <= 1) {
        unsigned char px0[4] = {0}, pxm[4] = {0};
        unsigned char patch[16 * 16 * 4];
        memset(patch, 0, sizeof(patch));
        p_get_tsub(tex, lv, 0, 0, 0, 1, 1, 1, 0x1908u, 0x1401u, 4, px0);
        p_get_tsub(tex, lv, w / 2, h / 2, 0, 1, 1, 1, 0x1908u, 0x1401u, 4, pxm);
        int px = w >= 256 ? 240 : 0, py = h >= 256 ? 240 : 0;
        p_get_tsub(tex, lv, px, py, 0, 16, 16, 1, 0x1908u, 0x1401u, sizeof(patch), patch);
        unsigned perr = g_gl_get_err ? g_gl_get_err() : 0;
        if (g_gl_get_err) while (g_gl_get_err() != 0) {}
        int nz = 0; unsigned char mn[3] = {255,255,255}, mx[3] = {0,0,0};
        for (int i = 0; i < 256; i++) {
            unsigned char *p = &patch[i * 4];
            if (p[0] || p[1] || p[2] || p[3]) nz++;
            for (int c = 0; c < 3; c++) { if (p[c] < mn[c]) mn[c] = p[c]; if (p[c] > mx[c]) mx[c] = p[c]; }
        }
        dlog("PANEL %s: tex=%u tgt=0x%x lv=%d %dx%d fmt=0x%x samp=%d p0=%02x%02x%02x%02x mid=%02x%02x%02x%02x p240(nz=%d min=%02x%02x%02x max=%02x%02x%02x perr=0x%x)",
             tag, tex, target, lv, w, h, fmt, samp,
             px0[0], px0[1], px0[2], px0[3], pxm[0], pxm[1], pxm[2], pxm[3],
             nz, mn[0], mn[1], mn[2], mx[0], mx[1], mx[2], perr);
    } else {
        dlog("PANEL %s: tex=%u tgt=0x%x lv=%d %dx%d fmt=0x%x samp=%d (no subread)",
             tag, tex, target, lv, w, h, fmt, samp);
    }
}

#define MAX_BH 8192
static unsigned g_bh_tex[MAX_BH];
static unsigned g_bh_samp[MAX_BH];
static unsigned char g_bh_issamp[MAX_BH];

void witness_probe_bindless_handle(const char *tag, unsigned long long h) {
    unsigned tex = (h < MAX_BH) ? g_bh_tex[h] : 0;
    unsigned smp = (h < MAX_BH) ? g_bh_samp[h] : 0;
    unsigned is_s = (h < MAX_BH) ? g_bh_issamp[h] : 0;
    dlog("PANEL UBO-H [%s]: handle=0x%llx -> tex=%u samp=%u is_samp=%u", tag, h, tex, smp, is_s);
    if (tex) panel_probe_tex(tag, tex, 0x0DE1u, 0);
}

static unsigned long long w_get_tex(unsigned t) {
    unsigned long long h = r_get_tex ? r_get_tex(t) : 0;
    if (h > 0 && h < MAX_BH) { g_bh_tex[h] = t; g_bh_samp[h] = 0; g_bh_issamp[h] = 0; }
    static int n, z;
    if (n < 20 || (!h && z < 10) || (t < 65536 && g_512_tex[t])) {
        n++; if (!h) z++;
        dlog("GetTextureHandle(%u%s) = 0x%llx", t, (t < 65536 && g_512_tex[t]) ? " [512]" : "", h);
    }
    return h;
}
static unsigned long long w_get_tex_samp(unsigned t, unsigned sm) {
    unsigned long long h = r_get_tex_samp ? r_get_tex_samp(t, sm) : 0;
    if (h > 0 && h < MAX_BH) { g_bh_tex[h] = t; g_bh_samp[h] = sm; g_bh_issamp[h] = 1; }
    static int n, z, p5;
    int is512 = (t < 65536 && g_512_tex[t]) || (t >= 130 && t <= 170);
    if (n < 20 || (!h && z < 10) || (is512 && p5 < 80)) {
        n++; if (!h) z++; if (is512) p5++;
        dlog("GetTextureSamplerHandle(%u,%u%s) = 0x%llx", t, sm, is512 ? " [512]" : "", h);
        if (is512) panel_probe_tex("bindless", t, 0x0DE1u, 0);
    }
    return h;
}
static void w_make_tex_res(unsigned long long h) {
    static int n, z;
    if (n < 20 || (!h && z < 10)) { n++; if (!h) z++; dlog("MakeTextureHandleResident(0x%llx)", h); }
    if (r_make_tex_res) r_make_tex_res(h);
}
static void w_uniform_h(int loc, unsigned long long h) {
    static int n; if (n++ < 20) dlog("UniformHandleui64(loc=%d) = 0x%llx", loc, h);
    if (r_uniform_h) r_uniform_h(loc, h);
}
static void w_uniform_hv(int loc, int count, const unsigned long long *v) {
    static int n; if (n++ < 20) dlog("UniformHandleui64v(loc=%d n=%d v0=0x%llx)", loc, count, v ? v[0] : 0ull);
    if (r_uniform_hv) r_uniform_hv(loc, count, v);
}
static void w_prog_uniform_h(unsigned prog, int loc, unsigned long long h) {
    static int n; if (n++ < 20) dlog("ProgramUniformHandleui64(p=%u loc=%d) = 0x%llx", prog, loc, h);
    if (r_prog_uniform_h) r_prog_uniform_h(prog, loc, h);
}
static void w_prog_uniform_hv(unsigned prog, int loc, int count, const unsigned long long *v) {
    static int n; if (n++ < 20) dlog("ProgramUniformHandleui64v(p=%u loc=%d n=%d v0=0x%llx)", prog, loc, count, v ? v[0] : 0ull);
    if (r_prog_uniform_hv) r_prog_uniform_hv(prog, loc, count, v);
}


/* DSA texture & VAO/FBO tracing */
static void (*r_create_textures)(unsigned, int, unsigned *);
static void (*r_tex_storage2d)(unsigned, int, unsigned, int, int);
static void (*r_tex_subimage2d)(unsigned, int, int, int, int, int, unsigned, unsigned, const void *);
static void (*r_comp_tex_subimage2d)(unsigned, int, int, int, int, int, unsigned, int, const void *);
static void (*r_bind_texture_unit)(unsigned, unsigned);
static void (*r_named_fb_tex)(unsigned, unsigned, unsigned, int);
static void (*r_vao_elem_buf)(unsigned, unsigned);
static void (*r_vao_vert_buf)(unsigned, unsigned, unsigned, long, int);
static void (*r_tex_storage2d_ms)(unsigned, int, unsigned, int, int, unsigned char);
static void (*r_copy_img_sub)(unsigned, unsigned, int, int, int, int, unsigned, unsigned, int, int, int, int, int, int, int);
static void (*r_gen_tex_mip)(unsigned);
static void (*r_blit_named_fb)(unsigned, unsigned, int, int, int, int, int, int, int, int, unsigned, unsigned);
static atomic_long g_dsa_create_tex = 0;
static atomic_long g_dsa_tex_storage2d = 0;
static atomic_long g_dsa_tex_sub2d = 0;
static atomic_long g_dsa_comp_tex_sub2d = 0;

static void w_create_textures(unsigned t, int n, unsigned *out) {
    if (r_create_textures) r_create_textures(t, n, out);
    long c = atomic_fetch_add(&g_dsa_create_tex, (long)n) + (long)n;
    if (c <= 15 || (c % 5000) < n) dlog("glCreateTextures(tgt=0x%x +%d -> %u) total=%ld", t, n, out ? out[0] : 0, c);
}
static void w_tex_storage2d(unsigned t, int lv, unsigned f, int w, int h) {
    long c = atomic_fetch_add(&g_dsa_tex_storage2d, 1) + 1;
    if (w == 512 && h == 512 && t < 65536) g_512_tex[t] = 1;
    if (c <= 15 || (c % 2000) == 0 || (w == 512 && h == 512)) {
        dlog("glTextureStorage2D(tex=%u lv=%d %dx%d fmt=0x%x) #%ld", t, lv, w, h, f, c);
    }
    if (r_tex_storage2d) r_tex_storage2d(t, lv, f, w, h);
    if (w == 512 && h == 512) {
        unsigned e = gl_err_peek();
        if (e) dlog("PANEL glTextureStorage2D(tex=%u) ERR=0x%x", t, e);
    }
}
static void w_tex_storage2d_ms(unsigned t, int samp, unsigned f, int w, int h, unsigned char fixed) {
    static int c;
    if (w == 512 && h == 512 && t < 65536) g_512_tex[t] = 2;
    if (c++ < 30 || (w == 512 && h == 512)) {
        dlog("glTextureStorage2DMultisample(tex=%u samp=%d %dx%d fmt=0x%x fixed=%d) #%d", t, samp, w, h, f, (int)fixed, c);
    }
    if (r_tex_storage2d_ms) r_tex_storage2d_ms(t, samp, f, w, h, fixed);
    if (w == 512 && h == 512) {
        unsigned e = gl_err_peek();
        if (e) dlog("PANEL glTextureStorage2DMultisample(tex=%u) ERR=0x%x", t, e);
    }
}
static void w_tex_subimage2d(unsigned t, int lv, int x, int y, int w, int h, unsigned f, unsigned ty, const void *px) {
    long c = atomic_fetch_add(&g_dsa_tex_sub2d, 1) + 1;
    if (c <= 10 || (c % 50000) == 0) dlog("glTextureSubImage2D(tex=%u %dx%d) #%ld", t, w, h, c);
    if (r_tex_subimage2d) r_tex_subimage2d(t, lv, x, y, w, h, f, ty, px);
}
static void w_comp_tex_subimage2d(unsigned t, int lv, int x, int y, int w, int h, unsigned f, int sz, const void *px) {
    long c = atomic_fetch_add(&g_dsa_comp_tex_sub2d, 1) + 1;
    if (c <= 10 || (c % 50000) == 0) dlog("glCompressedTextureSubImage2D(tex=%u %dx%d fmt=0x%x sz=%d) #%ld", t, w, h, f, sz, c);
    if (r_comp_tex_subimage2d) r_comp_tex_subimage2d(t, lv, x, y, w, h, f, sz, px);
}
static void w_bind_texture_unit(unsigned u, unsigned t) {
    static int c; if (c++ < 15) dlog("glBindTextureUnit(unit=%u tex=%u)", u, t);
    if (r_bind_texture_unit) r_bind_texture_unit(u, t);
}
static void w_named_fb_tex(unsigned fb, unsigned att, unsigned tex, int lv) {
    static int c, p5;
    int is512 = (tex < 65536 && g_512_tex[tex]);
    if (c < 25 || (is512 && p5 < 60)) {
        c++; if (is512) p5++;
        dlog("glNamedFramebufferTexture(fb=%u att=0x%x tex=%u%s lv=%d)", fb, att, tex, is512 ? " [512]" : "", lv);
    }
    if (r_named_fb_tex) r_named_fb_tex(fb, att, tex, lv);
}
static void w_copy_img_sub(unsigned sn, unsigned st, int sl, int sx, int sy, int sz,
                           unsigned dn, unsigned dt, int dl, int dx, int dy, int dz,
                           int w, int h, int d) {
    static int c;
    int log_it = (c < 40 || (w == 512 && h == 512 && c < 120));
    unsigned e0 = log_it ? gl_err_peek() : 0;
    if (r_copy_img_sub) r_copy_img_sub(sn, st, sl, sx, sy, sz, dn, dt, dl, dx, dy, dz, w, h, d);
    unsigned e1 = log_it ? gl_err_peek() : 0;
    if (log_it) {
        c++;
        dlog("PANEL CopyImageSubData #%d src=%u(0x%x lv=%d %d,%d)->dst=%u(0x%x lv=%d %d,%d) %dx%dx%d e0=0x%x e1=0x%x",
             c, sn, st, sl, sx, sy, dn, dt, dl, dx, dy, w, h, d, e0, e1);
        if (dn < 65536 && w == 512 && h == 512 && !g_512_tex[dn]) g_512_tex[dn] = 1;
        panel_probe_tex("copy-src", sn, st, sl);
        panel_probe_tex("copy-dst", dn, dt, dl);
    }
}
static void w_gen_tex_mip(unsigned t) {
    static int c;
    int is512 = (t < 65536 && g_512_tex[t]);
    unsigned e0 = (is512 && c < 60) ? gl_err_peek() : 0;
    if (r_gen_tex_mip) r_gen_tex_mip(t);
    if (is512 && c < 60) {
        c++;
        unsigned e1 = gl_err_peek();
        dlog("PANEL GenerateTextureMipmap(tex=%u [512]) #%d e0=0x%x e1=0x%x", t, c, e0, e1);
        panel_probe_tex("mip-lv0", t, 0x0DE1u, 0);
        panel_probe_tex("mip-lv4", t, 0x0DE1u, 4);
    }
}
static void w_blit_named_fb(unsigned rfb, unsigned dfb, int sx0, int sy0, int sx1, int sy1,
                            int dx0, int dy0, int dx1, int dy1, unsigned mask, unsigned filt) {
    static int c;
    int is512 = (sx1 == 512 || dx1 == 512 || (sx1 - sx0) == 512);
    unsigned e0 = (c < 20 || (is512 && c < 80)) ? gl_err_peek() : 0;
    if (r_blit_named_fb) r_blit_named_fb(rfb, dfb, sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filt);
    if (c < 20 || (is512 && c < 80)) {
        c++;
        unsigned e1 = gl_err_peek();
        dlog("PANEL BlitNamedFB #%d (%u->%u %d,%d-%d,%d -> %d,%d-%d,%d m=0x%x f=0x%x e0=0x%x e1=0x%x)",
             c, rfb, dfb, sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filt, e0, e1);
    }
}
static void w_vao_elem_buf(unsigned vao, unsigned buf) {
    static int c; if (c++ < 15) dlog("glVertexArrayElementBuffer(vao=%u buf=%u)", vao, buf);
    if (r_vao_elem_buf) r_vao_elem_buf(vao, buf);
}
static void w_vao_vert_buf(unsigned vao, unsigned bi, unsigned buf, long off, int stride) {
    static int c; if (c++ < 15) dlog("glVertexArrayVertexBuffer(vao=%u bi=%u buf=%u off=%ld str=%d)", vao, bi, buf, off, stride);
    if (r_vao_vert_buf) r_vao_vert_buf(vao, bi, buf, off, stride);
}


static void (*r_bind_textures)(unsigned, int, const unsigned *);
static void w_bind_textures(unsigned first, int count, const unsigned *tex) {
    static int c; if (c++ < 15) dlog("glBindTextures(first=%u count=%d tex0=%u)", first, count, tex ? tex[0] : 0);
    if (r_bind_textures) r_bind_textures(first, count, tex);
}


/* ---- inline hook: Asset_Loader::load_asset (exported dynsym, no BTI/PAC) ---- */
struct near_slab { uintptr_t base; size_t used, cap; };
static struct near_slab g_slabs[64];
static int g_nslabs;
static pthread_mutex_t g_slab_mtx = PTHREAD_MUTEX_INITIALIZER;

static void *near_alloc(void *target, size_t sz) {
    sz = (sz + 15u) & ~(size_t)15u;
    if (sz == 0) sz = 16;
    uintptr_t t = (uintptr_t)target;
    pthread_mutex_lock(&g_slab_mtx);
    for (int i = 0; i < g_nslabs; i++) {
        uintptr_t p = g_slabs[i].base + g_slabs[i].used;
        int64_t diff = (int64_t)p - (int64_t)t;
        if (g_slabs[i].used + sz <= g_slabs[i].cap && diff > -0x07800000LL && diff < 0x07800000LL) {
            g_slabs[i].used += sz;
            pthread_mutex_unlock(&g_slab_mtx);
            return (void *)p;
        }
    }
    long pg = sysconf(_SC_PAGESIZE);
    size_t need = (sz + (size_t)pg - 1u) & ~(size_t)(pg - 1u);
    uintptr_t base = t & ~(uintptr_t)(pg - 1u);
    for (int pass = 0; pass < 2; pass++) {
        uintptr_t step = pass == 0 ? 0x10000u : (uintptr_t)pg;
        int max_i = pass == 0 ? 1900 : 16384;
        for (int i = 1; i < max_i; i++) {
            for (int sd = -1; sd <= 1; sd += 2) {
                uintptr_t want = base + (uintptr_t)((int64_t)(sd * i) * (int64_t)step);
                int64_t diff = (int64_t)want - (int64_t)t;
                if (diff <= -0x07800000LL || diff >= 0x07800000LL) continue;
                void *p = mmap((void *)want, need, PROT_READ | PROT_WRITE | PROT_EXEC,
                               MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
                if (p != MAP_FAILED) {
                    if (g_nslabs < 64) {
                        g_slabs[g_nslabs].base = (uintptr_t)p;
                        g_slabs[g_nslabs].used = sz;
                        g_slabs[g_nslabs].cap = need;
                        g_nslabs++;
                    }
                    pthread_mutex_unlock(&g_slab_mtx);
                    return p;
                }
            }
        }
    }
    pthread_mutex_unlock(&g_slab_mtx);
    return NULL;
}

static void *patch_hook(void *target, void *replace) {
    long pg = sysconf(_SC_PAGESIZE);
    uintptr_t p = (uintptr_t)target & ~(uintptr_t)(pg - 1);
    if (mprotect((void *)p, pg * 2, PROT_READ | PROT_WRITE | PROT_EXEC)) { LOG("hook: mprotect failed"); return NULL; }
    uint32_t insn = *(uint32_t *)target;
    /* trampoline island next to the target: displaced insn (relocated if PC-rel) + b target+4 */
    void *tr = near_alloc(target, 32);
    if (!tr) { dlog("hook: no trampoline island %p", target); return NULL; }
    uint32_t out0 = insn;
    if ((insn & 0x9F000000u) == 0x90000000u) {
        uint32_t imm21_u = (((insn >> 5) & 0x7FFFFu) << 2) | ((insn >> 29) & 3u);
        int32_t imm21 = (imm21_u & 0x100000u) ? (int32_t)(imm21_u | 0xFFE00000u) : (int32_t)imm21_u;
        uint64_t orig_page = ((uint64_t)(uintptr_t)target & ~0xFFFULL) + (uint64_t)((int64_t)imm21 << 12);
        uint64_t tr_page = (uint64_t)(uintptr_t)tr & ~0xFFFULL;
        int64_t new_pages = ((int64_t)orig_page - (int64_t)tr_page) >> 12;
        if (new_pages < -(1LL << 20) || new_pages >= (1LL << 20)) { dlog("hook: adrp range %p", target); return NULL; }
        uint32_t np = (uint32_t)new_pages & 0x1FFFFFu;
        out0 = 0x90000000u | ((np & 3u) << 29) | (((np >> 2) & 0x7FFFFu) << 5) | (insn & 0x1Fu);
    } else if ((insn & 0xFC000000u) == 0x14000000u) {
        uint32_t imm26_u = insn & 0x3FFFFFFu;
        int32_t imm26 = (imm26_u & 0x2000000u) ? (int32_t)(imm26_u | 0xFC000000u) : (int32_t)imm26_u;
        uintptr_t dest = (uintptr_t)((intptr_t)target + ((intptr_t)imm26 << 2));
        int64_t bd = (int64_t)dest - (int64_t)(uintptr_t)tr;
        if (bd < -(1LL << 27) || bd >= (1LL << 27)) { dlog("hook: b range %p", target); return NULL; }
        out0 = 0x14000000u | ((uint32_t)(bd >> 2) & 0x3FFFFFFu);
    }
    ((uint32_t *)tr)[0] = out0;
    int64_t d = (char *)target + 4 - ((char *)tr + 4);
    if (d < -(1 << 27) || d >= (1 << 27)) { dlog("hook: tramp range"); return NULL; }
    ((uint32_t *)tr)[1] = 0x14000000u | ((uint32_t)(d >> 2) & 0x3FFFFFFu);
    /* redirect island: ldr x16,#8 ; br x16 ; .quad replace */
    void *rd = near_alloc(target, 32);
    if (!rd) { dlog("hook: no redirect island %p", target); return NULL; }
    ((uint32_t *)rd)[0] = 0x58000050u;
    ((uint32_t *)rd)[1] = 0xD61F0200u;
    ((void **)rd)[1] = replace;   /* quad at offset 8 */
    int64_t d2 = (char *)rd - (char *)target;
    if (d2 < -(1 << 27) || d2 >= (1 << 27)) { LOG("hook: redirect range"); return NULL; }
    __builtin___clear_cache((char *)tr, (char *)tr + 8);
    __builtin___clear_cache((char *)rd, (char *)rd + 16);
    *(uint32_t *)target = 0x14000000u | ((uint32_t)(d2 >> 2) & 0x3FFFFFFu);
    __builtin___clear_cache((char *)target, (char *)target + 8);
    LOG("hook: wrote 0x%08x at %p (readback 0x%08x)", *(uint32_t *)target, target, *(volatile uint32_t *)target);
    return tr;
}


/* second probe: Asset_Package::load_assets(const char*, bool) proves the mechanism */
typedef void *(*pkg_load_fn)(void *, const char *, int);
static pkg_load_fn g_pkg_tramp;
static void *hook_pkg_load(void *self, const char *name, int b) {
    static int n; if (n++ < 40) LOG("PKG load_assets name=%s", name ? name : "(null)");
    return g_pkg_tramp ? g_pkg_tramp(self, name, b) : NULL;
}
static void install_pkg_hook(void) {
    void *t = dlsym(RTLD_DEFAULT, "_ZN13Asset_Package11load_assetsEPKcb");
    if (!t) { LOG("hook: pkg symbol not found"); return; }
    pkg_load_fn tr = (pkg_load_fn)patch_hook(t, (void *)hook_pkg_load);
    if (tr) { g_pkg_tramp = tr; LOG("hook: pkg load_assets @%p installed", t); }
    else LOG("hook: pkg patch failed");
}

typedef void *(*load_asset_fn)(void *, int, const char *, unsigned, long, void *);
static load_asset_fn g_load_asset_tramp;
static int g_asset_logged, g_asset_fail;

static int looks_str(uint64_t v) { return v > 0x1000 && v < 0x8000000000ULL; }

static void *hook_load_asset(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    static int n, fails;
    void *r = g_load_asset_tramp ? g_load_asset_tramp((void *)a0, (int)a1, (const char *)a2, (unsigned)a3, (long)a4, (void *)a5) : NULL;
    if (!r) fails++;
    if (n < 40 || (!r && fails < 40))
        LOG("ASSET a0=%llx a1=%llx a2=%llx r=%p s1=%s s2=%s",
            (unsigned long long)a0, (unsigned long long)a1, (unsigned long long)a2, r,
            looks_str(a1) ? (const char *)a1 : "-", looks_str(a2) ? (const char *)a2 : "-");
    n++;
    return r;
}


/* query-based catalog loaders: dump Query_Data so we can see what the engine asks for */
typedef void *(*q_load_fn)(void *, void *);
static q_load_fn g_q_tramp[3];

static void dump_query(const char *tag, void *q) {
    if (!q) { LOG("%s q=(null)", tag); return; }
    unsigned char b[96];
    memcpy(b, q, sizeof(b));
    char hex[200]; size_t o = 0;
    for (int i = 0; i < 24 && o < sizeof(hex) - 4; i++)
        o += (size_t)snprintf(hex + o, sizeof(hex) - o, "%02x", b[i]);
    hex[o] = 0;
    char txt[120]; size_t t = 0;
    txt[0] = 0;
    for (int i = 0; i < 96; i++) {
        if (b[i] >= 32 && b[i] < 127) {
            int j = i; char run[48]; int k = 0;
            while (j < 96 && b[j] >= 32 && b[j] < 127 && k < 46) run[k++] = (char)b[j++];
            run[k] = 0;
            if (k >= 4) t += (size_t)snprintf(txt + t, sizeof(txt) - t, "[%s]", run);
            i = j;
        }
    }
    LOG("%s q=%p hex=%s str=%s", tag, q, hex, txt);
}

#define DEF_Q_HOOK(IDX, TAG) \
static void *hook_q_##IDX(void *self, void *q) { \
    static int n; if (n++ < 20) dump_query(TAG, q); \
    void *r = g_q_tramp[IDX] ? g_q_tramp[IDX](self, q) : NULL; \
    static int f; if (!r && f++ < 30) LOG(TAG " -> FAILED (%p)", q); \
    return r; }

DEF_Q_HOOK(0, "TEX_CAT")
DEF_Q_HOOK(1, "RAW_CAT")
DEF_Q_HOOK(2, "LIGHTMAP_CAT")

static void install_q_hook(int idx, const char *sym, void *fn) {
    void *t = dlsym(RTLD_DEFAULT, sym);
    if (!t) { LOG("qhook %d: not found", idx); return; }
    q_load_fn tr = (q_load_fn)patch_hook(t, fn);
    if (!tr) { LOG("qhook %d: patch failed", idx); return; }
    g_q_tramp[idx] = tr;
    LOG("qhook %d installed @%p", idx, t);
}


/* state-machine probe: update_reload() must run for a campaign to load */
static atomic_int g_world_active = 0;
static void (*g_reload_tramp)(void);
static void hook_update_reload(void) {
    atomic_store(&g_world_active, 1);
    static int n; if (n++ < 12) dlog("STATE: update_reload() called #%d", n);
    if (g_reload_tramp) g_reload_tramp();
}
static void install_state_hooks(void) {
    void *t = dlsym(RTLD_DEFAULT, "_Z13update_reloadv");
    if (!t) { LOG("STATE: update_reload symbol missing"); return; }
    g_reload_tramp = (void (*)(void))patch_hook(t, (void *)hook_update_reload);
    LOG("STATE: update_reload @%p hooked=%d", t, g_reload_tramp != NULL);
}


/* forward-progress probes after entity load */
static void (*g_postload_tramp)(void *);
static void hook_on_post_load(void *self) {
    if (wdbg_enabled()) LOG("STATE: on_post_load() ENTER");
    if (g_postload_tramp) g_postload_tramp(self);
    if (wdbg_enabled()) LOG("STATE: on_post_load() EXIT");
}
static void (*g_postload_begin_tramp)(void *);
static void hook_on_post_load_begin(void *self) {
    if (wdbg_enabled()) LOG("STATE: on_post_load_begin() ENTER");
    if (g_postload_begin_tramp) g_postload_begin_tramp(self);
}
static unsigned char (*g_appload_tramp)(void *, const char *);
static void *g_appload_addr;
static unsigned char hook_app_initial_load(void *pt, const char *n) {
    static int c;
    unsigned st = 0;
    if (wdbg_enabled()) {
        c++;
        static unsigned last = 0xFFFF;
        st = pt ? (unsigned)(*(unsigned short *)pt) : 0xEEEE;
        if (st != last) { dlog("STATE -> 0x%x (call #%d)", st, c); last = st; }
        static int rc;
        if (rc++ % 100 == 0)
            LOG("STATE: gate word now 0x%08x (expect 0x14000322)", *(volatile uint32_t *)((char *)g_appload_addr + 0xB4));
    }
    unsigned char ret = g_appload_tramp ? g_appload_tramp(pt, n) : 0;
    if (wdbg_enabled() && pt) {
        unsigned after = (unsigned)(*(unsigned short *)pt);
        if (after != st) dlog("STATE: 0x%x -> 0x%x (ret=%u) after call #%d", st, after, (unsigned)ret, c);
    }
    return ret;
}
static void force_signin_branch(void *fn);

static void install_state_hooks2(void) {
    void *t;
    if (wdbg_enabled()) {
        if ((t = dlsym(RTLD_DEFAULT, "_ZN21Game_Resource_Manager12on_post_loadEv"))) {
            g_postload_tramp = (void (*)(void *))patch_hook(t, (void *)hook_on_post_load);
            LOG("STATE: on_post_load %p hooked=%d", t, g_postload_tramp != NULL);
        } else LOG("STATE: on_post_load missing");
        if ((t = dlsym(RTLD_DEFAULT, "_ZN21Game_Resource_Manager18on_post_load_beginEv"))) {
            g_postload_begin_tramp = (void (*)(void *))patch_hook(t, (void *)hook_on_post_load_begin);
            LOG("STATE: on_post_load_begin %p hooked=%d", t, g_postload_begin_tramp != NULL);
        } else LOG("STATE: on_post_load_begin missing");
    }
    if ((t = dlsym(RTLD_DEFAULT, "_Z19pt_app_initial_loadR12proto_threadPKc"))) {
        g_appload_addr = t;
        g_appload_tramp = (unsigned char (*)(void *, const char *))patch_hook(t, (void *)hook_app_initial_load);
        LOG("STATE: pt_app_initial_load %p hooked=%d", t, g_appload_tramp != NULL);
        force_signin_branch(t);
    } else LOG("STATE: pt_app_initial_load missing");
}


/* the engine blocks its boot state machine (state 0x392) on getSignedInState();
   on a non-Play device that is永远 0, so the game never starts a campaign. */
static int (*g_signed_tramp)(void);
static int hook_signed_in(void) {
    int r = g_signed_tramp ? g_signed_tramp() : 0;
    static int n; if (n++ < 5) LOG("STATE: getSignedInState() real=%d -> forced 1", r);
    return 1;
}
static void install_signin_hook(void) {
    void *t = dlsym(RTLD_DEFAULT, "_Z16getSignedInStatev");
    if (!t) { LOG("STATE: getSignedInState missing"); return; }
    g_signed_tramp = (int (*)(void))patch_hook(t, (void *)hook_signed_in);
    LOG("STATE: getSignedInState @%p hooked=%d", t, g_signed_tramp != NULL);
}


/* Patch the sign-in gate inside the boot state machine:
   0x22cc1c: cbnz w0, 0x22d8a4  ->  b 0x22d8a4  (always take the signed-in path) */
static void force_signin_branch(void *fn) {
    unsigned char *base = (unsigned char *)fn;
    unsigned char *at = base + 0xB4;   /* 0x22cc1c - 0x22cb68 */
    long pg = sysconf(_SC_PAGESIZE);
    uintptr_t page = (uintptr_t)at & ~(uintptr_t)(pg - 1);
    if (mprotect((void *)page, pg * 2, PROT_READ | PROT_WRITE | PROT_EXEC)) { LOG("STATE: mprotect failed"); return; }
    uint32_t before = *(uint32_t *)at;
    uint32_t *prev = (uint32_t *)(at - 4);   /* 0x22cc18: bl getSignedInState -> nop */
    if (mprotect((void *)((uintptr_t)prev & ~(uintptr_t)(pg - 1)), pg * 2, PROT_READ | PROT_WRITE | PROT_EXEC) == 0) {
        *(uint32_t *)prev = 0xD503201Fu;
        __builtin___clear_cache((char *)prev, (char *)prev + 4);
    }
    *(uint32_t *)at = 0x14000322u;     /* b +0xc88 */
    __builtin___clear_cache((char *)at, (char *)at + 4);
    LOG("STATE: signin gate patched at %p (was 0x%08x -> 0x%08x)", at, before, *(uint32_t *)at);
}


/* The engine boots in "unbundled processed asset list" mode, which looks for loose
   asset files that this OBB does not contain (textures live inside the .pkg bundles
   and are indexed by save.asset_map.raw). Flip the bundled-assets switch. */
static void force_bundled_assets(void) {
    void *v = dlsym(RTLD_DEFAULT, "_ZN15Asset_Processor23use_only_bundled_assetsE");
    if (!v) { LOG("ASSET: use_only_bundled_assets symbol missing"); return; }
    LOG("ASSET: use_only_bundled_assets was %d @%p", *(char *)v, v);
    const char *ub = getenv("USE_BUNDLED_ASSETS");
    *(char *)v = ub ? (char)atoi(ub) : 0;   /* loose assets by default; env overrides */
    LOG("ASSET: use_only_bundled_assets -> %d", *(char *)v);
}


/* The async asset loader faults inside its own queue (Mutex::lock on a dead queue).
   Serialise the two queue entry points with a library-level lock and log the
   sequence, so we learn whether it is a race or a bad pointer. */
static pthread_mutex_t g_loader_lock = PTHREAD_MUTEX_INITIALIZER;
static void (*g_rel_tramp)(int);
static void hook_release_batch(int n) {
    static int c; if (c++ < 8) LOG("LOADER: release_batch(%d) #%d", n, c);
    /* Group_Loading_Data::batch lives at +0xc and is -1 when unused; anything outside
       a sane range means the struct was freed/uninitialised. Freeing it crashes the
       engine, so drop the call instead of following the bad pointer. */
    if (n < 0 || n > 1048576) {
        static int bad; if (bad++ < 20) LOG("LOADER: refusing bad batch id %d", n);
        return;
    }
    pthread_mutex_lock(&g_loader_lock);
    if (g_rel_tramp) g_rel_tramp(n);
    pthread_mutex_unlock(&g_loader_lock);
}
static void *(*g_fetch_tramp)(void *, void *);
static void *hook_fetch_next(void *self, void *arr) {
    static int c; if (c++ < 8) LOG("LOADER: fetch_next #%d", c);
    /* the engine calls this on a queue whose Mutex at +0x20 is still NULL while the
       world streams in; the real body dereferences it, so bail out instead */
    if (!self) {
        static int nn; if (nn++ < 5) LOG("LOADER: fetch_next on NULL queue");
        return NULL;
    }
    /* the queue's Mutex* lives at +0x20 and is still NULL when the engine queries
       before init; the real body locks it unconditionally */
    if (!*(void **)((char *)self + 0x20)) {
        static int mn; if (mn++ < 5) LOG("LOADER: fetch_next before queue init");
        return NULL;
    }
    pthread_mutex_lock(&g_loader_lock);
    void *r = g_fetch_tramp ? g_fetch_tramp(self, arr) : NULL;
    pthread_mutex_unlock(&g_loader_lock);
    return r;
}
static void (*g_mtx_tramp)(void *);
static void hook_mutex_lock(void *self) {
    if (!self) {                      /* engine locks before the object exists */
        static int c; if (c++ < 5) LOG("LOADER: Mutex::lock(NULL) ignored");
        return;
    }
    if (g_mtx_tramp) g_mtx_tramp(self);
}


static ANativeWindow * volatile g_active_win = NULL;
static int g_phys_win_w = 0;
static int g_phys_win_h = 0;
static uintptr_t g_witness_base;
static const Elf64_Phdr *g_witness_phdr = NULL;
static Elf64_Half g_witness_phnum = 0;

static int find_witness_cb(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size; (void)data;
    if (info->dlpi_name && strstr(info->dlpi_name, "libwitness_android64F.so")) {
        g_witness_base = (uintptr_t)info->dlpi_addr;
        g_witness_phdr = (const Elf64_Phdr *)info->dlpi_phdr;
        g_witness_phnum = (Elf64_Half)info->dlpi_phnum;
        return 1;
    }
    return 0;
}

static int (*g_orig_getSource)(const void *ev);
static int (*g_orig_getButtonState)(const void *ev);
static int (*g_orig_getPointerCount)(const void *ev);
static float (*g_orig_getX)(const void *ev, size_t idx);
static float (*g_orig_getY)(const void *ev, size_t idx);
static int32_t (*g_orig_setBuffersGeometry)(ANativeWindow *w, int32_t width, int32_t height, int32_t format);

static int is_touchscreen_ev(const void *ev) {
    if (!ev || !g_orig_getSource) return 0;
    int s = g_orig_getSource(ev);
    return (s & 0x1002) == 0x1002 && s != 0x2002;
}

static void get_input_scale(float *sx, float *sy) {
    *sx = 1.0f;
    *sy = 1.0f;
    ANativeWindow *win = g_active_win;
    uintptr_t base = g_witness_base;
    if (!win || !base) return;
    int32_t win_w = g_phys_win_w > 0 ? g_phys_win_w : ANativeWindow_getWidth(win);
    int32_t win_h = g_phys_win_h > 0 ? g_phys_win_h : ANativeWindow_getHeight(win);
    int32_t eng_w = *(const volatile int32_t *)(base + 0x7cc014);
    int32_t eng_h = *(const volatile int32_t *)(base + 0x7cc010);
    if (win_w > 64 && win_h > 64 && eng_w > 64 && eng_h > 64) {
        *sx = (float)eng_w / (float)win_w;
        *sy = (float)eng_h / (float)win_h;
        static int slog;
        if (!slog && wdbg_enabled()) {
            slog = 1;
            dlog("INPUT: scale win=%dx%d eng=%dx%d -> (%.3f,%.3f)", win_w, win_h, eng_w, eng_h, *sx, *sy);
        }
    }
}

static int32_t hook_ANativeWindow_setBuffersGeometry(ANativeWindow *w, int32_t width, int32_t height, int32_t format) {
    int32_t orig_fmt = format;
    const char *f0 = getenv("WITNESS_KEEP_FMT0");
    if (format == 0 && !(f0 && f0[0] == '1')) format = 1; /* WINDOW_FORMAT_RGBA_8888: match EGLConfig RGBA8888 (0x1) */
    int32_t rw = w ? ANativeWindow_getWidth(w) : 0;
    int32_t rh = w ? ANativeWindow_getHeight(w) : 0;
    if (rw > rh && rw >= 1920 && rh >= 1080) {
        g_phys_win_w = rw;
        g_phys_win_h = rh;
    }
    if (g_phys_win_w > 0 && g_phys_win_h > 0 && width <= 1280 && height <= 720) {
        const char *rscale = getenv("WITNESS_DISP_PCT");
        int pct = (rscale && atoi(rscale) >= 25 && atoi(rscale) <= 100) ? atoi(rscale) : 100;
        width = ((g_phys_win_w * pct) / 100) & ~15;
        height = ((g_phys_win_h * pct) / 100) & ~15;
        if (g_witness_base) {
            *(volatile int32_t *)(g_witness_base + 0x7cc00c) = width;
            *(volatile int32_t *)(g_witness_base + 0x7cc008) = height;
        }
        LOG("DISPLAY: setBuffersGeometry %dx%d fmt=%d (was=%d phys=%dx%d disp_pct=%d)",
            width, height, format, orig_fmt, g_phys_win_w, g_phys_win_h, pct);
    } else if (rw > rh && rw >= 1280 && rh >= 720) {
        if (g_witness_base) {
            *(volatile int32_t *)(g_witness_base + 0x7cc00c) = rw;
            *(volatile int32_t *)(g_witness_base + 0x7cc008) = rh;
        }
        dlog("DISPLAY: native setBuffersGeometry %dx%d fmt=%d (was=%d requested %dx%d)",
             rw, rh, format, orig_fmt, width, height);
        width = rw;
        height = rh;
    } else {
        dlog("DISPLAY: keep setBuffersGeometry %dx%d fmt=%d (was=%d win=%dx%d)",
             width, height, format, orig_fmt, rw, rh);
    }
    return g_orig_setBuffersGeometry ? g_orig_setBuffersGeometry(w, width, height, format) : -1;
}

static int hook_AInputEvent_getSource(const void *ev) {
    int s = g_orig_getSource ? g_orig_getSource(ev) : 0;
    if ((s & 0x1002) == 0x1002 && s != 0x2002) {
        static int use_mouse = -1, logged = 0;
        static int (*orig_getAction)(const void *) = NULL;
        if (use_mouse < 0) {
            use_mouse = getenv("WITNESS_MOUSE_TOUCH") ? 1 : 0;
            void *la = dlopen("libandroid.so", RTLD_LAZY | RTLD_NOLOAD);
            if (la) orig_getAction = (int (*)(const void *))dlsym(la, "AMotionEvent_getAction");
        }
        int act = (wdbg_enabled() && orig_getAction) ? orig_getAction(ev) : -1;
        if (wdbg_enabled() && logged < 30 && (act == -1 || (act & 0xff) != 2 || logged < 6)) {
            logged++;
            float rx = g_orig_getX ? g_orig_getX(ev, 0) : -1.0f;
            float ry = g_orig_getY ? g_orig_getY(ev, 0) : -1.0f;
            float sx = 1.0f, sy = 1.0f;
            get_input_scale(&sx, &sy);
            int pc = g_orig_getPointerCount ? g_orig_getPointerCount(ev) : -1;
            dlog("INPUT: touch act=0x%x ptrs=%d raw=(%.1f,%.1f) sc=(%.1f,%.1f) -> %s",
                 act, pc, rx, ry, rx * sx, ry * sy, use_mouse ? "0x2002" : "native 0x1002");
        }
        if (use_mouse) return 0x2002;
    }
    return s;
}

static int hook_AMotionEvent_getButtonState(const void *ev) {
    if (is_touchscreen_ev(ev)) {
        if (g_orig_getPointerCount && g_orig_getPointerCount(ev) >= 2) return 2;
        return 0;
    }
    return g_orig_getButtonState ? g_orig_getButtonState(ev) : 0;
}

static float hook_AMotionEvent_getX(const void *ev, size_t idx) {
    float x = g_orig_getX ? g_orig_getX(ev, idx) : 0.0f;
    float sx, sy;
    get_input_scale(&sx, &sy);
    return x * sx;
}

static float hook_AMotionEvent_getY(const void *ev, size_t idx) {
    float y = g_orig_getY ? g_orig_getY(ev, idx) : 0.0f;
    float sx, sy;
    get_input_scale(&sx, &sy);
    return y * sy;
}

/* --- Vulkan loader proxy: fix VK_SUBOPTIMAL_KHR swapchain rebuild loop & WSI A/B knobs --- */
static void *g_real_vk = NULL;
static _Atomic(PFN_vkGetInstanceProcAddr) g_real_gipa = NULL;
static _Atomic(PFN_vkGetDeviceProcAddr)   g_real_gdpa = NULL;
static _Atomic(PFN_vkCreateSwapchainKHR)  g_real_CreateSwapchainKHR = NULL;
static _Atomic(PFN_vkAcquireNextImageKHR) g_real_AcquireNextImageKHR = NULL;
static _Atomic(PFN_vkAcquireNextImage2KHR) g_real_AcquireNextImage2KHR = NULL;
static _Atomic(PFN_vkQueuePresentKHR)     g_real_QueuePresentKHR = NULL;
static _Atomic(PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR) g_real_GetSurfCapsKHR = NULL;
static atomic_int g_vk_swap_cnt = 0;
static atomic_long g_vk_pres_cnt = 0;
static atomic_long g_vk_subopt_cnt = 0;

static atomic_int g_disp_scaled_w = 0;
static atomic_int g_disp_scaled_h = 0;
static atomic_uintptr_t g_disp_scaled_win = 0;
static int32_t (*g_real_win_getWidth)(ANativeWindow *) = NULL;
static int32_t (*g_real_win_getHeight)(ANativeWindow *) = NULL;
static int32_t (*g_real_win_query)(const ANativeWindow *, int, int *) = NULL;

static int vk_fix_suboptimal_enabled(void) {
    static int c = -1;
    if (c < 0 && atomic_load(&g_env_loaded)) {
        const char *e = getenv("WITNESS_FIX_SUBOPTIMAL");
        c = (e && e[0] == '0' && e[1] == '\0') ? 0 : 1;
    }
    return c < 0 ? 1 : c;
}

static void get_target_disp_extent(uint32_t *out_w, uint32_t *out_h) {
    int tw = atomic_load(&g_disp_scaled_w);
    int th = atomic_load(&g_disp_scaled_h);
    if (tw <= 0 || th <= 0) {
        const char *dp = getenv("WITNESS_DISP_PCT");
        int pct = dp ? atoi(dp) : 100;
        if (pct >= 25 && pct < 100 && g_phys_win_w > 0 && g_phys_win_h > 0) {
            tw = (g_phys_win_w * pct / 100) & ~15;
            th = (g_phys_win_h * pct / 100) & ~15;
        }
    }
    *out_w = tw >= 64 ? (uint32_t)tw : 0;
    *out_h = th >= 64 ? (uint32_t)th : 0;
}

static VkResult VKAPI_CALL hook_vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
        VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR *pCaps) {
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR fn = atomic_load(&g_real_GetSurfCapsKHR);
    if (!fn) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult rc = fn(physicalDevice, surface, pCaps);
    if (rc == VK_SUCCESS && pCaps) {
        static atomic_int logged = 0;
        if (atomic_fetch_add(&logged, 1) < 4) {
            LOG("WSI: surfCaps min=%ux%u max=%ux%u cur=%ux%u minImg=%u maxImg=%u curT=0x%x supT=0x%x",
                pCaps->minImageExtent.width, pCaps->minImageExtent.height,
                pCaps->maxImageExtent.width, pCaps->maxImageExtent.height,
                pCaps->currentExtent.width, pCaps->currentExtent.height,
                pCaps->minImageCount, pCaps->maxImageCount,
                (unsigned)pCaps->currentTransform, (unsigned)pCaps->supportedTransforms);
        }
        const char *ce = getenv("WITNESS_VK_CLAMP_EXTENT");
        if (!ce || ce[0] != '0') {
            uint32_t tw = 0, th = 0;
            get_target_disp_extent(&tw, &th);
            if (tw >= 64 && th >= 64 && pCaps->currentExtent.width != 0xFFFFFFFFu) {
                if (pCaps->currentExtent.width > tw) pCaps->currentExtent.width = tw;
                if (pCaps->currentExtent.height > th) pCaps->currentExtent.height = th;
                if (pCaps->minImageExtent.width > pCaps->currentExtent.width)
                    pCaps->minImageExtent.width = pCaps->currentExtent.width;
                if (pCaps->minImageExtent.height > pCaps->currentExtent.height)
                    pCaps->minImageExtent.height = pCaps->currentExtent.height;
            }
        }
    }
    return rc;
}

static VkResult VKAPI_CALL hook_vkCreateSwapchainKHR(
        VkDevice device, const VkSwapchainCreateInfoKHR *pCreateInfo,
        const VkAllocationCallbacks *pAllocator, VkSwapchainKHR *pSwapchain) {
    PFN_vkCreateSwapchainKHR fn = atomic_load(&g_real_CreateSwapchainKHR);
    if (!fn) return VK_ERROR_INITIALIZATION_FAILED;
    VkSwapchainCreateInfoKHR ci = *pCreateInfo;
    const char *ce = getenv("WITNESS_VK_CLAMP_EXTENT");
    if (!ce || ce[0] != '0') {
        uint32_t tw = 0, th = 0;
        get_target_disp_extent(&tw, &th);
        if (tw >= 64 && th >= 64) {
            if (ci.imageExtent.width > tw) ci.imageExtent.width = tw;
            if (ci.imageExtent.height > th) ci.imageExtent.height = th;
        }
    }
    const char *pm = getenv("WITNESS_VK_PRESENT_MODE");
    if (pm && pm[0] && pm[0] != '-') {
        int m = atoi(pm);
        if (m >= 0 && m <= 3) ci.presentMode = (VkPresentModeKHR)m;
    }
    const char *mi = getenv("WITNESS_VK_MIN_IMAGES");
    if (mi && mi[0]) {
        uint32_t v = (uint32_t)atoi(mi);
        if (v >= 2 && v <= 8) ci.minImageCount = v;
    }
    const char *pt = getenv("WITNESS_VK_PRE_TRANSFORM");
    if (pt && pt[0] && pt[0] != '-') {
        uint32_t v = (uint32_t)strtoul(pt, NULL, 0);
        if (v) ci.preTransform = (VkSurfaceTransformFlagBitsKHR)v;
    }
    VkResult rc = fn(device, &ci, pAllocator, pSwapchain);
    int idx = atomic_fetch_add(&g_vk_swap_cnt, 1);
    if (idx < 16 || wdbg_enabled()) {
        LOG("WSI: vkCreateSwapchainKHR #%d ext=%ux%u minImg=%u fmt=%d mode=%d preT=0x%x old=%p -> rc=%d",
            idx + 1, ci.imageExtent.width, ci.imageExtent.height, ci.minImageCount,
            (int)ci.imageFormat, (int)ci.presentMode, (unsigned)ci.preTransform,
            (void *)(uintptr_t)ci.oldSwapchain, (int)rc);
    }
    return rc;
}

static VkResult VKAPI_CALL hook_vkAcquireNextImageKHR(
        VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout,
        VkSemaphore semaphore, VkFence fence, uint32_t *pImageIndex) {
    PFN_vkAcquireNextImageKHR fn = atomic_load(&g_real_AcquireNextImageKHR);
    if (!fn) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult rc = fn(device, swapchain, timeout, semaphore, fence, pImageIndex);
    if (rc == VK_SUBOPTIMAL_KHR && vk_fix_suboptimal_enabled()) return VK_SUCCESS;
    return rc;
}

static VkResult VKAPI_CALL hook_vkAcquireNextImage2KHR(
        VkDevice device, const VkAcquireNextImageInfoKHR *pAcquireInfo, uint32_t *pImageIndex) {
    PFN_vkAcquireNextImage2KHR fn = atomic_load(&g_real_AcquireNextImage2KHR);
    if (!fn) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult rc = fn(device, pAcquireInfo, pImageIndex);
    if (rc == VK_SUBOPTIMAL_KHR && vk_fix_suboptimal_enabled()) return VK_SUCCESS;
    return rc;
}

static VkResult VKAPI_CALL hook_vkQueuePresentKHR(VkQueue queue, const VkPresentInfoKHR *pPresentInfo) {
    PFN_vkQueuePresentKHR fn = atomic_load(&g_real_QueuePresentKHR);
    if (!fn) return VK_ERROR_INITIALIZATION_FAILED;
    VkResult rc = fn(queue, pPresentInfo);
    long p = atomic_fetch_add(&g_vk_pres_cnt, 1) + 1;
    if (rc == VK_SUBOPTIMAL_KHR) {
        long s = atomic_fetch_add(&g_vk_subopt_cnt, 1) + 1;
        int fix = vk_fix_suboptimal_enabled();
        if (s <= 3) {
            LOG("WSI: vkQueuePresentKHR #%ld VK_SUBOPTIMAL_KHR (suppressed=%d)", p, fix);
        }
        if (fix) {
            if (pPresentInfo && pPresentInfo->pResults) {
                for (uint32_t i = 0; i < pPresentInfo->swapchainCount; i++) {
                    if (pPresentInfo->pResults[i] == VK_SUBOPTIMAL_KHR) {
                        pPresentInfo->pResults[i] = VK_SUCCESS;
                    }
                }
            }
            rc = VK_SUCCESS;
        }
    } else if (p == 1) {
        LOG("WSI: vkQueuePresentKHR #1 -> rc=%d", (int)rc);
    }
    return rc;
}

__attribute__((visibility("default"))) VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL
vkGetDeviceProcAddr(VkDevice device, const char *pName);

__attribute__((visibility("default"))) VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL
vkGetInstanceProcAddr(VkInstance instance, const char *pName) {
    if (!pName) return NULL;
    if (strcmp(pName, "vkGetInstanceProcAddr") == 0) return (PFN_vkVoidFunction)vkGetInstanceProcAddr;
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    PFN_vkGetInstanceProcAddr gipa = atomic_load(&g_real_gipa);
    if (!gipa) return NULL;
    PFN_vkVoidFunction real = gipa(instance, pName);
    if (!real) return NULL;
    if (strcmp(pName, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR") == 0) {
        atomic_store(&g_real_GetSurfCapsKHR, (PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR)real);
        return (PFN_vkVoidFunction)hook_vkGetPhysicalDeviceSurfaceCapabilitiesKHR;
    }
    if (strcmp(pName, "vkCreateSwapchainKHR") == 0) {
        atomic_store(&g_real_CreateSwapchainKHR, (PFN_vkCreateSwapchainKHR)real);
        return (PFN_vkVoidFunction)hook_vkCreateSwapchainKHR;
    }
    if (strcmp(pName, "vkAcquireNextImageKHR") == 0) {
        atomic_store(&g_real_AcquireNextImageKHR, (PFN_vkAcquireNextImageKHR)real);
        return (PFN_vkVoidFunction)hook_vkAcquireNextImageKHR;
    }
    if (strcmp(pName, "vkAcquireNextImage2KHR") == 0) {
        atomic_store(&g_real_AcquireNextImage2KHR, (PFN_vkAcquireNextImage2KHR)real);
        return (PFN_vkVoidFunction)hook_vkAcquireNextImage2KHR;
    }
    if (strcmp(pName, "vkQueuePresentKHR") == 0) {
        atomic_store(&g_real_QueuePresentKHR, (PFN_vkQueuePresentKHR)real);
        return (PFN_vkVoidFunction)hook_vkQueuePresentKHR;
    }
    return real;
}

__attribute__((visibility("default"))) VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL
vkGetDeviceProcAddr(VkDevice device, const char *pName) {
    if (!pName) return NULL;
    if (strcmp(pName, "vkGetDeviceProcAddr") == 0) return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    PFN_vkGetDeviceProcAddr gdpa = atomic_load(&g_real_gdpa);
    if (!gdpa) return NULL;
    PFN_vkVoidFunction real = gdpa(device, pName);
    if (!real) return NULL;
    if (strcmp(pName, "vkCreateSwapchainKHR") == 0) {
        atomic_store(&g_real_CreateSwapchainKHR, (PFN_vkCreateSwapchainKHR)real);
        return (PFN_vkVoidFunction)hook_vkCreateSwapchainKHR;
    }
    if (strcmp(pName, "vkAcquireNextImageKHR") == 0) {
        atomic_store(&g_real_AcquireNextImageKHR, (PFN_vkAcquireNextImageKHR)real);
        return (PFN_vkVoidFunction)hook_vkAcquireNextImageKHR;
    }
    if (strcmp(pName, "vkAcquireNextImage2KHR") == 0) {
        atomic_store(&g_real_AcquireNextImage2KHR, (PFN_vkAcquireNextImage2KHR)real);
        return (PFN_vkVoidFunction)hook_vkAcquireNextImage2KHR;
    }
    if (strcmp(pName, "vkQueuePresentKHR") == 0) {
        atomic_store(&g_real_QueuePresentKHR, (PFN_vkQueuePresentKHR)real);
        return (PFN_vkVoidFunction)hook_vkQueuePresentKHR;
    }
    return real;
}

__attribute__((visibility("default"))) VKAPI_ATTR VkResult VKAPI_CALL
vkCreateInstance(const VkInstanceCreateInfo *pCreateInfo, const VkAllocationCallbacks *pAllocator, VkInstance *pInstance) {
    PFN_vkCreateInstance fn = g_real_vk ? (PFN_vkCreateInstance)dlsym(g_real_vk, "vkCreateInstance") : NULL;
    return fn ? fn(pCreateInfo, pAllocator, pInstance) : VK_ERROR_INITIALIZATION_FAILED;
}
__attribute__((visibility("default"))) VKAPI_ATTR void VKAPI_CALL
vkDestroyInstance(VkInstance instance, const VkAllocationCallbacks *pAllocator) {
    PFN_vkDestroyInstance fn = g_real_vk ? (PFN_vkDestroyInstance)dlsym(g_real_vk, "vkDestroyInstance") : NULL;
    if (fn) fn(instance, pAllocator);
}
__attribute__((visibility("default"))) VKAPI_ATTR VkResult VKAPI_CALL
vkEnumerateInstanceExtensionProperties(const char *pLayerName, uint32_t *pPropertyCount, VkExtensionProperties *pProperties) {
    PFN_vkEnumerateInstanceExtensionProperties fn = g_real_vk ? (PFN_vkEnumerateInstanceExtensionProperties)dlsym(g_real_vk, "vkEnumerateInstanceExtensionProperties") : NULL;
    return fn ? fn(pLayerName, pPropertyCount, pProperties) : VK_ERROR_INITIALIZATION_FAILED;
}
__attribute__((visibility("default"))) VKAPI_ATTR VkResult VKAPI_CALL
vkEnumerateInstanceLayerProperties(uint32_t *pPropertyCount, VkLayerProperties *pProperties) {
    PFN_vkEnumerateInstanceLayerProperties fn = g_real_vk ? (PFN_vkEnumerateInstanceLayerProperties)dlsym(g_real_vk, "vkEnumerateInstanceLayerProperties") : NULL;
    return fn ? fn(pPropertyCount, pProperties) : VK_ERROR_INITIALIZATION_FAILED;
}
__attribute__((visibility("default"))) VKAPI_ATTR VkResult VKAPI_CALL
vkEnumerateInstanceVersion(uint32_t *pApiVersion) {
    PFN_vkEnumerateInstanceVersion fn = g_real_vk ? (PFN_vkEnumerateInstanceVersion)dlsym(g_real_vk, "vkEnumerateInstanceVersion") : NULL;
    if (fn) return fn(pApiVersion);
    if (pApiVersion) *pApiVersion = VK_API_VERSION_1_0;
    return VK_SUCCESS;
}

static void apply_window_frame_rate(ANativeWindow *w) {
    if (!w) return;
    const char *e = getenv("WITNESS_LOCK_120HZ");
    if (e && e[0] == '0' && e[1] == '\0') return;
    float hz = 120.0f;
    if (e && e[0]) {
        char *ep = NULL;
        float v = strtof(e, &ep);
        if (ep != e && v >= 24.0f && v <= 240.0f) hz = v;
    }
    int8_t compat = 1; /* ANATIVEWINDOW_FRAME_RATE_COMPATIBILITY_FIXED_SOURCE */
    int8_t change = 0; /* ANATIVEWINDOW_CHANGE_FRAME_RATE_ONLY_IF_SEAMLESS */
    const char *ce = getenv("WITNESS_FRAMERATE_COMPAT");
    if (ce && ce[0]) compat = (int8_t)atoi(ce);
    const char *se = getenv("WITNESS_FRAMERATE_STRATEGY");
    if (se && se[0]) change = (int8_t)atoi(se);

    static pthread_mutex_t fr_mtx = PTHREAD_MUTEX_INITIALIZER;
    static ANativeWindow *last_w = NULL;
    static float last_hz = 0.0f;
    static int8_t last_c = -1, last_s = -1;
    typedef int32_t (*pfn_setfr_cs)(ANativeWindow *, float, int8_t, int8_t);
    typedef int32_t (*pfn_setfr)(ANativeWindow *, float, int8_t);
    static pfn_setfr_cs fn_cs = NULL;
    static pfn_setfr fn_fr = NULL;
    static int resolved = 0;

    pthread_mutex_lock(&fr_mtx);
    if (!resolved) {
        resolved = 1;
        void *nw = dlopen("libnativewindow.so", RTLD_LAZY | RTLD_NOLOAD);
        if (!nw) nw = dlopen("libnativewindow.so", RTLD_LAZY);
        if (!nw) nw = dlopen("libandroid.so", RTLD_LAZY | RTLD_NOLOAD);
        if (nw) {
            fn_cs = (pfn_setfr_cs)dlsym(nw, "ANativeWindow_setFrameRateWithChangeStrategy");
            fn_fr = (pfn_setfr)dlsym(nw, "ANativeWindow_setFrameRate");
        }
        if (!fn_cs) fn_cs = (pfn_setfr_cs)dlsym(RTLD_DEFAULT, "ANativeWindow_setFrameRateWithChangeStrategy");
        if (!fn_fr) fn_fr = (pfn_setfr)dlsym(RTLD_DEFAULT, "ANativeWindow_setFrameRate");
    }
    if (w == last_w && hz == last_hz && compat == last_c && change == last_s) {
        pthread_mutex_unlock(&fr_mtx);
        return;
    }
    last_w = w; last_hz = hz; last_c = compat; last_s = change;
    pthread_mutex_unlock(&fr_mtx);

    int32_t rc = -1;
    if (fn_cs) rc = fn_cs(w, hz, compat, change);
    else if (fn_fr) rc = fn_fr(w, hz, compat);
    LOG("WSI: setFrameRate(win=%p hz=%.1f compat=%d change=%d) -> %d (cs=%d fr=%d)",
        (void *)w, hz, (int)compat, (int)change, rc, fn_cs != NULL, fn_fr != NULL);
}

static int32_t hook_mesa_win_getWidth(ANativeWindow *w) {
    int tw = atomic_load(&g_disp_scaled_w);
    if (tw >= 64 && (uintptr_t)w == atomic_load(&g_disp_scaled_win)) return tw;
    return g_real_win_getWidth ? g_real_win_getWidth(w) : 0;
}

static int32_t hook_mesa_win_getHeight(ANativeWindow *w) {
    int th = atomic_load(&g_disp_scaled_h);
    if (th >= 64 && (uintptr_t)w == atomic_load(&g_disp_scaled_win)) return th;
    return g_real_win_getHeight ? g_real_win_getHeight(w) : 0;
}

static int32_t hook_mesa_win_query(const ANativeWindow *w, int what, int *val) {
    int32_t rc = g_real_win_query ? g_real_win_query(w, what, val) : -1;
    int tw = atomic_load(&g_disp_scaled_w);
    int th = atomic_load(&g_disp_scaled_h);
    if (rc >= 0 && val && tw >= 64 && th >= 64 && (uintptr_t)w == atomic_load(&g_disp_scaled_win)) {
        if (what == 0 || what == 6) *val = tw;
        else if (what == 1 || what == 7) *val = th;
    }
    return rc;
}

static int mesa_got_cb(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    int *patched = (int *)data;
    if (!info->dlpi_name || !strstr(info->dlpi_name, "libEGL_mesa.so")) return 0;
    const Elf64_Dyn *dyn = NULL;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) {
            dyn = (const Elf64_Dyn *)(info->dlpi_addr + info->dlpi_phdr[i].p_vaddr);
            break;
        }
    }
    if (!dyn) return 0;
    const char *strtab = NULL;
    const Elf64_Sym *symtab = NULL;
    const Elf64_Rela *jmprel = NULL;
    size_t pltrelsz = 0, syment = sizeof(Elf64_Sym);
    for (; dyn->d_tag != DT_NULL; dyn++) {
        uintptr_t val = (uintptr_t)dyn->d_un.d_ptr;
        if (val && val < (uintptr_t)info->dlpi_addr) val += (uintptr_t)info->dlpi_addr;
        if (dyn->d_tag == DT_STRTAB) strtab = (const char *)val;
        else if (dyn->d_tag == DT_SYMTAB) symtab = (const Elf64_Sym *)val;
        else if (dyn->d_tag == DT_JMPREL) jmprel = (const Elf64_Rela *)val;
        else if (dyn->d_tag == DT_PLTRELSZ) pltrelsz = (size_t)dyn->d_un.d_val;
        else if (dyn->d_tag == DT_SYMENT) syment = (size_t)dyn->d_un.d_val;
    }
    if (!strtab || !symtab || !jmprel || !pltrelsz) return 0;
    long pg = sysconf(_SC_PAGESIZE);
    size_t cnt = pltrelsz / sizeof(Elf64_Rela);
    for (size_t i = 0; i < cnt; i++) {
        if (ELF64_R_TYPE(jmprel[i].r_info) != R_AARCH64_JUMP_SLOT) continue;
        uint32_t si = ELF64_R_SYM(jmprel[i].r_info);
        const Elf64_Sym *sym = (const Elf64_Sym *)((const char *)symtab + si * syment);
        const char *sname = strtab + sym->st_name;
        void *rep = NULL;
        if (strcmp(sname, "ANativeWindow_getWidth") == 0) rep = (void *)hook_mesa_win_getWidth;
        else if (strcmp(sname, "ANativeWindow_getHeight") == 0) rep = (void *)hook_mesa_win_getHeight;
        else if (strcmp(sname, "ANativeWindow_query") == 0) rep = (void *)hook_mesa_win_query;
        if (!rep) continue;
        void **slot = (void **)(info->dlpi_addr + jmprel[i].r_offset);
        uintptr_t p0 = ((uintptr_t)slot) & ~(uintptr_t)(pg - 1);
        if (mprotect((void *)p0, (size_t)pg, PROT_READ | PROT_WRITE) == 0) {
            *slot = rep;
            (*patched)++;
        }
    }
    return 0;
}

static void patch_libegl_mesa_window_got(void) {
    static atomic_int done = 0;
    if (atomic_load(&done)) return;
    void *la = dlopen("libandroid.so", RTLD_LAZY | RTLD_NOLOAD);
    if (!la) la = dlopen("libandroid.so", RTLD_LAZY);
    if (la) {
        if (!g_real_win_getWidth) g_real_win_getWidth = (int32_t (*)(ANativeWindow *))dlsym(la, "ANativeWindow_getWidth");
        if (!g_real_win_getHeight) g_real_win_getHeight = (int32_t (*)(ANativeWindow *))dlsym(la, "ANativeWindow_getHeight");
        if (!g_real_win_query) g_real_win_query = (int32_t (*)(const ANativeWindow *, int, int *))dlsym(la, "ANativeWindow_query");
    }
    int patched = 0;
    dl_iterate_phdr(mesa_got_cb, &patched);
    if (patched > 0) {
        atomic_store(&done, 1);
        LOG("WSI: patched %d ANativeWindow GOT slots in libEGL_mesa.so", patched);
    }
}

static int32_t hook_ANativeWindow_setBuffersGeometry_ex(ANativeWindow *w, int32_t width, int32_t height, int32_t format) {
    patch_libegl_mesa_window_got();
    apply_window_frame_rate(w);
    if (w && g_real_win_getWidth && g_real_win_getHeight) {
        int32_t rw = g_real_win_getWidth(w);
        int32_t rh = g_real_win_getHeight(w);
        const char *dp = getenv("WITNESS_DISP_PCT");
        int pct = dp ? atoi(dp) : 100;
        if (pct >= 25 && pct < 100 && rw > rh && rw >= 1280) {
            int tw = (rw * pct / 100) & ~15;
            int th = (rh * pct / 100) & ~15;
            atomic_store(&g_disp_scaled_win, (uintptr_t)w);
            atomic_store(&g_disp_scaled_w, tw);
            atomic_store(&g_disp_scaled_h, th);
        } else if (rw > rh && rw >= 1280) {
            atomic_store(&g_disp_scaled_w, 0);
            atomic_store(&g_disp_scaled_h, 0);
        }
    }
    return hook_ANativeWindow_setBuffersGeometry(w, width, height, format);
}

static int install_input_got_hooks(void) {
    static pthread_mutex_t got_mtx = PTHREAD_MUTEX_INITIALIZER;
    static int done;
    pthread_mutex_lock(&got_mtx);
    if (done) { pthread_mutex_unlock(&got_mtx); return 0; }
    if (!g_witness_base) dl_iterate_phdr(find_witness_cb, NULL);
    if (!g_witness_base || !g_witness_phdr) { pthread_mutex_unlock(&got_mtx); LOG("INPUT: no witness phdr"); return 0; }
    void *liband = dlopen("libandroid.so", RTLD_LAZY | RTLD_NOLOAD);
    if (!liband) liband = dlopen("libandroid.so", RTLD_LAZY);
    if (!liband) { pthread_mutex_unlock(&got_mtx); LOG("INPUT: dlopen libandroid failed"); return 0; }
    g_orig_getSource = (int (*)(const void *))dlsym(liband, "AInputEvent_getSource");
    g_orig_getButtonState = (int (*)(const void *))dlsym(liband, "AMotionEvent_getButtonState");
    g_orig_getPointerCount = (int (*)(const void *))dlsym(liband, "AMotionEvent_getPointerCount");
    g_orig_getX = (float (*)(const void *, size_t))dlsym(liband, "AMotionEvent_getX");
    g_orig_getY = (float (*)(const void *, size_t))dlsym(liband, "AMotionEvent_getY");
    g_orig_setBuffersGeometry = (int32_t (*)(ANativeWindow *, int32_t, int32_t, int32_t))dlsym(liband, "ANativeWindow_setBuffersGeometry");
    if (!g_orig_getSource || !g_orig_getButtonState || !g_orig_getX || !g_orig_getY || !g_orig_setBuffersGeometry) {
        pthread_mutex_unlock(&got_mtx);
        LOG("INPUT: missing libandroid syms");
        return 0;
    }
    const Elf64_Dyn *dyn = NULL;
    for (Elf64_Half i = 0; i < g_witness_phnum; i++) {
        if (g_witness_phdr[i].p_type == PT_DYNAMIC) {
            dyn = (const Elf64_Dyn *)(g_witness_base + g_witness_phdr[i].p_vaddr);
            break;
        }
    }
    if (!dyn) { pthread_mutex_unlock(&got_mtx); LOG("INPUT: no PT_DYNAMIC"); return 0; }
    uintptr_t strtab = 0, symtab = 0, jmprel = 0;
    size_t pltrelsz = 0, syment = sizeof(Elf64_Sym);
    for (; dyn->d_tag != DT_NULL; dyn++) {
        uintptr_t v = (uintptr_t)dyn->d_un.d_ptr;
        switch (dyn->d_tag) {
            case DT_STRTAB: strtab = v < g_witness_base ? g_witness_base + v : v; break;
            case DT_SYMTAB: symtab = v < g_witness_base ? g_witness_base + v : v; break;
            case DT_JMPREL: jmprel = v < g_witness_base ? g_witness_base + v : v; break;
            case DT_PLTRELSZ: pltrelsz = (size_t)dyn->d_un.d_val; break;
            case DT_SYMENT: syment = (size_t)dyn->d_un.d_val; break;
            default: break;
        }
    }
    if (!strtab || !symtab || !jmprel || !pltrelsz) { pthread_mutex_unlock(&got_mtx); LOG("INPUT: incomplete DT"); return 0; }
    struct { const char *name; void *hook; } targets[] = {
        {"AInputEvent_getSource",           (void *)hook_AInputEvent_getSource},
        {"AMotionEvent_getButtonState",     (void *)hook_AMotionEvent_getButtonState},
        {"AMotionEvent_getX",               (void *)hook_AMotionEvent_getX},
        {"AMotionEvent_getY",               (void *)hook_AMotionEvent_getY},
        {"ANativeWindow_setBuffersGeometry",(void *)hook_ANativeWindow_setBuffersGeometry_ex},
    };
    long pg = sysconf(_SC_PAGESIZE);
    int patched = 0;
    const Elf64_Rela *rela = (const Elf64_Rela *)jmprel;
    size_t cnt = pltrelsz / sizeof(Elf64_Rela);
    for (size_t i = 0; i < cnt; i++) {
        if (ELF64_R_TYPE(rela[i].r_info) != R_AARCH64_JUMP_SLOT) continue;
        uint32_t sym_idx = ELF64_R_SYM(rela[i].r_info);
        const Elf64_Sym *sym = (const Elf64_Sym *)(symtab + sym_idx * syment);
        const char *name = (const char *)(strtab + sym->st_name);
        for (size_t j = 0; j < sizeof(targets) / sizeof(targets[0]); j++) {
            if (strcmp(name, targets[j].name) == 0) {
                void **slot = (void **)(g_witness_base + rela[i].r_offset);
                uintptr_t page = (uintptr_t)slot & ~(uintptr_t)(pg - 1);
                mprotect((void *)page, (size_t)pg * 2, PROT_READ | PROT_WRITE);
                *slot = targets[j].hook;
                __builtin___clear_cache((char *)slot, (char *)(slot + 1));
                LOG("INPUT: GOT patched %s @%p", name, (void *)slot);
                patched++;
                break;
            }
        }
    }
    done = 1;
    pthread_mutex_unlock(&got_mtx);
    return patched;
}
static uintptr_t get_witness_base(void) {
    if (!g_witness_base) dl_iterate_phdr(find_witness_cb, NULL);
    return g_witness_base;
}
static int read_pool_live(uintptr_t ptr_off) {
    uintptr_t b = get_witness_base();
    if (!b) return -1;
    void *pool = *(void * volatile *)(b + ptr_off);
    if (!pool) return 0;
    return *(int32_t volatile *)((char *)pool + 0x10);
}
static void read_scratch_ring(int *nodes, int *frame, int *bytes_mb) {
    *nodes = -1; *frame = -1; *bytes_mb = -1;
    uintptr_t b = get_witness_base();
    if (!b) return;
    void *ring = *(void * volatile *)(b + 0x66b1ea0);
    if (!ring) return;
    *nodes = *(int32_t volatile *)((char *)ring + 0x08);
    *frame = *(int32_t volatile *)((char *)ring + 0x0c);
    *bytes_mb = *(int32_t volatile *)((char *)ring + 0x18) / (1024 * 1024);
}
static void (*g_gl_get_stats_fn)(long *);
static void (*g_frame_marker_fn)(void);
static void (*g_tex_cat_cleanup_fn)(void *);

static void (*g_log_print_tramp)(const char *, ...);
static void hook_log_print(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int len = vsnprintf(buf, sizeof(buf), fmt ? fmt : "(null)", ap);
    va_end(ap);
    if (len > 0) {
        int trim = len < (int)sizeof(buf) ? len : (int)sizeof(buf) - 1;
        while (trim > 0 && (buf[trim - 1] == '\n' || buf[trim - 1] == '\r')) trim--;
        buf[trim] = '\0';
        if (trim > 0) __android_log_print(ANDROID_LOG_INFO, "WitnessEngine", "%s", buf);
    }
    if (g_log_print_tramp) g_log_print_tramp("%s\n", buf);
}


static void (*g_scope2_tramp)(void *, const char *, const char *);
static void (*g_scope4_tramp)(void *, const char *, const char *, int, unsigned char);

/* Error_Scope is what actually carries the engine's message text; error() itself gets
   a NULL format on this build. Two constructors exist: (a,b) and (a,b,int,bool). */
static void hook_error_scope2(void *self, const char *a, const char *b) {
    static int c; if (c++ < 200) LOG("SCOPE2: %s | %s", a ? a : "-", b ? b : "-");
    if (g_scope2_tramp) g_scope2_tramp(self, a, b);
}
static void hook_error_scope4(void *self, const char *a, const char *b, int n, unsigned char f) {
    static int c; if (c++ < 200) LOG("SCOPE4: %s | %s | %d | %d", a ? a : "-", b ? b : "-", n, f);
    if (g_scope4_tramp) g_scope4_tramp(self, a, b, n, f);
}

/* The engine's own error log is the only place the silent load failure is named.
   Log::error(fmt, line, ...) is intercepted, its format string printed, and the call
   swallowed (it writes to the engine log file we already read). */
static void hook_log_error(const char *fmt, int line, ...) {
    static int c;
    if (c++ < 200) LOG("ENGINE-ERR[%d]: %s", line, fmt ? fmt : "(null)");
}


/* Device_Context::im_init is what builds the vertex-layout manager; if the engine ever
   reaches create_vertex_layout with its hashmap null, this tells us whether init ran. */
static void (*g_iminit_tramp)(void *self);
static void hook_im_init(void *self) {
    static int c; if (c++ < 10) LOG("DEVC: im_init(%p)", self);
    if (g_iminit_tramp) g_iminit_tramp(self);
    if (c <= 10) LOG("DEVC: im_init done");
}


/* Texture path breadcrumbs: the world loads but no GL texture is ever created, so log
   whether the two entry points that must run are reached at all. */
static void (*g_lm_tramp)(void *, int, int, const void *, const void *, int);
static void hook_lm_preload(void *self, int a, int b, const void *fmt, const void *data, int len) {
    static int c; if (c++ < 12) LOG("TEX: lightmap_preload(self=%p a=%d b=%d len=%d)", self, a, b, len);
    if (g_lm_tramp) g_lm_tramp(self, a, b, fmt, data, len);
}
static unsigned (*g_gtex_tramp)(void *);
static unsigned hook_gen_texture(void *self) {
    unsigned n = g_gtex_tramp ? g_gtex_tramp(self) : 0;
    static int c; if (c++ < 12) LOG("TEX: gen_texture_name -> %u", n);
    return n;
}

static void (*g_vl_tramp)(void *, unsigned, unsigned *) = 0;

/* First failure gate in Device_Mesh_ANDROID::preload_stage: the vertex-layout builder
   returns NULL and the mesh is rejected. Log the mask it is asked for and what it gives. */
static void *hook_create_layout(void *self, unsigned mask, unsigned *out) {
    static int c;
    void *r = g_vl_tramp ? (void *)((void *(*)(void *, unsigned, unsigned *))g_vl_tramp)(self, mask, out) : 0;
    if (c++ < 40) LOG("LAYOUT: self=%p mask=0x%x -> %p", self, mask, r);
    return r;
}
static void (*g_mtxu_tramp)(void *);
static void hook_mutex_unlock(void *self) {
    if (!self) {                      /* same uninitialised-queue path as lock */
        static int c; if (c++ < 5) LOG("LOADER: Mutex::unlock(NULL) ignored");
        return;
    }
    if (g_mtxu_tramp) g_mtxu_tramp(self);
}
/* --- loader plumbing counters: who queues work, and does the worker run? --- */
static void (*g_addq_tramp)(void *);
static void hook_add_query(void *q) {
    static int c;
    if (c++ < 8) LOG("LOADER: add_query #%d q=%p", c, q);
    if (g_addq_tramp) g_addq_tramp(q);
}
static void (*g_sthread_tramp)(void *);
static void hook_start_thread(void *self) {
    LOG("LOADER: start_thread self=%p", self);
    if (g_sthread_tramp) g_sthread_tramp(self);
}
static void (*g_pfq_tramp)(void *, float, float, float, float);
static void hook_process_finished(void *self, float a, float b, float c, float d) {
    static atomic_long pfq_calls = 0;
    long n = atomic_fetch_add(&pfq_calls, 1) + 1;
    if (g_pfq_tramp) g_pfq_tramp(self, a, b, c, d);

    /* Device_Context::frame_marker() is only called in Display_System_ANDROID::end_draw_cycle()
       after frame rendering begins, and cleans up staging rings every 16 calls ((cnt & 0xf) == 0).
       Advance it during initial-load query processing so PBOs recycle instead of overflowing Names_Pool. */
    static int no_pfq_fm = -1;
    if (no_pfq_fm < 0) no_pfq_fm = getenv("NO_PFQ_FRAME_MARKER") ? 1 : 0;
    if (!no_pfq_fm && g_frame_marker_fn) {
        for (int i = 0; i < 16; i++) g_frame_marker_fn();
    }

    if (wdbg_enabled() && (n <= 5 || (n % 3000) == 0)) {
        int buf_live = read_pool_live(0x26b0560);
        int tex_live = read_pool_live(0x26b0568);
        int r_nodes = -1, r_frame = -1, r_mb = -1;
        read_scratch_ring(&r_nodes, &r_frame, &r_mb);
        long gs[6] = {0};
        if (g_gl_get_stats_fn) g_gl_get_stats_fn(gs);
        LOG("PFQ #%ld pools(buf=%d tex=%d) ring(n=%d f=%d %dMB) gl(genB=%ld delB=%ld genT=%ld delT=%ld) dsa(st=%ld sub=%ld csub=%ld)",
            n, buf_live, tex_live, r_nodes, r_frame, r_mb,
            gs[1], gs[2], gs[4], gs[5],
            atomic_load(&g_dsa_tex_storage2d),
            atomic_load(&g_dsa_tex_sub2d),
            atomic_load(&g_dsa_comp_tex_sub2d));
    }
}

static void (*g_warmup_tramp)(void *);
static void hook_warmup_data(void *self) {
    static atomic_long w_calls = 0;
    static long max_ticks = -2;
    if (max_ticks == -2) {
        const char *e = getenv("WARMUP_MAX_TICKS");
        max_ticks = e ? atol(e) : -1;
    }
    long n = atomic_fetch_add(&w_calls, 1) + 1;
    if (max_ticks >= 0 && n > max_ticks) {
        if (n == max_ticks + 1) {
            LOG("WARMUP-CAP: returning done at tick %ld (pools buf=%d tex=%d)",
                n, read_pool_live(0x26b0560), read_pool_live(0x26b0568));
        }
        return;
    }
    if (g_warmup_tramp) g_warmup_tramp(self);
    if (wdbg_enabled() && (n <= 10 || (n % 50) == 0)) {
        LOG("WARMUP tick #%ld (pools buf=%d tex=%d)",
            n, read_pool_live(0x26b0560), read_pool_live(0x26b0568));
    }
}

/* --- texture pipeline probe: does the asset even reach Texture_Map::load? --- */
static unsigned char (*g_tml_tramp)(void *, const void *, int);
static unsigned char hook_texture_load(void *self, const void *data, int len) {
    static int n;
    unsigned char r = g_tml_tramp ? g_tml_tramp(self, data, len) : 0;
    if (n++ < 6) LOG("TEX: load self=%p len=%d ret=%d", self, len, (int)r);
    return r;
}
/* --- asset lookup probe: which name fails, and what does the loader answer? --- */
static unsigned char (*g_ax_tramp)(int, const char *, unsigned);
static unsigned char hook_asset_exists(int type, const char *name, unsigned len) {
    static int n;
    unsigned char r = g_ax_tramp ? g_ax_tramp(type, name, len) : 0;
    if (n++ < 24) LOG("AX: type=%d name=%s -> %d", type, name ? name : "(null)", (int)r);
    return r;
}
/* --- streaming probes: static functions, args in w0 (no `this`) --- */
static void (*g_alinit_tramp)(void *);
static void hook_al_init(void *self) { LOG("AL: init self=%p", self); if (g_alinit_tramp) g_alinit_tramp(self); }
static void (*g_alen_tramp)(unsigned char);
static void hook_al_enable(unsigned char on) { LOG("AL: enable_async=%d", (int)on); if (g_alen_tramp) g_alen_tramp(on); }
static unsigned char (*g_alenq_tramp)(void);
static unsigned char hook_al_enabled(void) {
    unsigned char r = g_alenq_tramp ? g_alenq_tramp() : 0;
    static int n; if (n++ < 4) LOG("AL: are_async_enabled -> %d", (int)r);
    return r;
}
static unsigned char (*g_aluse_tramp)(int);
static unsigned char hook_al_use(int type) {
    unsigned char r = g_aluse_tramp ? g_aluse_tramp(type) : 0;
    static int n; if (n++ < 8) LOG("AL: use_streaming(type=%d) -> %d", type, (int)r);
    return r;
}
static unsigned char (*g_alstr_tramp)(int);
static unsigned char hook_al_streamable(int type) {
    unsigned char r = g_alstr_tramp ? g_alstr_tramp(type) : 0;
    static int n; if (n++ < 8) LOG("AL: streamable(type=%d) -> %d", type, (int)r);
    return r;
}

/* --- game loop probes: is the resource manager ticked at all? --- */
static void (*g_grmupd_tramp)(void *);
static void hook_grm_update(void *self) {
    static int n; if (n++ < 5) LOG("GRM: update #%d self=%p", n, self);
    if (g_grmupd_tramp) g_grmupd_tramp(self);
}
static void (*g_grmpq_tramp)(void *, unsigned char);
static void hook_grm_process_queries(void *self, unsigned char b) {
    static int n; if (n++ < 5) LOG("GRM: process_queries #%d", n);
    if (g_grmpq_tramp) g_grmpq_tramp(self, b);
}

static void (*g_apply_settings_tramp)(void *, unsigned char);
static void (*g_adjust_extents_tramp)(void);
static void (*g_alloc_main_tramp)(void);
static void (*g_create_aa_tramp)(void);

/* Bypass nonexistent streamed save_<cluster>_*.pkg FUSE opens when assets are unpacked in OBB.
   WITNESS_BUNDLE_FIX=0: stock behavior, =1 (default): fast-skip missing save_<digits>,
   =2: virtual bundle when <name>_asset_list.raw exists in mounted OBB ZIP. */
static unsigned char (*g_add_bundle_tramp)(const char *, const char *, int);
static void *g_add_bundle_target = NULL;
static void (*g_bundle_mtx_lock)(void *);
static void (*g_bundle_mtx_unlock)(void *);
static int (*g_zip_entry_find)(void *, const char **);

static int obb_zip_has_entry(const char *name) {
    if (!name || !g_witness_base || !g_bundle_mtx_lock || !g_bundle_mtx_unlock || !g_zip_entry_find)
        return -1;
    void *mtx = (void *)(g_witness_base + 0x26b0d28);
    void *map = (void *)(g_witness_base + 0x26b0d30);
    const char *key = name;
    g_bundle_mtx_lock(mtx);
    int idx = g_zip_entry_find(map, &key);
    g_bundle_mtx_unlock(mtx);
    return (idx >= 0) ? 1 : 0;
}

static unsigned char hook_add_bundle(const char *name, const char *path, int cache_mode) {
    static int fix_mode = -1;
    if (fix_mode < 0) {
        const char *e = getenv("WITNESS_BUNDLE_FIX");
        fix_mode = (e && e[0]) ? atoi(e) : 1;
        LOG("BUNDLE: hook mode=%d", fix_mode);
    }
    if (fix_mode > 0 && cache_mode == 0 && name && strncmp(name, "save_", 5) == 0 &&
        name[5] >= '0' && name[5] <= '9') {
        int in_zip = obb_zip_has_entry(name);
        if (in_zip == 0) {
            static int loose_dir_checked = 0, loose_dir_exists = 0;
            if (!loose_dir_checked) {
                struct stat st;
                loose_dir_exists = (stat("/sdcard/Android/data/com.nvidia.thekla.witness/files/data-android", &st) == 0) ? 1 : 0;
                loose_dir_checked = 1;
            }
            int on_disk = 0;
            if (loose_dir_exists && path) {
                struct stat st;
                if (stat(path, &st) == 0) on_disk = 1;
            }
            if (!on_disk) {
                static atomic_int skip_cnt = 0;
                int c = atomic_fetch_add(&skip_cnt, 1) + 1;
                unsigned char ret = 0;
                if (fix_mode >= 2) {
                    char list_name[256];
                    snprintf(list_name, sizeof(list_name), "%s_asset_list.raw", name);
                    if (obb_zip_has_entry(list_name) == 1) ret = 1;
                }
                if (c <= 8) LOG("BUNDLE: %s missing in ZIP/disk -> fast ret=%d (#%d)", name, (int)ret, c);
                return ret;
            }
        }
    }
    return g_add_bundle_tramp ? g_add_bundle_tramp(name, path, cache_mode) : 0;
}

static void apply_render_env_overrides(const char *tag) {
    static unsigned char *rs = NULL;
    static int rs_tried = 0;
    if (!rs_tried) {
        rs_tried = 1;
        rs = (unsigned char *)dlsym(RTLD_DEFAULT, "render_settings");
    }
    if (!rs) return;

    const char *dfe_s = getenv("WITNESS_DETAIL_FADE_END");
    if (dfe_s && dfe_s[0]) {
        float v = (float)atof(dfe_s);
        if (v >= 8.0f && v <= 256.0f) {
            *(float *)(rs + 0x4c) = v;
            static int dfe_logged = 0;
            if (!dfe_logged) { dfe_logged = 1; LOG("RENDER[dfe]: detail_fade_end=%.1f", v); }
        }
    }

    int base_w = 0, base_h = 0;
    if (g_witness_base) {
        int bw = *(volatile int32_t *)(g_witness_base + 0x7cc00c);
        int bh = *(volatile int32_t *)(g_witness_base + 0x7cc008);
        if (bw >= 800 && bh >= 450) { base_w = bw; base_h = bh; }
    }
    if (base_w <= 0 || base_h <= 0) {
        base_w = g_phys_win_w;
        base_h = g_phys_win_h;
    }

    const char *rp_s = getenv("WITNESS_RES_PCT");
    if (rp_s && rp_s[0] && base_w > 0 && base_h > 0) {
        int pct = atoi(rp_s);
        if (pct >= 25 && pct <= 100) {
            *(uint8_t *)(rs + 0x80) = 0;
            if (pct < 100) {
                *(uint8_t *)(rs + 0x8c) = 0;
                *(int32_t *)(rs + 0x84) = ((base_w * pct) / 100) & ~1;
                *(int32_t *)(rs + 0x88) = ((base_h * pct) / 100) & ~1;
            } else {
                *(uint8_t *)(rs + 0x8c) = 1;
                *(int32_t *)(rs + 0x84) = base_w;
                *(int32_t *)(rs + 0x88) = base_h;
            }
        }
    }
    const char *aa_s = getenv("WITNESS_AA_MODE");
    if (aa_s && aa_s[0]) {
        int v = atoi(aa_s);
        if (v >= 0 && v <= 3) *(int32_t *)(rs + 0x34) = v;
    }
    const char *mip_s = getenv("WITNESS_MIP_QUALITY");
    if (mip_s && mip_s[0]) {
        int v = atoi(mip_s);
        if (v >= 0 && v <= 2) *(int32_t *)(rs + 0x30) = v;
    }
    const char *shad_s = getenv("WITNESS_SHADOW_QUALITY");
    if (shad_s && shad_s[0]) {
        int v = atoi(shad_s);
        if (v >= 2 && v <= 3) *(int32_t *)(rs + 0x14) = v;
        else LOG("RENDER: ignoring unsafe WITNESS_SHADOW_QUALITY=%d (Android OBB requires >=2)", v);
    }
    const char *shdr_s = getenv("WITNESS_SHADER_QUALITY");
    if (shdr_s && shdr_s[0]) {
        int v = atoi(shdr_s);
        if (v >= 2 && v <= 3) *(int32_t *)(rs + 0x78) = v;
        else LOG("RENDER: ignoring unsafe WITNESS_SHADER_QUALITY=%d (Android OBB requires >=2)", v);
    }
    const char *sun_s = getenv("WITNESS_SUN_SHADOW_RES");
    if (sun_s && sun_s[0]) {
        int v = atoi(sun_s);
        if (v >= 64 && v <= 2048) *(int32_t *)(rs + 0x18) = v;
    }
    const char *pt_s = getenv("WITNESS_PT_SHADOW_RES");
    if (pt_s && pt_s[0]) {
        int v = atoi(pt_s);
        if (v >= 32 && v <= 1024) *(int32_t *)(rs + 0x1c) = v;
    }
    const char *spot_s = getenv("WITNESS_SPOT_LIGHTS");
    if (spot_s && spot_s[0]) {
        *(uint8_t *)(rs + 0x20) = (uint8_t)(atoi(spot_s) ? 1 : 0);
    }
    const char *grass_s = getenv("WITNESS_GRASS_DETAIL");
    if (grass_s && grass_s[0]) {
        char *ep = NULL;
        float v = strtof(grass_s, &ep);
        if (ep != grass_s && v >= 0.0f && v <= 2.0f) *(float *)(rs + 0x24) = v;
    }
    const char *gfe_s = getenv("WITNESS_GRASS_FADE_END");
    if (gfe_s && gfe_s[0]) {
        char *ep = NULL;
        float v = strtof(gfe_s, &ep);
        if (ep != gfe_s && v >= 5.0f && v <= 250.0f) {
            *(float *)(rs + 0x2c) = v;
            if (*(float *)(rs + 0x28) > v * 0.7f) *(float *)(rs + 0x28) = v * 0.5f;
        }
    }
    const char *clu_s = getenv("WITNESS_CLUSTER_DIST");
    if (clu_s && clu_s[0]) {
        char *ep = NULL;
        float v = strtof(clu_s, &ep);
        if (ep != clu_s && v >= 1.0f && v <= 256.0f) *(float *)(rs + 0x44) = v;
    }
    const char *lod_s = getenv("WITNESS_LOD_DIST");
    if (lod_s && lod_s[0]) {
        char *ep = NULL;
        float v = strtof(lod_s, &ep);
        if (ep != lod_s && v >= 2.0f && v <= 256.0f) *(float *)(rs + 0x48) = v;
    }
    const char *cull_s = getenv("WITNESS_CULL_THRESH");
    if (cull_s && cull_s[0]) {
        char *ep = NULL;
        float v = strtof(cull_s, &ep);
        if (ep != cull_s && v >= 0.0005f && v <= 0.25f) *(float *)(rs + 0x50) = v;
    }
    const char *part_s = getenv("WITNESS_PARTICLE_QUALITY");
    if (part_s && part_s[0]) {
        int v = atoi(part_s);
        if (v >= 0 && v <= 2) *(int32_t *)(rs + 0x7c) = v;
    }
    const char *lrr_s = getenv("WITNESS_LOW_RES_REFL");
    if (lrr_s && lrr_s[0]) {
        *(uint8_t *)(rs + 0x11) = (uint8_t)(atoi(lrr_s) ? 1 : 0);
    }

    static int lw = -1, lh = -1, lud = -1, laa = -1, lmip = -1;
    int cw = *(int32_t *)(rs + 0x84), ch = *(int32_t *)(rs + 0x88);
    int cud = *(uint8_t *)(rs + 0x8c), caa = *(int32_t *)(rs + 0x34), cmip = *(int32_t *)(rs + 0x30);
    if (cw != lw || ch != lh || cud != lud || caa != laa || cmip != lmip) {
        lw = cw; lh = ch; lud = cud; laa = caa; lmip = cmip;
        LOG("RENDER[%s]: %dx%d use_disp=%d dyn=%d aa=%d mip=%d shad=%d shdr=%d sun=%d pt=%d spot=%d grass=%.2f gfe=%.1f clu=%.1f lod=%.1f cull=%.4f part=%d lrr=%d (base=%dx%d)",
            tag, cw, ch, cud, *(uint8_t *)(rs + 0x80), caa, cmip,
            *(int32_t *)(rs + 0x14), *(int32_t *)(rs + 0x78),
            *(int32_t *)(rs + 0x18), *(int32_t *)(rs + 0x1c), *(uint8_t *)(rs + 0x20),
            *(float *)(rs + 0x24), *(float *)(rs + 0x2c), *(float *)(rs + 0x44), *(float *)(rs + 0x48),
            *(float *)(rs + 0x50), *(int32_t *)(rs + 0x7c), *(uint8_t *)(rs + 0x11), base_w, base_h);
    }
}

static void hook_user_settings_apply(void *self, unsigned char apply_all) {
    if (g_apply_settings_tramp) g_apply_settings_tramp(self, apply_all);
    apply_render_env_overrides("settings_apply");
}

static void hook_adjust_render_extents(void) {
    if (g_adjust_extents_tramp) g_adjust_extents_tramp();
    apply_render_env_overrides("adjust_extents");
}

static void hook_allocate_main_targets(void) {
    apply_render_env_overrides("alloc_main");
    if (g_alloc_main_tramp) g_alloc_main_tramp();
}

static void hook_create_aa_resources(void) {
    apply_render_env_overrides("create_aa");
    if (g_create_aa_tramp) g_create_aa_tramp();
}

static int install_loader_hooks(void) {
    /* two engine threads raced here and re-patched already-patched prologues, which made the
       trampoline jump into itself and crash at 0x10 inside __emutls_get_address */
    static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
    static int installed;
    pthread_mutex_lock(&mtx);
    if (installed) { pthread_mutex_unlock(&mtx); return installed; }
    int n = 0;
    void *t;
    get_witness_base();
    if (!g_frame_marker_fn) {
        g_frame_marker_fn = (void (*)(void))dlsym(RTLD_DEFAULT, "_ZN14Device_Context12frame_markerEv");
        LOG("DEVC: frame_marker @%p witness_base=0x%lx", (void *)g_frame_marker_fn, (unsigned long)g_witness_base);
    }
    if (!g_tex_cat_cleanup_fn) {
        g_tex_cat_cleanup_fn = (void (*)(void *))dlsym(RTLD_DEFAULT, "_ZN15Texture_Catalog18post_frame_cleanupEv");
    }
    if (wdbg_enabled()) {
        if (!g_gl_get_stats_fn) {
            void *glx = dlopen("libGLESvX.so", RTLD_NOW | RTLD_GLOBAL);
            if (glx) g_gl_get_stats_fn = (void (*)(long *))dlsym(glx, "witness_gl_get_stats");
        }
        if ((t = dlsym(RTLD_DEFAULT, "_ZN14Device_Context7im_initEv"))) {
            g_iminit_tramp = (void (*)(void *))patch_hook(t, (void *)hook_im_init);
            LOG("DEVC: im_init @%p hooked=%d", t, g_iminit_tramp != NULL); if (g_iminit_tramp) n++;
        } else LOG("DEVC: im_init missing");
        if ((t = dlsym(RTLD_DEFAULT, "_ZN29Vertex_Layout_Manager_ANDROID20create_vertex_layoutEjPj"))) {
            g_vl_tramp = (void (*)(void *, unsigned, unsigned *))patch_hook(t, (void *)hook_create_layout);
            LOG("LAYOUT: create_vertex_layout @%p hooked=%d", t, g_vl_tramp != NULL); if (g_vl_tramp) n++;
        } else LOG("LAYOUT: create_vertex_layout missing");
        if ((t = dlsym(RTLD_DEFAULT, "_ZN3Log5printEPKcz"))) {
            g_log_print_tramp = (void (*)(const char *, ...))patch_hook(t, (void *)hook_log_print);
            LOG("LOG: Log::print @%p hooked=%d", t, g_log_print_tramp != NULL);
            if (g_log_print_tramp) n++;
        } else LOG("LOG: Log::print missing");
    }
    if ((t = dlsym(RTLD_DEFAULT, "_ZN21Game_Resource_Manager11warmup_dataEv"))) {
        g_warmup_tramp = (void (*)(void *))patch_hook(t, (void *)hook_warmup_data);
        LOG("WARMUP: warmup_data @%p hooked=%d", t, g_warmup_tramp != NULL);
        if (g_warmup_tramp) n++;
    } else LOG("WARMUP: warmup_data missing");
    const char *nomtx = getenv("WITNESS_NO_MTX_HOOKS");
    if (!(nomtx && nomtx[0] && nomtx[0] != '0')) {
        if ((t = dlsym(RTLD_DEFAULT, "_ZN5Mutex6unlockEv"))) {
            g_mtxu_tramp = (void (*)(void *))patch_hook(t, (void *)hook_mutex_unlock); n++;
            LOG("LOADER: Mutex::unlock @%p hooked=%d", t, g_mtxu_tramp != NULL);
        } else LOG("LOADER: Mutex::unlock missing");
        if ((t = dlsym(RTLD_DEFAULT, "_ZN5Mutex4lockEv"))) {
            g_mtx_tramp = (void (*)(void *))patch_hook(t, (void *)hook_mutex_lock); n++;
            LOG("LOADER: Mutex::lock @%p hooked=%d", t, g_mtx_tramp != NULL);
        } else LOG("LOADER: Mutex::lock missing");
    } else {
        LOG("LOADER: Mutex hooks skipped (WITNESS_NO_MTX_HOOKS)");
    }
    if ((t = dlsym(RTLD_DEFAULT, "_ZN18Async_Asset_Loader13release_batchEi"))) {
        g_rel_tramp = (void (*)(int))patch_hook(t, (void *)hook_release_batch); n++;
        LOG("LOADER: release_batch @%p hooked=%d", t, g_rel_tramp != NULL);
    } else LOG("LOADER: release_batch missing");
    if ((t = dlsym(RTLD_DEFAULT, "_ZN18Async_Asset_Loader11Query_Queue10fetch_nextERN2nv5ArrayINS_5QueryEEE"))) {
        g_fetch_tramp = (void *(*)(void *, void *))patch_hook(t, (void *)hook_fetch_next); n++;
        LOG("LOADER: fetch_next @%p hooked=%d", t, g_fetch_tramp != NULL);
    } else LOG("LOADER: fetch_next missing");
    if ((t = dlsym(RTLD_DEFAULT, "_ZN18Async_Asset_Loader24process_finished_queriesEffff"))) {
        g_pfq_tramp = (void (*)(void *, float, float, float, float))patch_hook(t, (void *)hook_process_finished); n++;
        LOG("LOADER: process_finished @%p hooked=%d", t, g_pfq_tramp != NULL);
    } else LOG("LOADER: process_finished missing");
    if (wdbg_enabled()) {
        if ((t = dlsym(RTLD_DEFAULT, "_ZN18Async_Asset_Loader9add_queryERNS_5QueryE"))) {
            g_addq_tramp = (void (*)(void *))patch_hook(t, (void *)hook_add_query); n++;
            LOG("LOADER: add_query @%p hooked=%d", t, g_addq_tramp != NULL);
        } else LOG("LOADER: add_query missing");
        if ((t = dlsym(RTLD_DEFAULT, "_ZN18Async_Asset_Loader12start_threadEv"))) {
            g_sthread_tramp = (void (*)(void *))patch_hook(t, (void *)hook_start_thread); n++;
            LOG("LOADER: start_thread @%p hooked=%d", t, g_sthread_tramp != NULL);
        } else LOG("LOADER: start_thread missing");
        if ((t = dlsym(RTLD_DEFAULT, "_ZN11Texture_Map4loadEPKvi"))) {
            g_tml_tramp = (unsigned char (*)(void *, const void *, int))patch_hook(t, (void *)hook_texture_load); n++;
            LOG("TEX: Texture_Map::load @%p hooked=%d", t, g_tml_tramp != NULL);
        } else LOG("TEX: Texture_Map::load missing");
        if ((t = dlsym(RTLD_DEFAULT, "_ZN12Asset_Loader12asset_existsE10Asset_TypePKcj"))) {
            g_ax_tramp = (unsigned char (*)(int, const char *, unsigned))patch_hook(t, (void *)hook_asset_exists); n++;
            LOG("AX: asset_exists @%p hooked=%d", t, g_ax_tramp != NULL);
        } else LOG("AX: asset_exists missing");
        if ((t = dlsym(RTLD_DEFAULT, "_ZN18Async_Asset_Loader4initEv"))) {
            g_alinit_tramp = (void (*)(void *))patch_hook(t, (void *)hook_al_init); n++; LOG("AL: init hooked");
        } else LOG("AL: init missing");
        if ((t = dlsym(RTLD_DEFAULT, "_ZN21Game_Resource_Manager6updateEv"))) {
            g_grmupd_tramp = (void (*)(void *))patch_hook(t, (void *)hook_grm_update); n++; LOG("GRM: update hooked");
        } else LOG("GRM: update missing");
    }
    if ((t = dlsym(RTLD_DEFAULT, "_ZN13User_Settings5applyEb"))) {
        g_apply_settings_tramp = (void (*)(void *, unsigned char))patch_hook(t, (void *)hook_user_settings_apply);
        if (g_apply_settings_tramp) n++;
        LOG("RENDER: User_Settings::apply @%p hooked=%d", t, g_apply_settings_tramp != NULL);
    }
    if ((t = dlsym(RTLD_DEFAULT, "_Z21adjust_render_extentsv"))) {
        g_adjust_extents_tramp = (void (*)(void))patch_hook(t, (void *)hook_adjust_render_extents);
        if (g_adjust_extents_tramp) n++;
        LOG("RENDER: adjust_render_extents @%p hooked=%d", t, g_adjust_extents_tramp != NULL);
    }
    if ((t = dlsym(RTLD_DEFAULT, "_ZN6Render21allocate_main_targetsEv"))) {
        g_alloc_main_tramp = (void (*)(void))patch_hook(t, (void *)hook_allocate_main_targets);
        if (g_alloc_main_tramp) n++;
        LOG("RENDER: allocate_main_targets @%p hooked=%d", t, g_alloc_main_tramp != NULL);
    }
    if ((t = dlsym(RTLD_DEFAULT, "_ZN6Render29create_antialiasing_resourcesEv"))) {
        g_create_aa_tramp = (void (*)(void))patch_hook(t, (void *)hook_create_aa_resources);
        if (g_create_aa_tramp) n++;
        LOG("RENDER: create_antialiasing_resources @%p hooked=%d", t, g_create_aa_tramp != NULL);
    }
    if ((t = dlsym(RTLD_DEFAULT, "_ZN12Asset_Loader10add_bundleEPKcS1_NS_17Bundle_Cache_ModeE"))) {
        uintptr_t wb = get_witness_base();
        if (wb && (uintptr_t)t == wb + 0x438760) {
            g_bundle_mtx_lock = (void (*)(void *))dlsym(RTLD_DEFAULT, "_ZN5Mutex4lockEv");
            g_bundle_mtx_unlock = (void (*)(void *))dlsym(RTLD_DEFAULT, "_ZN5Mutex6unlockEv");
            g_zip_entry_find = (int (*)(void *, const char **))(wb + 0x436e40);
            g_add_bundle_target = t;
            g_add_bundle_tramp = (unsigned char (*)(const char *, const char *, int))patch_hook(t, (void *)hook_add_bundle);
            if (g_add_bundle_tramp) n++;
            LOG("BUNDLE: add_bundle @%p hooked=%d", t, g_add_bundle_tramp != NULL);
        } else {
            LOG("BUNDLE: add_bundle base mismatch t=%p wb=%p", t, (void *)wb);
        }
    }
    install_input_got_hooks();
    installed = n;
    pthread_mutex_unlock(&mtx);
    return n;
}

static void install_asset_hook(void) {
    static int done;
    if (done) return;
    done = 1;
    void *t = dlsym(RTLD_DEFAULT, "_ZN12Asset_Loader10load_assetE10Asset_TypePKcjlP5Asset");
    if (!t) { LOG("hook: load_asset symbol not found"); return; }
    Dl_info di;
    if (dladdr(t, &di) && di.dli_fname)
        LOG("hook: load_asset in %s +0x%lx", di.dli_fname, (unsigned long)((uintptr_t)t - (uintptr_t)di.dli_fbase));
    load_asset_fn tr = (load_asset_fn)patch_hook(t, (void *)hook_load_asset);
    if (!tr) { LOG("hook: patch failed"); return; }
    g_load_asset_tramp = tr;
    LOG("hook: load_asset @%p trampoline @%p installed", t, (void *)tr);
}

/* Crash reporter: the engine's own faults are the only diagnosis we get. */
static void crash_handler(int sig, siginfo_t *si, void *uc) {
    LOG("=== SIGNAL %d fault=%p ===", sig, si ? si->si_addr : 0);
    if (uc) {
        ucontext_t *u = (ucontext_t *)uc;
        void *pc = (void *)(uintptr_t)u->uc_mcontext.pc;
        Dl_info di;
        if (pc && dladdr(pc, &di) && di.dli_fname) {
            const char *b = strrchr(di.dli_fname, '/');
            LOG("  PC=%s+0x%lx", b ? b + 1 : di.dli_fname,
                (unsigned long)((uintptr_t)pc - (uintptr_t)di.dli_fbase));
        } else if (pc) {
            LOG("  PC=%p (no module)", pc);
        }
    }
    void *bt[40];
    int n = my_backtrace(bt, 40);
    for (int i = 0; i < n; i++) {
        Dl_info di = {0};
        if (dladdr(bt[i], &di) && di.dli_fname) {
            const char *base = strrchr(di.dli_fname, '/');
            LOG("  #%02d %s+0x%lx", i, base ? base + 1 : di.dli_fname,
                (unsigned long)((char *)bt[i] - (char *)di.dli_fbase));
        } else {
            LOG("  #%02d %p", i, bt[i]);
        }
    }
    _exit(139);
}

static void env(const char *k, const char *v);

/* Load FCL namespace bypass + linkerhook into an isolated vulkan-loader-NS,
   dlopen /system/lib64/libvulkan.so there so liblinkerhook intercepts sphal/vulkan.*,
   and export its handle via VULKAN_PTR for Zink. */
static void driver_hooks(const char *libdir, const char *cachedir) {
    if (getenv("WITNESS_SYS_VULKAN")) {
        dlog("hooks: WITNESS_SYS_VULKAN set, skipping in-APK Turnip");
        return;
    }
    env("DRIVER_PATH", libdir);
    env("DRIVER_LIB", "libvulkan_freedreno.so");

    if (getenv("WITNESS_USE_LEGACY_VKSHIM")) {
        void *ns = dlopen("libandroidnsbypass.so", RTLD_NOW | RTLD_GLOBAL);
        void *lh = dlopen("liblinkerhook.so", RTLD_NOW | RTLD_GLOBAL);
        void *vk = dlopen("libvkshim.so", RTLD_NOW | RTLD_GLOBAL);
        dlog("hooks (legacy): nsbypass=%p linkerhook=%p vkshim=%p", ns, lh, vk);
        return;
    }

    void *nsb = dlopen("libandroidnsbypass.so", RTLD_NOW | RTLD_LOCAL);
    if (!nsb) {
        dlog("hooks: dlopen libandroidnsbypass.so failed: %s", dlerror());
        return;
    }

    int (*fn_status)(void) = (int (*)(void))dlsym(nsb, "linkernsbypass_load_status");
    void *(*fn_create_ns)(const char *, const char *, const char *, uint64_t,
                          const char *, void *, const void *) =
        (void *(*)(const char *, const char *, const char *, uint64_t,
                   const char *, void *, const void *))dlsym(nsb, "private_create_namespace");
    void *(*fn_ns_dlopen)(const char *, int, void *) =
        (void *(*)(const char *, int, void *))dlsym(nsb, "linker_ns_dlopen");
    void *(*fn_get_escape)(void) =
        (void *(*)(void))dlsym(nsb, "get_escape_namespace");
    int (*fn_link_all)(void *, void *) =
        (int (*)(void *, void *))dlsym(nsb, "private_link_namespaces_all_libs");
    void *(*fn_ns_dlopen_unique)(const char *, const char *, int, void *) =
        (void *(*)(const char *, const char *, int, void *))dlsym(nsb, "linker_ns_dlopen_unique");

    if (!fn_status || !fn_create_ns || !fn_ns_dlopen || !fn_get_escape ||
        !fn_link_all || !fn_ns_dlopen_unique) {
        dlog("hooks: missing nsbypass symbols (status=%p create=%p dl=%p esc=%p link=%p uniq=%p)",
             fn_status, fn_create_ns, fn_ns_dlopen, fn_get_escape, fn_link_all, fn_ns_dlopen_unique);
        return;
    }

    int st = fn_status();
    void *esc = fn_get_escape();
    if (!st || !esc) {
        dlog("hooks: nsbypass inactive (status=%d esc=%p)", st, esc);
        return;
    }

    /* type 3 = ANDROID_NAMESPACE_TYPE_ISOLATED | ANDROID_NAMESPACE_TYPE_SHARED */
    void *vk_ns = fn_create_ns("vulkan-loader-NS", NULL, NULL, 3, NULL, NULL,
                               __builtin_return_address(0));
    if (!vk_ns) {
        dlog("hooks: private_create_namespace failed: %s", dlerror());
        return;
    }

    void *lh = fn_ns_dlopen("liblinkerhook.so", RTLD_NOW, vk_ns);
    if (!lh) {
        char lh_path[1024];
        snprintf(lh_path, sizeof(lh_path), "%s/liblinkerhook.so", libdir);
        lh = fn_ns_dlopen(lh_path, RTLD_NOW, vk_ns);
    }
    int linked = fn_link_all(vk_ns, esc);
    void *vk = fn_ns_dlopen_unique("/system/lib64/libvulkan.so", cachedir, RTLD_NOW, vk_ns);
    dlog("hooks: nsb=%p vk_ns=%p lh=%p linked=%d vk=%p err=%s",
         nsb, vk_ns, lh, linked, vk, vk ? "ok" : dlerror());

    if (vk && !getenv("VULKAN_PTR")) {
        g_real_vk = vk;
        atomic_store(&g_real_gipa, (PFN_vkGetInstanceProcAddr)dlsym(vk, "vkGetInstanceProcAddr"));
        atomic_store(&g_real_gdpa, (PFN_vkGetDeviceProcAddr)dlsym(vk, "vkGetDeviceProcAddr"));
        void *proxy_vk = NULL;
        if (!getenv("WITNESS_NO_VK_PROXY")) {
            Dl_info dlinfo;
            if (dladdr((void *)&vkGetInstanceProcAddr, &dlinfo) && dlinfo.dli_fname) {
                proxy_vk = dlopen(dlinfo.dli_fname, RTLD_NOLOAD | RTLD_LAZY);
                if (!proxy_vk) proxy_vk = dlopen(dlinfo.dli_fname, RTLD_LAZY);
            }
            if (!proxy_vk) proxy_vk = dlopen("libEGX.so", RTLD_NOLOAD | RTLD_LAZY);
            if (proxy_vk && (!dlsym(proxy_vk, "vkGetInstanceProcAddr") || !dlsym(proxy_vk, "vkGetDeviceProcAddr"))) {
                LOG("WSI: proxy dlsym failed, fallback to real vk");
                proxy_vk = NULL;
            }
        }
        void *exp_vk = (proxy_vk && atomic_load(&g_real_gipa) && atomic_load(&g_real_gdpa)) ? proxy_vk : vk;
        LOG("WSI: VULKAN_PTR=%p (proxy=%d real=%p)", exp_vk, exp_vk == proxy_vk, vk);
        char ptrbuf[32];
        snprintf(ptrbuf, sizeof(ptrbuf), "%lx", (unsigned long)(uintptr_t)exp_vk);
        env("VULKAN_PTR", ptrbuf);
    }
}

static void env_from_file(void);

static void *hook_boot(void *arg) {
    (void)arg;
    env_from_file();
    for (int i = 0; i < 3000; i++) {                 /* up to ~3s for libwitness to resolve */
        if (!getenv("NO_LOADER_HOOKS") && dlsym(RTLD_DEFAULT, "_ZN5Mutex4lockEv") && install_loader_hooks() > 0) return NULL;
        usleep(1000);
    }
    LOG("LOADER: hook_boot gave up");
    return NULL;
}

__attribute__((constructor)) static void install_handler(void) {
    { pthread_t th; if (!pthread_create(&th, NULL, hook_boot, NULL)) pthread_detach(th); }
    struct sigaction sa = {0};
    sa.sa_sigaction = crash_handler;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGABRT, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    LOG("crash handler installed");
    Dl_info info;
    if (dladdr((void *)&install_handler, &info) && info.dli_fname) {
        char dir[1024];
        snprintf(dir, sizeof(dir), "%s", info.dli_fname);
        char *slash = strrchr(dir, '/');
        (void)dir; /* FCL hook stack disabled: it killed EGL init */
    }
}

typedef void *EGLDisplay;
typedef void *EGLConfig;
typedef void *EGLContext;
typedef void *EGLSurface;
typedef void *EGLNativeDisplayType;
typedef void *EGLNativeWindowType;
typedef int32_t EGLint;
typedef uint32_t EGLBoolean;
typedef uint32_t EGLenum;
typedef void (*__eglMustCastToProperFunctionPointerType)(void);

static void *g_lib;
static int g_tried;

static void env(const char *k, const char *v) { setenv(k, v, 1); LOG("env %s=%s", k, v); }
static void env_default(const char *k, const char *v) { if (!getenv(k)) env(k, v); }
static pthread_mutex_t g_env_mtx = PTHREAD_MUTEX_INITIALIZER;
static void env_from_file(void) {
    static const char *path = "/sdcard/Android/data/com.nvidia.thekla.witness/files/loop_env.txt";
    pthread_mutex_lock(&g_env_mtx);
    FILE *f = fopen(path, "r");
    if (!f) {
        LOG("loop_env: none");
        atomic_store(&g_wdbg_cache, -1);
        atomic_store(&g_env_loaded, 1);
        pthread_mutex_unlock(&g_env_mtx);
        return;
    }
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, 61);
        if (!eq || line[0] == 35) continue;
        *eq = 0;
        char *val = eq + 1;
        while (*val == 32 || *val == 9) val++;
        for (char *q = val; *q; q++) if (*q == 10 || *q == 13) { *q = 0; break; }
        if (*line && *val) env(line, val);
    }
    fclose(f);
    atomic_store(&g_wdbg_cache, -1);
    atomic_store(&g_env_loaded, 1);
    pthread_mutex_unlock(&g_env_mtx);
}

/* Mesa was built with a CI path baked into dri-drivers-path; point it at our own dir. */
static void set_driver_path(void) {
    Dl_info info;
    if (!dladdr((void *)&set_driver_path, &info) || !info.dli_fname) {
        LOG("dladdr failed");
        return;
    }
    char dir[1024];
    snprintf(dir, sizeof(dir), "%s", info.dli_fname);
    char *slash = strrchr(dir, '/');
    if (!slash) return;
    *slash = 0;
    env("LIBGL_DRIVERS_PATH", dir);
}

/* Write a one-driver ICD manifest inside the app's own data dir and point the
   bundled Vulkan loader at it (VK_ICD_FILENAMES). Android's system loader is
   never used: zink dlopens our renamed copy instead. */
static void icd_setup(const char *libdir) {
    char cmd[256] = {0};
    FILE *f = fopen("/proc/self/cmdline", "rb");
    if (!f) { LOG("icd: no cmdline"); return; }
    size_t n = fread(cmd, 1, sizeof(cmd) - 1, f);
    fclose(f);
    if (n == 0) return;
    char path[512];
    snprintf(path, sizeof(path), "/data/user/0/%s/files/witness_icd.json", cmd);
    FILE *o = fopen(path, "wb");
    if (!o) { LOG("icd: cannot write %s", path); return; }
    char json[1024];
    snprintf(json, sizeof(json),
             "{\n"
             "  \"file_format_version\": \"1.0.0\",\n"
             "  \"ICD\": {\n"
             "    \"library_path\": \"%s/libvulkan_freedreno.so\",\n"
             "    \"api_version\": \"1.3.0\"\n"
             "  }\n"
             "}\n", libdir);
    fputs(json, o);
    fclose(o);
    /* VK_ICD_FILENAMES removed: this APK ships no ICD, the system loader is used */
    char cdir[256];
    snprintf(cdir, sizeof(cdir), "/data/user/0/%s/cache", cmd);
    mkdir(cdir, 0770);
    env_default("XDG_CACHE_HOME", cdir);
    env_default("MESA_SHADER_CACHE_DIR", cdir);
    env_default("MESA_SHADER_CACHE_DISABLE", "false");
    env_default("ZINK_DESCRIPTORS", "compact");
    env_default("ZINK_DEBUG", "optimal_keys,gpl,noreorder");
    env_default("GALLIUM_THREAD", "1");
    env_default("TEX_MEM_KB", "262144");
    env_default("WITNESS_SWAP_INTERVAL", "0");
    env_default("WITNESS_DISP_PCT", "60");
    env_default("WITNESS_RES_PCT", "67");
    env_default("WITNESS_CLUSTER_DIST", "28");
    env_default("WITNESS_LOD_DIST", "36");
    env_default("WITNESS_DETAIL_FADE_END", "48");
    env_default("WITNESS_CULL_THRESH", "0.004");
    env_default("WITNESS_PT_SHADOW_RES", "64");
    env_default("WITNESS_SPOT_LIGHTS", "0");
    env_default("WITNESS_LOW_RES_REFL", "1");
    env_default("USE_BUNDLED_ASSETS", "1");
    env_default("WITNESS_BUNDLE_FIX", "1");
    env_default("WRAPPER_MAX_IMAGE_COUNT", "0");
    env_default("MESA_SHADER_CACHE_MAX_SIZE", "512MB");
    driver_hooks(libdir, cdir);
}

static void *lib(void) {
    if (g_tried) return g_lib;
    g_tried = 1;
    env_from_file();
    if (wdbg_enabled()) start_stderr_capture();
    set_driver_path();
    {
        Dl_info info;
        if (dladdr((void *)&icd_setup, &info) && info.dli_fname) {
            char dir[1024];
            snprintf(dir, sizeof(dir), "%s", info.dli_fname);
            char *slash = strrchr(dir, '/');
            if (slash) { *slash = 0; icd_setup(dir); }
        }
    }
    env("MESA_LOADER_DRIVER_OVERRIDE", "zink");
    if (getenv("WITNESS_MESA_DEBUG")) {
        env("MESA_DEBUG", "1");
        env("LIBGL_DEBUG", "verbose");
    }
    env("GALLIUM_DRIVER", "zink");
    env_from_file();
    g_lib = dlopen("libEGL_mesa.so", RTLD_NOW | RTLD_GLOBAL);
    dlog("dlopen libEGL_mesa.so -> %p (%s)", g_lib, g_lib ? "ok" : dlerror());
    return g_lib;
}

static void *real(const char *name) {
    void *h = lib();
    void *p = h ? dlsym(h, name) : NULL;
    if (!p) LOG("missing %s", name);
    return p;
}

EGLDisplay eglGetDisplay(EGLNativeDisplayType d) {
    static EGLDisplay (*f)(EGLNativeDisplayType);
    if (!f) f = real("eglGetDisplay");
    return f ? f(d) : NULL;
}

EGLBoolean eglInitialize(EGLDisplay d, EGLint *maj, EGLint *min) {
    install_input_got_hooks();
    gate_wait();
    static EGLBoolean (*f)(EGLDisplay, EGLint *, EGLint *);
    if (!f) f = real("eglInitialize");
    EGLBoolean r = f ? f(d, maj, min) : 0;
    LOG("eglInitialize -> %u (%d.%d)", r, maj ? *maj : -1, min ? *min : -1);
    return r;
}

EGLBoolean eglBindAPI(EGLenum api) {
    static EGLBoolean (*f)(EGLenum);
    if (!f) f = real("eglBindAPI");
    EGLBoolean r = f ? f(api) : 0;
    LOG("eglBindAPI(0x%x) -> %u", api, r);
    return r;
}

EGLBoolean eglGetConfigs(EGLDisplay d, EGLConfig *c, EGLint sz, EGLint *num) {
    static EGLBoolean (*f)(EGLDisplay, EGLConfig *, EGLint, EGLint *);
    if (!f) f = real("eglGetConfigs");
    EGLBoolean r = f ? f(d, c, sz, num) : 0;
    LOG("eglGetConfigs(size=%d) -> %u (num=%d)", sz, r, num ? *num : -1);
    return r;
}

EGLBoolean eglGetConfigAttrib(EGLDisplay d, EGLConfig c, EGLint attr, EGLint *val) {
    static EGLBoolean (*f)(EGLDisplay, EGLConfig, EGLint, EGLint *);
    if (!f) f = real("eglGetConfigAttrib");
    return f ? f(d, c, attr, val) : 0;
}

EGLContext eglCreateContext(EGLDisplay d, EGLConfig c, EGLContext s, const EGLint *a) {
    static EGLContext (*f)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
    if (!f) f = real("eglCreateContext");
    EGLContext r = f ? f(d, c, s, a) : NULL;
    LOG("eglCreateContext -> %p", r);
    static int sdone;
    if (!sdone) { sdone = 1; force_bundled_assets(); if (!getenv("NO_LOADER_HOOKS")) install_loader_hooks(); if (wdbg_enabled()) install_state_hooks(); install_state_hooks2(); install_signin_hook(); }
    if (wdbg_enabled()) {
        static EGLBoolean (*ca)(EGLDisplay, EGLConfig, EGLint, EGLint *);
        if (!ca) ca = real("eglGetConfigAttrib");
        if (ca) {
            const EGLint ids[] = {0x3024, 0x3023, 0x3022, 0x3021, 0x3025, 0x3026, 0x3032, 0x3033, 0x3039, 0x3040};
            char buf[256]; size_t o = 0;
            for (int i = 0; i < 10; i++) {
                EGLint val = -1;
                if (ca(d, c, ids[i], &val))
                    o += (size_t)snprintf(buf + o, sizeof(buf) - o, "%s0x%x=%d", i ? " " : "", ids[i], val);
            }
            dlog("config: %s", buf);
        }
    }
    return r;
}

EGLint eglGetError(void);
EGLSurface eglCreateWindowSurface(EGLDisplay d, EGLConfig c, EGLNativeWindowType w, const EGLint *a) {
    static EGLSurface (*f)(EGLDisplay, EGLConfig, EGLNativeWindowType, const EGLint *);
    if (!f) f = real("eglCreateWindowSurface");
    EGLSurface r = f ? f(d, c, w, a) : NULL;
    if (a) {
        char sb[256]; size_t o = 0;
        for (int i = 0; a[i] != 0x3038 && i < 32 && o < sizeof(sb) - 24; i += 2)
            o += (size_t)snprintf(sb + o, sizeof(sb) - o, "0x%x=%d ", a[i], a[i+1]);
        dlog("surface attribs: %s", sb);
    }
    if (w) {
        ANativeWindow *nw = (ANativeWindow *)w;
        if (r) g_active_win = nw;
        static int ws_logged = 0;
        if (!ws_logged) {
            ws_logged = 1;
            LOG("eglCreateWindowSurface: window=%dx%d fmt=%d -> surface=%p err=0x%x",
                ANativeWindow_getWidth(nw), ANativeWindow_getHeight(nw), ANativeWindow_getFormat(nw), r, eglGetError());
        }
        dlog("eglCreateWindowSurface: window=%dx%d fmt=%d -> surface=%p err=0x%x",
            ANativeWindow_getWidth(nw), ANativeWindow_getHeight(nw), ANativeWindow_getFormat(nw), r, eglGetError());
    }
    return r;
}

EGLBoolean eglSwapInterval(EGLDisplay d, EGLint i);

EGLBoolean eglMakeCurrent(EGLDisplay d, EGLSurface dr, EGLSurface rd, EGLContext c) {
    static EGLBoolean (*f)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
    if (!f) f = real("eglMakeCurrent");
    EGLBoolean r = f ? f(d, dr, rd, c) : 0;
    dlog("eglMakeCurrent(dr=%p rd=%p ctx=%p) -> %u err=0x%x", (void *)dr, (void *)rd, (void *)c, r, eglGetError());
    if (r && c) {
        static int gl_logged = 0;
        if (!gl_logged) {
            static __eglMustCastToProperFunctionPointerType (*gpa)(const char *);
            if (!gpa) gpa = real("eglGetProcAddress");
            typedef const unsigned char *(*fn_gs)(unsigned);
            fn_gs p_gs = gpa ? (fn_gs)gpa("glGetString") : NULL;
            if (p_gs) {
                const unsigned char *v = p_gs(0x1F00), *rn = p_gs(0x1F01), *vr = p_gs(0x1F02);
                if (rn) {
                    gl_logged = 1;
                    LOG("GL VENDOR='%s' RENDERER='%s' VERSION='%s'",
                        v ? (const char *)v : "?", (const char *)rn, vr ? (const char *)vr : "?");
                    dlog("GL VENDOR='%s' RENDERER='%s' VERSION='%s'",
                        v ? (const char *)v : "?", (const char *)rn, vr ? (const char *)vr : "?");
                }
            }
        }
        const char *si = getenv("WITNESS_SWAP_INTERVAL");
        if (dr && si && si[0]) {
            static EGLSurface last_si_surf = NULL;
            if (dr != last_si_surf) {
                last_si_surf = dr;
                eglSwapInterval(d, atoi(si));
            }
        }
    }
    return r;
}

static void probe_gl_state(EGLDisplay d, EGLSurface s, const char *tag, int do_clear_test) {
    static __eglMustCastToProperFunctionPointerType (*gpa)(const char *);
    if (!gpa) gpa = real("eglGetProcAddress");
    if (!gpa) { dlog("%s: no eglGetProcAddress", tag); return; }

    typedef const unsigned char *(*fn_gs)(unsigned);
    typedef unsigned (*fn_ge)(void);
    typedef void (*fn_gi)(unsigned, int *);
    typedef unsigned char (*fn_ie)(unsigned);
    typedef unsigned (*fn_cfs)(unsigned);
    typedef void (*fn_bf)(unsigned, unsigned);
    typedef void (*fn_dis)(unsigned);
    typedef void (*fn_cm)(unsigned char, unsigned char, unsigned char, unsigned char);
    typedef void (*fn_cc)(float, float, float, float);
    typedef void (*fn_cl)(unsigned);
    typedef void (*fn_fin)(void);
    typedef void (*fn_rp)(int, int, int, int, unsigned, unsigned, void *);
    typedef EGLBoolean (*fn_qs)(EGLDisplay, EGLSurface, EGLint, EGLint *);
    typedef EGLContext (*fn_gcc)(void);
    typedef EGLSurface (*fn_gcs)(EGLint);

    fn_gs p_gs = (fn_gs)gpa("glGetString");
    fn_ge p_ge = (fn_ge)gpa("glGetError");
    fn_gi p_gi = (fn_gi)gpa("glGetIntegerv");
    fn_ie p_ie = (fn_ie)gpa("glIsEnabled");
    fn_cfs p_cfs = (fn_cfs)gpa("glCheckFramebufferStatus");
    fn_bf p_bf = (fn_bf)gpa("glBindFramebuffer");
    fn_dis p_dis = (fn_dis)gpa("glDisable");
    fn_cm p_cm = (fn_cm)gpa("glColorMask");
    fn_cc p_cc = (fn_cc)gpa("glClearColor");
    fn_cl p_cl = (fn_cl)gpa("glClear");
    fn_fin p_fin = (fn_fin)gpa("glFinish");
    fn_rp p_rp = (fn_rp)gpa("glReadPixels");
    fn_qs p_qs = (fn_qs)real("eglQuerySurface");
    fn_gcc p_gcc = (fn_gcc)real("eglGetCurrentContext");
    fn_gcs p_gcs = (fn_gcs)real("eglGetCurrentSurface");

    static int str_logged;
    if (!str_logged && p_gs) {
        str_logged = 1;
        dlog("GL VENDOR='%s' RENDERER='%s' VERSION='%s'",
             (const char *)p_gs(0x1F00), (const char *)p_gs(0x1F01), (const char *)p_gs(0x1F02));
    }

    EGLint sw = -1, sh = -1, cid = -1, cs = -1, rb = -1;
    if (p_qs) {
        p_qs(d, s, 0x3057, &sw); p_qs(d, s, 0x3056, &sh);
        p_qs(d, s, 0x3028, &cid); p_qs(d, s, 0x309D, &cs); p_qs(d, s, 0x3086, &rb);
    }
    dlog("%s: surf=%dx%d cfg=%d cs=0x%x rbuf=0x%x curCtx=%p curDraw=%p",
         tag, sw, sh, cid, cs, rb,
         p_gcc ? (void *)p_gcc() : NULL, p_gcs ? (void *)p_gcs(0x3059) : NULL);

    unsigned err0 = p_ge ? p_ge() : 0xFFFF;
    if (p_ge && err0) { while (p_ge() != 0) {} }
    int dfbo = -1, rfbo = -1, vp[4] = {0}, sbox[4] = {0}, cmask[4] = {-1,-1,-1,-1};
    int db0 = -1, rbuf = -1, stest = -1, rdisc = -1;
    unsigned fstat = 0;
    if (p_gi) {
        p_gi(0x8CA6, &dfbo); p_gi(0x8CAA, &rfbo);
        p_gi(0x0BA2, vp); p_gi(0x0C10, sbox);
        p_gi(0x0C23, cmask); p_gi(0x8825, &db0); p_gi(0x0C02, &rbuf);
    }
    if (p_ie) { stest = (int)p_ie(0x0C11); rdisc = (int)p_ie(0x8C89); }
    if (p_cfs) fstat = p_cfs(0x8D40);
    unsigned err_q = p_ge ? p_ge() : 0xFFFF;
    dlog("%s: dfbo=%d rfbo=%d fstat=0x%x err0=0x%x errq=0x%x vp=%d,%d,%d,%d",
         tag, dfbo, rfbo, fstat, err0, err_q, vp[0], vp[1], vp[2], vp[3]);
    dlog("%s: scissor=%d(%d,%d,%d,%d) cmask=%d,%d,%d,%d db0=0x%x rbuf=0x%x rdisc=%d",
         tag, stest, sbox[0], sbox[1], sbox[2], sbox[3],
         cmask[0], cmask[1], cmask[2], cmask[3], db0, rbuf, rdisc);

    if (p_rp) {
        unsigned char pre[3][4] = {{0}};
        p_rp(600, 300, 1, 1, 0x1908, 0x1401, pre[0]);
        p_rp(100, 100, 1, 1, 0x1908, 0x1401, pre[1]);
        p_rp(900, 500, 1, 1, 0x1908, 0x1401, pre[2]);
        unsigned er = p_ge ? p_ge() : 0xFFFF;
        dlog("%s: pre-rp err=0x%x (600,300)=%02x%02x%02x%02x (100,100)=%02x%02x%02x%02x (900,500)=%02x%02x%02x%02x",
             tag, er,
             pre[0][0],pre[0][1],pre[0][2],pre[0][3],
             pre[1][0],pre[1][1],pre[1][2],pre[1][3],
             pre[2][0],pre[2][1],pre[2][2],pre[2][3]);
    }
    if (do_clear_test && p_cc && p_cl && p_rp) {
        unsigned char q1[4] = {0}, q2[4] = {0};
        p_cc(1.f, 0.f, 0.f, 1.f); p_cl(0x4000);
        if (p_fin) p_fin();
        unsigned e1 = p_ge ? p_ge() : 0xFFFF;
        p_rp(600, 300, 1, 1, 0x1908, 0x1401, q1);
        dlog("%s: raw red clear err=0x%x px=%02x%02x%02x%02x", tag, e1, q1[0], q1[1], q1[2], q1[3]);

        if (p_bf) p_bf(0x8D40, 0);
        if (p_dis) { p_dis(0x0C11); p_dis(0x8C89); }
        if (p_cm) p_cm(1, 1, 1, 1);
        p_cc(0.f, 1.f, 0.f, 1.f); p_cl(0x4000);
        if (p_fin) p_fin();
        unsigned e2 = p_ge ? p_ge() : 0xFFFF;
        p_rp(600, 300, 1, 1, 0x1908, 0x1401, q2);
        dlog("%s: clean-fbo0 green clear err=0x%x fstat=0x%x px=%02x%02x%02x%02x",
             tag, e2, p_cfs ? p_cfs(0x8D40) : 0, q2[0], q2[1], q2[2], q2[3]);
    }
}

static EGLBoolean (*g_real_eglSwap)(EGLDisplay, EGLSurface);
static EGLBoolean timed_egl_swap(EGLDisplay d, EGLSurface s) {
    static struct timespec last_exit = {0, 0};
    static atomic_long swap_cnt = 0;
    struct timespec t_in, t_out;
    clock_gettime(CLOCK_MONOTONIC, &t_in);
    double game_ms = 0.0;
    if (last_exit.tv_sec || last_exit.tv_nsec) {
        game_ms = (t_in.tv_sec - last_exit.tv_sec) * 1000.0 + (t_in.tv_nsec - last_exit.tv_nsec) / 1e6;
    }
    EGLBoolean ok = g_real_eglSwap ? g_real_eglSwap(d, s) : 0;
    clock_gettime(CLOCK_MONOTONIC, &t_out);
    double swap_ms = (t_out.tv_sec - t_in.tv_sec) * 1000.0 + (t_out.tv_nsec - t_in.tv_nsec) / 1e6;
    last_exit = t_out;
    long idx = atomic_fetch_add(&swap_cnt, 1) + 1;
    if (idx > 200 && (game_ms + swap_ms) > 80.0) {
        LOG("SPIKE #%ld: total=%.1fms (game=%.1fms swap=%.1fms)", idx, game_ms + swap_ms, game_ms, swap_ms);
    }
    return ok;
}

EGLBoolean eglSwapBuffers(EGLDisplay d, EGLSurface s) {
    static EGLBoolean (*f)(EGLDisplay, EGLSurface);
    if (!f) {
        g_real_eglSwap = real("eglSwapBuffers");
        f = timed_egl_swap;
    }
    static void (*set_gl_trace)(int);
    static int tr_init;
    int wdbg = wdbg_enabled();
    if (wdbg && !tr_init) {
        tr_init = 1;
        void *glx = dlopen("libGLESvX.so", RTLD_NOW | RTLD_GLOBAL);
        if (glx) set_gl_trace = (void (*)(int))dlsym(glx, "witness_gl_set_trace");
    }
    static int n, wn, w_active;
    w_active = wdbg ? atomic_load(&g_world_active) : 0;
    if (wdbg && w_active && wn == 59 && set_gl_trace) {
        set_gl_trace(0);
        dlog("TRACE: stopped at swap world@59");
    }
    if (wdbg && (n == 5 || n == 60 || n == 120)) {
        char tag[32]; snprintf(tag, sizeof(tag), "boot@%d", n);
        probe_gl_state(d, s, tag, n == 120);
    }
    if (w_active) {
        wn++;
        if (wdbg && (wn == 5 || wn == 30 || wn == 60)) {
            char tag[32]; snprintf(tag, sizeof(tag), "world@%d(swap=%d)", wn, n);
            probe_gl_state(d, s, tag, wn == 60);
        }
    }
    EGLBoolean r = f ? f(d, s) : 0;
    {
        static void (*on_swap_fn)(void);
        static int swap_fn_tried;
        if (__builtin_expect(!swap_fn_tried, 0)) {
            swap_fn_tried = 1;
            void *glx = dlopen("libGLESvX.so", RTLD_NOW | RTLD_GLOBAL);
            if (glx) on_swap_fn = (void (*)(void))dlsym(glx, "witness_gl_on_swap");
        }
        if (on_swap_fn) on_swap_fn();
    }
    if (wdbg && w_active && wn == 58 && set_gl_trace) {
        set_gl_trace(1);
        dlog("TRACE: started after swap world@58");
    }
    n++;
    static struct timespec ts_win, ts_prev;
    static double max_ms = 0.0;
    static int gt33 = 0, gt80 = 0;
    struct timespec ts_now;
    clock_gettime(CLOCK_MONOTONIC, &ts_now);
    if (n == 1) {
        ts_win = ts_now;
        ts_prev = ts_now;
    } else {
        double fms = (ts_now.tv_sec - ts_prev.tv_sec) * 1000.0 + (ts_now.tv_nsec - ts_prev.tv_nsec) * 1e-6;
        ts_prev = ts_now;
        if (fms > max_ms) max_ms = fms;
        if (fms > 33.333) gt33++;
        if (fms > 80.0) gt80++;
        if ((n % 180) == 0) {
            double dt = (ts_now.tv_sec - ts_win.tv_sec) + (ts_now.tv_nsec - ts_win.tv_nsec) * 1e-9;
            ts_win = ts_now;
            if (dt > 0.0) {
                LOG("eglSwapBuffers #%d (%.1f FPS, %.2f ms/frame, max=%.1fms, >33ms=%d, >80ms=%d)",
                    n, 180.0 / dt, (dt * 1000.0) / 180.0, max_ms, gt33, gt80);
            }
            max_ms = 0.0;
            gt33 = 0;
            gt80 = 0;
        }
    }
    if (n <= 3) LOG("eglSwapBuffers #%d surf=%p -> %d", n, (void *)s, r);
    return r;
}

EGLBoolean eglSwapInterval(EGLDisplay d, EGLint i) {
    static EGLBoolean (*f)(EGLDisplay, EGLint);
    if (!f) f = real("eglSwapInterval");
    EGLint orig = i;
    const char *si = getenv("WITNESS_SWAP_INTERVAL");
    if (si && si[0]) i = atoi(si);
    EGLBoolean r = f ? f(d, i) : 0;
    LOG("eglSwapInterval(%d -> %d) -> %u", orig, i, r);
    return r;
}

EGLBoolean eglQuerySurface(EGLDisplay d, EGLSurface s, EGLint a, EGLint *v) {
    static EGLBoolean (*f)(EGLDisplay, EGLSurface, EGLint, EGLint *);
    if (!f) f = real("eglQuerySurface");
    return f ? f(d, s, a, v) : 0;
}

EGLBoolean eglQueryContext(EGLDisplay d, EGLContext c, EGLint a, EGLint *v) {
    static EGLBoolean (*f)(EGLDisplay, EGLContext, EGLint, EGLint *);
    if (!f) f = real("eglQueryContext");
    return f ? f(d, c, a, v) : 0;
}

EGLBoolean eglDestroySurface(EGLDisplay d, EGLSurface s) {
    static EGLBoolean (*f)(EGLDisplay, EGLSurface);
    if (!f) f = real("eglDestroySurface");
    return f ? f(d, s) : 0;
}

EGLBoolean eglDestroyContext(EGLDisplay d, EGLContext c) {
    static EGLBoolean (*f)(EGLDisplay, EGLContext);
    if (!f) f = real("eglDestroyContext");
    return f ? f(d, c) : 0;
}

EGLBoolean eglTerminate(EGLDisplay d) {
    static EGLBoolean (*f)(EGLDisplay);
    if (!f) f = real("eglTerminate");
    return f ? f(d) : 0;
}

EGLint eglGetError(void) {
    static EGLint (*f)(void);
    if (!f) f = real("eglGetError");
    return f ? f() : 0;
}


/* --- NV_shader_buffer_load (absent from Mesa). The engine uploads mesh data into a
   buffer, makes it resident and reads it in the shader through a 64-bit GPU address.
   Fake the residency and hand out (buffer<<32)|offset, the token the shaders expect,
   so Mesh::preload_stage stops returning false and the engine stops exit(-1). --- */
static void nv_make_named_resident(unsigned buf, unsigned access) {
    (void)access;
    static int c; if (c++ < 10) dlog("NV: make resident buffer %u", buf);
}
static void nv_make_resident(unsigned target, unsigned access) {
    static int c; if (c++ < 10) dlog("NV: make target resident 0x%x access=0x%x", target, access);
}
static unsigned char nv_is_named_resident(unsigned buf) { (void)buf; return 1; }
static unsigned char nv_is_resident(unsigned target) { (void)target; return 1; }
static void nv_get_named_addr(unsigned buf, unsigned pname, unsigned long long *out) {
    (void)pname;
    if (out) *out = ((unsigned long long)buf) << 32;
    static int c; if (c++ < 15) dlog("NV: address of buffer %u -> 0x%llx", buf, out ? *out : 0ull);
}
static void (*nv_get_integerv)(unsigned, int *);
static void nv_get_addr(unsigned target, unsigned pname, unsigned long long *out) {
    if (!out) return;
    if (!nv_get_integerv) nv_get_integerv = (void (*)(unsigned, int *))real("glGetIntegerv");
    unsigned bp = 0x8A28u; /* GL_UNIFORM_BUFFER_BINDING */
    if (target == 0x8892u) bp = 0x8894u;      /* GL_ARRAY_BUFFER */
    else if (target == 0x8893u) bp = 0x8895u; /* GL_ELEMENT_ARRAY_BUFFER */
    else if (target == 0x8A11u) bp = 0x8A28u; /* GL_UNIFORM_BUFFER */
    else if (target == 0x8F36u) bp = 0x8F36u; /* GL_COPY_READ_BUFFER */
    else if (target == 0x8F37u) bp = 0x8F37u; /* GL_COPY_WRITE_BUFFER */
    else if (target == 0x90D2u) bp = 0x90D3u; /* GL_SHADER_STORAGE_BUFFER */
    int buf = 0;
    if (nv_get_integerv) nv_get_integerv(bp, &buf);
    *out = ((unsigned long long)(unsigned)buf) << 32;
    static int c; if (c++ < 20) dlog("NV: get_addr(tgt=0x%x pname=0x%x) -> buf=%d (0x%llx)", target, pname, buf, *out);
}
static void nv_buffer_range(unsigned pname, unsigned index, unsigned long long addr, long len) {
    (void)pname; (void)index; (void)len;
    static int c; if (c++ < 10) dlog("NV: buffer range addr=0x%llx", addr);
}
static void nv_named_buffer_range(unsigned buf, unsigned long long offset, long len) {
    (void)buf; (void)offset; (void)len;
}


/* ---- NV_vertex_buffer_unified_memory emulation ------------------------------
   The engine hands us tokens (buffer<<32 | byteOffset) instead of bound VBOs and
   expects the driver to pull vertices from them. Core GL has no such path, so the
   token is decoded at draw time into ARB_vertex_attrib_binding state. Mesa does not
   implement any of these entry points, so nothing else can do it for us. */

#define NV_MAX_ATTR 16
struct nv_attr { int used; unsigned buf; unsigned off; int size; unsigned type; int norm; int stride; int idiv; };
static struct nv_attr g_nv_attr[NV_MAX_ATTR];
static int g_nv_attr_unified;      /* glEnableClientState(GL_VERTEX_ATTRIB_ARRAY_UNIFIED_NV) */
static int g_nv_elem_unified;
static unsigned g_nv_elem_buf, g_nv_elem_off;
static int g_nv_dirty;

static void (*nv_bind_vertex_buffer)(unsigned, unsigned, long, int);
static void (*nv_attrib_format)(unsigned, int, unsigned, unsigned char, unsigned);
static void (*nv_iattrib_format)(unsigned, int, unsigned, unsigned);
static void (*nv_attrib_binding)(unsigned, unsigned);
static void (*nv_bind_buffer)(unsigned, unsigned);
static void (*nv_bind_buffer_base)(unsigned, unsigned, unsigned);
static void (*nv_bind_buffer_range)(unsigned, unsigned, unsigned, long, long);

static void nv_resolve(void) {
    if (nv_bind_buffer_range) return;
    nv_bind_vertex_buffer = (void (*)(unsigned, unsigned, long, int))real("glBindVertexBuffer");
    nv_attrib_format = (void (*)(unsigned, int, unsigned, unsigned char, unsigned))real("glVertexAttribFormat");
    nv_iattrib_format = (void (*)(unsigned, int, unsigned, unsigned))real("glVertexAttribIFormat");
    nv_attrib_binding = (void (*)(unsigned, unsigned))real("glVertexAttribBinding");
    nv_bind_buffer = (void (*)(unsigned, unsigned))real("glBindBuffer");
    nv_bind_buffer_base = (void (*)(unsigned, unsigned, unsigned))real("glBindBufferBase");
    nv_bind_buffer_range = (void (*)(unsigned, unsigned, unsigned, long, long))real("glBindBufferRange");
}

/* pname values from NV_vertex_buffer_unified_memory */
#define NV_VERTEX_ATTRIB_ARRAY_ADDRESS 0x8F20u
#define NV_ELEMENT_ARRAY_ADDRESS       0x8F2Bu
#define NV_UNIFORM_BUFFER_ADDRESS      0x936Fu

static void nv_buffer_address_range(unsigned pname, unsigned index, unsigned long long addr, long len) {
    nv_resolve();
    unsigned buf = (unsigned)(addr >> 32), off = (unsigned)(addr & 0xffffffffu);
    if (pname == NV_VERTEX_ATTRIB_ARRAY_ADDRESS) {
        if (index < NV_MAX_ATTR) {
            g_nv_attr[index].used = 1; g_nv_attr[index].buf = buf; g_nv_attr[index].off = off;
            g_nv_dirty = 1;
            static int c; if (c++ < 12) dlog("NV: attrib %u <- buf=%u off=%u len=%ld", index, buf, off, len);
        }
    } else if (pname == NV_ELEMENT_ARRAY_ADDRESS) {
        g_nv_elem_buf = buf; g_nv_elem_off = off;
        static int c; if (c++ < 10) dlog("NV: elements <- buf=%u off=%u", buf, off);
    } else if (pname == NV_UNIFORM_BUFFER_ADDRESS) {
        static int uc;
        if (uc++ < 16) dlog("NV: uniform idx=%u <- buf=%u off=%u len=%ld (addr=0x%llx)", index, buf, off, len, addr);
        if (buf != 0 && len > 0 && nv_bind_buffer_range)
            nv_bind_buffer_range(0x8A11u /*GL_UNIFORM_BUFFER*/, index, buf, off, len);
        else if (nv_bind_buffer_base)
            nv_bind_buffer_base(0x8A11u /*GL_UNIFORM_BUFFER*/, index, buf);
    }
}

static void nv_vertex_attrib_format(unsigned index, int size, unsigned type, unsigned char normalized, int stride) {
    if (index < NV_MAX_ATTR) {
        g_nv_attr[index].size = size; g_nv_attr[index].type = type;
        g_nv_attr[index].norm = normalized; g_nv_attr[index].stride = stride;
        g_nv_attr[index].idiv = 0;
    }
    nv_resolve();
    if (nv_attrib_format) nv_attrib_format(index, size, type, normalized, 0);
}

static void nv_vertex_attrib_iformat(unsigned index, int size, unsigned type, int stride) {
    if (index < NV_MAX_ATTR) {
        g_nv_attr[index].size = size; g_nv_attr[index].type = type;
        g_nv_attr[index].norm = 0; g_nv_attr[index].stride = stride; g_nv_attr[index].idiv = 1;
    }
    nv_resolve();
    if (nv_iattrib_format) nv_iattrib_format(index, size, type, 0);
}

static void nv_client_state(unsigned cap, int enable) {
    static int c; if (c++ < 12) dlog("NV: client_state(cap=0x%x en=%d)", cap, enable);
    if (cap == 0x8F1Eu) g_nv_attr_unified = enable;
    else if (cap == 0x8F1Fu) g_nv_elem_unified = enable;
}
static void nv_enable_client_state(unsigned cap) { nv_client_state(cap, 1); }
static void nv_disable_client_state(unsigned cap) { nv_client_state(cap, 0); }

static void nv_get_integerui64i(unsigned pname, unsigned index, unsigned long long *out) {
    if (!out) return;
    if (pname == NV_VERTEX_ATTRIB_ARRAY_ADDRESS && index < NV_MAX_ATTR)
        *out = ((unsigned long long)g_nv_attr[index].buf << 32) | g_nv_attr[index].off;
    else *out = 0;
}

/* called from the GL draw wrappers before the real draw */
void nv_apply_before_draw(void) {
    static int log_n;
    if ((g_nv_attr_unified || g_nv_elem_unified) && log_n++ < 10)
        dlog("NV: apply attr_en=%d elem_en=%d elem_buf=%u elem_off=%u",
             g_nv_attr_unified, g_nv_elem_unified, g_nv_elem_buf, g_nv_elem_off);
    if (g_nv_elem_unified && g_nv_elem_buf && nv_bind_buffer)
        nv_bind_buffer(0x8893u /*GL_ELEMENT_ARRAY_BUFFER*/, g_nv_elem_buf);
    if (!g_nv_attr_unified || !nv_bind_vertex_buffer) return;
    for (int i = 0; i < NV_MAX_ATTR; i++) {
        struct nv_attr *a = &g_nv_attr[i];
        if (!a->used || !a->stride) continue;
        nv_attrib_binding(i, i);
        nv_bind_vertex_buffer(i, a->buf, (long)a->off, a->stride);
    }
    g_nv_dirty = 0;
}

/* element-array offset folded into the indices pointer */
unsigned long nv_index_offset(void) { return g_nv_elem_unified ? g_nv_elem_off : 0; }

struct nv_ent { const char *name; void *fn; };
static const struct nv_ent g_nv[] = {
    { "glMakeNamedBufferResidentNV", (void *)nv_make_named_resident },
    { "glMakeBufferResidentNV",      (void *)nv_make_resident },
    { "glIsNamedBufferResidentNV",   (void *)nv_is_named_resident },
    { "glIsBufferResidentNV",        (void *)nv_is_resident },
    { "glGetNamedBufferParameterui64vNV", (void *)nv_get_named_addr },
    { "glGetBufferParameterui64vNV", (void *)nv_get_addr },
    { "glBufferAddressRangeNV",      (void *)nv_buffer_address_range },
    { "glNamedBufferAddressNV",      (void *)nv_named_buffer_range },
    { "glVertexAttribFormatNV",      (void *)nv_vertex_attrib_format },
    { "glVertexAttribIFormatNV",     (void *)nv_vertex_attrib_iformat },
    { "glEnableClientState",         (void *)nv_enable_client_state },
    { "glDisableClientState",        (void *)nv_disable_client_state },
    { "glGetIntegerui64i_vNV",       (void *)nv_get_integerui64i },
};
static void *nv_lookup(const char *name) {
    if (!name) return NULL;
    for (unsigned i = 0; i < sizeof(g_nv) / sizeof(g_nv[0]); i++)
        if (!strcmp(g_nv[i].name, name)) return g_nv[i].fn;
    return NULL;
}

__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name) {
    static __eglMustCastToProperFunctionPointerType (*f)(const char *);
    if (!f) f = real("eglGetProcAddress");
    /* hand out our own GL wrappers first: they carry the compat fixes and logging */
    static void *gl;
    if (!gl) {
        gl = dlopen("libGLESvX.so", RTLD_NOW | RTLD_GLOBAL);
        LOG("dlopen libGLESvX.so -> %p", gl);
    }
    static const char *seen[400]; static int nseen;
    if (wdbg_enabled() && gl && name && nseen < 400) {
        int dup = 0;
        for (int i = 0; i < nseen; i++) if (!strcmp(seen[i], name)) { dup = 1; break; }
        if (!dup) { seen[nseen++] = name; dlog("GLENTRY %s", name); }
    }
    if (gl && name) {
        void *ov = dlsym(gl, name);
        if (ov) {
            if (wdbg_enabled() && strlen(name) > 6 && strncmp(name, "glDraw", 6) == 0)
                dlog("override %s -> %p", name, ov);
            return (__eglMustCastToProperFunctionPointerType)ov;
        }
    }
    {   /* NV_shader_buffer_load stand-ins beat Mesa's NULL */
        void *nv = nv_lookup(name);
        if (nv) return (__eglMustCastToProperFunctionPointerType)nv;
    }
    __eglMustCastToProperFunctionPointerType r = f ? f(name) : NULL;
    if (r && name && wdbg_enabled()) {
        if (!strcmp(name, "glCreateTextures")) { r_create_textures = (void (*)(unsigned, int, unsigned *))r; return (__eglMustCastToProperFunctionPointerType)w_create_textures; }
        if (!strcmp(name, "glTextureStorage2D")) { r_tex_storage2d = (void (*)(unsigned, int, unsigned, int, int))r; return (__eglMustCastToProperFunctionPointerType)w_tex_storage2d; }
        if (!strcmp(name, "glTextureStorage2DMultisample")) { r_tex_storage2d_ms = (void (*)(unsigned, int, unsigned, int, int, unsigned char))r; return (__eglMustCastToProperFunctionPointerType)w_tex_storage2d_ms; }
        if (!strcmp(name, "glTextureSubImage2D")) { r_tex_subimage2d = (void (*)(unsigned, int, int, int, int, int, unsigned, unsigned, const void *))r; return (__eglMustCastToProperFunctionPointerType)w_tex_subimage2d; }
        if (!strcmp(name, "glCompressedTextureSubImage2D")) { r_comp_tex_subimage2d = (void (*)(unsigned, int, int, int, int, int, unsigned, int, const void *))r; return (__eglMustCastToProperFunctionPointerType)w_comp_tex_subimage2d; }
        if (!strcmp(name, "glBindTextures")) { r_bind_textures = (void (*)(unsigned, int, const unsigned *))r; return (__eglMustCastToProperFunctionPointerType)w_bind_textures; }
        if (!strcmp(name, "glBindTextureUnit")) { r_bind_texture_unit = (void (*)(unsigned, unsigned))r; return (__eglMustCastToProperFunctionPointerType)w_bind_texture_unit; }
        if (!strcmp(name, "glNamedFramebufferTexture")) { r_named_fb_tex = (void (*)(unsigned, unsigned, unsigned, int))r; return (__eglMustCastToProperFunctionPointerType)w_named_fb_tex; }
        if (!strcmp(name, "glCopyImageSubData")) { r_copy_img_sub = (void (*)(unsigned, unsigned, int, int, int, int, unsigned, unsigned, int, int, int, int, int, int, int))r; return (__eglMustCastToProperFunctionPointerType)w_copy_img_sub; }
        if (!strcmp(name, "glGenerateTextureMipmap")) { r_gen_tex_mip = (void (*)(unsigned))r; return (__eglMustCastToProperFunctionPointerType)w_gen_tex_mip; }
        if (!strcmp(name, "glBlitNamedFramebuffer")) { r_blit_named_fb = (void (*)(unsigned, unsigned, int, int, int, int, int, int, int, int, unsigned, unsigned))r; return (__eglMustCastToProperFunctionPointerType)w_blit_named_fb; }
        if (!strcmp(name, "glVertexArrayElementBuffer")) { r_vao_elem_buf = (void (*)(unsigned, unsigned))r; return (__eglMustCastToProperFunctionPointerType)w_vao_elem_buf; }
        if (!strcmp(name, "glVertexArrayVertexBuffer")) { r_vao_vert_buf = (void (*)(unsigned, unsigned, unsigned, long, int))r; return (__eglMustCastToProperFunctionPointerType)w_vao_vert_buf; }
    }
    /* NV_bindless_texture -> ARB_bindless_texture: same 64-bit handle semantics, different suffix */
    if (!r && name) {
        size_t n = strlen(name);
        if (n > 2 && name[n-2] == 'N' && name[n-1] == 'V') {
            char alt[128];
            snprintf(alt, sizeof(alt), "%.*sARB", (int)(n - 2), name);
            if (gl) { void *ov = dlsym(gl, alt); if (ov) r = (__eglMustCastToProperFunctionPointerType)ov; }
            if (!r && f) r = f(alt);
            if (wdbg_enabled()) {
                if (r) dlog("map %s -> %s", name, alt);
                if (!strcmp(name, "glGetTextureHandleNV") && r) { r_get_tex = (unsigned long long (*)(unsigned))r; r = (__eglMustCastToProperFunctionPointerType)w_get_tex; }
                else if (!strcmp(name, "glGetTextureSamplerHandleNV") && r) { r_get_tex_samp = (unsigned long long (*)(unsigned, unsigned))r; r = (__eglMustCastToProperFunctionPointerType)w_get_tex_samp; }
                else if (!strcmp(name, "glMakeTextureHandleResidentNV") && r) { r_make_tex_res = (void (*)(unsigned long long))r; r = (__eglMustCastToProperFunctionPointerType)w_make_tex_res; }
                else if (!strcmp(name, "glUniformHandleui64NV") && r) { r_uniform_h = (void (*)(int, unsigned long long))r; r = (__eglMustCastToProperFunctionPointerType)w_uniform_h; }
                else if (!strcmp(name, "glUniformHandleui64vNV") && r) { r_uniform_hv = (void (*)(int, int, const unsigned long long *))r; r = (__eglMustCastToProperFunctionPointerType)w_uniform_hv; }
                else if (!strcmp(name, "glProgramUniformHandleui64NV") && r) { r_prog_uniform_h = (void (*)(unsigned, int, unsigned long long))r; r = (__eglMustCastToProperFunctionPointerType)w_prog_uniform_h; }
                else if (!strcmp(name, "glProgramUniformHandleui64vNV") && r) { r_prog_uniform_hv = (void (*)(unsigned, int, int, const unsigned long long *))r; r = (__eglMustCastToProperFunctionPointerType)w_prog_uniform_hv; }
            }
        }
    }
    /* NV_command_list must stay unreachable: the engine treats a non-NULL pointer as
       "supported", builds command lists, and then draws nothing on Mesa. */
    if (!r && name && (strstr(name, "CommandList") || !strncmp(name, "glDrawCommands", 14) ||
                       !strncmp(name, "glCreateStates", 14) || !strncmp(name, "glDeleteStates", 14) ||
                       !strncmp(name, "glGetCommandHeader", 18) || !strncmp(name, "glGetStageIndex", 15))) {
        static int once; if (!once++) dlog("withholding NV_command_list: %s", name);
        return NULL;
    }
    if (!r && name) {
        static void *stubs[NSTUB] = { stub_0, stub_1, stub_2, stub_3, stub_4, stub_5, stub_6, stub_7,
            stub_8, stub_9, stub_10, stub_11, stub_12, stub_13, stub_14, stub_15, stub_16, stub_17,
            stub_18, stub_19, stub_20, stub_21, stub_22, stub_23, stub_24, stub_25, stub_26, stub_27,
            stub_28, stub_29, stub_30, stub_31 };
        int i = (g_stub_n < NSTUB) ? g_stub_n++ : NSTUB - 1;
        g_stub_name[i] = name;
        r = (__eglMustCastToProperFunctionPointerType)stubs[i];
        dlog("MISSING %s -> stub_%d", name, i);
    }
    return r;
}

/* launch gate: hold the engine at the first eglInitialize (outside the linker
   lock, so frida can still inject) until this file is deleted. 60 s ceiling. */
static void gate_wait(void) {
    const char *g = "/storage/emulated/0/Android/data/com.nvidia.thekla.witness/files/GATE";
    for (int i = 0; i < 600 && access(g, F_OK) == 0; i++) usleep(100000);
}
