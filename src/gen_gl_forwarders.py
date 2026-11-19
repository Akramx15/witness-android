"""Generate libGLESvX.c: forwarders for every gl* symbol the game imports.

Each forwarder resolves lazily through Mesa's eglGetProcAddress and calls it with
the caller's registers untouched (K&R empty parameter list), so no GL type
headers or exact prototypes are needed.
"""
import subprocess, sys, re

NM = ("C:/Users/A/AppData/Local/Android/Sdk/ndk/26.1.10909125/toolchains/llvm/"
      "prebuilt/windows-x86_64/bin/llvm-nm.exe")
SO = "C:/Users/A/AppData/Local/hermes/profiles/re/cache/scratch/witness-p0/libs/libwitness_android64F.so"

out = subprocess.run([NM, "-D", "--undefined-only", SO], capture_output=True, text=True).stdout
syms = [p[1].split("@")[0] for p in (l.split() for l in out.splitlines())
        if len(p) >= 2 and p[0] == "U"]
allnames = sorted({s for s in syms if s.startswith("gl")})
assert len(allnames) > 100, allnames

body = ['''/*
 * libGLESvX.so - GL entry points for The Witness, dispatched into Mesa.
 *
 * Android's libGLESv3.so belongs to the Adreno driver; the game holds a Mesa
 * (zink) context, so every gl* call must reach Mesa. Each symbol here resolves
 * lazily via Mesa's eglGetProcAddress and forwards without touching arguments.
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
    body.append(f"static void *p_{n};\n"
                f"void *{n}(void) {{\n"
                f"    if (!p_{n}) p_{n} = resolve(\"{n}\");\n"
                f"    if (!p_{n}) {{ LOG(\"missing %s\", \"{n}\"); return 0; }}\n"
                f"    return ((void *(*)(void))p_{n})();\n"
                f"}}\n")
open("libGLESvX.c", "w").write("\n".join(body))
print(f"generated {len(allnames)} forwarders -> libGLESvX.c")
