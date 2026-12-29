#include "counts.h"
#include <sys/stat.h>

bool counts_stamp(CountsKey *k) {
    struct stat st;
    if (stat(k->book_path, &st)) return false;
    k->size = st.st_size; k->mtime = st.st_mtime;
    return true;
}
/* The file's name, and the first line it must carry: everything the counts depend on. */
static bool describe(const CountsKey *k, int chapters, char *path, size_t pmax, char *head, size_t hmax) {
    uint32_t h = 2166136261u;
    for (const char *p = k->book_path; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    snprintf(path, pmax, "%s/counts/%08x", k->data_dir, (unsigned)h);
    const Style *s = k->style;
    int n = snprintf(head, hmax, "%d\t%s\t%lld\t%lld\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%d\t%s\n",
                     COUNTS_FORMAT, k->version, k->size, k->mtime,
                     s->px, s->line_h, s->width, s->indent, s->lines, s->first_lines, s->drop_px, s->end_lines, s->note_px, s->note_line_h,
                     chapters, k->book_path);
    return n > 0 && (size_t)n < hmax;
}
bool counts_load(const CountsKey *k, int *pages, int chapters) {
    char path[1100], head[1400], line[1400];
    if (!describe(k, chapters, path, sizeof path, head, sizeof head)) return false;
    FILE *f = fopen(path, "r");
    if (!f) return false;
    bool ok = fgets(line, sizeof line, f) && !strcmp(line, head);
    for (int i = 0; ok && i < chapters; i++) {
        char *end;
        if (!fgets(line, sizeof line, f)) { ok = false; break; }
        long n = strtol(line, &end, 10);
        ok = end != line && *end == '\n' && n >= 1 && n <= 1000000;   /* no newline: cut short */
        pages[i] = (int)n;
    }
    fclose(f);
    return ok;
}
void counts_save(const CountsKey *k, const int *pages, int chapters) {
    char path[1100], head[1400], dir[1100], tmp[1110];
    if (!describe(k, chapters, path, sizeof path, head, sizeof head)) return;
    snprintf(dir, sizeof dir, "%s/counts", k->data_dir);
    mkdir(dir, 0755);
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fputs(head, f);
    for (int i = 0; i < chapters; i++) fprintf(f, "%d\n", pages[i]);
    bool ok = !ferror(f);
    ok = !fclose(f) && ok;
    if (!ok || rename(tmp, path)) remove(tmp);
}
