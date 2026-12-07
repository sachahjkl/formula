type: Fixed

**Parallel Pass 4 local-table exhaustion on 16+ threads.** Sized per-worker local slices in `run_pass4_parallel_wave` proportionally to wave size instead of reserving 75% of remaining `CAP_LOCALS` per wave, and added bounds guards in `body_alloc_local_only`, eliminating `index 2097152 is out of the bounds` crashes on large packages such as Wren `src/browser` at 16 threads.
