/* The digests of an overlay.json, named anew after a change of the ground. */
#ifndef CORE_RELIST_H
#define CORE_RELIST_H

#include "core/zip.h"

/* The text of an overlay.json with the digests of each level overlay and of the converted file under it as they are now. Nothing else in
 * the text changes. overlay_file answers the bytes of an overlay by the path of the list and its name in it. */
[[nodiscard]] Bytes relist(Bytes list, const ZipFiles *pack, const char *path, Bytes (*overlay_file)(const char *list, const char *file));

#endif
