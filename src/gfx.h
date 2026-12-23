#pragma once
#include "util.h"
/* 8-bit grey canvas. 255 is paper, 0 is ink. */
typedef struct { int w, h; uint8_t *px; } Canvas;
typedef struct { int x, y, w, h; } Rect;
void gfx_fill(Canvas *c, int x, int y, int w, int h, uint8_t grey);
/* The smallest box holding every pixel that differs between two w*h images, widened to
   multiples of 8 as e-ink controllers like it. False if they are the same. */
bool gfx_changed(const uint8_t *a, const uint8_t *b, int w, int h, Rect *out);
void gfx_circle(Canvas *c, int cx, int cy, int r, uint8_t grey);
void gfx_blend(Canvas *c, int x, int y, uint8_t coverage, uint8_t ink);
