/* Refuses an external name of the library that a game could have too. */
#ifndef TOOLS_NAME_GATE_H
#define TOOLS_NAME_GATE_H

#include "core/common.h"

typedef struct {
    size_t names;      /* that the table defines */
    const char *wrong; /* the lines that src/core/symbols.h lacks, empty for a good library */
} NameReport;

/* Judges what nm -g --defined-only prints of a library. */
[[nodiscard]] NameReport names_judge(const char *table);

#endif
