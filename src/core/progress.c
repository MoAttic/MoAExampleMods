#include "core/progress.h"

thread_local const Listener *listener;

void tell(MoaModsActivity activity, const char *file, uint64_t done, uint64_t total)
{
    const WorkStep step = {.activity = activity, .file = file, .done = done, .total = total};
    NEED(!listener || listener->hear(listener->context, &step), "the host stopped the work");
}

bool tell_written(const char *file, uint64_t done, uint64_t total, double rate)
{
    const WorkStep step = {.activity = MOA_MODS_WRITING, .file = file, .done = done, .total = total, .rate = rate};
    return !listener || listener->hear(listener->context, &step);
}
