#pragma once
#include "epub.h"
#include "text.h"
/* All sizes here are in device pixels. */
typedef struct {
    int px, line_h, width, indent;
    int lines;             /* lines on an ordinary page */
    int first_lines;       /* lines on a chapter opening page */
    int drop_px;           /* drop capital size */
    int end_lines;         /* room the chapter-end ornament needs, in lines */
} Style;
typedef struct { int para, start, len, x, w; bool italic, hyphen; } Run;  /* x relative to the column */
typedef struct { int first, count; bool indented; } Line;
typedef struct { int first, count; int words; } Page;   /* lines [first, first+count) */
typedef struct {
    VEC(Run) runs;
    VEC(Line) lines;
    VEC(Page) pages;
    char drop[8];          /* the dropped capital, "" if none */
    int drop_w;
    bool end_on_own_page;
} Layout;
void layout_chapter(const Chapter *ch, const Style *st, Layout *out);
void layout_free(Layout *l);
/* page holding byte `off` of paragraph `para` */
int layout_find(const Layout *l, int para, int off);
