/* groundpack make <pack> <source> <pack file>
 * groundpack list <pack file> <overlay.json>
 * groundpack audit <pack> <source> <report.json>
 *
 * A change of the ground of an arena, on the machine of the author. The installer refuses a navmesh of the old ground, and navbake needs a
 * pack of the new one. make writes the converted files alone, with no overlay on them. After the bakes, list names the digests of the
 * overlays and of the level files under them anew. An overlay of anything but a level keeps its line, and a pack that holds no file under
 * an overlay is refused.
 *
 * audit writes the measures of the import audit, each fighter with its source beside it, also for a pack that the audit refuses. */
#include <stdio.h>

#include "core/files.h"
#include "core/relist.h"
#include "core/zip.h"
#include "install/install.h"

static void write_whole(const char *path, Bytes data)
{
    FILE *file = fopen(path, "wb");
    NEED(file, "%s cannot be written", path);
    bool whole = fwrite(data.data, 1, data.size, file) == data.size;
    NEED(!fclose(file) && whole, "%s cannot be written", path);
    printf("%s: %zu bytes\n", path, data.size);
}

/* The bytes of an overlay file that lies beside its list. */
static Bytes beside(const char *list, const char *file)
{
    const char *end = strrchr(list, '/');
    return read_file(end ? text("%.*s/%s", (int)(end - list), list, file) : file);
}

int main(int count, char **arguments)
{
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        fprintf(stderr, "groundpack: %s\n", fail_message);
        return 1;
    }
    if (count == 5 && !strcmp(arguments[1], "make")) {
        write_whole(arguments[4], pack_ground(converter_find(arguments[2]), arguments[3]));
    } else if (count == 5 && !strcmp(arguments[1], "audit")) {
        write_whole(arguments[4], json_write(pack_audit(converter_find(arguments[2]), arguments[3]), false));
    } else {
        NEED(count == 4 && !strcmp(arguments[1], "list"),
             "usage: groundpack make <pack> <source> <pack file>, groundpack list <pack file> <overlay.json>, or groundpack audit <pack> "
             "<source> <report.json>");
        ZipFiles pack = zip_read(read_file(arguments[2]));
        write_whole(arguments[3], relist(read_file(arguments[3]), &pack, arguments[3], beside));
    }
    mem_free_all();
    return 0;
}
