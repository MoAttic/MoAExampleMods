/* monkeywars-modinstaller --pack <id> --source <your ROM or disc> [--user <the MonkeyWars user folder>] */
#include <stdio.h>

#include "install/install.h"

static int usage(FILE *out)
{
    fprintf(out,
            "Makes a MonkeyWars pack from your own ROM or disc.\n\n"
            "monkeywars-modinstaller --pack <id> --source <your ROM or disc> [--user <the MonkeyWars user folder>]\n\n"
            "Packs: %s\n",
            converter_names());
    return out == stdout ? 0 : 2;
}

int main(int count, char **arguments)
{
    const char *pack = nullptr, *source = nullptr, *user = nullptr;
    for (int i = 1; i < count; i++) {
        const char *name = arguments[i];
        if (!strcmp(name, "--help")) {
            return usage(stdout);
        }
        if (!strcmp(name, "--version")) {
            printf("MonkeyWars mod installer %s\n", INSTALLER_VERSION);
            return 0;
        }
        const char **value = !strcmp(name, "--pack")     ? &pack
                             : !strcmp(name, "--source") ? &source
                             : !strcmp(name, "--user")   ? &user
                                                         : nullptr;
        if (!value || i + 1 == count) {
            fprintf(stderr, "install: %s is no argument, or its value is missing\n", name);
            return usage(stderr);
        }
        *value = arguments[++i];
    }
    if (!pack || !source) {
        return usage(stderr);
    }
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        fprintf(stderr, "install: %s\n", fail_message);
        return 1;
    }
    const Converter *converter = converter_find(pack);
    const char *folder = user_folder(user);
    printf("install: %s\n", pack_install(converter, pack_build(converter, source), folder));
    mem_free_all();
    return 0;
}
