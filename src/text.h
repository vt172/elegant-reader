#pragma once
#include "gfx.h"
typedef enum { F_REGULAR, F_ITALIC, F_MEDIUM, F_BOLD, F_COUNT } Face;
int text_init(const char *font_dir);               /* 0 on success */
/* px is the em size in device pixels; tracking is extra space per glyph. */
float text_width(Face f, int px, const char *s, int len, float tracking);
void text_draw(Canvas *c, Face f, int px, float x, float baseline, const char *s, int len,
               float tracking, uint8_t ink);
float text_ascent(Face f, int px);
float text_descent(Face f, int px);
int utf8_next(const char *s, uint32_t *cp);        /* bytes consumed */
