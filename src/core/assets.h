/* The schemas and overlays of this repository, which the build puts into the program as one archive. */
#ifndef CORE_ASSETS_H
#define CORE_ASSETS_H

#include "core/json.h"
#include "core/zip.h"

/* The bytes of a file by its path in the repository. */
[[nodiscard]] Bytes asset(const char *path);
/* A JSON file by its path in the repository. It is read once. */
[[nodiscard]] const Json *asset_json(const char *path);
/* Every file, sorted by path. */
[[nodiscard]] const ZipFiles *assets(void);
/* Drops what was read, for a caller that frees the memory of a run. */
void assets_forget(void);

#endif
