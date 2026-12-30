/* Without an argument the wizard opens. With them one pack is made:
 * modinstaller --pack <id> --source <your ROM or disc> [--user <the MonkeyWars user folder>] */
#include <stdio.h>
#include <stdlib.h>

#include "core/parallel.h"
#include "install/install.h"
#include "install/window.h"

/* Only a build with maps bakes light, so only that one takes a number of threads. */
#if MODINSTALLER_MAPS
static const char JOBS[] = "--jobs", JOBS_USAGE[] = "--jobs <number> sets how many threads bake the light of a pack, all cores when left out.\n";
#else
static const char JOBS[] = "", JOBS_USAGE[] = "";
#endif

static int usage(FILE *out)
{
    (void)fprintf(out,
            "Brings the characters of your own ROM or disc into MonkeyWars.\n\n"
            "modinstaller opens the wizard. This makes one pack without it:\n"
            "modinstaller --pack <id> --source <your ROM or disc> [--user <the MonkeyWars user folder>]\n\n"
            "Packs: %s\n%s",
            converter_names(), JOBS_USAGE);
    return out == stdout ? 0 : 2;
}

/* What the caller asks for. */
typedef struct {
    const char *pack, *source, *user, *jobs;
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
    const Converter *converter = converter_find(asked->pack);
    (void)printf("install: %s\n", pack_install(converter, pack_build(converter, asked->source), folder));
    mem_free_all();
    fail_trap = nullptr;
    return 0;
}

int main(int count, char **arguments)
{
    if (count == 1) {
        return window_run(INSTALLER_VERSION);
    }
    Asked asked = {0};
    for (int i = 1; i < count; i++) {
        const char *name = arguments[i];
        if (!strcmp(name, "--help")) {
            return usage(stdout);
        }
        if (!strcmp(name, "--version")) {
            (void)printf("modinstaller %s\n", INSTALLER_VERSION);
            return 0;
        }
        const char **value = !strcmp(name, "--pack")     ? &asked.pack
                             : !strcmp(name, "--source") ? &asked.source
                             : !strcmp(name, "--user")   ? &asked.user
                             : *JOBS && !strcmp(name, JOBS) ? &asked.jobs
                                                         : nullptr;
        if (!value || i + 1 == count) {
            (void)fprintf(stderr, "install: %s is no argument, or its value is missing\n", name);
            return usage(stderr);
        }
        *value = arguments[++i];
    }
    if (!asked.pack || !asked.source) {
        return usage(stderr);
    }
    return work(&asked);
}
