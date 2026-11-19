    "glShaderSource": r'''static void (*p_glShaderSource)(GLuint, GLsizei, const GLchar *const *, const GLint *);
static int has_nv(const char *s, size_t n) {
    static const char pat[] = "#extension GL_NV";
    if (n < sizeof(pat) - 1) return 0;
    for (size_t i = 0; i + sizeof(pat) - 1 <= n; i++)
        if (s[i] == '#' && memcmp(s + i, pat, sizeof(pat) - 1) == 0) return 1;
    return 0;
}
void glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length) {
    if (!p_glShaderSource) p_glShaderSource = (void (*)(GLuint, GLsizei, const GLchar *const *, const GLint *))resolve("glShaderSource");
    if (!p_glShaderSource) return;
    GLchar *owned[32];
    const GLchar *use[32];
    GLsizei n = count > 32 ? 32 : count;
    int stripped = 0;
    for (GLsizei i = 0; i < n; i++) {
        owned[i] = NULL;
        use[i] = string[i];
        const char *s = string[i];
        size_t len = (length && length[i] >= 0) ? (size_t)length[i] : strlen(s);
        char *out = (char *)malloc(len + 8);
        char *o = out;
        const char *p = s, *end = s + len;
        while (p < end) {
            const char *nl = memchr(p, '\n', (size_t)(end - p));
            size_t l = nl ? (size_t)(nl - p) : (size_t)(end - p);
            if (has_nv(p, l)) { *o++ = '/'; *o++ = '/'; stripped++; }
            memcpy(o, p, l); o += l;
            if (nl) { *o++ = '\n'; p = nl + 1; } else p = end;
        }
        *o = 0;
        owned[i] = out;
        use[i] = out;
    }
    if (stripped) LOG("glShaderSource(%u): stripped %d NV extension lines", shader, stripped);
    p_glShaderSource(shader, n, use, NULL);
    for (GLsizei i = 0; i < n; i++) free(owned[i]);
}
''',
