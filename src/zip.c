#include "zip.h"
#include <zlib.h>
typedef struct { char *name; uint32_t method, csize, usize, offset; } Entry;
struct Zip { FILE *f; VEC(Entry) e; };

static uint32_t le(const uint8_t *p, int n) {
    uint32_t v = 0;
    for (int i = n - 1; i >= 0; i--) v = (v << 8) | p[i];
    return v;
}
Zip *zip_open(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long size = ftell(f), tail = size < 66000 ? size : 66000;
    uint8_t *t = xrealloc(NULL, tail);
    fseek(f, size - tail, SEEK_SET);
    Zip *z = NULL;
    if (fread(t, 1, tail, f) != (size_t)tail) goto out;
    long i = tail - 22;
    while (i >= 0 && le(t + i, 4) != 0x06054b50) i--;
    if (i < 0) goto out;
    uint32_t count = le(t + i + 10, 2), at = le(t + i + 16, 4);
    z = xcalloc(sizeof *z); z->f = f;
    fseek(f, at, SEEK_SET);
    for (uint32_t k = 0; k < count; k++) {
        uint8_t h[46];
        if (fread(h, 1, 46, f) != 46 || le(h, 4) != 0x02014b50) break;
        Entry e = {0, le(h + 10, 2), le(h + 20, 4), le(h + 24, 4), le(h + 42, 4)};
        uint32_t nl = le(h + 28, 2);
        e.name = xcalloc(nl + 1);
        if (fread(e.name, 1, nl, f) != nl) break;
        fseek(f, le(h + 30, 2) + le(h + 32, 2), SEEK_CUR);
        PUSH(z->e, e);
    }
out:
    free(t);
    if (!z) fclose(f);
    return z;
}
void zip_close(Zip *z) {
    if (!z) return;
    for (int i = 0; i < z->e.n; i++) free(z->e.d[i].name);
    free(z->e.d); fclose(z->f); free(z);
}
long zip_weight(const Zip *z) {
    long n = 0;
    for (int i = 0; i < z->e.n; i++) {
        const char *dot = strrchr(z->e.d[i].name, '.');
        if (dot && (!strcasecmp(dot, ".xhtml") || !strcasecmp(dot, ".html") || !strcasecmp(dot, ".htm")))
            n += z->e.d[i].usize;
    }
    return n;
}
char *zip_read(Zip *z, const char *name, size_t *len) {
    Entry *e = NULL;
    for (int i = 0; i < z->e.n; i++) if (!strcmp(z->e.d[i].name, name)) { e = &z->e.d[i]; break; }
    if (!e || e->usize > 32u * 1024 * 1024) return NULL;
    uint8_t h[30];
    fseek(z->f, e->offset, SEEK_SET);
    if (fread(h, 1, 30, z->f) != 30) return NULL;
    fseek(z->f, le(h + 26, 2) + le(h + 28, 2), SEEK_CUR);
    uint8_t *in = xrealloc(NULL, e->csize);
    char *out = xrealloc(NULL, (size_t)e->usize + 1);
    bool ok = fread(in, 1, e->csize, z->f) == e->csize;
    if (ok && e->method == 0 && e->csize == e->usize) memcpy(out, in, e->usize);
    else if (ok && e->method == 8) {
        z_stream s = {0};
        inflateInit2(&s, -15);
        s.next_in = in; s.avail_in = e->csize;
        s.next_out = (uint8_t *)out; s.avail_out = e->usize;
        ok = inflate(&s, Z_FINISH) == Z_STREAM_END;
        inflateEnd(&s);
    } else ok = false;
    free(in);
    if (!ok) { free(out); return NULL; }
    out[e->usize] = 0;
    if (len) *len = e->usize;
    return out;
}
