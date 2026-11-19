/* stub libhardware: Turnip links it for gralloc; returning -1 keeps it loadable */
int hw_get_module(const char *id, const void *module) { (void)id; if (module) *(void **)module = 0; return -1; }
int hw_get_module_by_class(const char *c, const char *i, const void *module) { (void)c; (void)i; if (module) *(void **)module = 0; return -1; }
