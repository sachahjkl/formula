type: Fixed

**Release builds keep the stores of a loop through a pointer into a local array**: a loop that wrote `rs[i].y` and read `rs[2].y` could read a value from before the store in release mode, because the strength reduction turned the address into a pointer that the alias analysis had not seen. Such a loop now gives the result of debug mode; the compiler and the benchmarks give the same bytes as before.
