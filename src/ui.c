#define _GNU_SOURCE            /* memmem */
#include <ctype.h>
#include <unistd.h>
/* Every screen of the reader. Coordinates are those of the approved mockup
   (536 x 724) and are scaled to the panel, 2x on the Kindle. */
#include "ui.h"
#include "zip.h"
#include "image.h"
#include "counts.h"
#include "library.h"
#include "layout.h"
#include "dict.h"
#include "hyph.h"
#include "search.h"
#include <time.h>

#define INK 0x11
#define SOFT 0x77
#define COUNT(a) (int)(sizeof(a) / sizeof *(a))

typedef enum { S_HOME, S_ALL, S_SEARCH, S_FOUND, S_READ, S_MENU, S_CONTENTS, S_DEVICE, S_DICT, S_PASSAGES, S_SLEEP, S_SECTION, S_PICK, S_CHOOSE, S_FAREWELL, S_UPDATE, S_WIFI, S_JOIN, S_SYNC, S_TITLE, S_PLATE, S_NOTES, S_HEAVY } Screen;
typedef enum { V_RECENT, V_AUTHOR, V_TITLE, V_SECTION } View;
typedef enum {
    A_NONE, A_HOME, A_ALL, A_VIEW, A_SEARCH, A_KEY, A_DELETE, A_GO, A_OPEN, A_CLOSE, A_MENU_HIDE,
    A_CONTENTS, A_DEVICE, A_CHAPTER, A_BACK, A_MORE, A_RADIO, A_DARK, A_PAGE_NEXT, A_RESUME,
    A_SEARCH_BOOK, A_PASSAGE, A_SECTION, A_SECTIONS, A_FOCUS, A_UNPICK, A_AUTHOR, A_BAR_HIDE, A_CHOOSE, A_TAKE, A_FIND, A_FINISH,
    A_UPDATE, A_RESTART, A_CANCEL, A_BEGIN, A_PLATE, A_NOTES,
    A_WIFI, A_LOOK, A_NETWORK, A_TYPE, A_ERASE, A_LAYER, A_JOIN,
    A_SYNC, A_SYNC_DONE
} Action;
typedef struct { float x, y, w, h; Action a; int arg; } Button;
typedef struct { char *title; char *line; } Row;

typedef struct { int at, len; Face face; } DictLine;   /* a line of the entry on show */
struct Ui {
    Config cfg;
    Library lib;
    float s;                               /* mockup units to pixels */
    Canvas *c;
    Screen screen, back;
    View view;
    int view_page, found_page, contents_page, contents_pages, dict_page, section, section_page, pick;
    int author;                            /* on the section page: a book by the author shown instead, or -1 */
    Screen from;                           /* where a held book was held */
    VEC(Button) buttons;
    bool quit, dark, dragging;
    bool bar;                              /* the top bar, over a library page */
    bool choosing;                         /* search finds a book for focus, not to open */
    int reveal;                            /* a book the chooser should turn to, or -1 */
    bool finished;                         /* which goodbye: read to the end, or let go */
    Screen under;                          /* where the device page was opened from */
    Screen picked_from;                    /* where a new book was picked up */
    char query[64];
    char update_lines[6][128];
    bool cancel, installing;               /* asked to stop; too late to */
    int opening;                           /* a long book on its way */
    bool loading;
    int nupdate, updating;                 /* updating: 1 wanted, 2 running, 3 nothing changed, 4 installed */
    bool restart;
    Network nets[12];
    int nnets, net, layer;                 /* net: the one being joined; layer: of the keys */
    char pass[64];
    int work;                              /* 1: look round, 2: join, 3: open a long book */
    bool refused;
    char sync_code[8], sync_address[40];
    bool sync_met, sync_over;
    bool contents_find;                    /* Contents has yet to turn to the right page */
    bool arrived;                          /* we have just started again to take in what the computer brought */
    bool stale, settled;                   /* the computer changed the files; settled: and has finished */
    bool sync_on, air;                     /* sync stays open while reading; air: Wi-Fi is off */
    char version[48];                      /* "0.9 Ishiguro", from the VERSION file beside the assets */
    bool in_book;                          /* the search is for words in the open book */
    Hits hits;
    VEC(int) hit_pages;                    /* the book page of each hit */
    int passage_page;
    /* the open book */
    int cur;                               /* index in lib.books, -1 none */
    Book *book;
    Style style;
    Layout lay;
    int lay_chapter, page;                 /* page within the chapter */
    int plate, leaf, heavy;                       /* the picture looked at; the page of notes */
    VEC(int) chapter_pages;                /* -1: not yet counted */
    int uncounted;
    CountsKey key;                         /* the open book's, as it was read */
    time_t page_shown;
    double chapter_seconds;
    /* dictionary */
    Entry entry;
    int dict_pages;
    VEC(DictLine) dict_lines;
};
static bool d_air(const Ui *u) { return u->cfg.dev.airplane() != 0; }
static void save(Ui *u) { u->lib.keep_retitled = u->stale; lib_save(&u->lib); }

/* ---------------- drawing helpers, in mockup units ---------------- */
typedef enum { LEFT, CENTER, RIGHT } Align;

static float tw(Ui *u, Face f, float size, const char *s, float track) {
    return text_width(f, (int)(size * u->s + .5f), s, strlen(s), track * size * u->s) / u->s;
}
/* A line box like CSS: lh 0 means the font's own height. Returns the drawn width. */
static float T(Ui *u, float x, float y, float w, Face f, float size, float lh, Align al, float track, const char *s) {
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
static void box(Ui *u, float x, float y, float w, float h, uint8_t grey) {
    int H = (int)(h * u->s + .5f), W = (int)(w * u->s + .5f);
    gfx_fill(u->c, (int)(x * u->s + .5f), (int)(y * u->s + .5f), W < 1 ? 1 : W, H < 1 ? 1 : H, grey);
}
static void btn(Ui *u, float x, float y, float w, float h, Action a, int arg) {
    Button b = {x, y, w, h, a, arg};
    PUSH(u->buttons, b);
}
/* The header. Every screen's top line is this and nothing else: ways out, in spaced capitals, on one
   baseline and one pair of margins. The left one goes back, the right one goes elsewhere. */
static void way(Ui *u, Align side, const char *word, Action a, int arg) {
    T(u, 60, 18, 416, F_REGULAR, 19, 0, side, .14f, word);
    if (a != A_NONE) btn(u, side == LEFT ? 0 : side == CENTER ? 180 : 356, 0, side == CENTER ? 176 : 180, 66, a, arg);
}
/* The footer, likewise. One baseline: what this page does stands in the middle; where you are in it
   on the left, and "more" on the right. */
#define FOOT 664
static void deed(Ui *u, const char *word, Action a, int arg) {
    T(u, 60, FOOT, 416, F_REGULAR, 28, 40, CENTER, 0, word);
    btn(u, 178, FOOT - 20, 180, 80, a, arg);
}
static const char *number_word(int n);
static void turning(Ui *u, int page, int pages) {
    if (pages < 2) return;
    char s[48];
    snprintf(s, sizeof s, "%d of %d", page + 1, pages);
    T(u, 60, FOOT, 200, F_ITALIC, 22, 40, LEFT, 0, s);
    T(u, 276, FOOT, 200, F_ITALIC, 22, 40, RIGHT, 0, "more");
    btn(u, 356, FOOT - 20, 180, 80, A_MORE, 0);
}
static void upper(char *d, size_t n, const char *s) {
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
static const char *fit(Ui *u, Face f, float size, float track, const char *s, float max) {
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
static void edges(Ui *u, float read) {
    int l = (int)(10 * read + .5f);
    if (l < 1) l = 1;
    if (l > 10) l = 10;
    for (int i = 0; i < l; i++) box(u, 3 + i * 4, 14, 1, 696, SOFT);
    for (int i = 0; i < 10 - l; i++) box(u, 532 - i * 4, 14, 1, 696, SOFT);
}
static const char *number_word(int n) {
    static const char *w[] = {"no", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine",
                              "ten", "eleven", "twelve"};
    static char buf[4][16];
    static int k;
    if (n >= 0 && n <= 12) return w[n];
    snprintf(buf[k = (k + 1) % 4], 16, "%d", n);
    return buf[k];
}

/* ---------------- the open book ---------------- */
static LBook *current(Ui *u) { return u->cur >= 0 ? &u->lib.books.d[u->cur] : NULL; }

/* "CHAPTER 42. The Whiteness of the Whale" -> "42", "The Whiteness of the Whale" */
static void split_title(const char *title, char *num, size_t nn, const char **rest) {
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
static int clamp_page(int *page, int pages);
static void turning(Ui *u, int page, int pages);
static const char *number_word(int n);
static int wrap(Ui *u, const char *s, Face f, float size, float track, float max, char lines[][200], int most);
static void load_layout(Ui *u, int chapter) {
    if (u->lay_chapter == chapter) return;
    layout_free(&u->lay);
    layout_chapter(&u->book->chapters.d[chapter], &u->style, &u->lay);
    u->lay_chapter = chapter;
    counted(u, chapter, u->lay.pages.n);
}
static int total_pages(Ui *u) {
    int n = 0;
    for (int i = 0; i < u->chapter_pages.n; i++) n += u->chapter_pages.d[i];
    return n;
}
static int global_page(Ui *u) {
    int n = 0;
    for (int i = 0; i < u->lay_chapter; i++) n += u->chapter_pages.d[i];
    return n + u->page + 1;
}
static float fraction(Ui *u) { int t = total_pages(u); return t ? (float)global_page(u) / t : 0; }

static int plain(const char *s, int start, int len, char *out, int max) {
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

static void remember(Ui *u) {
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
static void clock_page(Ui *u, bool count_words) {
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
static void finish_count(Ui *u) { while (ui_counting(u)) ui_count_step(u); }
#define BIG_BOOK 1000000     /* bytes of text: past this, opening is a wait worth mentioning */
static bool long_book(Ui *u, int index) {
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
static bool open_book(Ui *u, int index) {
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
static Refresh turn(Ui *u, int dir) {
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

static void find_passages(Ui *u) {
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

/* ---------------- reading screens ---------------- */
/* Unpacked, a picture takes several bytes a pixel. */
static bool picture_fits(Ui *u, int pic) {
    const Picture *p = &u->book->chapters.d[u->lay_chapter].pics.d[pic];
    long spare = u->cfg.memory ? u->cfg.memory() : 0, pixels = (long)p->w * p->h;
    return pixels <= (24L << 20) && (spare <= 0 || pixels * 6 < spare);
}
static char *picture_data(Ui *u, int pic, size_t *len) {
    Zip *z = zip_open(u->lib.books.d[u->cur].path);
    char *data = z ? zip_read(z, u->book->chapters.d[u->lay_chapter].pics.d[pic].name, len) : NULL;
    zip_close(z);
    return data;
}
/* One line of runs, in device pixels, its middle set in a line h tall. */
static void draw_line(Ui *u, char *const *paras, const Run *runs, Line ln, int px, float x, float y, int h) {
    float asc = text_ascent(F_REGULAR, px), desc = text_descent(F_REGULAR, px);
    float base = y + (h - asc - desc) / 2 + asc;
    for (int k = ln.first; k < ln.first + ln.count; k++) {
        Run r = runs[k];
        const char *p = paras[r.para] + r.start;
        char tmp[256];
        int len = r.len;
        if (r.hyphen && len < 254) { memcpy(tmp, p, len); tmp[len++] = '-'; p = tmp; }
        if (r.note >= 0) text_draw(u->c, F_REGULAR, u->style.note_px, x + r.x + 1, base - px * .36f, p, len, 0, INK);
        else text_draw(u->c, r.italic ? F_ITALIC : F_REGULAR, px, x + r.x, base, p, len, 0, INK);
    }
}
static void draw_runs(Ui *u, int first_line, int count, float top) {
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    float y = top * u->s;
    for (int i = 0; i < count; i++) {
        Line ln = u->lay.lines.d[first_line + i];
        if (ln.pic >= 0) {
            size_t len;
            char *data = picture_data(u, ln.pic, &len);
            int x = (int)(60 * u->s) + (u->style.width - ln.pic_w) / 2, at = (int)y + (ln.h - ln.pic_h) / 2;
            /* a caption takes the lower margin, so the picture sits against the upper one */
            if (!picture_fits(u, ln.pic)) T(u, 60, (at + ln.pic_h / 2) / u->s - 15, 416, F_ITALIC, 20, 30, CENTER, 0, "A picture too large to show.");
            else if (data) image_draw(u->c, data, len, x, at, ln.pic_w, ln.pic_h);
            free(data);
            /* the middle of it opens it; the sides still turn the page */
            float t = at / u->s, h = ln.pic_h / u->s;
            if (t < 90) h -= 90 - t, t = 90;
            if (h > 0) btn(u, 134, t, 268, h, A_PLATE, ln.pic);
        } else draw_line(u, ch->paras.d, u->lay.runs.d, ln, ln.small ? u->style.note_px : u->style.px, 60 * u->s, y,
                         ln.small ? u->style.note_line_h : u->style.line_h);
        y += ln.h;
    }
}
/* The page's notes, at its foot, under a short rule. */
static void draw_foot(Ui *u, Page pg) {
    if (!pg.notes) return;
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    int px = u->style.note_px, lh = u->style.note_line_h;
    float left = 60 * u->s, top = 668 * u->s - pg.foot, y = top + lh;
    bool cut = false;
    int unshown = 0;
    box(u, 60, (top + lh / 2) / u->s, 60, 1, INK);
    for (int i = pg.note; i < pg.note + pg.notes; i++) {
        const NoteLay *nl = &u->lay.notes.d[i];
        const Note *nt = &ch->notes.d[i];
        if (!nl->shown) { unshown++; continue; }
        float asc = text_ascent(F_REGULAR, px), desc = text_descent(F_REGULAR, px);
        text_draw(u->c, F_REGULAR, px * 4 / 5, left, y + (lh - asc - desc) / 2 + asc - px * .3f, nt->mark, strlen(nt->mark), 0, INK);
        for (int k = 0; k < nl->shown; k++, y += lh) {
            Line ln = nl->lines.d[k];
            bool last = k == nl->shown - 1 && nl->shown < nl->lines.n;
            if (!last) { draw_line(u, nt->paras.d, nl->runs.d, ln, px, left, y, lh); continue; }
            /* room made for the invitation, straight after the last word that stays */
            const char *on = "\xE2\x80\xA6 read on";
            float room = u->style.width - text_width(F_ITALIC, px, on, strlen(on), 0) - px / 3, end = 0;
            int keep = 0;
            while (keep < ln.count && nl->runs.d[ln.first + keep].x + nl->runs.d[ln.first + keep].w <= room)
                end = nl->runs.d[ln.first + keep].x + nl->runs.d[ln.first + keep].w, keep++;
            ln.count = keep;
            draw_line(u, nt->paras.d, nl->runs.d, ln, px, left, y, lh);
            text_draw(u->c, F_ITALIC, px, left + end + (keep ? px / 4 : 0), y + (lh - asc - desc) / 2 + asc, on, strlen(on), 0, INK);
            cut = true;
        }
        y += lh / 4;
    }
    if (unshown) {
        char more[64];
        snprintf(more, sizeof more, "and %s more \xE2\x80\xA6 read on", number_word(unshown));
        T(u, 60, (y - lh / 4) / u->s, 416, F_ITALIC, px / u->s, lh / u->s, LEFT, 0, more);
        cut = true;
    }
    if (cut) btn(u, 40, top / u->s, 456, 676 - top / u->s, A_NOTES, 0);
}
/* A picture by itself, as large as the page allows. */
static void draw_plate(Ui *u) {
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    const Picture *pic = &ch->pics.d[u->plate];
    const char *cap = ch->paras.d[pic->para] + 1;
    float w = 512, h = w * pic->h / pic->w, most = *cap ? 620 : 690;
    if (h > most) { w = w * most / h; h = most; }
    float y = (*cap ? 340 : 362) - h / 2;
    size_t len;
    char *data = picture_data(u, u->plate, &len);
    if (data && picture_fits(u, u->plate)) image_draw(u->c, data, len, (int)((268 - w / 2) * u->s), (int)(y * u->s), (int)(w * u->s), (int)(h * u->s));
    free(data);
    if (*cap) {
        char lines[3][200], plain[600];
        int n = 0;
        for (const char *p = cap; *p && n < 599; p++) if ((unsigned char)*p > PARA_MARKS) plain[n++] = *p;
        plain[n] = 0;
        int k = wrap(u, plain, F_ITALIC, 19, 0, 440, lines, 2);
        for (int i = 0; i < k; i++) T(u, 40, y + h + 14 + i * 27, 456, F_ITALIC, 19, 27, CENTER, 0, lines[i]);
    }
    btn(u, 0, 0, 536, 724, A_BACK, 0);
}
/* All of this page's notes, whole, set for reading; as many leaves as they need. */
static void draw_leaf(Ui *u) {
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    Page pg = u->lay.pages.d[u->page];
    int px = u->style.px * 18 / 19, lh = u->style.line_h * 26 / 28;
    float left = 60 * u->s, bottom = 640 * u->s, y = 48 * u->s;
    int leaf = 0, leaves = 1;
    Style st = u->style;
    st.px = px; st.line_h = lh; st.indent = u->style.indent * 18 / 19;
    for (int pass = 0; pass < 2; pass++) {             /* count the leaves, then draw one */
        y = 48 * u->s; leaf = 0;
        for (int i = pg.note; i < pg.note + pg.notes; i++) {
            const Note *nt = &ch->notes.d[i];
            Chapter c = {0};
            c.paras.d = nt->paras.d; c.paras.n = nt->paras.n;
            /* the same breaking as the page, at the leaf's size */
            Layout one;
            Style broad = st;
            broad.lines = broad.first_lines = 10000;
            layout_note(&c, nt->mark, &broad, &one);
            for (int k = 0; k < one.lines.n; k++) {
                if (y + lh > bottom) { leaf++; y = 48 * u->s; }
                if (pass && leaf == u->leaf) {
                    if (!k) text_draw(u->c, F_REGULAR, px * 4 / 5, left, y + lh * .55f, nt->mark, strlen(nt->mark), 0, INK);
                    draw_line(u, nt->paras.d, one.runs.d, one.lines.d[k], px, left, y, lh);
                }
                y += lh;
            }
            y += lh / 2;
            layout_free(&one);
        }
        if (!pass) { leaves = leaf + 1; clamp_page(&u->leaf, leaves); }
    }
    turning(u, u->leaf, leaves);
    char back[48];
    snprintf(back, sizeof back, "back to page %d", global_page(u));
    T(u, 60, FOOT, 416, F_ITALIC, 22, 40, CENTER, 0, back);
    btn(u, 178, FOOT - 20, 180, 80, A_BACK, 0);
}
static float page_top(Ui *u) { return u->page || u->book->chapters.d[u->lay_chapter].cont ? 56 : 300; }

static void draw_page(Ui *u, bool folio) {
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    Page pg = u->lay.pages.d[u->page];
    if (!u->uncounted) edges(u, fraction(u));
    int battery = u->cfg.dev.battery();
    bool low = battery >= 0 && battery <= 15 && !u->cfg.dev.charging();
    if (folio)                                  /* the running head: the book, or a warning in its place */
        T(u, 60, 18, 416, F_ITALIC, 18, 0, CENTER, 0, low ? "Battery low. Time to charge."
          : fit(u, F_ITALIC, 18, 0, lib_shown(u->lib.books.d[u->cur].title), 416));
    if (!u->page && !ch->cont) {
        char num[16]; const char *name;
        split_title(ch->title, num, sizeof num, &name);
        if (num[0]) T(u, 0, 88, 536, F_REGULAR, 96, 100, CENTER, 0, num);
        float y = num[0] ? 200 : 150;
        /* wrap a long chapter title over two lines */
        if (*name && tw(u, F_ITALIC, 30, name, 0) > 440) {
            int n = strlen(name), cut = n / 2;
            while (cut > 0 && name[cut] != ' ') cut--;
            if (cut) {
                char *a = xstrndup(name, cut);
                T(u, 0, y, 536, F_ITALIC, 30, 0, CENTER, 0, fit(u, F_ITALIC, 30, 0, a, 440));
                T(u, 0, y + 38, 536, F_ITALIC, 30, 0, CENTER, 0, fit(u, F_ITALIC, 30, 0, name + cut + 1, 440));
                free(a);
            } else T(u, 0, y, 536, F_ITALIC, 30, 0, CENTER, 0, fit(u, F_ITALIC, 30, 0, name, 440));
        } else if (*name) T(u, 0, y, 536, F_ITALIC, 30, 0, CENTER, 0, name);
        if (u->lay.drop[0]) {                           /* baseline sits on the third line */
            int px = u->style.px;
            float asc = text_ascent(F_REGULAR, px), desc = text_descent(F_REGULAR, px);
            float base = 300 * u->s + 2 * u->style.line_h + (u->style.line_h - asc - desc) / 2 + asc;
            text_draw(u->c, F_REGULAR, u->style.drop_px, 60 * u->s, base, u->lay.drop, strlen(u->lay.drop), 0, INK);
        }
    }
    draw_runs(u, pg.first, pg.count, page_top(u));
    draw_foot(u, pg);
    bool brief = ch->paras.n <= 2 && u->lay.pages.n <= 2;   /* an epigraph or part opener */
    bool goes_on = u->lay_chapter + 1 < u->book->chapters.n && u->book->chapters.d[u->lay_chapter + 1].cont;
    if (u->page == u->lay.pages.n - 1 && !brief && !goes_on) {      /* chapter end */
        float used = pg.used / u->s;
        float y = pg.count ? page_top(u) + used + 30 : 320;
        T(u, 0, y, 536, F_REGULAR, 40, 0, CENTER, 0, "\xE2\x9D\xA6");
        char a[96], b[96];
        int mins = (int)(u->chapter_seconds / 60 + .5);
        if (mins < 1) snprintf(a, sizeof a, "You have reached the end of this chapter.");
        else snprintf(a, sizeof a, "You read this chapter in %d minute%s.", mins, mins == 1 ? "" : "s");
        b[0] = 0;
        if (u->lay_chapter + 1 < u->book->chapters.n) {
            const Chapter *nx = &u->book->chapters.d[u->lay_chapter + 1];
            int words = 0;
            for (int i = 0; i < nx->paras.n; i++) {
                words++;
                for (const char *p = nx->paras.d[i]; *p; p++) if (*p == ' ') words++;
            }
            int m = (words + lib_wpm(&u->lib) / 2) / lib_wpm(&u->lib);
            if (m < 1) m = 1;
            snprintf(b, sizeof b, "The next is %s%d minute%s.", m <= 5 ? "short: about " : "about ", m, m == 1 ? "" : "s");
        }
        T(u, 0, y + 68, 536, F_ITALIC, 22, 30, CENTER, 0, a);
        T(u, 0, y + 98, 536, F_ITALIC, 22, 30, CENTER, 0, b);
    }
    if (folio && !u->uncounted) {
        char n[16];
        snprintf(n, sizeof n, "%d", global_page(u));
        T(u, 60, 676, 416, F_REGULAR, 17, 0, CENTER, 0, n);
    }
}
static void draw_menu(Ui *u) {
    draw_page(u, false);
    box(u, 60, 14, 416, 36, 255);
    way(u, LEFT, "LIBRARY", A_HOME, 0);
    way(u, CENTER, "CONTENTS", A_CONTENTS, 0);
    way(u, RIGHT, "DEVICE", A_DEVICE, 0);
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    int words = 0;
    for (int i = u->page + 1; i < u->lay.pages.n; i++) words += u->lay.pages.d[i].words;
    words += u->lay.pages.d[u->page].words / 2;
    int m = (words + lib_wpm(&u->lib) - 1) / lib_wpm(&u->lib);
    char num[16], s[320]; const char *name;
    split_title(ch->title, num, sizeof num, &name);
    if (m < 1) m = 1;
    snprintf(s, sizeof s, "%s%s%d minute%s left", fit(u, F_ITALIC, 22, 0, name, 280), *name ? " \xC2\xB7 " : "",
             m, m == 1 ? "" : "s");
    box(u, 60, 674, 416, 44, 255);
    T(u, 0, 682, 536, F_ITALIC, 22, 0, CENTER, 0, s);
    btn(u, 0, 90, 536, 560, A_MENU_HIDE, 0);
}
/* Where a contents title must break to fit two lines; 0 if it fits on one. */
static int title_break(Ui *u, const char *name, float max) {
    if (tw(u, F_REGULAR, 24, name, 0) <= max) return 0;
    char tmp[256];
    int best = 0;
    for (int i = 1; name[i] && i < 250; i++)
        if (name[i] == ' ') {
            memcpy(tmp, name, i); tmp[i] = 0;
            if (tw(u, F_REGULAR, 24, tmp, 0) > max) break;
            best = i;
        }
    return best;
}
/* "Book One: The History of a Family" -> "Book One" over "The History of a Family" */
static const char *split_part(const char *title, char *label, size_t n) {
    static const char *kinds[] = {"part ", "book ", "volume "};
    label[0] = 0;
    for (int k = 0; k < 3; k++) {
        size_t len = strlen(kinds[k]);
        if (strncasecmp(title, kinds[k], len)) continue;
        const char *end = title + len;
        while (*end && !strchr(" .:,", *end) && strncmp(end, "\xE2\x80", 2)) end++;
        const char *rest = end;
        for (;;) {
            if (*rest && strchr(" .:,-", *rest)) rest++;
            else if (!strncmp(rest, "\xE2\x80\x94", 3) || !strncmp(rest, "\xE2\x80\x93", 3)) rest += 3;
            else break;
        }
        if (!*rest || (size_t)(end - title) >= n) break;
        snprintf(label, n, "%.*s", (int)(end - title), title);
        return rest;
    }
    return title;
}
/* One line of the Contents: a part's heading, or a chapter. */
typedef struct { int chapter, part; bool heading; } TocRow;
typedef VEC(TocRow) TocRows;
/* Parts are headings over their chapters, all of them laid open. */
static void contents_entries(Ui *u, TocRows *out) {
    const Book *b = u->book;
    for (int i = 0; i < b->chapters.n; i++) {
        const Chapter *c = &b->chapters.d[i];
        if (!c->part) { TocRow e = {i, 0, false}; PUSH(*out, e); continue; }
        if (!i || b->chapters.d[i - 1].part != c->part) {
            TocRow e = {i, c->part, true};
            PUSH(*out, e);
        }
        if (!c->opens && !c->cont) { TocRow e = {i, c->part, false}; PUSH(*out, e); }
    }
}
/* A chapter's name, split over two lines if it must be. */
static const char *entry_name(Ui *u, int i, char *num, size_t nn, char *label, size_t ln) {
    const char *name;
    split_title(u->book->chapters.d[i].title, num, nn, &name);
    if (!*name) {                     /* "Chapter I" with nothing after it */
        if (num[0]) snprintf(label, ln, "Chapter %s", num);
        else snprintf(label, ln, "Part %s", number_word(i + 1));
        name = label;
    }
    return name;
}
#define CONTENTS_TOP 74
#define LEAF 492                 /* your place is marked in the margin, past the page number */
#define CONTENTS_END 640
/* A book with parts sets what stands outside them as large as their headings. */
static float entry_height(Ui *u, const TocRow *e, bool follows_chapter) {
    char num[16], label[64];
    if (e->heading) {
        split_part(u->book->parts.d[e->part - 1], label, sizeof label);
        return (label[0] ? 66 : 50) + (follows_chapter ? 16 : 0);
    }
    if (!e->part && u->book->parts.n) return 50 + (follows_chapter ? 16 : 0);
    return title_break(u, entry_name(u, e->chapter, num, sizeof num, label, sizeof label), e->part ? 306 : 324) ? 68 : 40;
}
static void page_number(Ui *u, int chapter, float y, Face f) {
    int start = 0;
    for (int i = 0; i < chapter; i++) start += u->chapter_pages.d[i];
    char pg[16];
    snprintf(pg, sizeof pg, "%d", start + 1);
    T(u, 60, y, 416, f, 18, 30, RIGHT, 0, pg);
}
static void draw_contents(Ui *u) {
    int head = u->lay_chapter;                       /* the piece being read belongs to its first */
    while (head > 0 && u->book->chapters.d[head].cont) head--;
    way(u, LEFT, "BACK", A_BACK, 0);
    way(u, CENTER, "CONTENTS", A_BACK, 0);
    TocRows all = {0};
    contents_entries(u, &all);
    /* cut into pages by height; open on the one that holds your place */
    VEC(int) first = {0};
    int mine = -1;
    float y = CONTENTS_TOP;
    for (int k = 0; k < all.n; k++) {
        TocRow *e = &all.d[k];
        bool after = k && !all.d[k - 1].heading && all.d[k - 1].part;
        float h = entry_height(u, e, after);
        /* a heading takes its first chapter with it */
        float keep = e->heading && k + 1 < all.n && !all.d[k + 1].heading ? entry_height(u, &all.d[k + 1], false) : 0;
        if (!first.n || y + h + keep > CONTENTS_END) { PUSH(first, k); y = CONTENTS_TOP; h = entry_height(u, e, false); }
        y += h;
        const Chapter *cur = &u->book->chapters.d[u->lay_chapter];
        if (e->heading ? cur->opens && cur->part == e->part : e->chapter == head) mine = first.n - 1;
    }
    if (u->contents_find && mine >= 0) u->contents_page = mine;
    u->contents_find = false;
    int pages = u->contents_pages = first.n;
    if (u->contents_page >= pages) u->contents_page = pages - 1;
    if (u->contents_page < 0) u->contents_page = 0;

    y = CONTENTS_TOP;
    int from = pages ? first.d[u->contents_page] : 0, to = u->contents_page + 1 < pages ? first.d[u->contents_page + 1] : all.n;
    for (int k = from; k < to; k++) {
        TocRow *e = &all.d[k];
        bool after = k > from && !all.d[k - 1].heading && all.d[k - 1].part;
        float h = entry_height(u, e, after), top = y;
        if (e->heading || (!e->part && u->book->parts.n)) {
            if (after) y += 16;
            char label[64], num[16], other[64];
            const char *name = e->heading ? split_part(u->book->parts.d[e->part - 1], label, sizeof label)
                                          : entry_name(u, e->chapter, num, sizeof num, other, sizeof other);
            if (!e->heading) label[0] = 0;
            const Chapter *cur = &u->book->chapters.d[u->lay_chapter];
            bool here = e->heading ? cur->opens && cur->part == e->part
                                   : e->chapter == head;
            Face f = here ? F_ITALIC : F_REGULAR;
            if (label[0]) { T(u, 60, y, 370, F_ITALIC, 17, 22, LEFT, 0, label); y += 20; }
            T(u, 60, y, 370, f, 30, 40, LEFT, 0, fit(u, f, 30, 0, name, 360));
            if (here) T(u, LEAF, y + 6, 30, F_REGULAR, 20, 30, LEFT, 0, "\xE2\x9D\xA6");
            page_number(u, e->chapter, y + 6, f);
            btn(u, 40, top, 456, h, A_CHAPTER, e->chapter);
        } else {
            char num[16], label[64], line[256];
            const char *name = entry_name(u, e->chapter, num, sizeof num, label, sizeof label);
            float x = e->part ? 108 : 90, room = e->part ? 306 : 324;
            bool here = e->chapter == head;
            Face f = here ? F_ITALIC : F_REGULAR;
            T(u, x - 30, y + 3, 30, f, 18, 30, LEFT, 0, num);
            int cut = title_break(u, name, room);
            float at = y;
            if (cut) {
                snprintf(line, sizeof line, "%.*s", cut, name);
                T(u, x, at, room + 20, f, 23, 28, LEFT, 0, line);
                at += 28; name += cut + 1;
            }
            T(u, x, at, room, f, 23, 32, LEFT, 0, fit(u, f, 23, 0, name, room));
            if (here) T(u, LEAF, y + 2, 30, F_REGULAR, 19, 30, LEFT, 0, "\xE2\x9D\xA6");
            page_number(u, e->chapter, y + 2, f);
            btn(u, 40, top - 4, 456, h, A_CHAPTER, e->chapter);
        }
        y = top + h;
    }
    free(all.d);
    free(first.d);
    deed(u, "search", A_SEARCH_BOOK, 0);
    turning(u, u->contents_page, pages);
}
#define TRACK_X 122          /* the brightness line, between its two words */
#define TRACK_W 278
#define TRACK_Y (FOOT + 22)
/* The Kindle answers in blocks headed "Hash Index: n", one "name = value" to a line.
   A name seen twice (two bands) is listed once. */
static int wifi_add(Network *out, int n, int max, const Network *w) {
    if (!w->ssid[0]) return n;
    int i = 0;
    while (i < n && strcmp(out[i].ssid, w->ssid)) i++;
    if (i < n) out[i].known |= w->known;
    else if (n < max) out[n++] = *w;
    return n;
}
int wifi_parse(const char *text, Network *out, int max) {
    int n = 0;
    Network w = {0};
    for (const char *p = text; *p; ) {
        size_t len = strcspn(p, "\n");
        const char *end = p + len, *s = p;
        p = *end ? end + 1 : end;
        while (s < end && isspace((unsigned char)*s)) s++;
        while (end > s && isspace((unsigned char)end[-1])) end--;
        if (end - s >= 11 && !strncmp(s, "Hash Index:", 11)) { n = wifi_add(out, n, max, &w); memset(&w, 0, sizeof w); continue; }
        const char *eq = memchr(s, '=', (size_t)(end - s));
        if (!eq) continue;
        const char *k = eq, *v = eq + 1;
        while (k > s && k[-1] == ' ') k--;
        while (v < end && *v == ' ') v++;
        if (end - v >= 2 && *v == '"' && end[-1] == '"') { v++; end--; }   /* a name may hold quotes of its own */
        int kl = (int)(k - s), vl = (int)(end - v);
#define IS(name) (kl == (int)strlen(name) && !strncmp(s, name, (size_t)kl))
        if (IS("essid")) snprintf(w.ssid, sizeof w.ssid, "%.*s", vl, v);
        else if (IS("known")) w.known = vl == 3 && !strncmp(v, "yes", 3);
        else if (IS("secured") && vl == 3 && !strncmp(v, "yes", 3)) w.secured = true;
        else if (IS("key_mgmt") && (memmem(v, (size_t)vl, "WPA", 3) || memmem(v, (size_t)vl, "WEP", 3))) w.secured = true;
#undef IS
    }
    return wifi_add(out, n, max, &w);
}
bool ui_busy(const Ui *u) { return u->work != 0; }
Refresh ui_work(Ui *u) {
    Device *d = &u->cfg.dev;
    int job = u->work;
    u->work = 0;
    if (!job) return R_NONE;
    if (job == 3) { u->loading = true; open_book(u, u->opening); u->loading = false; return R_FULL; }   /* if it will not open, the page returns */
    if (job == 2) {
        u->refused = !d->join || !d->join(u->nets[u->net].ssid, u->nets[u->net].known ? NULL : u->pass);
        memset(u->pass, 0, sizeof u->pass);
    }
    u->nnets = d->networks ? d->networks(u->nets, 12) : 0;
    return R_PAGE;
}
/* One switch for the radio: off here is the Kindle's airplane mode. */
static void draw_wifi(Ui *u) {
    way(u, LEFT, "BACK", A_DEVICE, 1);
    T(u, 60, 96, 416, F_REGULAR, 40, 50, LEFT, 0, "Wi-Fi");
    bool air = u->cfg.dev.airplane();
    const char *word[2] = {"on", "off"};
    for (int i = 0; i < 2; i++) {
        float x = 370 + i * 54;
        float ww = T(u, x, 105, 52, F_REGULAR, 24, 32, CENTER, 0, word[i]);
        if ((i == 0) == !air) box(u, x + (52 - ww) / 2, 137, ww, 3, INK);
        btn(u, x, 93, 54, 58, A_RADIO, i == 0);
    }
    const char *says = air ? "Off. The world may wait." : u->work == 2 ? "Joining." : u->work ? "Looking for networks."
        : u->refused ? "It would not let us in. Try again." : !u->nnets ? "No network in reach." : NULL;
    if (says) T(u, 60, 154, 416, F_ITALIC, 22, 30, LEFT, 0, says);
    for (int i = 0; !air && !u->work && i < u->nnets && i < 7; i++) {
        float y = 204 + i * 56;
        Network *w = &u->nets[i];
        float wide = w->current ? 320 : 416;
        T(u, 60, y, wide, F_REGULAR, 26, 44, LEFT, 0, fit(u, F_REGULAR, 26, 0, w->ssid, wide));
        if (w->current) T(u, 376, y, 100, F_ITALIC, 22, 44, RIGHT, 0, "joined");
        else btn(u, 50, y - 6, 436, 56, A_NETWORK, i);
    }
    if (!air && !u->work) {
        deed(u, "Look again", A_LOOK, 0);
    }
}
static const char *const PASS_KEYS[3][3] = {
    {"qwertyuiop", "asdfghjkl", "zxcvbnm"},
    {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"},
    {"1234567890", "-_.@#$%&*!?", "+=/:;,()'\""},
};
static void draw_join(Ui *u) {
    way(u, LEFT, "BACK", A_WIFI, 0);
    T(u, 56, 96, 424, F_REGULAR, 34, 42, LEFT, 0, fit(u, F_REGULAR, 34, 0, u->nets[u->net].ssid, 424));
    T(u, 56, 150, 424, F_ITALIC, 22, 30, LEFT, 0, "Its password, please.");
    /* shown as typed: there is no other way to check it on this screen */
    const char *p = u->pass;
    while (*p && tw(u, F_REGULAR, 32, p, 0) > 414) p++;
    float w = *p ? T(u, 56, 216, 424, F_REGULAR, 32, 44, LEFT, 0, p) : 0;
    box(u, 56 + w + 4, 222, 2, 32, INK);
    box(u, 56, 270, 424, 1, INK);
    for (int r = 0; r < 3; r++) {
        const char *keys = PASS_KEYS[u->layer][r];
        int n = (int)strlen(keys);
        float kw = n > 10 ? 47 : 52, left = (536 - n * kw) / 2, y = 470 + r * 62;
        for (int i = 0; i < n; i++) {
            char k[2] = {keys[i], 0};
            T(u, left + i * kw, y, kw, F_REGULAR, 30, 62, CENTER, 0, k);
            btn(u, left + i * kw, y, kw, 62, A_TYPE, (unsigned char)k[0]);
        }
    }
    T(u, 56, 668, 90, F_ITALIC, 22, 40, LEFT, 0, u->layer == 1 ? "abc" : "ABC");
    btn(u, 30, 664, 110, 50, A_LAYER, u->layer == 1 ? 0 : 1);
    T(u, 150, 668, 90, F_ITALIC, 22, 40, CENTER, 0, u->layer == 2 ? "abc" : "123");
    btn(u, 150, 664, 90, 50, A_LAYER, u->layer == 2 ? 0 : 2);
    T(u, 250, 668, 90, F_REGULAR, 22, 40, CENTER, 0, "space");
    btn(u, 250, 664, 90, 50, A_TYPE, ' ');
    T(u, 344, 668, 70, F_REGULAR, 22, 40, CENTER, 0, "delete");
    btn(u, 344, 664, 80, 50, A_ERASE, 0);
    float jw = T(u, 420, 666, 60, F_REGULAR, 28, 40, RIGHT, 0, "Join");
    box(u, 480 - jw, 704, jw, 2, INK);
    btn(u, 426, 664, 90, 50, A_JOIN, 0);
}

static void begin_again(Ui *u);
bool ui_sync_screen(const Ui *u) { return u->screen == S_SYNC || (u->screen == S_SLEEP && u->back == S_SYNC); }
bool ui_syncing(const Ui *u) { return !u->air && (u->sync_on || ui_sync_screen(u)); }
bool ui_sync_always(const Ui *u) { return u->sync_on; }
static void set_sync(Ui *u, bool on) {
    char path[1200];
    snprintf(path, sizeof path, "%s/sync-on", u->cfg.data_dir);
    if (on) { FILE *f = fopen(path, "w"); if (f) fclose(f); }
    else remove(path);
    u->sync_on = on; u->sync_met = u->sync_over = false;
}
Refresh ui_sync_line(Ui *u, const char *line) {
    if (!strncmp(line, "code ", 5)) snprintf(u->sync_code, sizeof u->sync_code, "%.6s", line + 5);
    else if (!strncmp(line, "address ", 8)) snprintf(u->sync_address, sizeof u->sync_address, "%.39s", line + 8);
    else if (!strcmp(line, "connected")) {
        u->sync_met = true;
    } else if (!strcmp(line, "changed")) { u->stale = true; u->settled = false; }
    else if (!strcmp(line, "settled") && u->stale) {
        u->settled = true;                          /* a book is never interrupted: it waits for the library */
        if (u->screen == S_SYNC || u->screen == S_HOME || u->screen == S_ALL) begin_again(u);
    } else if (!strcmp(line, "closed")) u->sync_over = true;
    return u->screen == S_SYNC ? R_PAGE : R_NONE;
}
static void draw_sync(Ui *u) {
    way(u, LEFT, "BACK", A_SYNC_DONE, 0);
    T(u, 60, 96, 416, F_REGULAR, 40, 50, LEFT, 0, "Sync");
    bool off = u->air;
    const char *says = off ? "Wi-Fi is off." : u->sync_over ? "Closed. Come back to open it again."
        : u->arrived && !u->sync_met ? "What your computer brought is in."
        : u->sync_on ? "On. Your computer may come in at any time."
        : u->sync_met ? "Your computer is here." : "Waiting for your computer.";
    T(u, 60, 154, 416, F_ITALIC, 22, 30, LEFT, 0, says);
    if (!off && !u->sync_over && *u->sync_code) {
        T(u, 60, 260, 416, F_ITALIC, 20, 26, LEFT, 0, "The code, if it asks:");
        T(u, 60, 300, 416, F_REGULAR, 58, 72, LEFT, .14f, u->sync_code);
        char at[64];
        snprintf(at, sizeof at, *u->sync_address ? "at %s" : "No network yet. Join one under Wi-Fi.", u->sync_address);
        T(u, 60, 390, 416, F_ITALIC, 20, 26, LEFT, 0, at);
    }
    deed(u, "Done", A_SYNC_DONE, 0);
}
bool ui_update_wanted(Ui *u) {
    if (u->updating != 1) return false;
    u->updating = 2;
    return true;
}
void ui_update_line(Ui *u, const char *line) {
    if (!strcmp(line, "Installing.")) u->installing = true;
    if (u->nupdate == 6) { memmove(u->update_lines, u->update_lines[1], sizeof u->update_lines[0] * 5); u->nupdate--; }
    snprintf(u->update_lines[u->nupdate++], 128, "%s", line);
}
bool ui_update_cancelled(const Ui *u) { return u->cancel; }
void ui_update_done(Ui *u, bool installed) {
    if (u->cancel && !installed) ui_update_line(u, "Stopped. Nothing has changed.");
    u->updating = installed ? 4 : 3;
}
bool ui_restart(const Ui *u) { return u->restart; }
static int wrap(Ui *u, const char *s, Face f, float size, float track, float max, char lines[][200], int most);
static void draw_title(Ui *u) {
    LBook *b = current(u);
    char lines[3][200], pages[32];
    int k = wrap(u, lib_shown(b->title), F_REGULAR, 40, 0, 416, lines, 3), n = total_pages(u);
    if (k > 3) k = 3;
    float y = 280 - k * 25;
    way(u, LEFT, "BACK", A_BACK, 0);
    for (int i = 0; i < k; i++, y += 50)
        T(u, 60, y, 416, F_REGULAR, 40, 50, CENTER, 0, fit(u, F_REGULAR, 40, 0, lines[i], 416));
    T(u, 60, y + 14, 416, F_ITALIC, 24, 32, CENTER, 0, fit(u, F_ITALIC, 24, 0, b->by, 416));
    snprintf(pages, sizeof pages, n == 1 ? "1 page" : "%d pages", n);
    T(u, 60, y + 62, 416, F_REGULAR, 20, 28, CENTER, 0, pages);
    /* plain type, close under what it opens */
    T(u, 60, y + 132, 416, F_REGULAR, 32, 44, CENTER, 0, "Open");
    btn(u, 178, y + 112, 180, 84, A_BEGIN, 0);
}
static void draw_heavy(Ui *u) {
    char lines[3][200];
    int k = wrap(u, lib_shown(u->lib.books.d[u->heavy].title), F_REGULAR, 30, 0, 416, lines, 3);
    way(u, LEFT, "BACK", A_BACK, 0);
    for (int i = 0; i < k && i < 2; i++) T(u, 60, 210 + i * 40, 416, F_REGULAR, 30, 40, CENTER, 0, lines[i]);
    T(u, 60, 320, 416, F_ITALIC, 22, 32, CENTER, 0, "Too large for the memory there is to spare.");
    T(u, 60, 386, 416, F_REGULAR, 20, 30, CENTER, 0, "Restart and try once more. If it still will not fit,");
    T(u, 60, 416, 416, F_REGULAR, 20, 30, CENTER, 0, "divide the book in two on your computer.");
    deed(u, "Restart", A_RESTART, 0);
}
static void draw_opening(Ui *u) {
    char lines[3][200];
    int k = wrap(u, lib_shown(u->lib.books.d[u->opening].title), F_REGULAR, 30, 0, 416, lines, 3);
    if (k > 2) k = 2;
    for (int i = 0; i < k; i++)
        T(u, 60, 310 - k * 20 + i * 40, 416, F_REGULAR, 30, 40, CENTER, 0, fit(u, F_REGULAR, 30, 0, lines[i], 416));
    T(u, 60, 318 + k * 20, 416, F_ITALIC, 22, 30, CENTER, 0, "A long one. Give it a moment.");
    if (u->cfg.stop) deed(u, "Cancel", A_NONE, 0);
}
static void draw_update(Ui *u) {
    T(u, 60, 96, 416, F_REGULAR, 40, 50, LEFT, 0, "Update");
    for (int i = 0; i < u->nupdate; i++)
        T(u, 60, 200 + i * 44, 416, F_ITALIC, 24, 34, LEFT, 0, fit(u, F_ITALIC, 24, 0, u->update_lines[i], 416));
    if (u->updating < 3) {                          /* until it installs, you may think better of it */
        if (!u->installing && !u->cancel) deed(u, "Cancel", A_CANCEL, 0);
        return;
    }
    bool new = u->updating == 4;
    deed(u, new ? "Restart" : "Done", new ? A_RESTART : A_DEVICE, 1);
}
/* A sentence on the Device page. The underlined word is the switch, and the whole line takes the finger. */
static void sentence(Ui *u, float y, const char *lead, const char *word, Action a, int arg) {
    float x = 60 + T(u, 60, y, 416, F_REGULAR, 40, 56, LEFT, 0, lead) + 10;
    float w = T(u, x, y, 200, F_ITALIC, 40, 56, LEFT, 0, word);
    box(u, x, y + 55, w, 2, INK);
    T(u, x + w + 2, y, 20, F_REGULAR, 40, 56, LEFT, 0, ".");
    btn(u, 40, y - 6, 456, 70, a, arg);
}
#define COLOPHON 418         /* one paragraph: the hint, the version, the battery */
static void draw_device(Ui *u) {
    Device *d = &u->cfg.dev;
    way(u, LEFT, "BACK", A_BACK, 0);
    btn(u, 0, 0, 536, 120, A_BACK, 0);             /* or a tap anywhere along the top */
    /* the page says how things stand */
    sentence(u, 178, "The page is", u->dark ? "black" : "white", A_DARK, !u->dark);
    sentence(u, 250, "Wi-Fi is", d->airplane() ? "off" : "on", A_WIFI, 0);
    sentence(u, 322, "Sync is", u->sync_on && !d->airplane() ? "on" : "off", A_SYNC, 0);
    T(u, 60, COLOPHON, 416, F_ITALIC, 21, 30, LEFT, 0, "Hold Wi-Fi or Sync for more.");
    /* and ends, as a book does, with a colophon */
    char number[96];
    char *named = strchr(u->version, ' ');
    if (named) snprintf(number, sizeof number, "Version %.*s, \xE2\x80\x9C%s\xE2\x80\x9D.", (int)(named - u->version), u->version, named + 1);
    else snprintf(number, sizeof number, "Version %s.", u->version);
    const char *newer = "Look for a newer one";
    float y = COLOPHON + 30, x = 60 + T(u, 60, y, 416, F_ITALIC, 21, 30, LEFT, 0, number) + 6;
    if (x + tw(u, F_ITALIC, 21, newer, 0) > 470) { x = 60; y += 30; }
    float w = T(u, x, y, 300, F_ITALIC, 21, 30, LEFT, 0, newer);
    box(u, x, y + 27, w, 1, INK);
    T(u, x + w + 1, y, 12, F_ITALIC, 21, 30, LEFT, 0, ".");
    btn(u, 40, COLOPHON + 30, 456, y - COLOPHON + 8, A_UPDATE, 0);
    int battery = d->battery();
    if (battery >= 0) {
        char line[64];
        snprintf(line, sizeof line, d->charging() ? "Charging, at %d%%." : "%d%% of the battery remains.", battery > 100 ? 100 : battery);
        T(u, 60, y + 30, 416, F_ITALIC, 21, 30, LEFT, 0, line);
    }
    /* brightness at the foot, where a thumb already is; its two ends name it */
    float at = TRACK_X + TRACK_W * d->light() / 24.0f;
    box(u, TRACK_X, TRACK_Y, TRACK_W, 1, INK);
    box(u, TRACK_X, TRACK_Y - 1, at - TRACK_X, 3, INK);
    gfx_circle(u->c, (int)(at * u->s), (int)((TRACK_Y + .5f) * u->s), (int)(10 * u->s), INK);
    T(u, 60, FOOT, 60, F_ITALIC, 22, 40, LEFT, 0, "dim");
    T(u, 396, FOOT, 80, F_ITALIC, 22, 40, RIGHT, 0, "bright");
}

/* ---------------- dictionary ---------------- */
#define DICT_LINES 14                  /* to a page */
static const char *dict_body(const Ui *u) { return u->entry.text ? u->entry.text : "No definition was found."; }
/* Breaks the entry into lines, once, when it is opened: the longest run to thousands. Each word is
   measured by itself and the widths added up. Returns the page count. */
static int dict_break(Ui *u) {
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
static void draw_dict(Ui *u) {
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
static bool french(const Ui *u) {
    const Chapter *ch = &u->book->chapters.d[u->lay_chapter];
    int read = dict_french(ch->paras.d, ch->paras.n);
    return read >= 0 ? read : u->book->lang && !strncasecmp(u->book->lang, "fr", 2);
}
/* The word under a point on the reading page, without punctuation. */
static int word_at(Ui *u, int x, int y, char *out, int max) {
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
static void highlight(Ui *u, int from, int to) {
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

/* ---------------- library screens ---------------- */
static int cmp_recent(const void *a, const void *b) {
    const LBook *x = *(LBook *const *)a, *y = *(LBook *const *)b;
    return x->opened != y->opened ? (x->opened < y->opened ? 1 : -1) : strcasecmp(lib_shown(x->title), lib_shown(y->title));
}
static int cmp_title(const void *a, const void *b) {
    return strcasecmp(lib_shown((*(LBook *const *)a)->title), lib_shown((*(LBook *const *)b)->title));
}
static const char *surname(const char *s) { const char *p = strrchr(s, ' '); return p ? p + 1 : s; }
static int cmp_author(const void *a, const void *b) {
    const LBook *x = *(LBook *const *)a, *y = *(LBook *const *)b;
    int c = strcasecmp(surname(x->by), surname(y->by));
    if (!c) c = strcasecmp(x->by, y->by);
    return c ? c : strcasecmp(lib_shown(x->title), lib_shown(y->title));
}
/* The books on the device, sorted. Caller frees. */
static LBook **sorted(Ui *u, int (*cmp)(const void *, const void *), int *n) {
    LBook **v = xrealloc(NULL, (u->lib.books.n + 1) * sizeof *v);
    *n = 0;
    for (int i = 0; i < u->lib.books.n; i++) if (u->lib.books.d[i].present) v[(*n)++] = &u->lib.books.d[i];
    qsort(v, *n, sizeof *v, cmp);
    return v;
}
static int book_index(Ui *u, const LBook *b) { return (int)(b - u->lib.books.d); }

static const char *home_status(const LBook *b, long now) {
    static const char *w[] = {"unopened", "just begun", "a third read", "halfway", "nearly there",
                              "finished", "read twice", "set aside"};
    return w[lib_stage(b, now)];
}
/* Breaks a sentence into lines no wider than max; returns the count. */
static int wrap(Ui *u, const char *s, Face f, float size, float track, float max, char lines[][200], int most) {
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
static int title_lines(Ui *u, const char *s, Face f, float size, float max, char lines[][200], int most) {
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
static void home_foot(Ui *u) {
    float wa = tw(u, F_REGULAR, 19, "ALL BOOKS", .14f), ws = tw(u, F_REGULAR, 19, "SEARCH", .14f);
    float left = 268 - (wa + 44 + ws) / 2;
    T(u, left, FOOT, wa, F_REGULAR, 19, 40, LEFT, .14f, "ALL BOOKS");
    T(u, left + wa, FOOT, 44, F_REGULAR, 19, 40, CENTER, 0, "\xC2\xB7");
    T(u, left + wa + 44, FOOT, ws, F_REGULAR, 19, 40, LEFT, .14f, "SEARCH");
    btn(u, left - 16, 644, wa + 38, 70, A_ALL, 0);
    btn(u, left + wa + 22, 644, ws + 38, 70, A_SEARCH, 0);
}
/* The books in focus that are still on the shelf, in the order they were chosen. */
static int focused(Ui *u, const char **titles) {
    int k = 0;
    for (int f = 0; f < u->lib.n_focus; f++)
        for (int i = 0; i < u->lib.books.n; i++)
            if (!strcasecmp(u->lib.books.d[i].title, u->lib.focus[f])) { titles[k++] = u->lib.focus[f]; break; }
    return k;
}
static int in_focus(const char **titles, int n, const char *title) {
    for (int i = 0; i < n; i++)
        if (!strcasecmp(titles[i], title)) return i;
    return -1;
}
/* With books in focus the home page holds only those, the last read still first. */
static int keep_focused(Ui *u, LBook **v, int n) {
    bool used[4] = {false};                     /* two copies of one book take one place */
    int k = 0;
    for (int i = 0; i < n; i++)
        for (int f = 0; f < u->lib.n_focus; f++)
            if (!used[f] && !strcasecmp(v[i]->title, u->lib.focus[f])) { used[f] = true; v[k++] = v[i]; break; }
    return k ? k : n;
}
/* The two pages that have only something to say: a headline ending in italic, and one thing to do. */
static void statement(Ui *u, const char *a, const char *b, const char *c, const char *action, Action does) {
    T(u, 60, 92, 440, F_REGULAR, 68, 76, LEFT, 0, a);
    T(u, 60, 168, 440, F_REGULAR, 68, 76, LEFT, 0, b);
    T(u, 60, 244, 440, F_ITALIC, 68, 76, LEFT, 0, c);
    float w = T(u, 60, 512, 416, F_REGULAR, 32, 42, LEFT, 0, action);
    box(u, 60, 558, w, 2, INK);
    btn(u, 40, 494, 340, 94, does, 0);
}
static void draw_home(Ui *u) {
    long now = time(NULL);
    int n; LBook **v = sorted(u, cmp_recent, &n);
    if (!n) {
        statement(u, "There is", "nothing to", "read.", "Close the reader", A_CLOSE);
        T(u, 60, 364, 440, F_REGULAR, 25, 36, LEFT, 0, "Add books from your Mac");
        T(u, 60, 400, 440, F_REGULAR, 25, 36, LEFT, 0, "with Elegant Reader.");
        T(u, 60, 436, 440, F_ITALIC, 25, 36, LEFT, 0, "The shelf is being patient.");
        T(u, 60, 574, 440, F_ITALIC, 20, 28, LEFT, 0, "and open it again once they arrive.");
        free(v);
        return;
    }
    const char *chosen[4];
    if (!focused(u, chosen)) {
        statement(u, "Nothing yet", "has your", "attention.", "Choose a book", A_CHOOSE);
        T(u, 60, 376, 440, F_REGULAR, 25, 36, LEFT, 0, "Keep up to four books here.");
        T(u, 60, 412, 440, F_ITALIC, 25, 36, LEFT, 0, "The others will pretend not to mind.");
        home_foot(u);
        free(v);
        return;
    }
    n = keep_focused(u, v, n);
    bool focus = u->lib.n_focus && in_focus((const char **)u->lib.focus, u->lib.n_focus, v[0]->title) >= 0;
    LBook *b = v[0];
    char a[256];
    upper(a, sizeof a, b->by);
    T(u, 0, 44, 536, F_REGULAR, 19, 20, CENTER, .14f, fit(u, F_REGULAR, 19, .14f, a, 420));
    float size = 76;
    while (size > 40 && tw(u, F_REGULAR, size, lib_shown(b->title), 0) > 440) size -= 4;
    T(u, 0, 80, 536, F_REGULAR, size, 90, CENTER, 0, fit(u, F_REGULAR, size, 0, lib_shown(b->title), 440));
    T(u, 0, 186, 536, F_REGULAR, 24, 30, CENTER, 0, "\xE2\x9D\xA6");
    if (b->opened && *b->quote) {
        char q[300], lines[3][200];
        snprintf(q, sizeof q, "\xE2\x80\x9C%s\xE2\x80\x9D", b->quote);
        int k = wrap(u, q, F_ITALIC, 23, 0, 400, lines, 3);
        for (int i = 0; i < k; i++) T(u, 60, 232 + i * 36, 416, F_ITALIC, 23, 36, CENTER, 0, lines[i]);
        char s[200];
        if (focus) snprintf(s, sizeof s, "%s", fit(u, F_ITALIC, 22, 0, lib_line(&u->lib, b, now), 490));
        else {
            char at[40];
            lib_place(b, ", ", at, sizeof at);
            snprintf(s, sizeof s, "where you left off%s", at);
        }
        T(u, 0, 248 + k * 36 > 336 ? 248 + k * 36 : 336, 536, F_ITALIC, 22, 0, CENTER, 0, s);
    } else T(u, 60, 268, 416, F_ITALIC, 23, 36, CENTER, 0, lib_line(&u->lib, b, now));
    btn(u, 0, 60, 536, 320, A_OPEN, book_index(u, b));
    if (n > 1) box(u, 208, 404, 120, 1, INK);
    for (int i = 1; focus && i < n && i < 4; i++) {          /* each with its line, under its name */
        float y = 426 + (i - 1) * 72;
        T(u, 0, y, 536, F_REGULAR, 30, 38, CENTER, 0, fit(u, F_REGULAR, 30, 0, lib_shown(v[i]->title), 440));
        T(u, 0, y + 36, 536, F_ITALIC, 20, 26, CENTER, 0, fit(u, F_ITALIC, 20, 0, lib_line(&u->lib, v[i], now), 470));
        btn(u, 30, y - 3, 476, 70, A_OPEN, book_index(u, v[i]));
    }
    for (int i = 1; !focus && i < n && i < 4; i++) {
        float y = 440 + (i - 1) * 60;
        const char *st = home_status(v[i], now);
        T(u, 60, y, 416, F_REGULAR, 30, 0, LEFT, 0, fit(u, F_REGULAR, 30, 0, lib_shown(v[i]->title), 290));
        T(u, 60, y + 7, 416, F_ITALIC, 22, 0, RIGHT, 0, st);
        btn(u, 60, y - 8, 416, 56, A_OPEN, book_index(u, v[i]));
    }
    int held = focused(u, chosen);
    if (focus && held < 4 && u->lib.books.n > held) {       /* while a place is free */
        float y = 426 + (held - 1) * 72;
        float w = T(u, 0, y, 536, F_ITALIC, 22, 30, CENTER, 0, "add another");
        box(u, 268 - w / 2, y + 33, w, 1, INK);
        btn(u, 168, y - 8, 200, 56, A_CHOOSE, 0);
    }
    home_foot(u);
    free(v);
}
static void header(Ui *u) {
    bool back = u->choosing && u->screen != S_CHOOSE;   /* a search on the way to choosing */
    way(u, LEFT, back ? "BACK" : "LIBRARY", back ? A_CHOOSE : A_HOME, 0);
}
static void all_frame(Ui *u) {
    header(u);
    way(u, RIGHT, "SEARCH", A_SEARCH, 0);
    T(u, 0, 58, 536, F_REGULAR, 40, 50, CENTER, 0, "All books");
    static const struct { float x, w; const char *n; } tab[] = {
        {58, 100, "recent"}, {168, 100, "author"}, {278, 70, "title"}, {368, 110, "section"}};
    for (int i = 0; i < 4; i++) {
        float w = T(u, tab[i].x, 112, tab[i].w, F_REGULAR, 24, 44, CENTER, 0, tab[i].n);
        if ((int)u->view == i) box(u, tab[i].x + (tab[i].w - w) / 2, 148, w, 2, INK);
        btn(u, tab[i].x, 104, tab[i].w, 60, A_VIEW, i);
    }
}
/* The largest size, down to least, at which s fits; what still does not is cut by fit(). */
static float shrink(Ui *u, Face f, float size, float least, float track, const char *s, float max) {
    while (size > least && tw(u, f, size, s, track) > max) size--;
    return size;
}
static int clamp_page(int *page, int pages) {
    if (pages < 1) pages = 1;
    if (*page >= pages) *page = 0;              /* "more" from the last page starts over */
    if (*page < 0) *page = pages - 1;
    return pages;
}
/* Every list of books: the title, wrapped and never cut, and its author under it. A page holds
   as many as fit. `show` turns to the page with that book. Returns the number of pages. */
static int rows(Ui *u, LBook **v, int n, float top, float bottom, int *page, bool author,
                Action does, const char **held, int nheld, int show) {
    int *on = xrealloc(NULL, sizeof *on * (size_t)(n + 1)), pages = 0;
    float *tall = xrealloc(NULL, sizeof *tall * (size_t)(n + 1)), y = bottom;
    char lines[3][200];
    for (int i = 0; i < n; i++) {
        tall[i] = title_lines(u, lib_shown(v[i]->title), F_REGULAR, 28, nheld ? 380 : 416, lines, 3) * 34
                  + (author ? 28 : 0) + 18;
        if (y + tall[i] - 18 > bottom) { pages++; y = top; }
        on[i] = pages - 1;
        y += tall[i];
        if (book_index(u, v[i]) == show) *page = on[i];
    }
    pages = clamp_page(page, pages);
    y = top;
    for (int i = 0; i < n; i++) {
        if (on[i] != *page) continue;
        bool in = nheld && in_focus(held, nheld, v[i]->title) >= 0;
        Face f = in ? F_ITALIC : F_REGULAR;
        int k = title_lines(u, lib_shown(v[i]->title), f, 28, nheld ? 380 : 416, lines, 3);
        for (int l = 0; l < k; l++) T(u, 60, y + l * 34, 420, f, 28, 36, LEFT, 0, lines[l]);
        if (in) T(u, 436, y, 40, F_REGULAR, 26, 36, RIGHT, 0, "\xE2\x9D\xA6");
        if (author) T(u, 60, y + k * 34 + 1, 416, F_ITALIC, 21, 26, LEFT, 0, fit(u, F_ITALIC, 21, 0, v[i]->by, 416));
        btn(u, 40, y - 6, 456, tall[i] - 2, does, book_index(u, v[i]));
        y += tall[i];
    }
    free(on);
    free(tall);
    return pages;
}
static int section_books(const Section *sec, LBook **all, int n, LBook **held) {
    int k = 0;
    for (int i = 0; i < n; i++)
        for (int t = 0; t < sec->titles.n; t++)
            if (!strcasecmp(all[i]->title, sec->titles.d[t])) { held[k++] = all[i]; break; }
    return k;
}
/* Your own line about an author, if you wrote one. */
static const char *author_line(Ui *u, const LBook *b) {
    const char *own = lib_author_line(&u->lib, b->by);
    if (!own) own = lib_author_line(&u->lib, b->author);
    return own ? own : "";
}

/* Writers and sections keep four equal places between long rules, so the page has one beat whatever is
   on it. Three sizes only: the heading, the titles, and everything that is about them. Each
   place holds its lines in its middle, close to one another and well clear of the rules. */
#define PLACE_Y 172
#define ABOUT 22
/* A list of books, by title or by when you read them, is a catalogue: close set, every title
   the same size. A long one takes a second line rather than shrink. */
#define LIST_SIZE 19
static int title_row(Ui *u, float y, LBook *b, bool author, bool draw) {
    char caps[256], lines[3][200];
    upper(caps, sizeof caps, lib_shown(b->title));
    int k = wrap(u, caps, F_MEDIUM, LIST_SIZE, .12f, 430, lines, 3);
    if (k > 2) {                                  /* only an absurd one is cut, at its very end */
        char both[400];
        snprintf(both, sizeof both, "%s %s", lines[1], lines[2]);
        memcpy(lines[1], both, 199); lines[1][199] = 0;
        k = 2;
    }
    int tall = 54 + (k - 1) * 24;
    if (!draw) return tall;
    box(u, 48, y, 440, 1, INK);
    float top = y + (author ? 5 : 14);
    for (int l = 0; l < k; l++)
        T(u, 30, top + l * 24, 476, F_MEDIUM, LIST_SIZE, 26, CENTER, .12f, fit(u, F_MEDIUM, LIST_SIZE, .12f, lines[l], 440));
    if (author) T(u, 30, top + k * 24, 476, F_REGULAR, 19, 22, CENTER, 0, fit(u, F_REGULAR, 19, 0, b->by, 440));
    btn(u, 48, y + 2, 440, tall - 4, A_OPEN, book_index(u, b));
    return tall;
}
/* One page of the catalogue, closed with a rule where it ends; returns how many pages. */
static int title_list(Ui *u, LBook **books, int n, int *page, bool author) {
    int *on = xrealloc(NULL, sizeof *on * (size_t)(n + 1)), pages = 0;
    float y = 664;
    for (int i = 0; i < n; i++) {
        int tall = title_row(u, 0, books[i], author, false);
        if (y + tall > 664) { pages++; y = PLACE_Y; }
        on[i] = pages - 1;
        y += tall;
    }
    pages = clamp_page(page, pages);
    y = PLACE_Y;
    for (int i = 0; i < n; i++)
        if (on[i] == *page) y += title_row(u, y, books[i], author, true);
    if (n) box(u, 48, y, 440, 1, INK);
    free(on);
    return pages;
}
/* The writers, set like the titles: each name over the number of books. */
static int author_row(Ui *u, float y, LBook *b, int books, bool draw) {
    const int tall = 54;
    if (!draw) return tall;
    char caps[256], count[32];
    upper(caps, sizeof caps, b->by);
    snprintf(count, sizeof count, books == 1 ? "1 book" : "%d books", books);
    box(u, 48, y, 440, 1, INK);
    T(u, 30, y + 5, 476, F_MEDIUM, LIST_SIZE, 26, CENTER, .12f, fit(u, F_MEDIUM, LIST_SIZE, .12f, caps, 430));
    T(u, 30, y + 29, 476, F_REGULAR, 19, 22, CENTER, 0, count);
    btn(u, 48, y + 2, 440, tall - 4, A_AUTHOR, book_index(u, b));
    return tall;
}
static int author_list(Ui *u, LBook **v, const int *first, const int *count, int m, int *page) {
    int per = (664 - PLACE_Y) / author_row(u, 0, NULL, 0, false), pages = clamp_page(page, (m + per - 1) / per);
    float y = PLACE_Y;
    for (int i = *page * per; i < m && i < (*page + 1) * per; i++) y += author_row(u, y, v[first[i]], count[i], true);
    if (m) box(u, 48, y, 440, 1, INK);
    return pages;
}
/* The sections, set the same way: the name, your line about it, the number of books. */
static int section_row(Ui *u, float y, int i, LBook **v, int n, bool draw) {
    const Section *sec = &u->lib.sections.d[i];
    bool said = sec->line && *sec->line;
    int tall = said ? 76 : 54;
    if (!draw) return tall;
    int books = 0;
    for (int t = 0; t < sec->titles.n; t++)
        for (int b = 0; b < n; b++)
            if (!strcasecmp(v[b]->title, sec->titles.d[t])) { books++; break; }
    char caps[256], count[32];
    upper(caps, sizeof caps, sec->name);
    snprintf(count, sizeof count, books == 1 ? "1 book" : "%d books", books);
    box(u, 48, y, 440, 1, INK);
    T(u, 30, y + 5, 476, F_MEDIUM, LIST_SIZE, 26, CENTER, .12f, fit(u, F_MEDIUM, LIST_SIZE, .12f, caps, 430));
    if (said) T(u, 30, y + 29, 476, F_ITALIC, 19, 22, CENTER, 0, fit(u, F_ITALIC, 19, 0, sec->line, 430));
    T(u, 30, y + tall - 25, 476, F_REGULAR, 19, 22, CENTER, 0, count);
    btn(u, 48, y + 2, 440, tall - 4, A_SECTION, i);
    return tall;
}
static int section_list(Ui *u, LBook **v, int n, int *page) {
    int m = u->lib.sections.n, *on = xrealloc(NULL, sizeof *on * (size_t)(m + 1)), pages = 0;
    float y = 664;
    for (int i = 0; i < m; i++) {
        int tall = section_row(u, 0, i, v, n, false);
        if (y + tall > 664) { pages++; y = PLACE_Y; }
        on[i] = pages - 1;
        y += tall;
    }
    pages = clamp_page(page, pages);
    y = PLACE_Y;
    for (int i = 0; i < m; i++)
        if (on[i] == *page) y += section_row(u, y, i, v, n, true);
    if (m) box(u, 48, y, 440, 1, INK);
    free(on);
    return pages;
}
static void draw_all(Ui *u) {
    int n, m = 0;
    LBook **v = sorted(u, u->view == V_AUTHOR ? cmp_author : u->view == V_TITLE ? cmp_title : cmp_recent, &n);
    all_frame(u);
    bool books = u->view == V_RECENT || u->view == V_TITLE, authors = u->view == V_AUTHOR;
    int *first = xrealloc(NULL, sizeof *first * (size_t)(n + 1)), *count = xrealloc(NULL, sizeof *count * (size_t)(n + 1));
    for (int i = 0; authors && i < n; m++) {
        first[m] = i;
        while (i < n && !strcmp(v[i]->by, v[first[m]]->by)) i++;
        count[m] = i - first[m];
    }
    if (!books && !authors && !u->lib.sections.n) {
        T(u, 0, 330, 536, F_ITALIC, 24, 0, CENTER, 0, "No sections yet.");
        T(u, 0, 370, 536, F_REGULAR, 20, 0, CENTER, 0, "Write them on your computer, in sections.txt.");
    }
    int pages = books ? title_list(u, v, n, &u->view_page, true)
              : authors ? author_list(u, v, first, count, m, &u->view_page) : section_list(u, v, n, &u->view_page);
    turning(u, u->view_page, pages);
    free(first); free(count); free(v);
}

/* One section on its own: every book in it, by title. */
static void draw_section(Ui *u) {                     /* or an author's books, on the same page */
    bool by = u->author >= 0;
    header(u);
    way(u, RIGHT, by ? "AUTHORS" : "SECTIONS", A_SECTIONS, 0);
    if (!by && u->section >= u->lib.sections.n) return;
    int n, k = 0;
    LBook **v = sorted(u, cmp_title, &n), **held = xrealloc(NULL, sizeof *held * (size_t)(n + 1));
    const char *name, *line;
    char caps[256];
    if (by) {
        name = u->lib.books.d[u->author].by;
        for (int i = 0; i < n; i++) if (!strcmp(v[i]->by, name)) held[k++] = v[i];
        line = author_line(u, &u->lib.books.d[u->author]);
    } else {
        Section *sec = &u->lib.sections.d[u->section];
        k = section_books(sec, v, n, held);
        name = sec->name; line = sec->line;
    }
    /* close set, as the list by title is; a writer's own books need no name under them */
    upper(caps, sizeof caps, name);
    float big = shrink(u, F_MEDIUM, 30, 20, .1f, caps, 430);
    T(u, 48, *line ? 74 : 92, 440, F_MEDIUM, big, 42, CENTER, .1f, fit(u, F_MEDIUM, big, .1f, caps, 430));
    if (*line) T(u, 48, 120, 440, F_ITALIC, ABOUT, 30, CENTER, 0, fit(u, F_ITALIC, ABOUT, 0, line, 430));
    int pages = title_list(u, held, k, &u->section_page, !by);
    if (!k) box(u, 48, PLACE_Y, 440, 1, INK);
    if (!k) T(u, 48, 200, 440, F_ITALIC, 24, 34, CENTER, 0, "Nothing here yet.");
    turning(u, u->section_page, pages);
    free(held);
    free(v);
}

/* A held book: keep it in focus, or let it go. */
/* Here a tap is enough to give a book its place. */
static void draw_choose(Ui *u) {
    int n; LBook **v = sorted(u, cmp_title, &n);
    const char *titles[4];
    int held = focused(u, titles);
    if (!held) header(u);                        /* back, until there is something to be done with */
    T(u, 60, 76, 440, F_REGULAR, 40, 50, LEFT, 0, "Choose up to four.");
    if (held == 4) T(u, 60, 134, 440, F_ITALIC, 24, 34, LEFT, 0, "Four is all. Tap one to let it go.");
    else {                                       /* quicker than twenty pages of titles */
        float w = T(u, 60, 134, 300, F_ITALIC, 24, 34, LEFT, 0, "Find a title");
        box(u, 60, 170, w, 1, INK);
        btn(u, 40, 126, 260, 56, A_FIND, 0);
    }
    int pages = rows(u, v, n, 200, 636, &u->view_page, false, A_TAKE, titles, held, u->reveal);
    u->reveal = -1;
    if (held) {
        deed(u, "Done", A_HOME, 0);
    }
    turning(u, u->view_page, pages);
    free(v);
}
static void draw_pick(Ui *u) {
    LBook *b = &u->lib.books.d[u->pick];
    const char *titles[4];
    int n = focused(u, titles);
    bool held = in_focus(titles, n, b->title) >= 0;
    float size = 56, down = 0;
    char head[3][200];
    const char *name = lib_shown(b->title);
    while (size > 40 && tw(u, F_REGULAR, size, name, 0) > 440) size -= 4;
    int hn = title_lines(u, name, F_REGULAR, size, 440, head, 3);
    if (hn > 1) down = (hn - 1) * 48;
    for (int i = 0; i < hn; i++) T(u, 0, 180 - down / 2 + i * 48, 536, F_REGULAR, size, 70, CENTER, 0, head[i]);
    float by = 260 + down / 2;
    T(u, 0, by, 536, F_ITALIC, 24, 30, CENTER, 0, fit(u, F_ITALIC, 24, 0, b->by, 440));
    box(u, 208, by + 70, 120, 1, INK);
    float y = by + 140;
    Stage st = lib_stage(b, time(NULL));
    if (st != ST_FINISHED && st != ST_AGAIN) {
        T(u, 0, y, 536, F_REGULAR, 30, 40, CENTER, 0, "I have finished it");
        btn(u, 60, y - 12, 416, 66, A_FINISH, 0);
        y += 86;
    }
    if (held || n < 4) {
        T(u, 0, y, 536, F_REGULAR, 30, 40, CENTER, 0, held ? "Take out of focus" : "Add to focus");
        btn(u, 60, y - 12, 416, 66, A_FOCUS, 0);
    } else {
        T(u, 0, y, 536, F_ITALIC, 24, 34, CENTER, 0, "Four books are in focus already.");
        T(u, 0, y + 36, 536, F_ITALIC, 24, 34, CENTER, 0, "Take one out first.");
    }
    way(u, LEFT, "BACK", A_UNPICK, 0);
}

/* A word as a book leaves, in the manner of the empty page. Any tap carries on. */
static void draw_farewell(Ui *u) {
    T(u, 60, 244, 440, F_ITALIC, 68, 76, LEFT, 0, u->finished ? "Finished." : "Let go.");
    T(u, 60, 376, 440, F_REGULAR, 25, 36, LEFT, 0, u->finished ? "It has had the last word." : "You owe no book");
    T(u, 60, 412, 440, F_ITALIC, 25, 36, LEFT, 0, u->finished ? "The next one is yours." : "its ending.");
    float w = T(u, 60, 512, 416, F_REGULAR, 32, 42, LEFT, 0, "Carry on");
    box(u, 60, 558, w, 2, INK);
    btn(u, 0, 0, 536, 724, A_UNPICK, 0);
}

static const char *KEYS[3] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
static void draw_search(Ui *u) {
    if (u->in_book) {
        way(u, LEFT, "CONTENTS", A_CONTENTS, 0);
    } else header(u);
    float w = u->query[0] ? T(u, 56, 84, 424, F_ITALIC, 64, 80, LEFT, 0, u->query) : 0;
    box(u, 56 + w + 4, 100, 2, 52, INK);
    box(u, 56, 174, 424, 1, INK);
    box(u, 56, 480, 424, 1, 0x99);
    static const float left[3] = {8, 34, 86};
    for (int r = 0; r < 3; r++)
        for (int i = 0; KEYS[r][i]; i++) {
            char k[2] = {KEYS[r][i], 0};
            float x = left[r] + i * 52, y = 506 + r * 62;
            T(u, x, y, 52, F_REGULAR, 30, 62, CENTER, 0, k);
            btn(u, x, y, 52, 62, A_KEY, k[0]);
        }
    T(u, 56, 684, 90, F_REGULAR, 22, 34, LEFT, 0, "delete");
    btn(u, 30, 690, 130, 34, A_DELETE, 0);
    T(u, 186, 684, 164, F_REGULAR, 22, 34, CENTER, 0, "space");
    btn(u, 186, 690, 164, 34, A_KEY, ' ');
    T(u, 360, 684, 120, F_REGULAR, 28, 34, RIGHT, 0, "search");
    btn(u, 366, 690, 140, 34, A_GO, 0);
}
static bool matches(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    for (; *hay; hay++) if (!strncasecmp(hay, needle, n)) return true;
    return false;
}
static void draw_found(Ui *u) {
    header(u);
    T(u, 56, 84, 424, F_ITALIC, 64, 80, LEFT, 0, fit(u, F_ITALIC, 64, 0, u->query, 424));
    btn(u, 56, 80, 424, 90, A_SEARCH, 0);
    box(u, 56, 174, 424, 1, INK);
    int n, hits = 0;
    LBook **v = sorted(u, cmp_title, &n);
    for (int i = 0; i < n; i++)
        if (matches(v[i]->title, u->query) || matches(v[i]->author, u->query)) v[hits++] = v[i];
    const char *titles[4];
    int held = u->choosing ? focused(u, titles) : 0;
    int pages = rows(u, v, hits, 198, 656, &u->found_page, true, u->choosing ? A_TAKE : A_OPEN, titles, held, -1);
    if (!hits) T(u, 60, 198, 416, F_ITALIC, 24, 38, LEFT, 0, "Nothing by that name.");
    turning(u, u->found_page, pages);
    free(v);
}
/* A chapter's name over its lines, then each line with the word in the middle. */
static void chapter_label(Ui *u, int ch, char *out, size_t max) {
    char num[16], name[256], line[300]; const char *rest;
    split_title(u->book->chapters.d[ch].title, num, sizeof num, &rest);
    if (*rest) snprintf(name, sizeof name, "%s", rest);
    else snprintf(name, sizeof name, "Part %s", number_word(ch + 1));
    snprintf(line, sizeof line, "%s", name);
    upper(out, max, line);
}
/* The words next to a match, cut at word boundaries to fit `room`. dir < 0 is what comes before. */
static void beside(Ui *u, const char *s, int from, int dir, float room, char *out, size_t max) {
    int len = strlen(s), a = from, b = from;
    out[0] = 0;
    for (;;) {
        int na = a, nb = b;
        if (dir < 0) {
            if (!a) break;
            na = a - 1;
            while (na > 0 && s[na - 1] != ' ') na--;
        } else {
            if (b >= len) break;
            nb = b + 1;
            while (nb < len && s[nb] != ' ') nb++;
        }
        char t[256];
        if (nb - na >= (int)sizeof t || nb - na >= (int)max) break;
        snprintf(t, sizeof t, "%.*s", nb - na, s + na);
        const char *v = t;
        while (*v == ' ') v++;
        if (tw(u, F_REGULAR, 22, v, 0) > room) break;
        snprintf(out, max, "%s", v);
        a = na; b = nb;
    }
}
/* Screens of passages: draws screen `page` and returns how many there are. */
static int passage_screens(Ui *u, int page, bool draw, int *after) {
    int screen = 0, chapter = -1, left_after = 0;
    float y = 170;
    for (int i = 0; i < u->hits.n; i++) {
        Hit h = u->hits.d[i];
        float need = 46 + (h.ch != chapter ? 40 : 0);
        if (y + need > 662) { screen++; y = 170; chapter = -1; need = 86; }
        bool label = h.ch != chapter;
        chapter = h.ch;
        if (screen > page) left_after++;
        if (draw && screen == page) {
            if (label) {
                char name[300];
                chapter_label(u, h.ch, name, sizeof name);
                T(u, 0, y + 10, 536, F_REGULAR, 17, 24, CENTER, .14f, fit(u, F_REGULAR, 17, .14f, name, 440));
            }
            float top = y + (label ? 40 : 0);
            char *s = para_plain(u->book->chapters.d[h.ch].paras.d[h.para], NULL);
            char word[128], before[256], after_text[256], pg[16];
            snprintf(word, sizeof word, "%.*s", h.len, s + h.at);
            float ww = tw(u, F_ITALIC, 25, word, 0);
            if (ww > 200) ww = 200;
            float l = 268 - ww / 2, r = 268 + ww / 2;
            const char *next = s + h.at + h.len;
            float gap = *next == ' ' ? 6 : 0;            /* punctuation stays against its word */
            beside(u, s, h.at, -1, l - 6 - 16, before, sizeof before);
            beside(u, s, h.at + h.len + (*next == ' '), 1, 480 - r - gap, after_text, sizeof after_text);
            T(u, 16, top + 8, l - 6 - 16, F_REGULAR, 22, 30, RIGHT, 0, before);
            T(u, l, top + 6, ww, F_ITALIC, 25, 34, CENTER, 0, fit(u, F_ITALIC, 25, 0, word, 200));
            T(u, r + gap, top + 8, 480 - r - gap, F_REGULAR, 22, 30, LEFT, 0, after_text);
            snprintf(pg, sizeof pg, "%d", u->hit_pages.d[i]);
            T(u, 484, top + 11, 44, F_REGULAR, 19, 24, RIGHT, 0, pg);
            btn(u, 0, top, 536, 46, A_PASSAGE, i);
            free(s);
        }
        y += need;
    }
    if (after) *after = left_after;
    return screen + 1;
}
static void draw_passages(Ui *u) {
    way(u, LEFT, "SEARCH", A_SEARCH_BOOK, 0);
    T(u, 0, 60, 536, F_ITALIC, 48, 56, CENTER, 0, fit(u, F_ITALIC, 48, 0, u->query, 440));
    if (!u->hits.n) {
        T(u, 0, 198, 536, F_ITALIC, 24, 38, CENTER, 0, "Not in this book.");
        return;
    }
    char count[64];
    if (u->hits.n == 1) snprintf(count, sizeof count, "one place in this book");
    else snprintf(count, sizeof count, "%s places in this book", number_word(u->hits.n));
    T(u, 0, 122, 536, F_ITALIC, 22, 28, CENTER, 0, count);
    int pages = passage_screens(u, 0, false, NULL), left = 0;
    clamp_page(&u->passage_page, pages);
    passage_screens(u, u->passage_page, true, &left);
    turning(u, u->passage_page, pages);
}
static void draw_sleep(Ui *u) {
    int n; LBook **v = sorted(u, cmp_recent, &n);
    LBook *b = current(u) ? current(u) : n ? v[0] : NULL;
    if (b && *b->quote) {
        char q[300], lines[4][200];
        snprintf(q, sizeof q, "\xE2\x80\x9C%s\xE2\x80\x9D", b->quote);
        float size = 54;
        int k = wrap(u, q, F_ITALIC, size, 0, 424, lines, 4);
        if (k > 3) k = wrap(u, q, F_ITALIC, size = 40, 0, 424, lines, 4);
        float lh = size * 1.26f, y = 330 - k * lh / 2;
        for (int i = 0; i < k; i++) T(u, 56, y + i * lh, 424, F_ITALIC, size, lh, CENTER, 0, lines[i]);
        box(u, 208, 500, 120, 1, INK);
        char s[320], caps[320], at[40];
        lib_place(b, " \xC2\xB7 ", at, sizeof at);
        snprintf(s, sizeof s, "%s%s", lib_shown(b->title), at);
        upper(caps, sizeof caps, s);
        char two[3][200];
        int tn = title_lines(u, caps, F_REGULAR, 19, 380, two, 3);    /* 380, plus the letter spacing */
        for (int i = 0; i < tn; i++) T(u, 0, 522 + i * 30, 536, F_REGULAR, 19, 26, CENTER, .14f, two[i]);
    } else T(u, 0, 320, 536, F_REGULAR, 40, 0, CENTER, 0, "\xE2\x9D\xA6");
    free(v);
}

/* ---------------- events ---------------- */
/* Over the library the menu holds only what the page does not already offer. */
static void draw_bar(Ui *u) {
    u->buttons.n = 0;                                  /* only the bar answers while it is up */
    box(u, 0, 0, 536, u->screen == S_HOME ? 76 : 62, 255);
    way(u, RIGHT, "DEVICE", A_NONE, 0);
    btn(u, 0, 62, 536, 662, A_BAR_HIDE, 0);
    btn(u, 0, 0, 356, 62, A_BAR_HIDE, 0);
    btn(u, 356, 0, 180, 62, A_DEVICE, 0);
    if (u->screen == S_HOME) {                         /* the way out, where the way back is over a book */
        way(u, LEFT, "CLOSE", A_NONE, 0);
        btn(u, 0, 0, 180, 62, A_CLOSE, 0);
    }
}
static bool library_page(Screen s) {
    return s == S_HOME || s == S_ALL || s == S_SECTION || s == S_SEARCH || s == S_FOUND || s == S_PICK || s == S_CHOOSE;
}
void ui_draw(Ui *u, Canvas *c) {
    u->c = c;
    u->s = c->w / 536.0f;
    u->buttons.n = 0;
    gfx_fill(c, 0, 0, c->w, c->h, 255);
    if (u->work == 3) draw_opening(u);
    else
    switch (u->screen) {
    case S_HOME: draw_home(u); break;
    case S_ALL: draw_all(u); break;
    case S_SECTION: draw_section(u); break;
    case S_PICK: draw_pick(u); break;
    case S_CHOOSE: draw_choose(u); break;
    case S_FAREWELL: draw_farewell(u); break;
    case S_SEARCH: draw_search(u); break;
    case S_FOUND: draw_found(u); break;
    case S_PASSAGES: draw_passages(u); break;
    case S_READ: draw_page(u, true); break;
    case S_MENU: draw_menu(u); break;
    case S_CONTENTS: draw_contents(u); break;
    case S_DEVICE: draw_device(u); break;
    case S_DICT: draw_dict(u); break;
    case S_UPDATE: draw_update(u); break;
    case S_TITLE: draw_title(u); break;
    case S_PLATE: draw_plate(u); break;
    case S_HEAVY: draw_heavy(u); break;
    case S_NOTES: draw_leaf(u); break;
    case S_WIFI: draw_wifi(u); break;
    case S_JOIN: draw_join(u); break;
    case S_SYNC: draw_sync(u); break;
    case S_SLEEP: draw_sleep(u); break;
    }
    if (u->bar) draw_bar(u);
}
/* What the computer brought is read by starting again, at a moment that interrupts nothing. */
static void begin_again(Ui *u) {
    if (u->screen == S_SYNC) {                    /* come back here, so the computer can carry on */
        char path[1200];
        snprintf(path, sizeof path, "%s/sync-again", u->cfg.data_dir);
        FILE *f = fopen(path, "w");
        if (f) fclose(f);
    }
    u->restart = u->quit = true;
}
static Refresh go(Ui *u, Screen s) {
    if (s == S_HOME) u->choosing = false;
    if (s == S_HOME && u->settled) begin_again(u);
    u->screen = s; return R_PAGE;
}

static Refresh act(Ui *u, Action a, int arg) {
    Device *d = &u->cfg.dev;
    u->bar = false;
    switch (a) {
    case A_HOME: clock_page(u, false); return go(u, S_HOME);
    case A_ALL: u->view = V_RECENT; u->view_page = 0; return go(u, S_ALL);
    case A_VIEW: u->view = (View)arg; u->view_page = 0; return go(u, S_ALL);
    case A_AUTHOR: u->author = arg; u->section_page = 0; return go(u, S_SECTION);
    case A_SECTION: u->author = -1; u->section = arg; u->section_page = 0; return go(u, S_SECTION);
    case A_SECTIONS: return go(u, S_ALL);            /* back to the page of sections or authors you left */
    case A_UNPICK: return go(u, u->from);
    case A_CHOOSE: u->choosing = true; u->view_page = 0; u->reveal = -1; return go(u, S_CHOOSE);
    case A_FIND: u->query[0] = 0; u->found_page = 0; u->in_book = false; return go(u, S_SEARCH);
    case A_TAKE: {
        const char *titles[5];
        int n = focused(u, titles), at = in_focus(titles, n, u->lib.books.d[arg].title);
        if (at >= 0) { memmove(titles + at, titles + at + 1, sizeof *titles * (size_t)(n - at - 1)); n--; }
        else if (n < 4) titles[n++] = u->lib.books.d[arg].title;
        lib_set_focus(&u->lib, titles, n);
        if (u->screen != S_CHOOSE) {                  /* found by name: show it in its place in the list */
            u->reveal = arg;
            return go(u, S_CHOOSE);
        }
        return R_PAGE;
    }
    case A_FOCUS: {
        const char *titles[5];
        int n = focused(u, titles), at = in_focus(titles, n, u->lib.books.d[u->pick].title);
        if (at >= 0) { memmove(titles + at, titles + at + 1, sizeof *titles * (size_t)(n - at - 1)); n--; }
        else if (n < 4) titles[n++] = u->lib.books.d[u->pick].title;
        lib_set_focus(&u->lib, titles, n);
        if (at < 0) return go(u, u->from);
        LBook *b = &u->lib.books.d[u->pick];
        Stage st = lib_stage(b, time(NULL));
        if (st == ST_FINISHED || st == ST_AGAIN) return go(u, u->from);   /* nothing was given up */
        u->finished = false;
        return go(u, S_FAREWELL);
    }
    case A_FINISH: {
        LBook *b = &u->lib.books.d[u->pick];
        if (u->pick == u->cur) finish_count(u);        /* or the end of the count would write over the mark */
        const char *titles[5];
        int n = focused(u, titles), at = in_focus(titles, n, b->title);
        if (at >= 0) { memmove(titles + at, titles + at + 1, sizeof *titles * (size_t)(n - at - 1)); lib_set_focus(&u->lib, titles, n - 1); }
        if (b->pages <= 0) b->pages = 1;                /* never opened: finished elsewhere */
        b->page = b->pages; b->finishes++; b->opened = time(NULL);
        save(u);
        u->finished = true;
        return go(u, S_FAREWELL);
    }
    case A_SEARCH: u->query[0] = 0; u->found_page = 0; u->in_book = false; return go(u, S_SEARCH);
    case A_SEARCH_BOOK: u->query[0] = 0; u->in_book = true; return go(u, S_SEARCH);
    case A_PASSAGE: {
        Hit h = u->hits.d[arg];
        load_layout(u, h.ch); u->page = layout_find(&u->lay, h.para, h.off);
        u->chapter_seconds = 0; u->page_shown = time(NULL);
        u->screen = S_READ; remember(u); return R_FULL;
    }
    case A_KEY: {
        size_t n = strlen(u->query);
        if (n < 20 && (arg != ' ' || (n && u->query[n - 1] != ' '))) { u->query[n] = arg; u->query[n + 1] = 0; }
        return R_FAST;
    }
    case A_DELETE: { size_t n = strlen(u->query); if (n) u->query[n - 1] = 0; return R_FAST; }
    case A_GO:
        if (!u->query[0]) return R_NONE;
        if (u->in_book) { find_passages(u); return go(u, S_PASSAGES); }
        u->found_page = 0; return go(u, S_FOUND);
    case A_OPEN:
        if (long_book(u, arg)) { u->work = 3; u->opening = arg; return R_PAGE; }
        return open_book(u, arg) ? R_FULL : R_NONE;
    case A_CLOSE: u->quit = true; return R_NONE;
    case A_MENU_HIDE: u->page_shown = time(NULL); return go(u, S_READ);
    case A_CONTENTS:
        u->contents_find = true;
        finish_count(u);
        return go(u, S_CONTENTS);
    case A_DEVICE:
        if (!arg) u->under = u->screen == S_MENU ? S_READ : u->screen;     /* arg: back from updating */
        return go(u, S_DEVICE);
    case A_WIFI:
        if (u->screen == S_DEVICE) { u->nnets = 0; u->refused = false; u->work = u->cfg.dev.airplane() ? 0 : 1; }
        memset(u->pass, 0, sizeof u->pass);
        return go(u, S_WIFI);
    case A_LOOK: u->refused = false; u->work = 1; return R_PAGE;
    case A_NETWORK:
        u->net = arg; u->layer = 0; u->refused = false; u->pass[0] = 0;
        if (u->nets[arg].secured && !u->nets[arg].known) return go(u, S_JOIN);
        u->work = 2; return R_PAGE;
    case A_TYPE: { size_t n = strlen(u->pass); if (n + 1 < sizeof u->pass) { u->pass[n] = (char)arg; u->pass[n + 1] = 0; } return R_FAST; }
    case A_ERASE: { size_t n = strlen(u->pass); if (n) u->pass[n - 1] = 0; return R_FAST; }
    case A_LAYER: u->layer = arg; return R_PAGE;
    case A_JOIN: if (strlen(u->pass) < 8) return R_NONE; u->work = 2; return go(u, S_WIFI);
    case A_SYNC:
        save(u);                                  /* the computer reads what is on disk */
        if (!u->sync_on) { u->sync_code[0] = u->sync_address[0] = 0; u->sync_met = u->sync_over = false; }
        u->air = d->airplane();
        return go(u, S_SYNC);
    case A_SYNC_DONE:
        if (u->stale) { begin_again(u); return R_NONE; }          /* see what it brought */
        return go(u, S_DEVICE);
    case A_UPDATE: u->nupdate = 0; u->cancel = u->installing = false; u->updating = 1; return go(u, S_UPDATE);
    case A_RESTART: u->restart = u->quit = true; return R_NONE;
    case A_BAR_HIDE: return R_PAGE;
    case A_CANCEL: u->cancel = true; ui_update_line(u, "Stopping."); return R_PAGE;
    case A_CHAPTER:
        load_layout(u, arg); u->page = 0; u->chapter_seconds = 0; u->page_shown = time(NULL);
        u->screen = S_READ; remember(u); return R_FULL;
    case A_PLATE: u->plate = arg; u->screen = S_PLATE; return R_FULL;      /* a picture wants a clean sheet */
    case A_NOTES: finish_count(u); u->leaf = 0; return go(u, S_NOTES);   /* it says which page to go back to */
    case A_BEGIN: u->screen = S_READ; u->page_shown = time(NULL); remember(u); return R_FULL;
    case A_BACK:
        if (u->screen == S_TITLE || u->screen == S_HEAVY) return go(u, u->picked_from);
        if (u->screen == S_DEVICE && u->under != S_READ) return go(u, u->under);
        u->page_shown = time(NULL); return go(u, S_READ);
    case A_MORE:
        if (u->screen == S_NOTES) u->leaf++;
        else if (u->screen == S_CONTENTS && u->contents_pages) u->contents_page = (u->contents_page + 1) % u->contents_pages;
        else if (u->screen == S_DICT) u->dict_page = (u->dict_page + 1) % u->dict_pages;
        else if (u->screen == S_FOUND) u->found_page++;
        else if (u->screen == S_PASSAGES) u->passage_page = (u->passage_page + 1) % passage_screens(u, 0, false, NULL);
        else if (u->screen == S_SECTION) u->section_page++;
        else u->view_page++;
        return R_PAGE;
    case A_RADIO:
        if (arg == !d->airplane()) return R_NONE;
        d->set_airplane(!arg); u->air = !arg;
        u->nnets = 0; u->refused = false; u->work = arg;          /* on: look round at once */
        return R_PAGE;
    case A_DARK: if (u->dark == (arg != 0)) return R_NONE; u->dark = arg; return R_FULL;
    default: return R_NONE;
    }
}
/* Wi-Fi and Sync on the Device page: a tap switches them. */
static Refresh flip(Ui *u, Action a) {
    Device *d = &u->cfg.dev;
    u->air = d_air(u);
    if (a == A_WIFI) { d->set_airplane(!u->air); u->air = !u->air; }
    else if (u->sync_on && !u->air) set_sync(u, false);
    else {
        if (u->air) { d->set_airplane(0); u->air = false; }
        set_sync(u, true);
    }
    return R_PAGE;
}
static Refresh tap(Ui *u, int x, int y) {
    float mx = x / u->s, my = y / u->s;
    for (int i = u->buttons.n - 1; i >= 0; i--) {
        Button b = u->buttons.d[i];
        if (mx >= b.x && mx < b.x + b.w && my >= b.y && my < b.y + b.h) {
            if (u->screen == S_DEVICE && (b.a == A_WIFI || b.a == A_SYNC)) return flip(u, b.a);
            return act(u, b.a, b.arg);
        }
    }
    if (u->screen == S_READ) {
        if (my < 90) return go(u, S_MENU);
        return turn(u, mx < 134 ? -1 : 1);
    }
    if (my < 90 && library_page(u->screen)) { u->bar = true; return R_PAGE; }
    return R_NONE;
}
static Refresh set_light_at(Ui *u, float mx) {
    int v = (int)((mx - TRACK_X) / TRACK_W * 24 + .5f);
    v = v < 0 ? 0 : v > 24 ? 24 : v;
    u->cfg.dev.set_light(v);
    return R_NONE;                     /* the light changes; the knob waits for the finger to lift */
}
Refresh ui_event(Ui *u, Event e) {
    if (!u->s) return R_NONE;
    float dx = (e.x - e.x0) / u->s, dy = (e.y - e.y0) / u->s, x0 = e.x0 / u->s, y0 = e.y0 / u->s;
    bool slider = u->screen == S_DEVICE && y0 > TRACK_Y - 35 && y0 < TRACK_Y + 35;
    bool edge = u->screen == S_READ && x0 < 45;       /* slide the left edge for brightness */
    switch (e.type) {
    case E_SLEEP:
        if (u->screen == S_SLEEP) return R_NONE;
        clock_page(u, false); u->back = u->screen; u->screen = S_SLEEP; return R_FULL;
    case E_WAKE:
        if (u->screen != S_SLEEP) return R_FULL;
        u->screen = u->back; u->page_shown = time(NULL); return R_FULL;
    case E_TAP: return tap(u, e.x, e.y);
    case E_DRAG:
        if (slider) return set_light_at(u, e.x / u->s);
        return R_NONE;
    case E_DRAG_END:
        if (slider) { set_light_at(u, e.x / u->s); return R_FAST; }
        return R_NONE;
    case E_SWIPE:
        if (slider) { set_light_at(u, e.x / u->s); return R_FAST; }
        if (edge && dy * dy > dx * dx) {
            int v = u->cfg.dev.light() + (int)(-dy / 25);
            u->cfg.dev.set_light(v < 0 ? 0 : v > 24 ? 24 : v);
            return R_NONE;
        }
        if (dx * dx < dy * dy) return R_NONE;
        {
            int dir = dx < 0 ? 1 : -1;
            u->bar = false;
            if (u->screen == S_READ) return turn(u, dir);
            if (u->screen == S_CONTENTS) { u->contents_page += dir; return R_PAGE; }
            if (u->screen == S_NOTES) { u->leaf += dir; return R_PAGE; }
            if (u->screen == S_ALL || u->screen == S_CHOOSE) { u->view_page += dir; return R_PAGE; }
            if (u->screen == S_SECTION) { u->section_page += dir; return R_PAGE; }
            if (u->screen == S_FOUND) { u->found_page += dir; return R_PAGE; }
            if (u->screen == S_PASSAGES) { u->passage_page += dir; return R_PAGE; }
            if (u->screen == S_DICT) {
                int p = u->dict_page + dir;
                if (p < 0 || p >= u->dict_pages) return R_NONE;
                u->dict_page = p; return R_PAGE;
            }
        }
        return R_NONE;
    case E_HOLD: {
        if (u->screen != S_READ) {
            float mx = e.x / u->s, my = e.y / u->s;
            for (int i = u->buttons.n - 1; i >= 0; i--) {
                Button b = u->buttons.d[i];
                if (mx >= b.x && mx < b.x + b.w && my >= b.y && my < b.y + b.h) {
                    if (u->screen == S_DEVICE && (b.a == A_WIFI || b.a == A_SYNC)) return act(u, b.a, b.arg);   /* held: its screen */
                    if (b.a != A_OPEN) break;
                    u->from = u->screen; u->pick = b.arg;
                    return go(u, S_PICK);
                }
            }
            return tap(u, e.x, e.y);
        }
        char w[64], w2[64];
        int a = word_at(u, e.x0, e.y0, w, sizeof w);
        if (a < 0) return R_NONE;
        if (dx * dx + dy * dy > 30 * 30) {             /* held and dragged: a highlight */
            int b = word_at(u, e.x, e.y, w2, sizeof w2);
            if (b >= 0 && b != a) { highlight(u, a, b); return R_NONE; }
        }
        free(u->entry.word); free(u->entry.text);
        u->entry = (Entry){0};
        if (french(u)) {                               /* the Littré, where it has been added */
            u->entry = dict_lookup_fr(u->cfg.data_dir, w);
            if (!u->entry.word) u->entry = dict_lookup_fr(u->cfg.asset_dir, w);
        }
        if (!u->entry.word) {
            u->entry = dict_lookup(u->cfg.data_dir, w);
            if (!u->entry.text) {                      /* the dictionary ships with the app */
                free(u->entry.word);
                u->entry = dict_lookup(u->cfg.asset_dir, w);
            }
        }
        u->dict_page = 0;
        u->dict_pages = dict_break(u);
        return go(u, S_DICT);
    }
    }
    return R_NONE;
}

Ui *ui_new(const Config *cfg) {
    Ui *u = xcalloc(sizeof *u);
    u->cfg = *cfg;
    u->cur = -1; u->lay_chapter = -1;
    u->s = cfg->w / 536.0f;
    char path[1100];
    snprintf(path, sizeof path, "%s/fonts", cfg->asset_dir);
    if (text_init(path)) { free(u); return NULL; }
    snprintf(path, sizeof path, "%s/../VERSION", cfg->asset_dir);
    char *version = read_file(path, NULL);
    if (version) { snprintf(u->version, sizeof u->version, "%.*s", (int)strcspn(version, "\r\n"), version); free(version); }
    snprintf(path, sizeof path, "%s/hyph_en_US.dic", cfg->asset_dir);
    if (hyph_load(path)) fprintf(stderr, "no hyphenation patterns at %s\n", path);
    /* the one adjustable thing, from the computer: <data>/size.txt holds the text size in mockup units */
    float size = 22;
    snprintf(path, sizeof path, "%s/size.txt", cfg->data_dir);
    char *s = read_file(path, NULL);
    if (s) { float v = atof(s); if (v >= 18 && v <= 30) size = v; free(s); }
    Style *st = &u->style;
    st->px = (int)(size * u->s + .5f);
    st->line_h = (int)(size * 34 / 22 * u->s + .5f);
    st->width = (int)(416 * u->s);
    st->indent = (int)(st->px * 1.4f);
    st->lines = (int)(612 * u->s) / st->line_h;          /* from y=56 to y=668 */
    st->first_lines = (int)(368 * u->s) / st->line_h;    /* from y=300 */
    st->drop_px = (int)((2 * st->line_h + 0.65f * st->px) / 0.65f);
    st->end_lines = (int)(170 * u->s / st->line_h) + 1;
    st->note_px = st->px * 16 / 19;
    st->note_line_h = st->line_h * 23 / 28;
    lib_open(&u->lib, cfg->data_dir, cfg->asset_dir);
    snprintf(path, sizeof path, "%s/sync-on", cfg->data_dir);
    u->sync_on = !access(path, F_OK);
    u->air = cfg->dev.airplane() != 0;
    snprintf(path, sizeof path, "%s/sync-again", cfg->data_dir);
    bool again = !remove(path);
    lib_scan(&u->lib, cfg->books_dir);
    save(u);
    if (again) { u->screen = S_SYNC; u->arrived = true; }
    return u;
}
bool ui_quit(const Ui *u) { return u->quit; }
bool ui_dark(const Ui *u) { return u->dark; }
void ui_free(Ui *u) {
    if (!u) return;
    save(u);
    free(u->hits.d); free(u->hit_pages.d); free(u->dict_lines.d);
    epub_free(u->book);
    layout_free(&u->lay);
    free(u);
}
