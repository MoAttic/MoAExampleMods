/* The light bake of the author. It bakes the light of every Rage Wars level that has a profile, from the pack that the game made of the
 * cartridge. The program of the player holds no command for it. */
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
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        (void)fprintf(stderr, "lightbake: %s\n", fail_message);
        return 1;
    }
    NEED(count == 3 || count == 4, "usage: lightbake <pack of the game> <ragewars-light.pk3> [<number of threads>]");
    long threads = count == 4 ? strtol(arguments[3], nullptr, 10) : 0;
    NEED(count == 3 || threads > 0, "%s is no number of threads", arguments[3]);
    parallel_limit((size_t)threads);
    Bytes made = ragewars_light(read_file(arguments[1]), tell);
    FILE *file = fopen(arguments[2], "wb");
    NEED(file, "%s cannot be written", arguments[2]);
    bool whole = fwrite(made.data, 1, made.size, file) == made.size;
    NEED(!fclose(file) && whole, "%s cannot be written", arguments[2]);
    (void)printf("%s: %zu bytes, sha256 %s\n", arguments[2], made.size, sha256_text(made));
    mem_free_all();
    return 0;
}
