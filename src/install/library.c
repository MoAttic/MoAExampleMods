/* The calls of moa_example_mods.h for the games of this library. */
#include "install/install.h"

MoaModsStatus moa_mods_scan(const MoaModsFolders *folders, MoaModsProgressFn progress, void *context, MoaModsScan *out)
{
    return shelf_scan(shelf_here(), folders, progress, context, out);
}

MoaModsStatus moa_mods_install(const MoaModsFolders *folders, MoaModsScan *scan, MoaModsProgressFn progress, void *context)
{
    return shelf_install(shelf_here(), folders, scan, progress, context);
}

MoaModsStatus moa_mods_identify(const char *path, MoaModsRom *out) { return shelf_identify(shelf_here(), path, out); }
