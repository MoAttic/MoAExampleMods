/* name_gate <nm> <library>: judges every external name of a built library. */
#include <stdio.h>

#include "name_gate.h"

int main(int count, char **arguments)
{
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        fprintf(stderr, "name_gate: %s\n", fail_message);
        return 2;
    }
    NEED(count == 3 && !strchr(arguments[1], '\'') && !strchr(arguments[2], '\''), "usage: name_gate <nm> <library>");
    FILE *rows = popen(text("'%s' -g --defined-only '%s'", arguments[1], arguments[2]), "r");
    NEED(rows, "%s cannot be started", arguments[1]);
    Buffer table = {0};
    char part[4096];
    for (size_t size; (size = fread(part, 1, sizeof part, rows)) > 0;) {
        put(&table, part, size);
    }
    put_u8(&table, 0);
    NEED(!pclose(rows), "%s cannot read %s", arguments[1], arguments[2]);
    const NameReport report = names_judge((const char *)table.data);
    NEED(report.names, "%s has no external name", arguments[2]);
    const bool good = !*report.wrong;
    if (!good) {
        printf("src/core/symbols.h lacks these lines:\n%s", report.wrong);
    }
    printf("name_gate: %zu names\n", report.names);
    mem_free_all();
    return !good;
}
