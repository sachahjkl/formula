type: Changed

**`formula build` writes a Linux executable as a build program does**: the code reaches its data relative to the instruction, and `elf.executable_file` of `std:binary/elf` writes the file, without the zeroes at the end of the data. `src/driver` is 1.61% smaller in debug and 0.16% in release, and each program of `benchmarks/` is about 4 KiB smaller.
