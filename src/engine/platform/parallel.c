#include "engine/platform/parallel.h"

#include <SDL3/SDL.h>

enum {
    /* A run starts at most this many threads besides the calling one. */
    MAX_HELPERS = 31,
};

/* What the threads of one run share: the job, and the next index that no thread has taken. */
typedef struct ParallelRun {
    ParallelJob job;
    void* context;
    uint32_t jobCount;
    SDL_AtomicInt nextIndex;
} ParallelRun;

/* Takes indices one after another until none is left, so faster threads take more jobs. */
static void takeJobs(ParallelRun* run) {
    for (;;) {
        int index = SDL_AddAtomicInt(&run->nextIndex, 1);
        if (index < 0 || (uint32_t)index >= run->jobCount) {
            return;
        }
        run->job(run->context, (uint32_t)index);
    }
}

static int helperMain(void* data) {
    takeJobs(data);
    return 0;
}

void platformRunInParallel(ParallelJob job, void* context, uint32_t jobCount) {
    if (jobCount == 0) {
        return;
    }
    ParallelRun run = {job, context, jobCount, {0}};
    int cores = SDL_GetNumLogicalCPUCores();
    uint32_t helperCount = cores > 1 ? (uint32_t)cores - 1 : 0;
    /* The calling thread takes a job itself, so the other jobs need a helper each at most. */
    if (helperCount > jobCount - 1) {
        helperCount = jobCount - 1;
    }
    if (helperCount > MAX_HELPERS) {
        helperCount = MAX_HELPERS;
    }
    SDL_Thread* helpers[MAX_HELPERS];
    uint32_t started = 0;
    for (uint32_t helper = 0; helper < helperCount; helper++) {
        helpers[started] = SDL_CreateThread(helperMain, "phantom job", &run);
        /* A thread that cannot start leaves its jobs to the others. */
        started += helpers[started] != NULL;
    }
    takeJobs(&run);
    for (uint32_t helper = 0; helper < started; helper++) {
        SDL_WaitThread(helpers[helper], NULL);
    }
}
