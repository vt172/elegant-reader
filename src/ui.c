/* Events in, screens out: what each tap does, and the life of the interface.
   Coordinates are those of the approved mockup (536 x 724), scaled to the panel: 2x on the Kindle. */
#include "ui_internal.h"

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
void begin_again(Ui *u) {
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

/* Four books at most may be in focus. */
static bool is_focused(Ui *u, int book) {
    const char *titles[5];
    return in_focus(titles, focused(u, titles), u->lib.books.d[book].title) >= 0;
}
static void set_focused(Ui *u, int book, bool on) {
    const char *titles[5], *title = u->lib.books.d[book].title;
    int n = focused(u, titles), at = in_focus(titles, n, title);
    if (on && at < 0 && n < 4) titles[n++] = title;
    else if (!on && at >= 0) { memmove(titles + at, titles + at + 1, sizeof *titles * (size_t)(n - at - 1)); n--; }
    else return;
    lib_set_focus(&u->lib, titles, n);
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
    case A_TAKE:
        set_focused(u, arg, !is_focused(u, arg));
        if (u->screen != S_CHOOSE) {                  /* found by name: show it in its place in the list */
            u->reveal = arg;
            return go(u, S_CHOOSE);
        }
        return R_PAGE;
    case A_FOCUS: {
        bool had = is_focused(u, u->pick);
        set_focused(u, u->pick, !had);
        if (!had) return go(u, u->from);
        Stage st = lib_stage(&u->lib.books.d[u->pick], time(NULL));
        if (st == ST_FINISHED || st == ST_AGAIN) return go(u, u->from);   /* nothing was given up */
        u->finished = false;
        return go(u, S_FAREWELL);
    }
    case A_FINISH: {
        LBook *b = &u->lib.books.d[u->pick];
        if (u->pick == u->cur) finish_count(u);        /* or the end of the count would write over the mark */
        set_focused(u, u->pick, false);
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
/* What lies under the finger; the last drawn is on top. */
static const Button *button_at(const Ui *u, float x, float y) {
    for (int i = u->buttons.n - 1; i >= 0; i--) {
        const Button *b = &u->buttons.d[i];
        if (x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h) return b;
    }
    return NULL;
}
static bool is_switch(const Ui *u, const Button *b) { return u->screen == S_DEVICE && (b->a == A_WIFI || b->a == A_SYNC); }
static Refresh tap(Ui *u, int x, int y) {
    float mx = x / u->s, my = y / u->s;
    const Button *b = button_at(u, mx, my);
    if (b) return is_switch(u, b) ? flip(u, b->a) : act(u, b->a, b->arg);
    if (u->screen == S_READ) {
        if (my < 90) return go(u, S_MENU);
        return turn(u, mx < 134 ? -1 : 1);
    }
    if (my < 90 && library_page(u->screen)) { u->bar = true; return R_PAGE; }
    return R_NONE;
}
static void set_light(Ui *u, int v) { u->cfg.dev.set_light(v < 0 ? 0 : v > 24 ? 24 : v); }
static void set_light_at(Ui *u, float mx) { set_light(u, (int)((mx - TRACK_X) / TRACK_W * 24 + .5f)); }
/* Sideways: the next of whatever there are more of. */
static Refresh swipe(Ui *u, int dir) {
    u->bar = false;
    switch (u->screen) {
    case S_READ: return turn(u, dir);
    case S_CONTENTS: u->contents_page += dir; break;
    case S_NOTES: u->leaf += dir; break;
    case S_ALL: case S_CHOOSE: u->view_page += dir; break;
    case S_SECTION: u->section_page += dir; break;
    case S_FOUND: u->found_page += dir; break;
    case S_PASSAGES: u->passage_page += dir; break;
    case S_DICT:
        if (u->dict_page + dir < 0 || u->dict_page + dir >= u->dict_pages) return R_NONE;
        u->dict_page += dir; break;
    default: return R_NONE;
    }
    return R_PAGE;
}
/* Held, away from a page: a switch opens its screen, a book its choices. */
static Refresh hold(Ui *u, Event e) {
    const Button *b = button_at(u, e.x / u->s, e.y / u->s);
    if (b && is_switch(u, b)) return act(u, b->a, b->arg);
    if (b && b->a == A_OPEN) {
        u->from = u->screen; u->pick = b->arg;
        return go(u, S_PICK);
    }
    return tap(u, e.x, e.y);
}
/* The French dictionary where it has been added and the text is French, else the one that ships. */
static void look_up(Ui *u, const char *word) {
    free(u->entry.word); free(u->entry.text);
    u->entry = (Entry){0};
    if (french(u)) {
        u->entry = dict_lookup_fr(u->cfg.data_dir, word);
        if (!u->entry.word) u->entry = dict_lookup_fr(u->cfg.asset_dir, word);
    }
    if (!u->entry.word) {
        u->entry = dict_lookup(u->cfg.data_dir, word);
        if (!u->entry.text) {
            free(u->entry.word);
            u->entry = dict_lookup(u->cfg.asset_dir, word);
        }
    }
    u->dict_page = 0;
    u->dict_pages = dict_break(u);
}
/* Held on the page: a word to look up; held and dragged: a passage to keep. */
static Refresh hold_word(Ui *u, Event e, bool dragged) {
    char word[64], other[64];
    int a = word_at(u, e.x0, e.y0, word, sizeof word);
    if (a < 0) return R_NONE;
    if (dragged) {
        int b = word_at(u, e.x, e.y, other, sizeof other);
        if (b >= 0 && b != a) { highlight(u, a, b); return R_NONE; }
    }
    look_up(u, word);
    return go(u, S_DICT);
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
        if (slider) set_light_at(u, e.x / u->s);   /* the knob waits for the finger to lift */
        return R_NONE;
    case E_DRAG_END:
        if (slider) { set_light_at(u, e.x / u->s); return R_FAST; }
        return R_NONE;
    case E_SWIPE:
        if (slider) { set_light_at(u, e.x / u->s); return R_FAST; }
        if (edge && dy * dy > dx * dx) {
            set_light(u, u->cfg.dev.light() + (int)(-dy / 25));
            return R_NONE;
        }
        return dx * dx < dy * dy ? R_NONE : swipe(u, dx < 0 ? 1 : -1);
    case E_HOLD: return u->screen == S_READ ? hold_word(u, e, dx * dx + dy * dy > 30 * 30) : hold(u, e);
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
