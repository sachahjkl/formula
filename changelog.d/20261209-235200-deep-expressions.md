type: Fixed

**A chain such as `x * 1 + x * 2 + ...` compiles in a time in proportion to its terms**: a chain of 10,000 terms such as `x * 1 + x * 2 + ...` or `1 + 2 + ...` took 9 seconds, now 40 milliseconds. `threads.thread_spawn` of std:threads takes the size of the stack as a third argument.
