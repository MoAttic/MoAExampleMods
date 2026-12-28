/* The light bake of the author. It bakes the light of every Rage Wars level that has a profile, from the pack that the game made of the
 * cartridge. The program of the player holds no command for it. */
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

static long number_of(const char *value, long least)
{
    char *end;
    long out = strtol(value, &end, 10);
    NEED(end != value && !*end && out >= least && out <= INT_MAX, "%s is no number from %ld", value, least);
    return out;
}

int main(int count, char **arguments)
{
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        (void)fprintf(stderr, "lightbake: %s\n", fail_message);
        return 1;
    }
    NEED(count >= 5, "usage: lightbake images|tiles <pack of the game> <archive> <number of threads> [<level> ...]");
    bool tiles = !strcmp(arguments[1], "tiles");
    NEED(tiles || !strcmp(arguments[1], "images"), "%s is no form of light: images or tiles", arguments[1]);
    parallel_limit((size_t)number_of(arguments[4], 1));
    Ints numbers = {0};
    for (int i = 5; i < count; i++) {
        PUSH(&numbers, (int)number_of(arguments[i], 0));
    }
    Bytes made = ragewars_light(read_file(arguments[2]), tiles, numbers, tell);
    FILE *file = fopen(arguments[3], "wb");
    NEED(file, "%s cannot be written", arguments[3]);
    bool whole = fwrite(made.data, 1, made.size, file) == made.size;
    NEED(!fclose(file) && whole, "%s cannot be written", arguments[3]);
    (void)printf("%s: %zu bytes, sha256 %s\n", arguments[3], made.size, sha256_text(made));
    mem_free_all();
    return 0;
}
