type: Fixed

**An expression of 10,000 terms compiles in a fraction of a second**: the compiler stopped with SIGSEGV near 1,000 terms in each mode, as its walks of the tree recurse once for each level and its threads had stacks of 8 MiB and 2 MiB; each thread of the compiler now has a stack of 1 GiB, which the system fills as it is used. A chain such as `x * 1 + x * 2 + ...` or `1 + 2 + ...` also took a time in the square of its count of terms: 10,000 terms took 9 seconds, now 40 milliseconds. `threads.thread_spawn` of std:threads takes the size of the stack as a third argument.
