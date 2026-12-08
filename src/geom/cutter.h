#pragma once
#include "doc/doc.h"

enum { TRIM_MULTIPLE, TRIM_SINGLE, TRIM_WHOLE };
// Cut against the original drawing topology. Commits once, only if something changes.
int cutter_sweep(Doc *d, const V2 *gesture, int count, int mode, bool all_layers);
