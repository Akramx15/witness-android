/*
 * libvulkn0.so - Vulkan shim that makes Mesa's zink talk to Turnip.
 *
 * Android's Turnip is not a Khronos ICD: it exports HAL_MODULE_INFO_SYM ("HMI")
 * and hands out a hwvulkan_device_t whose GetInstanceProcAddr is the only entry
 * point. zink dlopens a library named "libvulkn0.so" (renamed in the shipped
 * driver) and expects vkGetInstanceProcAddr, so this file bridges the two.
 *
 * Personal, non-distributed test build.
 */
#include <dlfcn.h>
#include <stdint.h>
#include <string.h>
#include <android/log.h>

#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "WitnessVK", __VA_ARGS__)

typedef void *VkInstance;
typedef void *VkDevice;
typedef int32_t VkResult;
typedef void (*PFN_vkVoidFunction)(void);
typedef PFN_vkVoidFunction (*PFN_vkGetInstanceProcAddr)(VkInstance, const char *);

/* AOSP hardware/hardware.h + hardware/hwvulkan.h layouts (stable ABI) */
typedef struct hw_module_t hw_module_t;
typedef struct hw_device_t hw_device_t;
typedef VkResult (*PFN_CreateInstance)(const void *, const void *, VkInstance *);
typedef struct hw_module_methods_t {
    int (*open)(const hw_module_t *module, const char *id, struct hw_device_t **device);
} hw_module_methods_t;

struct hw_module_t {
    uint32_t tag;
    uint16_t module_api_version;
    uint16_t hal_api_version;
    const char *id;
    const char *name;
    const char *author;
    hw_module_methods_t *methods;
    void *dso;
    uint32_t reserved[32];
};

struct hw_device_t {
    uint32_t tag;
    uint32_t version;
    hw_module_t *module;
    uint32_t reserved[12];
    int (*close_fn)(struct hw_device_t *device);   /* Android 10+ */
};

typedef struct hwvulkan_device_t {
    hw_device_t common;
    void *EnumerateInstanceExtensionProperties;
    void *CreateInstance;
    void *EnumerateInstanceLayerProperties;
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
} hwvulkan_device_t;

static hwvulkan_device_t *g_dev;
static PFN_vkGetInstanceProcAddr g_real_gipa;
static VkInstance g_instance;
static PFN_CreateInstance g_real_create_instance;
static void *g_enum_extensions, *g_enum_layers;

static int vk_init(void) {
    if (g_dev) return 0;
    void *h = dlopen("libvulkan_freedreno.so", RTLD_NOW | RTLD_LOCAL);
    if (!h) { LOG("turnip dlopen failed: %s", dlerror()); return -1; }
    hw_module_t *m = (hw_module_t *)dlsym(h, "HMI");
    if (!m) { LOG("turnip has no HMI"); return -1; }
    if (!m->methods || !m->methods->open) { LOG("turnip HMI has no open()"); return -1; }
    hw_device_t *dev = NULL;
    int rc = m->methods->open(m, "vk0", &dev);
    if (rc != 0 || !dev) { LOG("HMI open failed rc=%d", rc); return -1; }
    g_dev = (hwvulkan_device_t *)dev;
    for (int i = 0; i < 20; i++) {
        void *w = ((void **)dev)[i];
        Dl_info di = {0};
        if (w && dladdr(w, &di) && di.dli_fname)
            LOG("  dev[%02d] = %p (%s+0x%lx)", i, w, strrchr(di.dli_fname, '/') ? strrchr(di.dli_fname, '/') + 1 : di.dli_fname,
                (unsigned long)((char *)w - (char *)di.dli_fbase));
        else
            LOG("  dev[%02d] = %p", i, w);
    }
    g_real_gipa = (PFN_vkGetInstanceProcAddr)((void **)dev)[17];  /* measured layout */
    g_enum_extensions = ((void **)dev)[14];
    g_real_create_instance = (PFN_CreateInstance)((void **)dev)[15];
    g_enum_layers = ((void **)dev)[16];
    LOG("turnip opened: module=%s gipa=%p", m->id ? m->id : "?", (void *)(uintptr_t)g_real_gipa);
    return g_real_gipa ? 0 : -1;
}

static VkResult shim_create_instance(const void *ci, const void *alloc, VkInstance *out) {
    if (vk_init()) return -3;
    if (!g_real_create_instance) { LOG("no vkCreateInstance slot"); return -3; }
    VkResult r = g_real_create_instance(ci, alloc, out);
    if (r == 0 && out) { g_instance = *out; LOG("instance %p created", g_instance); }
    return r;
}

PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance, const char *name);
PFN_vkVoidFunction vkGetDeviceProcAddr(VkDevice device, const char *name);

PFN_vkVoidFunction vkGetInstanceProcAddr(VkInstance instance, const char *name) {
    if (!name) return NULL;
    if (!strcmp(name, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)vkGetInstanceProcAddr;
    if (!strcmp(name, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    if (!strcmp(name, "vkCreateInstance")) return (PFN_vkVoidFunction)shim_create_instance;
    if (!strcmp(name, "vkEnumerateInstanceExtensionProperties")) return (PFN_vkVoidFunction)g_enum_extensions;
    if (!strcmp(name, "vkEnumerateInstanceLayerProperties")) return (PFN_vkVoidFunction)g_enum_layers;
    if (vk_init()) return NULL;
    return g_real_gipa(instance, name);
}

PFN_vkVoidFunction vkGetDeviceProcAddr(VkDevice device, const char *name) {
    if (!name) return NULL;
    if (!strcmp(name, "vkGetDeviceProcAddr")) return (PFN_vkVoidFunction)vkGetDeviceProcAddr;
    if (!strcmp(name, "vkGetInstanceProcAddr")) return (PFN_vkVoidFunction)vkGetInstanceProcAddr;
    (void)device;
    if (vk_init()) return NULL;
    return g_real_gipa(g_instance, name);
}
