/* Linked into the tests by `make screens`: notes a fingerprint of every screen they draw, so that a
   change meant to leave the look alone can be shown to have left it alone. */
#include <stdio.h>
#include <stdlib.h>
#include "ui.h"

void __real_ui_draw(Ui *u, Canvas *c);
void __wrap_ui_draw(Ui *u, Canvas *c) {
    __real_ui_draw(u, c);
    unsigned long long h = 1469598103934665603ULL;
    for (long i = 0; i < (long)c->w * c->h; i++) h = (h ^ c->px[i]) * 1099511628211ULL;
    const char *to = getenv("SCREENS");
    FILE *f = to ? fopen(to, "a") : NULL;
    if (f) { fprintf(f, "%016llx\n", h); fclose(f); }
}
