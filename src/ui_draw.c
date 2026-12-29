/* The toolkit every screen is drawn with, in mockup units: type, rules, buttons, head and foot. */
#include "ui_internal.h"

float tw(Ui *u, Face f, float size, const char *s, float track) {
    return text_width(f, (int)(size * u->s + .5f), s, strlen(s), track * size * u->s) / u->s;
}
/* A line box like CSS: lh 0 means the font's own height. Returns the drawn width. */
float T(Ui *u, float x, float y, float w, Face f, float size, float lh, Align al, float track, const char *s) {
    int px = (int)(size * u->s + .5f);
    float tr = track * size * u->s;
    float asc = text_ascent(f, px), desc = text_descent(f, px);
    float h = lh > 0 ? lh * u->s : asc + desc;
    float base = y * u->s + (h - asc - desc) / 2 + asc;
    float width = text_width(f, px, s, strlen(s), tr) - tr;
    float X = x * u->s;
    if (al == CENTER) X += (w * u->s - width) / 2;
    else if (al == RIGHT) X += w * u->s - width;
    text_draw(u->c, f, px, X, base, s, strlen(s), tr, INK);
    return width / u->s;
}
void box(Ui *u, float x, float y, float w, float h, uint8_t grey) {
    int H = (int)(h * u->s + .5f), W = (int)(w * u->s + .5f);
    gfx_fill(u->c, (int)(x * u->s + .5f), (int)(y * u->s + .5f), W < 1 ? 1 : W, H < 1 ? 1 : H, grey);
}
void btn(Ui *u, float x, float y, float w, float h, Action a, int arg) {
    Button b = {x, y, w, h, a, arg};
    PUSH(u->buttons, b);
}
/* The header. Every screen's top line is this and nothing else: ways out, in spaced capitals, on one
   baseline and one pair of margins. The left one goes back, the right one goes elsewhere. */
void way(Ui *u, Align side, const char *word, Action a, int arg) {
    T(u, 60, 18, 416, F_REGULAR, 19, 0, side, .14f, word);
    if (a != A_NONE) btn(u, side == LEFT ? 0 : side == CENTER ? 180 : 356, 0, side == CENTER ? 176 : 180, 66, a, arg);
}
void deed(Ui *u, const char *word, Action a, int arg) {
    T(u, 60, FOOT, 416, F_REGULAR, 28, 40, CENTER, 0, word);
    btn(u, 178, FOOT - 20, 180, 80, a, arg);
}
void turning(Ui *u, int page, int pages) {
    if (pages < 2) return;
    char s[48];
    snprintf(s, sizeof s, "%d of %d", page + 1, pages);
    T(u, 60, FOOT, 200, F_ITALIC, 22, 40, LEFT, 0, s);
    T(u, 276, FOOT, 200, F_ITALIC, 22, 40, RIGHT, 0, "more");
    btn(u, 356, FOOT - 20, 180, 80, A_MORE, 0);
}
void upper(char *d, size_t n, const char *s) {
    size_t i = 0;
    for (; s[i] && i + 1 < n; i++) {
        unsigned char c = s[i];
        if (c >= 'a' && c <= 'z') c -= 32;
        else if (i && (unsigned char)s[i - 1] == 0xC3 && c >= 0xA0 && c <= 0xBE && c != 0xB7) c -= 32;
        d[i] = c;
    }
    d[i] = 0;
}
/* Shortens s with an ellipsis until it fits. */
const char *fit(Ui *u, Face f, float size, float track, const char *s, float max) {
    static char buf[4][256];
    static int k;
    if (tw(u, f, size, s, track) <= max) return s;
    char *b = buf[k = (k + 1) % 4];
    int n = strlen(s) > 250 ? 250 : (int)strlen(s);
    do {
        n--;
        while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
        snprintf(b, 256, "%.*s\xE2\x80\xA6", n, s);
    } while (n > 1 && tw(u, f, size, b, track) > max);
    return b;
}
/* The signature: pages behind you on the left edge, pages ahead on the right. */
void edges(Ui *u, float read) {
    int l = (int)(10 * read + .5f);
    if (l < 1) l = 1;
    if (l > 10) l = 10;
    for (int i = 0; i < l; i++) box(u, 3 + i * 4, 14, 1, 696, SOFT);
    for (int i = 0; i < 10 - l; i++) box(u, 532 - i * 4, 14, 1, 696, SOFT);
}
const char *number_word(int n) {
    static const char *w[] = {"no", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine",
                              "ten", "eleven", "twelve"};
    static char buf[4][16];
    static int k;
    if (n >= 0 && n <= 12) return w[n];
    snprintf(buf[k = (k + 1) % 4], 16, "%d", n);
    return buf[k];
}
/* Breaks a sentence into lines no wider than max; returns the count. */
int wrap(Ui *u, const char *s, Face f, float size, float track, float max, char lines[][200], int most) {
    int n = 0;
    while (*s && n < most) {
        int fit_to = 0, i = 0;
        while (s[i]) {
            int j = i + 1;
            while (s[j] && s[j] != ' ') j++;
            if (j >= 199) break;
            memcpy(lines[n], s, j); lines[n][j] = 0;
            if (tw(u, f, size, lines[n], track) > max && fit_to) break;
            fit_to = j; i = j;
        }
        if (!fit_to) fit_to = strlen(s) > 190 ? 190 : strlen(s);
        memcpy(lines[n], s, fit_to); lines[n][fit_to] = 0;
        s += fit_to;
        while (*s == ' ') s++;
        n++;
    }
    return n;
}
/* A title is never cut while there is a line to carry it on to. Returns the number of lines. */
int title_lines(Ui *u, const char *s, Face f, float size, float max, char lines[][200], int most) {
    char t[6][200];
    if (most > 4) most = 4;
    int n = wrap(u, s, f, size, 0, max, t, most + 1);
    if (n > most) {                                    /* only an absurd one is cut, at its very end */
        char joined[400];
        snprintf(joined, sizeof joined, "%s %s", t[most - 1], t[most]);
        memcpy(t[most - 1], joined, 199); t[most - 1][199] = 0;
        n = most;
    }
    for (int i = 0; i < n; i++)
        snprintf(lines[i], 200, "%s", tw(u, f, size, t[i], 0) > max ? fit(u, f, size, 0, t[i], max) : t[i]);
    return n;
}
