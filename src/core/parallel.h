/* Shares work among the cores of the machine. */
#ifndef CORE_PARALLEL_H
#define CORE_PARALLEL_H

#include "core/common.h"

/* Runs the work once for each number below count, on several threads and in no fixed order, and returns when all is done. Two numbers may
 * not write to one place. The refusal of one of them stops the rest and is refused here again. */
void parallel(size_t count, void (*work)(void *context, size_t number), void *context);
/* The most threads from now on, or 0 for one on each core. */
void parallel_limit(size_t threads);

#endif
