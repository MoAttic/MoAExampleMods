#include "install/work.h"

#include "core/assets.h"
#include "install/install.h"

void job_run(Job *job)
{
    if (job->converter) {
        job->good = pack_make(job->converter, job->source, job->user, job->message, sizeof job->message);
    } else {
        rom_read(job->source, &job->rom);
        job->good = job->rom.converter;
    }
    assets_forget();
    mem_free_all();
}

static void *run(void *argument)
{
    Worker *worker = argument;
    job_run(&worker->job);
    atomic_store(&worker->done, true);
    worker->notify(worker->context);
    return nullptr;
}

bool worker_start(Worker *worker, const Job *job)
{
    worker->job = *job;
    atomic_store(&worker->done, false);
    worker->active = !pthread_create(&worker->thread, nullptr, run, worker);
    return worker->active;
}

const Job *worker_take(Worker *worker)
{
    if (!worker->active || !atomic_load(&worker->done)) {
        return nullptr;
    }
    (void)pthread_join(worker->thread, nullptr);
    worker->active = false;
    return &worker->job;
}
