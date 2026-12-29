type: Fixed

**Multi-threaded bootstrap builds succeed**: a compiler built by the seed now gives each worker its own heap and temporary arena. A bootstrap build of `src/driver` at 1, 4 or 16 threads finishes and writes the same driver bytes. If the system cannot join a worker, the profile still records its work, idle time and CPU time.
