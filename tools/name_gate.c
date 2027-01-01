#include "name_gate.h"

static const char PREFIX[] = "moa_mods_";

NameReport names_judge(const char *table)
{
    NameReport out = {.wrong = ""};
    while (*table) {
        const size_t size = strcspn(table, "\n");
        const char *line = text("%.*s", (int)size, table), *name = strrchr(line, ' ');
        table += size + (table[size] == '\n');
        /* A row is a place, a letter and a name. The other lines name the members of the library. */
        if (!name || name < line + 2 || name[-2] != ' ') {
            continue;
        }
        name++;
        out.names++;
        if (strncmp(name, PREFIX, strlen(PREFIX)) != 0) {
            out.wrong = text("%s#define %s %s%s\n", out.wrong, name, PREFIX, name);
        }
    }
    return out;
}
