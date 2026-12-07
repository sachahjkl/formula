type: Added

**`sync.sema_wait_with_timeout`.** Added portable timed semaphore waiting to `std:sync` across Linux (`FUTEX_WAIT_PRIVATE`), Windows (`SleepConditionVariableSRW`), Modus, and freestanding targets.
