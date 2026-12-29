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
    int note_px, note_line_h;   /* footnotes and captions */
    int hang;              /* only inside the layout: room on a note's first line for its mark */
} Style;
typedef struct { int para, start, len, x, w; bool italic, hyphen; int note; } Run;  /* x relative to the column; note: its mark, or -1 */
typedef struct {
    int first, count; bool indented;
    bool small;            /* a caption: set in the note size */
    int h;                 /* height */
    int pic;               /* the picture standing here, or -1 */
    int para, pic_w, pic_h;
} Line;
/* A footnote's text, broken to the column; runs name paragraphs of the note. */
typedef struct {
    VEC(Run) runs;
    VEC(Line) lines;
    int shown;             /* lines that fit at the foot of its page */
} NoteLay;
typedef struct {
    int first, count; int words;              /* lines [first, first+count) */
    int used;                                 /* their height */
    int note, notes;                          /* the footnotes marked here */
    int foot;                                 /* height of the foot, 0 for none */
} Page;
typedef struct {
    VEC(Run) runs;
    VEC(Line) lines;
    VEC(Page) pages;
    VEC(NoteLay) notes;
    char drop[8];          /* the dropped capital, "" if none */
    int drop_w;
    bool end_on_own_page;
} Layout;
void layout_chapter(const Chapter *ch, const Style *st, Layout *out);
void layout_free(Layout *l);
/* one footnote's paragraphs, broken to the column with room for its mark */
void layout_note(const Chapter *paras, const char *mark, const Style *st, Layout *out);
/* page holding byte `off` of paragraph `para` */
int layout_find(const Layout *l, int para, int off);
/* the paragraph and byte a page begins with; false for a page of no text */
bool layout_start(const Layout *l, int page, int *para, int *off);
