/*
 * nvsi_stub.c - fake libnvsi.so for local personal testing only.
 *
 * The SHIELD build's libwitness_android64F.so imports 11 symbols from NVIDIA's
 * libnvsi.so (Tegra DRM/licensing). The real library pulls in libtsec_wrapper.so,
 * which cannot load on a Qualcomm device, so this stub is dropped in its place.
 * Every function is a no-op returning 0. Not for distribution.
 *
 * K&R-style empty parameter lists on purpose: unknown argument counts are safe.
 * shortcut: nvsiGetSharedSegment returns NULL and no state is tracked, so any
 * caller that dereferences or asserts on success must be diagnosed from logcat.
 */

#include <string.h>
#include <math.h>

static unsigned char g_fake_segment[262144]; /* zeroed BSS, stands in for the TSEC shared buffer */

long nvsiInitEx() { return 0; }            /* Sets up the DRM/licensing client session (config + callback args). */
long nvsiInitJNINative() { return 0; }     /* Registers the JNI natives behind the Java nvsi wrapper class. */
long nvsiCheckStatus() { return 0; }       /* Reports current license/DRM state; 0 = OK in the real API. */
long nvsiForceRecheckEx() { return 0; }    /* Forces a fresh license validation instead of using the cached verdict. */
long nvsiGetSharedSegment(void **out) {
    /* Real libnvsi returns status (0 = OK, 8 = invalid out arg) and writes *out = shared segment. */
    if (!out) return 8;
    *out = g_fake_segment;
    return 0;
}
long nvsiRunSnippet() {
    const float *f = (const float *)g_fake_segment;
    float *w = (float *)g_fake_segment;
    /* Sync camera orientation (+0x10 -> +0x00) and camera/ray origins (+0x4c -> +0x40 and +0x64) */
    float qn = f[4]*f[4] + f[5]*f[5] + f[6]*f[6] + f[7]*f[7];
    if (isfinite(qn) && qn > 0.1f) {
        memcpy(w + 0, f + 4, 16);
    }
    if (isfinite(f[19]) && isfinite(f[20]) && isfinite(f[21])) {
        memcpy(w + 16, f + 19, 12);
        memcpy(w + 25, f + 19, 12);
    }
    return 0;
}
long nvsiLock() { return 0; }              /* Takes the lock guarding the shared segment. */
long nvsiUnlock() { return 0; }            /* Releases the shared-segment lock. */
long nvsiPause() { return 0; }             /* Suspends background license monitoring. */
long nvsiResume() { return 0; }            /* Resumes background license monitoring. */
long nvsiClose() { return 0; }             /* Tears the session down and frees its resources. */
