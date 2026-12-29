#pragma once
#include "util.h"
/* GCIDE in dictd form: <dir>/gcide.index and the uncompressed <dir>/gcide.dict */
/* text is NULL if nothing was found; otherwise one paragraph per line,
   and a line that begins with byte 0x01 is a part of speech, set in italics. */
typedef struct { char *word; char *text; } Entry;
Entry dict_lookup(const char *dir, const char *word);
/* The Littré add-on: <dir>/littre.index, .dict and .forms, made by the companion app. word is NULL if it
   is not installed there. In the text, 0x02 begins a quotation and 0x03 a further headword. */
Entry dict_lookup_fr(const char *dir, const char *word);
/* Whether these paragraphs read as French: 1 or 0, or -1 if they are too short to say. */
int dict_french(char *const *paras, int n);
