/* The work of the wizard that takes long, one job at a time on a thread of its own. */
#ifndef INSTALL_WORK_H
#define INSTALL_WORK_H

#include <pthread.h>
#include <stdatomic.h>

#include "install/roms.h"

enum { WORK_MESSAGE = 512 };

/* Installs the characters of a source, or finds out what it is where no converter is known yet. */
typedef struct {
    size_t entry; /* of the list of the wizard */
    char source[PATH_ROOM];
    const Converter *converter;
    char user[PATH_ROOM]; /* where an install goes */
    /* What came of it. */
    Rom rom;
    bool good;
    char message[WORK_MESSAGE];
} Job;

/* Does a job. It takes and frees the memory of core/common.h, so no other thread may use that. */
void job_run(Job *job);

typedef struct {
    Job job;
    pthread_t thread;
    bool active;
    atomic_bool done;
    void (*notify)(void *context); /* called on the thread as the job ends */
    void *context;
} Worker;

/* Starts a job while none is active. False when the machine gives no thread. */
[[nodiscard]] bool worker_start(Worker *worker, const Job *job);
/* The finished job, or NULL while there is none. */
[[nodiscard]] const Job *worker_take(Worker *worker);

#endif
