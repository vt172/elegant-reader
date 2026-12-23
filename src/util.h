#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <ctype.h>

static inline void *xrealloc(void *p, size_t n) {
    p = realloc(p, n ? n : 1);
    if (!p) { fputs("out of memory\n", stderr); exit(1); }
    return p;
}
static inline void *xcalloc(size_t n) { void *p = xrealloc(NULL, n); memset(p, 0, n); return p; }
static inline char *xstrndup(const char *s, size_t n) {
    char *d = xrealloc(NULL, n + 1); memcpy(d, s, n); d[n] = 0; return d;
}
static inline char *xstrdup(const char *s) { return xstrndup(s, strlen(s)); }
/* Growable array: VEC(T) v = {0}; PUSH(v, item); */
#define VEC(T) struct { T *d; int n, cap; }
#define PUSH(v, x) do { if ((v).n == (v).cap) { (v).cap = (v).cap ? (v).cap * 2 : 16; \
    (v).d = xrealloc((v).d, (size_t)(v).cap * sizeof *(v).d); } (v).d[(v).n++] = (x); } while (0)
typedef VEC(char) Str;
static inline void str_add(Str *s, const char *p, int n) {
    for (int i = 0; i < n; i++) PUSH(*s, p[i]);
    PUSH(*s, 0); s->n--;
}
static inline char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    char *d = xrealloc(NULL, (size_t)n + 1);
    size_t got = fread(d, 1, (size_t)n, f); d[got] = 0; fclose(f);
    if (len) *len = got;
    return d;
}
