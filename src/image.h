#pragma once
#include "gfx.h"
/* The pictures in a book: JPEG, PNG and GIF, in grey. */
bool image_size(const void *data, size_t n, int *w, int *h);
/* Drawn to fill exactly w by h at x, y. Clear parts are paper. */
void image_draw(Canvas *c, const void *data, size_t n, int x, int y, int w, int h);
