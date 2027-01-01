/* host <folder>: a made game that scans a folder with no image in it. Its own functions have names that the library uses inside. */
#include <stdio.h>
#include <string.h>

#include "moa_example_mods.h"

const char *text(const char *value);
void fail(const char *why);

const char *text(const char *value) { return value; }
void fail(const char *why) { (void)fprintf(stderr, "host: %s\n", why); }

static bool go_on(const MoaModsProgress *progress, void *context)
{
    (void)context;
    return progress->fraction <= 1;
}

int main(int count, char **arguments)
{
    static MoaModsScan scan;
    static MoaModsRom rom;
    if (count != 2) {
        fail(text("usage: host <folder>"));
        return 2;
    }
    const MoaModsFolders folders = {.roms = arguments[1], .user = arguments[1]};
    if (moa_mods_scan(&folders, go_on, NULL, &scan) != MOA_MODS_OK || scan.count || scan.current) {
        fail(scan.message);
        return 1;
    }
    if (moa_mods_install(&folders, &scan, go_on, NULL) != MOA_MODS_OK || moa_mods_identify(arguments[0], &rom) != MOA_MODS_UNKNOWN) {
        fail("the library takes a program for an image");
        return 1;
    }
    return 0;
}
