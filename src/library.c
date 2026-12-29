#include <ctype.h>
#include "library.h"
#include "epub.h"
#include <dirent.h>
#include <sys/stat.h>

static char *chomp(char *s) { s[strcspn(s, "\r\n")] = 0; return s; }

static void load_stock(Library *l, const char *dir) {
    char path[1024], line[512];
    snprintf(path, sizeof path, "%s/stock-lines.txt", dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    int stage = -1, n = 0;
    while (fgets(line, sizeof line, f)) {
        chomp(line);
        if (line[0] == '#') { stage++; n = 0; }
        else if (line[0] && stage >= 0 && stage < STAGES && n < LINES_PER_STAGE) l->stock[stage][n++] = xstrdup(line);
    }
    fclose(f);
}
/* sections.txt: "# Name | line" followed by one title per line */
static void load_sections(Library *l, const char *dir) {
    char path[1024], line[512];
    snprintf(path, sizeof path, "%s/sections.txt", dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        chomp(line);
        if (!strncmp(line, "# ", 2)) {
            Section s = {0};
            char *bar = strstr(line, " | ");
            s.line = xstrdup(bar ? bar + 3 : "");
            if (bar) *bar = 0;
            s.name = xstrdup(line + 2);
            PUSH(l->sections, s);
        } else if (line[0] && line[0] != ';' && l->sections.n)
            PUSH(l->sections.d[l->sections.n - 1].titles, xstrdup(line));
    }
    fclose(f);
}
/* focus.txt: one title per line, four at most */
static void load_focus(Library *l, const char *dir) {
    char path[1024], line[512];
    snprintf(path, sizeof path, "%s/focus.txt", dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (l->n_focus < 4 && fgets(line, sizeof line, f)) {
        chomp(line);
        if (line[0]) l->focus[l->n_focus++] = xstrdup(line);
    }
    fclose(f);
}
/* The companion app reads and writes the same file, so it is never left half written. */
void lib_set_focus(Library *l, const char *const *titles, int n) {
    char *kept[4], tmp[1040];
    if (n > 4) n = 4;
    for (int i = 0; i < n; i++) kept[i] = xstrdup(titles[i]);    /* they may be the old list's own */
    for (int i = 0; i < l->n_focus; i++) free(l->focus[i]);
    for (int i = 0; i < n; i++) l->focus[i] = kept[i];
    l->n_focus = n;
    snprintf(tmp, sizeof tmp, "%s.tmp", l->focus_path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    for (int i = 0; i < n; i++) fprintf(f, "%s\n", l->focus[i]);
    if (!fclose(f)) rename(tmp, l->focus_path);
}
/* authors.txt: "Name | line" */
static void load_authors(Library *l, const char *dir) {
    char path[1024], line[512];
    snprintf(path, sizeof path, "%s/authors.txt", dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f) && l->n_authors < 128) {
        chomp(line);
        char *bar = strstr(line, " | ");
        if (!bar || line[0] == ';') continue;
        *bar = 0;
        l->authors[l->n_authors].name = xstrdup(line);
        l->authors[l->n_authors++].line = xstrdup(bar + 3);
    }
    fclose(f);
}
const char *lib_author_line(const Library *l, const char *author) {
    for (int i = 0; i < l->n_authors; i++) if (!strcmp(l->authors[i].name, author)) return l->authors[i].line;
    return NULL;
}

static char *field(char **p) {
    char *s = *p, *t = strchr(s, '\t');
    if (t) { *t = 0; *p = t + 1; } else *p = s + strlen(s);
    return s;
}
static void load_state(Library *l) {
    FILE *f = fopen(l->state_path, "r");
    if (!f) return;
    static char line[4096];
    while (fgets(line, sizeof line, f)) {
        chomp(line);
        char *p = line, *kind = field(&p);
        if (!strcmp(kind, "stats")) { l->words_read = atof(field(&p)); l->seconds_read = atof(field(&p)); l->next_deal = atoi(field(&p)); }
        else if (!strcmp(kind, "book")) {
            LBook b = {0};
            b.path = xstrdup(field(&p)); b.title = xstrdup(field(&p)); b.author = xstrdup(field(&p));
            b.chapter = atoi(field(&p)); b.para = atoi(field(&p)); b.off = atoi(field(&p));
            b.page = atoi(field(&p)); b.pages = atoi(field(&p));
            b.finishes = atoi(field(&p)); b.deal = atoi(field(&p)); b.opened = atol(field(&p));
            b.quote = xstrdup(field(&p));
            PUSH(l->books, b);
        }
    }
    fclose(f);
}
void lib_save(const Library *l) {
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.new", l->state_path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "stats\t%.0f\t%.0f\t%d\n", l->words_read, l->seconds_read, l->next_deal);
    for (int i = 0; i < l->books.n; i++) {
        const LBook *b = &l->books.d[i];
        fprintf(f, "book\t%s\t%s\t%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%ld\t%s\n", b->path, b->title, b->author,
                b->chapter, b->para, b->off, b->page, b->pages, b->finishes, b->deal, b->opened, b->quote);
    }
    bool ok = !ferror(f);
    ok = !fclose(f) && ok;
    if (ok && !rename(tmp, l->state_path) && !l->keep_retitled)   /* never leave a half-written state file */
        remove(l->retitled_path);             /* the new names are now remembered */
}
void lib_open(Library *l, const char *data_dir, const char *asset_dir) {
    memset(l, 0, sizeof *l);
    mkdir(data_dir, 0755);
    snprintf(l->state_path, sizeof l->state_path, "%s/state.tsv", data_dir);
    snprintf(l->retitled_path, sizeof l->retitled_path, "%s/retitled.txt", data_dir);
    load_stock(l, asset_dir);
    load_sections(l, data_dir);
    snprintf(l->focus_path, sizeof l->focus_path, "%s/focus.txt", data_dir);
    load_focus(l, data_dir);
    load_authors(l, data_dir);
    load_state(l);
}
static void one_line(char *s) { for (; *s; s++) if (*s == '\t' || *s == '\n' || *s == '\r') *s = ' '; }

/* retitled.txt, written by the companion app: books (relative to the books folder) whose
   title or author changed inside the file, so what we remembered must be read again. */
static void reread(Library *l, const char *books_dir) {
    char line[1024], path[2100];
    FILE *f = fopen(l->retitled_path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        chomp(line);
        snprintf(path, sizeof path, "%s/%s", books_dir, line);
        for (int i = 0; i < l->books.n; i++) {
            if (strcmp(l->books.d[i].path, path)) continue;
            Book *bk = epub_open(path, true);
            if (!bk) break;
            free(l->books.d[i].title); free(l->books.d[i].author);
            l->books.d[i].title = xstrdup(bk->title); l->books.d[i].author = xstrdup(bk->author);
            one_line(l->books.d[i].title); one_line(l->books.d[i].author);
            epub_free(bk);
        }
    }
    fclose(f);
}
static void scan(Library *l, const char *dir, int depth) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char path[1024];
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(path, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (depth < 4) scan(l, path, depth + 1); continue; }
        size_t n = strlen(path);
        if (n < 5 || strcasecmp(path + n - 5, ".epub")) continue;
        int i = 0;
        while (i < l->books.n && strcmp(l->books.d[i].path, path)) i++;
        if (i < l->books.n) { l->books.d[i].present = true; continue; }
        Book *bk = epub_open(path, true);
        if (!bk) continue;
        LBook b = {0};
        b.path = xstrdup(path); b.title = xstrdup(bk->title); b.author = xstrdup(bk->author);
        one_line(b.title); one_line(b.author);
        b.quote = xstrdup(""); b.present = true; b.deal = l->next_deal++;
        PUSH(l->books, b);
        epub_free(bk);
    }
    closedir(d);
}
/* An EPUB's author field may hold translators and editors, and "Last, First". */
typedef struct { char name[96], last[64]; } Who;
static bool suffix(const char *t) {
    static const char *const w[] = {"Jr.", "Jr", "Sr.", "Sr", "II", "III", "IV", "PhD", "Ph.D.", "M.D.", "MD"};
    for (size_t i = 0; i < sizeof w / sizeof *w; i++) if (!strcasecmp(t, w[i])) return true;
    return false;
}
/* "Le Guin" and "von Franz" are surnames; "Neil Gaiman" is a whole name. */
static bool surname_only(const char *t) {
    static const char *const p[] = {"le ", "la ", "de ", "del ", "della ", "da ", "di ", "du ", "van ", "von ", "der ", "st. "};
    if (!strchr(t, ' ')) return true;
    for (size_t i = 0; i < sizeof p / sizeof *p; i++) if (!strncasecmp(t, p[i], strlen(p[i]))) return true;
    return false;
}
static int people(const char *author, Who *who, int most) {
    char copy[512], *tok[24];
    int n = 0, k = 0;
    snprintf(copy, sizeof copy, "%s", author);
    char *more = strpbrk(copy, ";&");                     /* those listed after are not the author */
    if (more) *more = 0;
    if ((more = strstr(copy, " and "))) *more = 0;
    for (char *p = copy; p && n < 24;) {
        char *comma = strchr(p, ',');
        if (comma) *comma = 0;
        while (*p == ' ') p++;
        size_t len = strlen(p);
        while (len && p[len - 1] == ' ') p[--len] = 0;
        if (*p && !suffix(p)) tok[n++] = p;
        p = comma ? comma + 1 : NULL;
    }
    bool pairs = n > 1 && n % 2 == 0 && surname_only(tok[0]);
    for (int i = 0; i < n && k < most; i += pairs ? 2 : 1, k++) {
        const char *space = strrchr(tok[i], ' ');
        if (pairs) {
            snprintf(who[k].name, sizeof who[k].name, "%s %s", tok[i + 1], tok[i]);
            snprintf(who[k].last, sizeof who[k].last, "%s", tok[i]);
        } else {
            snprintf(who[k].name, sizeof who[k].name, "%s", tok[i]);
            snprintf(who[k].last, sizeof who[k].last, "%s", space ? space + 1 : tok[i]);
        }
    }
    return k;
}
static bool holds(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    for (; n && *hay; hay++) if (!strncasecmp(hay, needle, n)) return true;
    return false;
}
/* Of several: the one the title names, else the one with most books here, else the first. */
void lib_main_author(const char *author, const char *title, const Library *l, char *out, size_t max) {
    Who who[8];
    int k = people(author, who, 8), best = 0, score = -1;
    for (int i = 0; i < k && k > 1; i++) {
        int s = holds(title, who[i].last) ? 100000 : 0;
        for (int b = 0; l && b < l->books.n; b++) s += holds(l->books.d[b].author, who[i].last);
        if (s > score) { score = s; best = i; }
    }
    snprintf(out, max, "%s", k ? who[best].name : author);
}
void lib_scan(Library *l, const char *dir) {
    scan(l, dir, 0);
    reread(l, dir);
    for (int i = 0; i < l->books.n; i++) {
        char name[96];
        lib_main_author(l->books.d[i].author, l->books.d[i].title, l, name, sizeof name);
        free(l->books.d[i].by);
        l->books.d[i].by = xstrdup(name);
    }
}

Stage lib_stage(const LBook *b, long now) {
    if (!b->opened || b->pages <= 0) return ST_NOT_STARTED;
    if (b->page >= b->pages) return b->finishes >= 2 ? ST_AGAIN : ST_FINISHED;
    if (now - b->opened > 30L * 86400) return ST_ASIDE;
    int pct = b->page * 100 / b->pages;
    return pct < 20 ? ST_BEGUN : pct < 45 ? ST_THIRD : pct <= 75 ? ST_HALF : ST_NEARLY;
}
const char *lib_status(const LBook *b, long now) {
    static const char *w[] = {"not started", "just begun", "a third read", "half read", "nearly done",
                              "finished", "read twice", "set aside"};
    return w[lib_stage(b, now)];
}
/* Each book is dealt one line per stage; 7 is coprime to 25, so no two of 25 books share one. */
const char *lib_line(const Library *l, const LBook *b, long now) {
    Stage s = lib_stage(b, now);
    const char *t = l->stock[s][(b->deal * 7 + (int)s * 3) % LINES_PER_STAGE];
    return t ? t : "";
}
void lib_place(const LBook *b, const char *before, char *out, size_t max) {
    if (b->page > 0) snprintf(out, max, "%spage %d", before, b->page);
    else if (max) out[0] = 0;
}
int lib_wpm(const Library *l) {
    if (l->seconds_read < 300) return 230;
    int w = (int)(l->words_read * 60 / l->seconds_read);
    return w < 80 ? 80 : w > 700 ? 700 : w;
}

/* the length of a volume word at s ("vol.", "book", "#"...), or 0 */
static int volume_word(const char *s) {
    static const char *const word[] = {"volume", "vol.", "vol", "book", "tome", "part", "no.", "#"};
    for (size_t i = 0; i < sizeof word / sizeof *word; i++)
        if (!strncasecmp(s, word[i], strlen(word[i]))) return (int)strlen(word[i]);
    return 0;
}

/* three letters for a series: "The Lord of the Rings" is LOR, "A Song of Ice and Fire" SIF, "Dune" DUN */
static void initials(const char *s, int len, char out[16]) {
    const char *word[24];
    int size[24], n = 0, strong = 0;
    for (const char *p = s, *stop = s + len; p < stop && n < 24;) {
        while (p < stop && strchr(" ,:-.([", *p)) p++;
        const char *a = p;
        while (p < stop && !strchr(" ,:-.([", *p)) p++;
        int l = (int)(p - a);
        if (!l || (l == 1 && (*a == 'A' || *a == 'a')) || (l == 3 && !strncasecmp(a, "the", 3))
            || (l == 2 && !strncasecmp(a, "an", 2))) continue;
        word[n] = a; size[n++] = l;
    }
    static const char *const little[] = {"of", "in", "on", "to", "and"};
    bool weak[24] = {0};
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < 5; k++)
            if (size[i] == (int)strlen(little[k]) && !strncasecmp(word[i], little[k], size[i])) weak[i] = true;
        strong += !weak[i];
    }
    int used = 0, letters = 0;
    for (int i = 0; i < n && letters < 3; i++) {
        if (strong >= 3 && weak[i]) continue;
        /* too few words: the rest of the letters come from the last one */
        int take = i == n - 1 ? 3 - letters : 1;
        for (const char *p = word[i]; take && p < word[i] + size[i] && used < 12; take--, letters++) {
            out[used++] = (char)toupper((unsigned char)*p++);
            while (p < word[i] + size[i] && ((unsigned char)*p & 0xC0) == 0x80) out[used++] = *p++;
        }
    }
    out[used] = 0;
}

const char *lib_shown(const char *title) {
    static char held[64][256];          /* several titles are drawn together */
    static int next;
    for (const char *p = title; *p; p++) {
        if (p > title && !strchr(" ([,:-", p[-1]) && *p != '#') continue;
        int w = volume_word(p);
        if (!w) continue;
        const char *num = p + w;
        while (*num == ' ') num++;
        const char *end = num;
        if (isdigit((unsigned char)*end)) while (isdigit((unsigned char)*end) && end - num < 3) end++;
        else while (*end && strchr("ivxlIVXL", *end)) end++;
        if (end == num || isalnum((unsigned char)*end)) continue;

        const char *sub = NULL, *rest = end, *series = title;
        int len = 0, series_len = (int)(p - title);
        bool closed = *rest == ')' || *rest == ']';
        if (closed) rest++;
        const char *q = rest;
        while (*q == ' ') q++;
        if (closed && !*q) {                        /* "Subtitle (Series, Book 2)" */
            const char *open = p;
            while (open > title && *open != '(' && *open != '[') open--;
            if (*open != '(' && *open != '[') continue;
            series = open + 1; series_len = (int)(p - series);
            while (open > title && strchr(" ,:-", open[-1])) open--;
            sub = title; len = (int)(open - title);
        } else {                                    /* "Series, Book 2: Subtitle" */
            int mark = *q == ':' ? 1 : (*q == ',' || *q == '.' || *q == '-') && q[1] == ' ' ? 1
                     : (!strncmp(q, "\xE2\x80\x93", 3) || !strncmp(q, "\xE2\x80\x94", 3)) ? 3 : 0;
            if (!mark) continue;
            q += mark;
            while (*q == ' ') q++;
            sub = q; len = (int)strlen(q);
        }
        if (len <= 0) continue;
        /* two figures, roman ones too, so that 02 comes before 10 */
        int number = 0, last = 0;
        if (isdigit((unsigned char)*num)) number = atoi(num);
        else for (const char *r = end; r-- > num;) {
            int c = tolower((unsigned char)*r), v = c == 'i' ? 1 : c == 'v' ? 5 : c == 'x' ? 10 : 50;
            number += v < last ? -v : v;
            last = v;
        }
        char *out = held[next = (next + 1) % 64], n[16];
        snprintf(n, sizeof n, "%02d", number);
        char three[16];
        initials(series, series_len, three);
        snprintf(out, sizeof held[0], "%s %s: %.*s", *three ? three : "Vol.", n, len, sub);
        return out;
    }
    return title;
}
