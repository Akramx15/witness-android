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
        if (l && memchr(p, '#', l) == memchr(p, '#', l) && memchr(p, '#', l) < p + l) {
            char line[512];
            size_t k = l < sizeof(line) - 1 ? l : sizeof(line) - 1;
            memcpy(line, p, k); line[k] = 0;
            if (strstr(line, "#version")) {
                memcpy(w, p, l); w += l; *w++ = '\n';
                memcpy(w, "layout(bindless_sampler) uniform;\n", 34); w += 34;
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
    const GLchar *one = src;
    p_glShaderSource(shader, 1, &one, NULL);
    free(src);
}
''',
