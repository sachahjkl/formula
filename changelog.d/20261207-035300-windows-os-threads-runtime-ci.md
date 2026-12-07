type: Added

**Native Windows and Linux runtime CI coverage for `std:os`, `std:threads`, `std:sync`, and slab allocator**: Added `tests/stdlib_os_threads_portable.fm` (files, directories, environment variables, process/time metadata, worker threads, `Mutex`, `Cond`, `RW_Mutex`, `Wait_Group`, `Once`, and `futex_wait_with_timeout`) and enabled `tests/heap_allocator_slab.fm` natively on Windows CI hosts as well as Linux.
