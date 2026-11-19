/* Minimal libcutils for app-private use: Mesa only needs property_get. */
#include <sys/system_properties.h>
#include <string.h>

int property_get(const char *key, char *value, const char *default_value) {
    int n = __system_property_get(key, value);
    if (n <= 0 && default_value) {
        strcpy(value, default_value);
        n = (int)strlen(value);
    }
    return n;
}

int property_set(const char *key, const char *value) { (void)key; (void)value; return -1; }

int property_list(void (*propfn)(const char *, const char *, void *), void *cookie) {
    (void)propfn; (void)cookie;
    return -1;
}

/* Mesa's atrace hooks: no tracing in an app process */
unsigned long long atrace_get_enabled_tags(void) { return 0; }
int atrace_is_tag_enabled(unsigned long long tag) { (void)tag; return 0; }
void atrace_init(void) {}
void atrace_update_tags(void) {}
void atrace_begin_body(const char *s) { (void)s; }
void atrace_end_body(void) {}
void atrace_begin(unsigned long long tag, const char *s) { (void)tag; (void)s; }
void atrace_end(unsigned long long tag) { (void)tag; }
