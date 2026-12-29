#include "search.h"
#include <strings.h>
#include <ctype.h>

char *para_plain(const char *para, int **map) {
    size_t n = strlen(para), k = 0;
    char *out = xrealloc(NULL, n + 1);
    if (map) *map = xrealloc(NULL, (n + 1) * sizeof **map);
    for (size_t i = 0; i < n; i++) {
        if (para[i] == NOTE_OPEN) {                        /* a note's mark is not a word */
            while (para[i + 1] && para[i] != NOTE_CLOSE) i++;
            continue;
        }
        if ((unsigned char)para[i] <= PARA_MARKS) continue;
        if (map) (*map)[k] = (int)i;
        out[k++] = para[i];
    }
    out[k] = 0;
    return out;
}
/* Letters and digits make words; so does anything beyond ASCII except the punctuation books use. */
static bool wordy(const char *p) {
    unsigned char c = p[0];
    if (c < 0x80) return isalnum(c);
    if (c == 0xE2 && (unsigned char)p[1] == 0x80) return false;   /* dashes, curly quotes, ellipsis */
    return !(c == 0xC2);                                          /* no-break space and friends */
}
static bool starts_word(const char *s, int i) {
    if (!i) return true;
    int j = i - 1;
    while (j > 0 && ((unsigned char)s[j] & 0xC0) == 0x80) j--;
    return !wordy(s + j);
}
void book_search(const Book *b, const char *query, Hits *out) {
    out->n = 0;
    char q[64];
    snprintf(q, sizeof q, "%s", query);
    size_t n = strlen(q);
    while (n && q[n - 1] == ' ') q[--n] = 0;
    if (!n) return;
    for (int c = 0; c < b->chapters.n; c++)
        for (int p = 0; p < b->chapters.d[c].paras.n; p++) {
            int *map;
            char *s = para_plain(b->chapters.d[c].paras.d[p], &map);
            int len = strlen(s);
            for (int i = 0; i + (int)n <= len; i++) {
                if (strncasecmp(s + i, q, n) || !starts_word(s, i)) continue;
                int end = i + (int)n;
                while (end < len && ((unsigned char)s[end] & 0xC0) == 0x80) end++;
                while (end < len && wordy(s + end)) {
                    end++;
                    while (end < len && ((unsigned char)s[end] & 0xC0) == 0x80) end++;
                }
                Hit h = {c, p, map[i], i, end - i};
                PUSH(*out, h);
                i = end - 1;
            }
            free(s); free(map);
        }
}
