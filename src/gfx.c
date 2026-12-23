#include <string.h>
#include "gfx.h"
void gfx_fill(Canvas *c, int x, int y, int w, int h, uint8_t grey) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > c->w) w = c->w - x;
    if (y + h > c->h) h = c->h - y;
    for (int j = 0; j < h && w > 0; j++) memset(c->px + (size_t)(y + j) * c->w + x, grey, w);
}
void gfx_blend(Canvas *c, int x, int y, uint8_t cov, uint8_t ink) {
    if (x < 0 || y < 0 || x >= c->w || y >= c->h) return;
    uint8_t *p = c->px + (size_t)y * c->w + x;
    *p = (uint8_t)((*p * (255 - cov) + ink * cov) / 255);
}
void gfx_circle(Canvas *c, int cx, int cy, int r, uint8_t grey) {
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++)
            if (x * x + y * y <= r * r) gfx_blend(c, cx + x, cy + y, 255, grey);
}

bool gfx_changed(const uint8_t *a, const uint8_t *b, int w, int h, Rect *out) {
    int x0 = w, y0 = h, x1 = 0, y1 = 0;
    for (int y = 0; y < h; y++) {
        const uint8_t *p = a + (size_t)y * w, *q = b + (size_t)y * w;
        if (!memcmp(p, q, w)) continue;
        int l = 0, r = w - 1;
        while (p[l] == q[l]) l++;
        while (p[r] == q[r]) r--;
        if (l < x0) x0 = l;
        if (r + 1 > x1) x1 = r + 1;
        if (y < y0) y0 = y;
        y1 = y + 1;
    }
    if (y1 <= y0) return false;
    x0 &= ~7; y0 &= ~7;
    x1 = (x1 + 7) & ~7; y1 = (y1 + 7) & ~7;
    if (x1 > w) x1 = w;
    if (y1 > h) y1 = h;
    *out = (Rect){x0, y0, x1 - x0, y1 - y0};
    return true;
}
