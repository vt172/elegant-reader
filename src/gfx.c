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
