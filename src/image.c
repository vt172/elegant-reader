/* stb_image (public domain) does the decoding; FBInk carries its own copy, so ours stays private. */
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS (1 << 13)
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#include "stb_image.h"
#include "image.h"
#include <string.h>

bool image_size(const void *data, size_t n, int *w, int *h) {
    int of;
    return stbi_info_from_memory(data, (int)n, w, h, &of) && *w > 0 && *h > 0;
}
void image_draw(Canvas *c, const void *data, size_t n, int x, int y, int w, int h) {
    int sw, sh, of;
    /* a JPEG has nothing clear in it, so grey alone will do: half the room */
    int step = n > 2 && !memcmp(data, "\xFF\xD8", 2) ? 1 : 2;
    uint8_t *px = stbi_load_from_memory(data, (int)n, &sw, &sh, &of, step);
    if (!px) return;
    for (int j = 0; j < h; j++) {
        int a = (int)((long)j * sh / h), b = (int)((long)(j + 1) * sh / h);
        if (b <= a) b = a + 1;
        for (int i = 0; i < w; i++) {
            int l = (int)((long)i * sw / w), r = (int)((long)(i + 1) * sw / w);
            if (r <= l) r = l + 1;
            unsigned long sum = 0, count = 0;             /* the average of what this pixel covers */
            for (int v = a; v < b; v++)
                for (int u = l; u < r; u++, count++) {
                    const uint8_t *p = px + step * ((size_t)v * sw + u);
                    sum += step == 1 ? p[0] : 255 - (255 - p[0]) * p[1] / 255;
                }
            if (x + i >= 0 && x + i < c->w && y + j >= 0 && y + j < c->h) c->px[(y + j) * c->w + x + i] = sum / count;
        }
    }
    stbi_image_free(px);
}
