/* Refuses game content in a repository. A file is judged by its bytes and never by its name. */
#ifndef TOOLS_CLEAN_GATE_H
#define TOOLS_CLEAN_GATE_H

#include "core/common.h"

/* Why a file may not be tracked, or NULL. */
[[nodiscard]] const char *gate_judge(const char *path, Bytes data);

#endif
