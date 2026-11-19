/*
 * libEGL.so drop-in probe for The Witness (SHIELD build) — personal test harness.
 * Forwards every imported EGL entry point to /system/lib64/libEGL.so and logs
 * what the engine asks for. Not a renderer; the shim gets replaced by Mesa later.
 */
#include <dlfcn.h>
#include <android/log.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "WitnessEGL", __VA_ARGS__)
#define EGL_NONE 0x3038
#define EGL_OPENGL_ES_API 0x30A0
#define EGL_OPENGL_API 0x30A2
#define EGL_OPENVG_API 0x30A1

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
static void *real(const char *name) {
    if (!g_lib) {
        g_lib = dlopen("/system/lib64/libEGL.so", RTLD_NOW | RTLD_LOCAL);
        if (!g_lib) LOG("FATAL dlopen system libEGL: %s", dlerror());
    }
    void *p = g_lib ? dlsym(g_lib, name) : NULL;
    if (!p) LOG("missing real symbol %s", name);
    return p;
}

static void dump(const char *what, const EGLint *a) {
    if (!a) { LOG("%s attribs{NULL}", what); return; }
    char buf[1024];
    size_t n = 0;
    for (int i = 0; i < 64; i++) {
        EGLint k = a[i * 2], v = a[i * 2 + 1];
        if (k == EGL_NONE) {
            n += (size_t)snprintf(buf + n, sizeof(buf) - n, "EGL_NONE ");
            break;
        }
        n += (size_t)snprintf(buf + n, sizeof(buf) - n, "0x%x=%d ", k, v);
        if (n > sizeof(buf) - 64) break;
    }
    LOG("%s attribs{%s}", what, buf);
}

EGLDisplay eglGetDisplay(EGLNativeDisplayType d) {
    static EGLDisplay (*f)(EGLNativeDisplayType);
    if (!f) f = real("eglGetDisplay");
    EGLDisplay r = f(d);
    LOG("eglGetDisplay(native=%p) -> %p", d, r);
    return r;
}

EGLBoolean eglInitialize(EGLDisplay d, EGLint *maj, EGLint *min) {
    static EGLBoolean (*f)(EGLDisplay, EGLint *, EGLint *);
    if (!f) f = real("eglInitialize");
    EGLBoolean r = f(d, maj, min);
    LOG("eglInitialize -> %u (client %d.%d)", r, maj ? *maj : -1, min ? *min : -1);
    return r;
}

EGLBoolean eglBindAPI(EGLenum api) {
    static EGLBoolean (*f)(EGLenum);
    if (!f) f = real("eglBindAPI");
    EGLBoolean r = f(api);
    LOG("eglBindAPI(0x%x=%s) -> %u", api,
        api == EGL_OPENGL_ES_API ? "GLES" : api == EGL_OPENGL_API ? "DESKTOP_GL" : "OTHER", r);
    return r;
}

EGLBoolean eglGetConfigs(EGLDisplay d, EGLConfig *c, EGLint sz, EGLint *num) {
    static EGLBoolean (*f)(EGLDisplay, EGLConfig *, EGLint, EGLint *);
    if (!f) f = real("eglGetConfigs");
    EGLBoolean r = f(d, c, sz, num);
    LOG("eglGetConfigs(size=%d) -> %u (num=%d)", sz, r, num ? *num : -1);
    return r;
}

EGLBoolean eglGetConfigAttrib(EGLDisplay d, EGLConfig c, EGLint attr, EGLint *val) {
    static EGLBoolean (*f)(EGLDisplay, EGLConfig, EGLint, EGLint *);
    if (!f) f = real("eglGetConfigAttrib");
    EGLBoolean r = f(d, c, attr, val);
    if (attr == 0x3040 || attr == 0x3098 || attr == 0x30FB) /* RENDERABLE_TYPE / CONFORMANT */
        LOG("eglGetConfigAttrib(cfg=%p, 0x%x) -> %u val=0x%x", c, attr, r, val ? *val : 0);
    return r;
}

EGLContext eglCreateContext(EGLDisplay d, EGLConfig c, EGLContext share, const EGLint *a) {
    static EGLContext (*f)(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
    if (!f) f = real("eglCreateContext");
    dump("eglCreateContext", a);
    EGLContext r = f(d, c, share, a);
    LOG("eglCreateContext -> %p", r);
    return r;
}

EGLSurface eglCreateWindowSurface(EGLDisplay d, EGLConfig c, EGLNativeWindowType w, const EGLint *a) {
    static EGLSurface (*f)(EGLDisplay, EGLConfig, EGLNativeWindowType, const EGLint *);
    if (!f) f = real("eglCreateWindowSurface");
    dump("eglCreateWindowSurface", a);
    EGLSurface r = f(d, c, w, a);
    LOG("eglCreateWindowSurface -> %p", r);
    return r;
}

EGLBoolean eglMakeCurrent(EGLDisplay d, EGLSurface draw, EGLSurface read, EGLContext ctx) {
    static EGLBoolean (*f)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
    if (!f) f = real("eglMakeCurrent");
    EGLBoolean r = f(d, draw, read, ctx);
    LOG("eglMakeCurrent(draw=%p ctx=%p) -> %u", draw, ctx, r);
    return r;
}

EGLBoolean eglSwapBuffers(EGLDisplay d, EGLSurface s) {
    static EGLBoolean (*f)(EGLDisplay, EGLSurface);
    if (!f) f = real("eglSwapBuffers");
    return f(d, s);
}

EGLBoolean eglSwapInterval(EGLDisplay d, EGLint i) {
    static EGLBoolean (*f)(EGLDisplay, EGLint);
    if (!f) f = real("eglSwapInterval");
    LOG("eglSwapInterval(%d)", i);
    return f(d, i);
}

EGLBoolean eglQuerySurface(EGLDisplay d, EGLSurface s, EGLint a, EGLint *v) {
    static EGLBoolean (*f)(EGLDisplay, EGLSurface, EGLint, EGLint *);
    if (!f) f = real("eglQuerySurface");
    return f(d, s, a, v);
}

EGLBoolean eglQueryContext(EGLDisplay d, EGLContext c, EGLint a, EGLint *v) {
    static EGLBoolean (*f)(EGLDisplay, EGLContext, EGLint, EGLint *);
    if (!f) f = real("eglQueryContext");
    return f(d, c, a, v);
}

EGLBoolean eglDestroySurface(EGLDisplay d, EGLSurface s) {
    static EGLBoolean (*f)(EGLDisplay, EGLSurface);
    if (!f) f = real("eglDestroySurface");
    return f(d, s);
}

EGLBoolean eglDestroyContext(EGLDisplay d, EGLContext c) {
    static EGLBoolean (*f)(EGLDisplay, EGLContext);
    if (!f) f = real("eglDestroyContext");
    LOG("eglDestroyContext(%p)", c);
    return f(d, c);
}

EGLBoolean eglTerminate(EGLDisplay d) {
    static EGLBoolean (*f)(EGLDisplay);
    if (!f) f = real("eglTerminate");
    return f(d);
}

__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name) {
    static __eglMustCastToProperFunctionPointerType (*f)(const char *);
    if (!f) f = real("eglGetProcAddress");
    __eglMustCastToProperFunctionPointerType r = f(name);
    if (name && strlen(name) > 4 && (name[3] == 'N' || name[3] == 'A' || name[3] == 'K' || name[3] == 'E'))
        LOG("eglGetProcAddress(%s) -> %p", name, (void *)r);
    return r;
}
