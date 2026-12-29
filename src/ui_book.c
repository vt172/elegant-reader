/* The open book, apart from its drawing: opening it, counting its pages, turning, remembering. */
#include "ui_internal.h"

/* ---------------- the open book ---------------- */
LBook *current(Ui *u) { return u->cur >= 0 ? &u->lib.books.d[u->cur] : NULL; }

/* "CHAPTER 42. The Whiteness of the Whale" -> "42", "The Whiteness of the Whale" */
void split_title(const char *title, char *num, size_t nn, const char **rest) {
    const char *p = title;
    num[0] = 0;
    if (!strncasecmp(p, "chapter", 7)) p += 7;
    while (*p == ' ') p++;
    size_t i = 0;
    const char *q = p;
    while (isdigit((unsigned char)*q) && i + 1 < nn) num[i++] = *q++;
    if (!i && p != title) while (*q && strchr("IVXLC", *q) && i + 1 < nn) num[i++] = *q++;
    num[i] = 0;
    if (!i || (*q && !strchr(" .:-)\xE2", *q))) { num[0] = 0; *rest = title; return; }
    while (*q && (strchr(" .:-)", *q))) q++;
    if (!strncmp(q, "\xE2\x80\x94", 3) || !strncmp(q, "\xE2\x80\x93", 3)) q += 3;
    while (*q == ' ') q++;
    *rest = q;
}
static void counted(Ui *u, int chapter, int pages) {
    if (u->chapter_pages.d[chapter] >= 0) return;
    u->chapter_pages.d[chapter] = pages;
    if (--u->uncounted) return;
    counts_save(&u->key, u->chapter_pages.d, u->chapter_pages.n);
}
void load_layout(Ui *u, int chapter) {
    if (u->lay_chapter == chapter) return;
    layout_free(&u->lay);
    layout_chapter(&u->book->chapters.d[chapter], &u->style, &u->lay);
    u->lay_chapter = chapter;
    counted(u, chapter, u->lay.pages.n);
}
int total_pages(Ui *u) {
    int n = 0;
    for (int i = 0; i < u->chapter_pages.n; i++) n += u->chapter_pages.d[i];
    return n;
}
int global_page(Ui *u) {
    int n = 0;
    for (int i = 0; i < u->lay_chapter; i++) n += u->chapter_pages.d[i];
    return n + u->page + 1;
}
float fraction(Ui *u) { int t = total_pages(u); return t ? (float)global_page(u) / t : 0; }

int plain(const char *s, int start, int len, char *out, int max) {
    int n = 0;
    for (int i = start; i < start + len && n < max; i++) if ((unsigned char)s[i] > PARA_QUOTE) out[n++] = s[i];
    out[n] = 0;
    return n;
}
/* The last whole sentence on this page that is short enough to stand alone. */
static void page_quote(Ui *u, char *out, int max) {
    out[0] = 0;
    Page pg = u->lay.pages.d[u->page];
    Str t = {0};
    /* start a page early, so that a sentence running over the turn is whole */
    int from = u->page ? u->lay.pages.d[u->page - 1].first : pg.first;
    for (int i = from; i < pg.first + pg.count; i++) {
        Line ln = u->lay.lines.d[i];
        for (int k = ln.first; k < ln.first + ln.count; k++) {
            Run r = u->lay.runs.d[k];
            if (r.note >= 0) continue;
            const char *p = u->book->chapters.d[u->lay_chapter].paras.d[r.para];
            if (ln.pic >= 0 || ln.small) continue;
            if (!t.n && !from && k == 0) str_add(&t, u->lay.drop, strlen(u->lay.drop));
            else if (t.n && r.start && p[r.start - 1] == ' ') str_add(&t, " ", 1);
            else if (t.n && k == ln.first && !r.start) str_add(&t, " ", 1);
            str_add(&t, p + r.start, r.len);
        }
    }
    if (!t.n) return;
    bool from_top = !from;                               /* the text begins where a sentence does */
    int end = -1;
    for (int i = t.n - 1; i > 0; i--)
        if (strchr(".?!", t.d[i]) && (i + 1 == t.n || t.d[i + 1] == ' ' || (unsigned char)t.d[i + 1] >= 0x80)) {
            int start = i - 1;
            while (start > 0 && !(strchr(".?!;", t.d[start - 1]) && t.d[start] == ' ')) start--;
            while (t.d[start] == ' ') start++;
            if ((start || from_top) && i - start >= 12 && i - start + 1 <= 90) { end = i; plain(t.d, start, i - start + 1, out, max - 1); break; }
        }
    if (end < 0) {                                        /* no short sentence: take the last words */
        int start = t.n > 60 ? t.n - 60 : 0;
        while (start && start < t.n && t.d[start - 1] != ' ') start++;
        int head = start ? snprintf(out, max, "\xE2\x80\xA6") : 0;
        plain(t.d, start, t.n - start, out + head, max - head - 1);
    }
    free(t.d);
}

void remember(Ui *u) {
    LBook *b = current(u);
    if (!b || !u->book) return;
    Page pg = u->lay.pages.d[u->page];
    int para, off;
    b->chapter = u->lay_chapter;
    if (layout_start(&u->lay, u->page, &para, &off)) {
        b->para = para; b->off = off;
    } else { b->para = u->book->chapters.d[u->lay_chapter].paras.n; b->off = 0; }
    if (!u->uncounted) {                  /* until then, what was known stands */
        int was = b->page, total = total_pages(u);
        b->page = global_page(u); b->pages = total;
        if (b->page >= total && was < total) b->finishes++;
    }
    b->opened = time(NULL);
    if (pg.count) {
        char q[256];
        page_quote(u, q, sizeof q);
        for (char *p = q; *p; p++) if (*p == '\t') *p = ' ';
        free(b->quote); b->quote = xstrdup(q);
    }
    save(u);
}
/* Time spent on the page being left feeds the reading speed. */
void clock_page(Ui *u, bool count_words) {
    time_t now = time(NULL);
    double sec = u->page_shown ? difftime(now, u->page_shown) : 0;
    u->page_shown = now;
    if (sec < 3 || sec > 300 || !u->book || u->page >= u->lay.pages.n) return;
    u->chapter_seconds += sec;
    if (count_words) { u->lib.words_read += u->lay.pages.d[u->page].words * 1.3; u->lib.seconds_read += sec; }
}

static long ms_since(const struct timespec *t) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (now.tv_sec - t->tv_sec) * 1000L + (now.tv_nsec - t->tv_nsec) / 1000000;
}
bool ui_counting(const Ui *u) { return u->book && u->uncounted > 0; }
void ui_count_step(Ui *u) {
    if (!ui_counting(u)) return;
    int i = 0;
    while (u->chapter_pages.d[i] >= 0) i++;
    Layout l;                             /* apart from the page on screen */
    layout_chapter(&u->book->chapters.d[i], &u->style, &l);
    counted(u, i, l.pages.n);
    layout_free(&l);
    if (!u->uncounted && current(u)->opened) remember(u);     /* a book not yet begun has no progress */
}
void finish_count(Ui *u) { while (ui_counting(u)) ui_count_step(u); }
#define BIG_BOOK 1000000     /* bytes of text: past this, opening is a wait worth mentioning */
bool long_book(Ui *u, int index) {
    if (u->cur == index && u->book) return false;
    Zip *z = zip_open(u->lib.books.d[index].path);
    long n = z ? zip_weight(z) : 0;
    zip_close(z);
    return n > (u->cfg.big_book ? u->cfg.big_book : BIG_BOOK);
}
/* Text costs a few times its size once opened; pictures wait on the disk until seen. */
static bool too_heavy(Ui *u, int index) {
    long spare = u->cfg.memory ? u->cfg.memory() : 0;
    if (spare <= 0) return false;
    Zip *z = zip_open(u->lib.books.d[index].path);
    long n = z ? zip_weight(z) : 0;
    zip_close(z);
    return n * 3 + (24L << 20) > spare;
}
static void forget_book(Ui *u) {
    epub_free(u->book); layout_free(&u->lay);
    u->book = NULL; u->cur = -1; u->lay_chapter = -1; u->chapter_pages.n = 0; u->uncounted = 0;
}
/* "Cancel", touched while a long book is on its way. */
static bool thought_better(Ui *u) { return u->loading && u->cfg.stop && u->cfg.stop(); }
bool open_book(Ui *u, int index) {
    if (u->cur != index || !u->book) {
        forget_book(u);                         /* the last one's room is wanted first */
        if (too_heavy(u, index)) {
            u->heavy = index; u->picked_from = u->screen; u->screen = S_HEAVY;
            return true;
        }
        struct timespec from, read;
        clock_gettime(CLOCK_MONOTONIC, &from);
        CountsKey key = {u->cfg.data_dir, u->lib.books.d[index].path, u->version, &u->style, 0, 0};
        bool stamped = counts_stamp(&key);
        Book *bk = epub_open(key.book_path, false);
        if (!bk || !bk->chapters.n) { epub_free(bk); return false; }
        long reading = ms_since(&from);
        clock_gettime(CLOCK_MONOTONIC, &read);
        epub_free(u->book);
        u->book = bk; u->cur = index; u->lay_chapter = -1;
        u->chapter_pages.n = 0;
        for (int i = 0; i < bk->chapters.n; i++) PUSH(u->chapter_pages, -1);
        u->uncounted = bk->chapters.n;
        u->key = key;
        int *saved = xrealloc(NULL, (size_t)bk->chapters.n * sizeof *saved);
        if (stamped && counts_load(&u->key, saved, bk->chapters.n)) {
            memcpy(u->chapter_pages.d, saved, (size_t)bk->chapters.n * sizeof *saved);
            u->uncounted = 0;
        }
        free(saved);
        LBook *b = current(u);
        if (!b->opened) b->chapter = bk->start;
        int ch = b->chapter >= 0 && b->chapter < bk->chapters.n ? b->chapter : 0;
        load_layout(u, ch);
        u->page = b->para >= bk->chapters.d[ch].paras.n && b->opened ? u->lay.pages.n - 1
                                                                      : layout_find(&u->lay, b->para, b->off);
        u->chapter_seconds = 0;
        bool stop = thought_better(u);
        while (!stop && !b->opened && ui_counting(u)) {     /* its title page gives the length */
            ui_count_step(u);
            stop = ui_counting(u) && thought_better(u);
        }
        if (stop) { forget_book(u); return false; }
        fprintf(stderr, "opened \"%s\": read %ld ms, layout %ld ms\n", u->lib.books.d[index].title, reading, ms_since(&read));
    }
    if (!current(u)->opened) {                  /* a new book is introduced first */
        u->picked_from = u->screen;
        u->screen = S_TITLE;
        return true;
    }
    u->screen = S_READ;
    u->page_shown = time(NULL);
    remember(u);
    return true;
}
Refresh turn(Ui *u, int dir) {
    int ch = u->lay_chapter, page = u->page + dir;
    clock_page(u, dir > 0);
    if (page >= u->lay.pages.n) {
        if (ch + 1 >= u->book->chapters.n) return R_NONE;
        load_layout(u, ch + 1); page = 0; u->chapter_seconds = 0;
    } else if (page < 0) {
        if (!ch) return R_NONE;
        load_layout(u, ch - 1); page = u->lay.pages.n - 1; u->chapter_seconds = 0;
    }
    u->page = page;
    remember(u);
    /* turning a page never flashes; a new chapter is the moment to clear any ghosting */
    return u->lay_chapter != ch ? R_FULL : R_PAGE;
}

void find_passages(Ui *u) {
    finish_count(u);
    int ch = u->lay_chapter, page = u->page;
    book_search(u->book, u->query, &u->hits);
    u->hit_pages.n = 0;
    int before = 0, c = 0;
    for (int i = 0; i < u->hits.n; i++) {
        Hit h = u->hits.d[i];
        while (c < h.ch) before += u->chapter_pages.d[c++];
        load_layout(u, h.ch);
        PUSH(u->hit_pages, before + layout_find(&u->lay, h.para, h.off) + 1);
    }
    load_layout(u, ch);
    u->page = page;
    u->passage_page = 0;
}
