type: Changed

**`formulatool test` runs its steps at the same time and prints the time of each**: after the seed chain, each step runs as a child process as soon as the steps it needs have passed, the outputs print in a fixed order, and one line for each step gives its time, the slowest first. The full suite takes 1 min 11 s instead of 7 min 14 s.
