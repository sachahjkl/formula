#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

// Link this witness with the Mach-O object from sync_wait_darwin.fm.
extern bool wait_futex(int64_t duration, bool changed);
extern bool wait_semaphore(int64_t duration, bool available, bool expected_acquired);
extern bool wait_condition(int64_t duration, bool expected_wake);
extern void change_mutex_owner(void *mutex, bool take);

enum {
    // Darwin sys/ulock.h defines this operation and raw status flag.
    COMPARE_AND_WAIT = 1,
    NO_ERRNO = 0x01000000,
    // A positive success reports the number of waiters left in XNU.
    WAITER_REMAINS = 1,
    // The artificial clock starts above zero and can advance by part of the budget.
    CLOCK_ORIGIN = 1,
    BUDGET = 10,
    ELAPSED = 3,
};

struct wait_step {
    uint64_t timeout;
    int status;
    uint64_t elapsed;
    bool publish;
    bool compete_for_mutex;
};

static const struct wait_step *steps;
static size_t remaining_steps;
static uint64_t clock_now;
static void *watched_mutex;
static _Atomic uint32_t *signal_on_reacquire;

void watch_mutex(void *mutex)
{
    watched_mutex = mutex;
}

uint64_t clock_gettime_nsec_np(clockid_t clock)
{
    assert(clock == CLOCK_MONOTONIC);
    return clock_now;
}

int __ulock_wait2(uint32_t operation, void *address, uint64_t expected,
                  uint64_t timeout, uint64_t unused)
{
    assert(operation == (COMPARE_AND_WAIT | NO_ERRNO));
    if (signal_on_reacquire != NULL) {
        // Only mutex reacquisition can use an untimed wait at this point.
        assert(address == watched_mutex && timeout == 0);
        atomic_store_explicit(signal_on_reacquire, 1, memory_order_release);
        signal_on_reacquire = NULL;
        change_mutex_owner(watched_mutex, false);
        return 0;
    }
    assert(expected == 0 && unused == 0);
    assert(remaining_steps > 0);
    const struct wait_step step = *steps++;
    --remaining_steps;
    assert(timeout > 0 && timeout == step.timeout);
    _Atomic uint32_t *word = address;
    assert(atomic_load_explicit(word, memory_order_acquire) == expected);
    if (step.publish) {
        atomic_store_explicit(word, 1, memory_order_release);
    }
    if (step.compete_for_mutex) {
        assert(watched_mutex != NULL && watched_mutex != address);
        change_mutex_owner(watched_mutex, true);
        signal_on_reacquire = word;
    }
    clock_now += step.elapsed;
    return step.status;
}

int __ulock_wake(uint32_t operation, void *address, uint64_t value)
{
    // Publishing a permit in a single-threaded test has no kernel waiter to wake.
    (void)operation;
    (void)address;
    (void)value;
    return -ENOENT;
}

static void set_script(const struct wait_step *script, size_t count)
{
    assert(remaining_steps == 0);
    assert(signal_on_reacquire == NULL);
    steps = script;
    remaining_steps = count;
    clock_now = CLOCK_ORIGIN;
    watched_mutex = NULL;
}

static void check_futex_status(int status, bool publishes, bool wakes)
{
    const struct wait_step script[] = {{.timeout = BUDGET, .status = status, .publish = publishes}};
    set_script(script, sizeof script / sizeof script[0]);
    assert(wait_futex(BUDGET, false) == wakes);
    assert(remaining_steps == 0);
}

static void check_retry(int error)
{
    const struct wait_step recovers[] = {
        {.timeout = BUDGET, .status = error, .elapsed = ELAPSED},
        {.timeout = BUDGET - ELAPSED, .status = WAITER_REMAINS},
    };
    set_script(recovers, sizeof recovers / sizeof recovers[0]);
    assert(wait_futex(BUDGET, false));

    const struct wait_step persists[] = {
        {.timeout = BUDGET, .status = error, .elapsed = ELAPSED},
        {.timeout = BUDGET - ELAPSED, .status = error},
    };
    set_script(persists, sizeof persists / sizeof persists[0]);
    assert(!wait_futex(BUDGET, false));

    const struct wait_step changes_on_retry[] = {
        {.timeout = BUDGET, .status = error, .elapsed = ELAPSED},
        {.timeout = BUDGET - ELAPSED, .status = error, .publish = true},
    };
    set_script(changes_on_retry, sizeof changes_on_retry / sizeof changes_on_retry[0]);
    assert(wait_futex(BUDGET, false));
    assert(remaining_steps == 0);
}

int main(void)
{
    set_script(NULL, 0);
    assert(!wait_futex(0, false));
    assert(wait_futex(-BUDGET, true));
    assert(wait_futex(BUDGET, true));
    assert(wait_condition(0, false));
    assert(wait_semaphore(-BUDGET, true, true));

    check_futex_status(-EINVAL, false, false);
    check_futex_status(-EINVAL, true, true);
    check_futex_status(-ETIMEDOUT, false, false);
    check_futex_status(-ETIMEDOUT, true, true);
    check_futex_status(-EINTR, true, true);
    check_futex_status(-EFAULT, true, true);
    check_futex_status(0, false, true);
    check_futex_status(WAITER_REMAINS, false, true);
    check_retry(-EINTR);
    check_retry(-EFAULT);

    const struct wait_step interrupted_at_deadline[] = {
        {.timeout = BUDGET, .status = -EINTR, .elapsed = BUDGET},
    };
    set_script(interrupted_at_deadline, sizeof interrupted_at_deadline / sizeof interrupted_at_deadline[0]);
    assert(!wait_futex(BUDGET, false));

    const struct wait_step wake_without_permit[] = {
        {.timeout = BUDGET, .status = WAITER_REMAINS, .elapsed = ELAPSED},
        {.timeout = BUDGET - ELAPSED, .status = -ETIMEDOUT, .elapsed = BUDGET - ELAPSED},
    };
    set_script(wake_without_permit, sizeof wake_without_permit / sizeof wake_without_permit[0]);
    assert(wait_semaphore(BUDGET, false, false));

    const struct wait_step permit_at_deadline[] = {
        {.timeout = BUDGET, .status = -ETIMEDOUT, .elapsed = BUDGET, .publish = true},
    };
    set_script(permit_at_deadline, sizeof permit_at_deadline / sizeof permit_at_deadline[0]);
    assert(wait_semaphore(BUDGET, false, true));

    const struct wait_step unexpected_error[] = {{.timeout = BUDGET, .status = -EINVAL}};
    set_script(unexpected_error, sizeof unexpected_error / sizeof unexpected_error[0]);
    assert(wait_condition(BUDGET, false));

    set_script(permit_at_deadline, sizeof permit_at_deadline / sizeof permit_at_deadline[0]);
    assert(wait_condition(BUDGET, true));

    const struct wait_step signal_during_reacquire[] = {
        {.timeout = BUDGET, .status = -ETIMEDOUT, .compete_for_mutex = true},
    };
    set_script(signal_during_reacquire, sizeof signal_during_reacquire / sizeof signal_during_reacquire[0]);
    assert(wait_condition(BUDGET, true));
    assert(signal_on_reacquire == NULL);
    assert(remaining_steps == 0);
    return 0;
}
