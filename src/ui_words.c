/* The dictionary and highlights: what a held finger does on a page. */
#include "ui_internal.h"

/* ---------------- dictionary ---------------- */
#define DICT_LINES 14                  /* to a page */
static const char *dict_body(const Ui *u) { return u->entry.text ? u->entry.text : "No definition was found."; }
/* Breaks the entry into lines, once, when it is opened: the longest run to thousands. Each word is
   measured by itself and the widths added up. Returns the page count. */
int dict_break(Ui *u) {
    const char *text = dict_body(u), *p = text;
    float space[F_COUNT];
    for (int f = 0; f < F_COUNT; f++) space[f] = tw(u, (Face)f, 23, " ", 0);
    u->dict_lines.n = 0;
    while (*p) {
        Face f = F_REGULAR;
        bool apart = false;                                           /* room before it */
        if (*p == 1) { f = F_ITALIC; apart = true; p++; }             /* a part of speech */
        else if (*p == 2) { f = F_ITALIC; p++; }                      /* a quotation */
        else if (*p == 3) { f = F_MEDIUM; apart = true; p++; }        /* a further headword */
        if (apart && u->dict_lines.n % DICT_LINES) PUSH(u->dict_lines, ((DictLine){0, 0, F_REGULAR}));
        const char *end = strchr(p, '\n');
        if (!end) end = p + strlen(p);
        while (p < end) {
            char word[400];
            int fit = 0, i = 0, max = end - p > 390 ? 390 : (int)(end - p);
            float wide = 0;
            while (i < max) {
                int from = i ? i + 1 : 0, j = i + 1;                  /* past the space */
                while (j < max && p[j] != ' ') j++;
                memcpy(word, p + from, j - from); word[j - from] = 0;
                wide += (i ? space[f] : 0) + tw(u, f, 23, word, 0);
                if (fit && wide > 424) break;
                fit = i = j;
            }
            PUSH(u->dict_lines, ((DictLine){(int)(p - text), fit, f}));
            p += fit;
            while (p < end && *p == ' ') p++;
        }
        p = *end ? end + 1 : end;
    }
    return u->dict_lines.n ? (u->dict_lines.n + DICT_LINES - 1) / DICT_LINES : 1;
}
void draw_dict(Ui *u) {
    way(u, LEFT, "BACK", A_BACK, 0);
    T(u, 56, 84, 424, F_ITALIC, 64, 80, LEFT, 0, fit(u, F_ITALIC, 64, 0, u->entry.word, 424));
    box(u, 56, 174, 424, 1, INK);
    const float lh = 32, top = 192;
    for (int i = 0, at = u->dict_page * DICT_LINES; i < DICT_LINES && at < u->dict_lines.n; i++, at++) {
        DictLine l = u->dict_lines.d[at];
        char s[400];
        memcpy(s, dict_body(u) + l.at, l.len); s[l.len] = 0;
        if (l.len) T(u, 56, top + i * lh, 424, l.face, 23, lh, LEFT, 0, s);
    }
    turning(u, u->dict_page, u->dict_pages);
}
/* Judged by the chapter in hand; the book's own mark decides only when that is too short. */
bool french(const Ui *u) {
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    int read = dict_french(ch->paras.d, ch->paras.n);
    return read >= 0 ? read : u->book->lang && !strncasecmp(u->book->lang, "fr", 2);
}
/* The word under a point on the reading page, without punctuation. */
int word_at(Ui *u, int x, int y, char *out, int max) {
    Page pg = u->lay.pages.d[u->page];
    float mx = x / u->s - 60, my = y / u->s - page_top(u);
    int line = 0;
    for (float down = my * u->s; line < pg.count && down >= u->lay.lines.d[pg.first + line].h; line++)
        down -= u->lay.lines.d[pg.first + line].h;
    if (my < 0 || line >= pg.count || u->lay.lines.d[pg.first + line].small) return -1;
    Line ln = u->lay.lines.d[pg.first + line];
    for (int k = ln.first; k < ln.first + ln.count; k++) {
        Run r = u->lay.runs.d[k];
        if (r.note >= 0 || mx * u->s < r.x - 4 || mx * u->s > r.x + r.w + 4) continue;
        const char *p = u->book->chapters.d[u->lay_chapter].paras.d[r.para];
        /* grow to the whole word, which may be hyphenated across two lines */
        int a = r.start, b = r.start + r.len;
        while (a > 0 && (isalpha((unsigned char)p[a - 1]) || (unsigned char)p[a - 1] >= 0x80) && (unsigned char)p[a - 1] != 0x94) a--;
        while (p[b] && (isalpha((unsigned char)p[b]) || (unsigned char)p[b] >= 0x80) && (unsigned char)p[b] != 0xE2) b++;
        /* the dropped capital belongs to the first word of the chapter, which may have grown back over it */
        bool dropped = !u->page && k == 0 && u->lay.drop[0] && a >= (int)strlen(u->lay.drop);
        while (a < b && !isalpha((unsigned char)p[a]) && (unsigned char)p[a] != 0xC3) a++;
        int n = 0;
        while (a < b && n < max - 1) {
            uint32_t cp; int len = utf8_next(p + a, &cp);
            if (cp == 0x2019 && french(u)) ;                    /* l\u2019homme is one word to the Littr\u00e9 */
            else if (cp >= 0x2000 || !(isalpha(cp < 128 ? (int)cp : 'a') || cp == '-' || cp == '\'')) break;
            if (n + len >= max) break;
            memcpy(out + n, p + a, len); n += len; a += len;
        }
        out[n] = 0;
        if (dropped && n + (int)strlen(u->lay.drop) < max) {
            size_t d = strlen(u->lay.drop);
            memmove(out + d, out, n + 1);
            memcpy(out, u->lay.drop, d);
        }
        return n ? k : -1;
    }
    return -1;
}
void highlight(Ui *u, int from, int to) {
    finish_count(u);
    char path[1100];
    snprintf(path, sizeof path, "%s/highlights.txt", u->cfg.data_dir);
    FILE *f = fopen(path, "a");
    if (!f) return;
    if (from > to) { int t = from; from = to; to = t; }
    fprintf(f, "%s, page %d\n\"", current(u)->title, global_page(u));
    for (int k = from; k <= to; k++) {
        Run r = u->lay.runs.d[k];
        if (r.note >= 0) continue;
        char buf[256];
        plain(u->book->chapters.d[u->lay_chapter].paras.d[r.para], r.start, r.len, buf, 250);
        fprintf(f, "%s%s", k > from ? " " : "", buf);
    }
    fputs("\"\n\n", f);
    fclose(f);
}
