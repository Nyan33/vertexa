#pragma once
#include "doc/doc.h"

extern const char *TEXT_FONT_NAMES[TEXT_FONT_COUNT];

// Decode one UTF-8 scalar, substituting U+FFFD for malformed bytes.
int text_utf8_next(const char **s);
int text_utf8_encode(int cp, char out[4]);
// Build or replace the cached vector outline. The placement matrix maps the
// top-left of the line box into drawing space. Nothing changes on failure.
bool text_rebuild(Item *it, const char *text, int font, float size);
