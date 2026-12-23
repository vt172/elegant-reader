#include "text.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <hb.h>
#include <hb-ft.h>

static FT_Library lib;
static FT_Face faces[F_COUNT];
static hb_font_t *hbf[F_COUNT];
static int cur_px[F_COUNT];

typedef struct { uint64_t key; int w, h, left, top; uint8_t *bits; } Glyph;
#define GCACHE 8192
static Glyph cache[GCACHE];
static hb_buffer_t *buf;

int text_init(const char *dir) {
    if (buf) return 0;
    static const char *names[F_COUNT] = {"Regular", "Italic", "Medium", "Bold"};
    if (FT_Init_FreeType(&lib)) return -1;
    for (int i = 0; i < F_COUNT; i++) {
        char path[1024];
        snprintf(path, sizeof path, "%s/%s.ttf", dir, names[i]);
        if (FT_New_Face(lib, path, 0, &faces[i])) { fprintf(stderr, "cannot load %s\n", path); return -1; }
    }
    buf = hb_buffer_create();
    return 0;
}

static void set_size(Face f, int px) {
    if (cur_px[f] == px) return;
    FT_Set_Pixel_Sizes(faces[f], 0, px);
    if (hbf[f]) hb_font_destroy(hbf[f]);
    hbf[f] = hb_ft_font_create_referenced(faces[f]);
    hb_ft_font_set_load_flags(hbf[f], FT_LOAD_NO_HINTING);
    cur_px[f] = px;
}

static hb_glyph_info_t *shape(Face f, int px, const char *s, int len, unsigned *n,
                              hb_glyph_position_t **pos, float tracking) {
    set_size(f, px);
    hb_buffer_clear_contents(buf);
    hb_buffer_add_utf8(buf, s, len, 0, len);
    hb_buffer_guess_segment_properties(buf);
    /* Letter-spaced capitals must not form ligatures. */
    hb_feature_t off = {HB_TAG('l','i','g','a'), 0, 0, (unsigned)-1};
    hb_shape(hbf[f], buf, &off, tracking > 0 ? 1 : 0);
    *pos = hb_buffer_get_glyph_positions(buf, n);
    return hb_buffer_get_glyph_infos(buf, n);
}

float text_width(Face f, int px, const char *s, int len, float tracking) {
    unsigned n; hb_glyph_position_t *pos;
    shape(f, px, s, len, &n, &pos, tracking);
    float w = 0;
    for (unsigned i = 0; i < n; i++) w += pos[i].x_advance / 64.0f + tracking;
    return w;
}

static Glyph *glyph(Face f, int px, uint32_t gid) {
    uint64_t key = ((uint64_t)f << 48) | ((uint64_t)px << 32) | gid;
    Glyph *g = &cache[(gid * 31u + px * 7u + f) % GCACHE];
    if (g->bits && g->key == key) return g;
    if (FT_Load_Glyph(faces[f], gid, FT_LOAD_RENDER | FT_LOAD_NO_HINTING)) return NULL;
    FT_GlyphSlot s = faces[f]->glyph;
    free(g->bits);
    g->key = key; g->w = s->bitmap.width; g->h = s->bitmap.rows;
    g->left = s->bitmap_left; g->top = s->bitmap_top;
    g->bits = xrealloc(NULL, (size_t)g->w * g->h);
    for (int y = 0; y < g->h; y++) memcpy(g->bits + y * g->w, s->bitmap.buffer + y * s->bitmap.pitch, g->w);
    return g;
}

void text_draw(Canvas *c, Face f, int px, float x, float baseline, const char *s, int len,
               float tracking, uint8_t ink) {
    unsigned n; hb_glyph_position_t *pos;
    hb_glyph_info_t *info = shape(f, px, s, len, &n, &pos, tracking);
    for (unsigned i = 0; i < n; i++) {
        Glyph *g = glyph(f, px, info[i].codepoint);
        if (g) {
            int gx = (int)(x + pos[i].x_offset / 64.0f + 0.5f) + g->left;
            int gy = (int)(baseline - pos[i].y_offset / 64.0f + 0.5f) - g->top;
            for (int j = 0; j < g->h; j++)
                for (int k = 0; k < g->w; k++)
                    if (g->bits[j * g->w + k]) gfx_blend(c, gx + k, gy + j, g->bits[j * g->w + k], ink);
        }
        x += pos[i].x_advance / 64.0f + tracking;
    }
}

float text_ascent(Face f, int px) { return (float)faces[f]->ascender * px / faces[f]->units_per_EM; }
float text_descent(Face f, int px) { return (float)-faces[f]->descender * px / faces[f]->units_per_EM; }

int utf8_next(const char *s, uint32_t *cp) {
    const unsigned char *u = (const unsigned char *)s;
    if (u[0] < 0x80) { *cp = u[0]; return 1; }
    int n = u[0] >= 0xF0 ? 4 : u[0] >= 0xE0 ? 3 : 2;
    uint32_t c = u[0] & (0x7F >> n);
    for (int i = 1; i < n; i++) {
        if ((u[i] & 0xC0) != 0x80) { *cp = 0xFFFD; return i; }
        c = (c << 6) | (u[i] & 0x3F);
    }
    *cp = c; return n;
}
