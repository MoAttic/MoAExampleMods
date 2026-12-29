/* packfacts: prints the facts of one arena of a pack for `cakeunbake parity`. */
#include <stdio.h>

#include "facts.h"

int main(int count, char **arguments)
{
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        fprintf(stderr, "packfacts: %s\n", fail_message);
        return 1;
    }
    NEED(count == 3, "usage: packfacts <pack file> <folder of the arena in it>");
    ZipFiles files = zip_read(read_file(arguments[1]));
    Pack pack = facts_pack(&files);
    Bytes made = json_write(facts_of(&pack, arguments[2]), true);
    bool whole = fwrite(made.data, 1, made.size, stdout) == made.size;
    NEED(!fflush(stdout) && whole, "the facts cannot be written");
    mem_free_all();
    return 0;
}
