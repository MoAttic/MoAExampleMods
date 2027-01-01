/* Tells the host what the work does now. Only the thread that runs a call of the library has a listener, so elsewhere a step is not heard. */
#ifndef CORE_PROGRESS_H
#define CORE_PROGRESS_H

#include "core/common.h"
#include "moa_example_mods.h"

typedef struct {
    MoaModsActivity activity;
    const char *file;
    uint64_t done, total;
    double rate;
} WorkStep;

typedef struct {
    bool (*hear)(void *context, const WorkStep *step); /* false stops the work */
    void *context;
} Listener;
extern thread_local const Listener *listener;

/* Tells a step. The work is refused when the host stops it. */
void tell(MoaModsActivity activity, const char *file, uint64_t done, uint64_t total);
/* Tells that a file is written at a rate. False when the host stops the work, for a writer that has to clean up. */
[[nodiscard]] bool tell_written(const char *file, uint64_t done, uint64_t total, double rate);

#endif
