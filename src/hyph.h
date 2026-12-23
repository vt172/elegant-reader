#pragma once
#include "util.h"
/* Liang hyphenation from a libhyphen .dic file. */
int hyph_load(const char *path);
/* Sets can[i] = true when the ASCII-letter word may be broken before byte i. */
void hyph_word(const char *word, int len, bool *can);
