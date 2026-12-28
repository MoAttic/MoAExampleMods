/* The light bake of the author. It bakes the light of every Rage Wars level that has a profile, from the pack that the game made of the
 * cartridge, and writes finished bakes as the files that MonkeyWars tracks. The program of the player holds no command for it. */
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#include "core/parallel.h"
#include "core/sha256.h"
#include "games/ragewars/ragewars.h"

static void tell(const char *line)
{
    (void)printf("light: %s\n", line);
    (void)fflush(stdout);
}

int main(int count, char **arguments)
{
    static const char usage[] = "usage: lightbake images <ragewars-light.pk3> <number of threads> <pack of the game>\n"
                                "       lightbake tiles <archive> <number of threads> <pack of the game> <ragewars-light.pk3> [<another edition> <its light>] ...";
    enum { FIRST = 4 }; /* the first pack */
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        (void)fprintf(stderr, "lightbake: %s\n", fail_message);
        return 1;
    }
    NEED(count > FIRST, "%s", usage);
    bool images = !strcmp(arguments[1], "images");
    NEED(images ? count == FIRST + 1 : !strcmp(arguments[1], "tiles") && count % 2 == 0, "%s", usage);
    char *end;
    long threads = strtol(arguments[3], &end, 10);
    NEED(!*end && threads > 0 && threads <= INT_MAX, "%s is no number of threads", arguments[3]);
    parallel_limit((size_t)threads);
    size_t packs = (size_t)(count - FIRST);
    RageBake *bakes = mem(packs, sizeof *bakes);
    for (size_t i = 0; !images && i < packs; i += 2) {
        bakes[i / 2] = (RageBake){read_file(arguments[FIRST + i]), read_file(arguments[FIRST + i + 1])};
    }
    Bytes made = images ? ragewars_light(read_file(arguments[FIRST]), tell) : ragewars_light_files(bakes, packs / 2, tell);
    FILE *file = fopen(arguments[2], "wb");
    NEED(file, "%s cannot be written", arguments[2]);
    bool whole = fwrite(made.data, 1, made.size, file) == made.size;
    NEED(!fclose(file) && whole, "%s cannot be written", arguments[2]);
    (void)printf("%s: %zu bytes, sha256 %s\n", arguments[2], made.size, sha256_text(made));
    mem_free_all();
    return 0;
}
