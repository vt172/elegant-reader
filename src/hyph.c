#include "hyph.h"
typedef struct { char *key; uint8_t *val; } Pat;
#define HSIZE 32768
static Pat table[HSIZE];
static int maxlen;

static uint32_t hash(const char *s, int n) {
    uint32_t h = 2166136261u;
    for (int i = 0; i < n; i++) h = (h ^ (uint8_t)s[i]) * 16777619u;
    return h;
}
static void add(const char *line) {
    char key[64]; uint8_t val[65] = {0}; int n = 0;
    for (const char *p = line; *p && *p != '/' && n < 63; p++) {
        if (isdigit((unsigned char)*p)) val[n] = *p - '0';
        else key[n++] = *p;
    }
    if (!n) return;
    uint32_t i = hash(key, n) % HSIZE;
    while (table[i].key) i = (i + 1) % HSIZE;
    table[i].key = xstrndup(key, n);
    table[i].val = xrealloc(NULL, n + 1);
    memcpy(table[i].val, val, n + 1);
    if (n > maxlen) maxlen = n;
}
int hyph_load(const char *path) {
    if (maxlen) return 0;          /* already loaded: loading twice would fill the table */
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[256]; int count = 0;
    while (fgets(line, sizeof line, f) && count < HSIZE * 3 / 4) {
        line[strcspn(line, "\r\n")] = 0;
        /* skip the charset line, comments and the *HYPHENMIN directives */
        if (!line[0] || line[0] == '%' || line[0] == '#' || isupper((unsigned char)line[0])) continue;
        if (!strcmp(line, "NEXTLEVEL")) break;
        add(line); count++;
    }
    fclose(f);
    return 0;
}
void hyph_word(const char *word, int len, bool *can) {
    memset(can, 0, len);
    if (len < 5 || len > 60) return;
    char w[64]; uint8_t pts[65] = {0};
    w[0] = '.';
    for (int i = 0; i < len; i++) w[i + 1] = (char)tolower((unsigned char)word[i]);
    w[len + 1] = '.';
    int n = len + 2;
    for (int i = 0; i < n; i++)
        for (int l = 1; l <= maxlen && i + l <= n; l++) {
            uint32_t h = hash(w + i, l) % HSIZE;
            for (; table[h].key; h = (h + 1) % HSIZE)
                if ((int)strlen(table[h].key) == l && !memcmp(table[h].key, w + i, l)) {
                    for (int k = 0; k <= l; k++)
                        if (table[h].val[k] > pts[i + k]) pts[i + k] = table[h].val[k];
                    break;
                }
        }
    /* keep at least two letters before and three after */
    for (int i = 2; i <= len - 3; i++) can[i] = pts[i + 1] & 1;
}
