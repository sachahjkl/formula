type: Fixed

**The errors of a build are the same for each count of threads**: with `--threads 1`, and in `formula test`, which compiles each file on one thread, a failed build also listed "unknown type name" at `size_of(T)` in `std:memory`, once for each instance of `memory.free` on a slice, before its real error. These lines were no errors of the program.
