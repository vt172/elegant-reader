#pragma once
#include "util.h"
/* GCIDE in dictd form: <dir>/gcide.index and the uncompressed <dir>/gcide.dict */
/* text is NULL if nothing was found; otherwise one paragraph per line,
   and a line that begins with byte 0x01 is a part of speech, set in italics. */
typedef struct { char *word; char *text; } Entry;
Entry dict_lookup(const char *dir, const char *word);
