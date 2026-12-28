/* monkeywars-modinstaller --pack <id> --source <your ROM or disc> [--user <the MonkeyWars user folder>]
 * monkeywars-modinstaller --bake-lighting [--user <the MonkeyWars user folder>] */
#include <stdio.h>
#include <stdlib.h>

#include "core/parallel.h"
#include "install/install.h"

static int usage(FILE *out)
{
    (void)fprintf(out,
            "Makes a MonkeyWars pack from your own ROM or disc, or bakes the light of your Rage Wars levels.\n\n"
            "monkeywars-modinstaller --pack <id> --source <your ROM or disc> [--user <the MonkeyWars user folder>]\n"
            "monkeywars-modinstaller --bake-lighting [--user <the MonkeyWars user folder>]\n\n"
            "Packs: %s\n"
            "--jobs <number> sets how many threads bake light, all cores when left out.\n",
            converter_names());
    return out == stdout ? 0 : 2;
}

static void tell(const char *line)
{
    (void)printf("light: %s\n", line);
    (void)fflush(stdout);
}

/* What the caller asks for. */
typedef struct {
    const char *pack, *source, *user, *jobs;
    bool bake_lighting;
} Asked;

static int work(const Asked *asked)
{
    jmp_buf trap;
    fail_trap = &trap;
    if (setjmp(trap)) {
        (void)fprintf(stderr, "install: %s\n", fail_message);
        fail_trap = nullptr;
        return 1;
    }
    long threads = asked->jobs ? strtol(asked->jobs, nullptr, 10) : 0;
    NEED(!asked->jobs || threads > 0, "%s is no number of threads", asked->jobs);
    parallel_limit((size_t)threads);
    const char *folder = user_folder(asked->user);
    if (asked->bake_lighting) {
        (void)printf("light: %s\n", light_install(folder, tell));
    } else {
        const Converter *converter = converter_find(asked->pack);
        (void)printf("install: %s\n", pack_install(converter, pack_build(converter, asked->source), folder));
    }
    mem_free_all();
    fail_trap = nullptr;
    return 0;
}

int main(int count, char **arguments)
{
    Asked asked = {0};
    for (int i = 1; i < count; i++) {
        const char *name = arguments[i];
        if (!strcmp(name, "--help")) {
            return usage(stdout);
        }
        if (!strcmp(name, "--version")) {
            (void)printf("MonkeyWars mod installer %s\n", INSTALLER_VERSION);
            return 0;
        }
        if (!strcmp(name, "--bake-lighting")) {
            asked.bake_lighting = true;
            continue;
        }
        const char **value = !strcmp(name, "--pack")     ? &asked.pack
                             : !strcmp(name, "--source") ? &asked.source
                             : !strcmp(name, "--user")   ? &asked.user
                             : !strcmp(name, "--jobs")   ? &asked.jobs
                                                         : nullptr;
        if (!value || i + 1 == count) {
            (void)fprintf(stderr, "install: %s is no argument, or its value is missing\n", name);
            return usage(stderr);
        }
        *value = arguments[++i];
    }
    if (asked.bake_lighting ?asked.pack || asked.source : !asked.pack || !asked.source) {
        return usage(stderr);
    }
    return work(&asked);
}
