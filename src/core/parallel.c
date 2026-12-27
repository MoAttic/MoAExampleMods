#include "core/parallel.h"

#include <pthread.h>
#include <stdatomic.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

enum { MOST = 64 };

typedef struct {
    void (*work)(void *context, size_t number);
    void *context;
    size_t count;
    atomic_size_t next;
    atomic_bool refused;
    char message[sizeof fail_message];
} Job;

static size_t most_threads;

void parallel_limit(size_t threads) { most_threads = threads; }

static size_t cores(void)
{
#ifdef _WIN32
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return info.dwNumberOfProcessors;
#else
    long count = sysconf(_SC_NPROCESSORS_ONLN);
    return count > 0 ? (size_t)count : 1;
#endif
}

static void work_on(Job *job)
{
    for (size_t number; (number = atomic_fetch_add(&job->next, 1)) < job->count;) {
        job->work(job->context, number);
    }
}

static void *run(void *argument)
{
    Job *job = argument;
    jmp_buf trap;
    fail_trap = &trap;
    if (!setjmp(trap)) {
        work_on(job);
    } else {
        atomic_store(&job->next, job->count);
        if (!atomic_exchange(&job->refused, true)) {
            memcpy(job->message, fail_message, sizeof fail_message);
        }
    }
    fail_trap = nullptr;
    return nullptr;
}

void parallel(size_t count, void (*work)(void *context, size_t number), void *context)
{
    size_t threads = most_threads ? most_threads : cores();
    threads = threads > MOST ? MOST : threads;
    threads = threads > count ? count : threads;
    Job job = {.work = work, .context = context, .count = count};
    pthread_t others[MOST];
    size_t started = 0;
    while (started + 1 < threads && !pthread_create(&others[started], nullptr, run, &job)) {
        started++;
    }
    jmp_buf *outer = fail_trap;
    run(&job);
    fail_trap = outer;
    for (size_t i = 0; i < started; i++) {
        pthread_join(others[i], nullptr);
    }
    NEED(!atomic_load(&job.refused), "%s", job.message);
}
