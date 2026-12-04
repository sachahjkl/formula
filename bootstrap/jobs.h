// The job system: a batch of jobs, each an index, on threads that share the
// memory of the compiler (src/md/infrastructure/compiler_architecture.md,
// "Threads"). A job writes only what belongs to its index, so the result
// of a batch does not depend on the schedule.
#ifndef FORMULA_JOBS_H
#define FORMULA_JOBS_H

#include "arena.h"

#define JOB_THREADS_MOST 64

// A job: the argument of the batch, the worker that runs it (0 is the
// calling thread), and its index.
typedef void Job_Work(void *argument, u32 worker, u32 index);

// The threads for a count that the user asked: 0 asks for one for each processor.
u32 jobs_thread_count(u32 asked);
// Runs each index below count once, on the threads, and returns when all
// are done. A seed other than 0 shuffles the order in which the jobs are
// taken, to test that the result does not depend on it.
void jobs_run(Arena *arena, u32 threads, u64 seed, u32 count, Job_Work *work, void *argument);

#endif
