type: Fixed

**Each thread of a Linux executable has its own thread-local variables**: a program of `formula build` gave all its threads one copy of each `@(thread_local)` variable; now the main thread and each thread of `std:threads` have their own, zero when the thread starts. A Windows executable still gives its threads one copy.
