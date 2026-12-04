#include "jobs.h"
#include "system.h"

#define WORKER_STACK_SIZE ((u64)1 << 24)

typedef struct Job_Batch {
    Job_Work *work;
    void *argument;
    const u32 *order;
    u32 count;
    u32 threads;       // the workers below this index take jobs
    u32 stride;        // items claimed per atomic increment to cut contention
    volatile u32 next;
} Job_Batch;

typedef struct Job_Worker {
    Thread_Context context;
    System_Thread thread;
    u32 index;
    u32 start_epoch;
    u8 *stack;
} Job_Worker;

// The pool: its workers live from their first batch to the end of the
// process, and sleep on the epoch between batches. A new batch raises the
// epoch; each worker counts itself out of running when it is done, and the
// last one wakes the caller.
static Job_Worker job_workers[JOB_THREADS_MOST];
static u32 job_started = 1;
static Job_Batch *volatile job_batch;
static volatile u32 job_epoch;
static volatile u32 job_running;

static void job_loop(Job_Batch *batch, u32 worker) {
    if (worker < batch->threads) {
        u32 count = batch->count;
        u32 stride = batch->stride;
        const u32 *order = batch->order;
        for (;;) {
            u32 start = system_atomic_add(&batch->next, stride);
            if (start >= count) break;
            u32 end = start + stride;
            if (end > count) end = count;
            if (order != NULL) {
                for (u32 i = start; i < end; i++) batch->work(batch->argument, worker, order[i]);
            } else {
                for (u32 i = start; i < end; i++) batch->work(batch->argument, worker, i);
            }
        }
    }
}

static void job_worker_entry(void *argument) {
    Job_Worker *worker = (Job_Worker *)argument;
    u32 seen = worker->start_epoch;
    for (;;) {
        u32 epoch = system_atomic_add(&job_epoch, 0);
        while (epoch == seen) {
            system_wait(&job_epoch, seen);
            epoch = system_atomic_add(&job_epoch, 0);
        }
        seen = epoch;
        job_loop(job_batch, worker->index);
        if (system_atomic_add(&job_running, (u32)-1) == 1) system_wake(&job_running, 1);
    }
}

u32 jobs_thread_count(u32 asked) {
    u32 result = asked == 0 ? system_processor_count() : asked;
    if (result > JOB_THREADS_MOST) result = JOB_THREADS_MOST;
    if (result == 0) result = 1;
    return result;
}

void jobs_run(Arena *arena, u32 threads, u64 seed, u32 count, Job_Work *work, void *argument) {
    if (count == 0) return;
    if (threads <= 1 && seed == 0) {
        for (u32 i = 0; i < count; i++) work(argument, 0, i);
        return;
    }
    Temp temp = temp_begin(arena);
    u32 *order = NULL;
    if (seed != 0) {
        order = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, count + 1);
        for (u32 i = 0; i < count; i++) order[i] = i;
        // Fisher and Yates with xorshift: a schedule that a seed repeats.
        u64 state = seed;
        for (u32 i = count; i > 1; i--) {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            u32 j = (u32)(state % i);
            u32 held = order[i - 1];
            order[i - 1] = order[j];
            order[j] = held;
        }
    }
    if (threads <= 1) {
        for (u32 i = 0; i < count; i++) work(argument, 0, order[i]);
        temp_end(temp);
        return;
    }
    // The workers that the batch lacks start now, and stay.
    while (job_started < threads) {
        Job_Worker *worker = &job_workers[job_started];
        worker->index = job_started;
        worker->start_epoch = system_atomic_add(&job_epoch, 0);
        worker->stack = (u8 *)system_reserve(WORKER_STACK_SIZE);
        bool ready = worker->stack != NULL && thread_context_create(&worker->context);
        if (!ready || !system_thread_start(&worker->thread, job_worker_entry, worker, worker->stack + WORKER_STACK_SIZE, &worker->context)) break;
        job_started++;
    }
    u32 stride = seed != 0 ? 1 : (count >= threads * 64 ? 16 : (count >= threads * 16 ? 4 : 1));
    Job_Batch batch = {work, argument, order, count, threads, stride, 0};
    if (job_started > 1) {
        job_batch = &batch;
        system_atomic_add(&job_running, job_started - 1);
        system_atomic_add(&job_epoch, 1);
        system_wake(&job_epoch, JOB_THREADS_MOST);
    }
    job_loop(&batch, 0);
    if (job_started > 1) {
        u32 running = system_atomic_add(&job_running, 0);
        while (running != 0) {
            system_wait(&job_running, running);
            running = system_atomic_add(&job_running, 0);
        }
    }
    temp_end(temp);
}
