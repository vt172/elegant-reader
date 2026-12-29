/* Library screens: home, the lists, search, passages and the sleep screen. */
#include "ui_internal.h"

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
int focused(Ui *u, const char **titles) {
    int k = 0;
    for (int f = 0; f < u->lib.n_focus; f++)
        for (int i = 0; i < u->lib.books.n; i++)
            if (!strcasecmp(u->lib.books.d[i].title, u->lib.focus[f])) { titles[k++] = u->lib.focus[f]; break; }
    return k;
}
int in_focus(const char **titles, int n, const char *title) {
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
void draw_home(Ui *u) {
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
int clamp_page(int *page, int pages) {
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
void draw_all(Ui *u) {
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
void draw_section(Ui *u) {                     /* or an author's books, on the same page */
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
void draw_choose(Ui *u) {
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
void draw_pick(Ui *u) {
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
void draw_farewell(Ui *u) {
    T(u, 60, 244, 440, F_ITALIC, 68, 76, LEFT, 0, u->finished ? "Finished." : "Let go.");
    T(u, 60, 376, 440, F_REGULAR, 25, 36, LEFT, 0, u->finished ? "It has had the last word." : "You owe no book");
    T(u, 60, 412, 440, F_ITALIC, 25, 36, LEFT, 0, u->finished ? "The next one is yours." : "its ending.");
    float w = T(u, 60, 512, 416, F_REGULAR, 32, 42, LEFT, 0, "Carry on");
    box(u, 60, 558, w, 2, INK);
    btn(u, 0, 0, 536, 724, A_UNPICK, 0);
}

static const char *KEYS[3] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
void draw_search(Ui *u) {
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
void draw_found(Ui *u) {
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
int passage_screens(Ui *u, int page, bool draw, int *after) {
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
void draw_passages(Ui *u) {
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
void draw_sleep(Ui *u) {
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
