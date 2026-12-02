# Benchmarks

Fifteen programs, each written in formula, C, Rust and Odin. They show where the code of the release mode of formula is slower than the code of mature compilers. `odin run tools/formula -- bench` builds them, checks that the four languages give the same result, and times them ([../src/md/infrastructure/benchmarks.md](../src/md/infrastructure/benchmarks.md)).

## The programs

| Program | Work | What it measures | Result |
|---|---|---|---|
| `sort` | Sorts 5,000,000 random `u32` with a quicksort: the median of three as pivot, an insertion sort below 16 elements, recursion into the smaller part only | Branches that the processor cannot predict, loads and stores | A checksum of the sorted array |
| `nbody` | The n-body simulation: the Sun and the four giant planets, 5,000,000 steps of 0.01, in `f64` | Float registers, square roots and divisions | The energy, with 12 decimals |
| `matmul` | The product of two random 512x512 matrices of `f64`, in the order i-k-j, which reads and writes by rows | A loop of loads, products and stores | The sum of the product. The elements are integers from 0 to 15, so the sum is exact in each order of additions |
| `hash` | A hash table with open addressing and linear probing: 2,000,000 random keys in 4,194,304 slots, then 4,000,000 lookups, half of them misses | Products and loads at random places | The sum of the values found and the count of misses |
| `nqueens` | Counts the placements of 14 queens with a depth-first search: one call for each row, the taken columns and diagonals as bit masks | Recursion: about 27,000,000 small calls | The count of placements |
| `trees` | Binary trees of depth 4 to 16 built, walked and freed, and one tree that lives to the end | Allocation and recursion | The sum of the node counts |
| `fannkuch` | The pancake flips of each of the 3,628,800 permutations of 10 elements | Small integer arrays: reversals, rotations and copies | A checksum of the flips and the greatest count |
| `spectral` | The spectral norm of a 2000x2000 matrix whose elements a procedure computes, by 10 steps of the power method | A call and a float division for each element | The norm, with 12 decimals |
| `mandelbrot` | The Mandelbrot set on a 1600x1600 grid, 50 steps, 8 points in a byte | A short float loop with an early exit | A checksum of the bytes |
| `sha256` | SHA-256 of 64 MiB of random bytes | Rotations, shifts and additions of 32 bits, with 8 values live in registers | The digest in hex |
| `words` | A tokenizer over 32 MiB of generated text (words from a vocabulary of 1024): the lines, the words, the FNV-1a hash of each word; then the count of a pattern of 4 bytes | A loop over bytes with a state, and a search | The four counts |
| `knucleotide` | Counts the substrings of length 1, 2, 3, 4, 6, 12 and 18 of 2,000,000 random bases, in hash tables with string keys | Hashes over bytes, and the comparison of keys | The counts of different keys, the greatest counts, and the counts of two fixed keys |
| `bfs` | Breadth-first search on a 2048x2048 grid with 30% walls, from each of the four corners | A queue, and loads near each other in memory | The count of cells reached and the sum of their distances |
| `interp` | An interpreter of a register machine with 10 operations: a loop that switches on the operation of each instruction. The program sums the lengths of the Collatz sequences of 1 to 300,000 | The dispatch of a `switch` in a hot loop | The sum |
| `lz` | LZ77 matching over 32 MiB of generated text: a hash of 4 bytes finds the last place with the same hash in a window of 64 KiB, and a match of 4 to 255 bytes gives a pair (distance, length) | Unaligned loads, byte comparisons and a table of places | The counts of literals and matches, and a checksum of the tokens |

Each folder holds `<name>.fm` with its `build.fm`, `<name>.c`, `<name>.rs` and `<name>.odin`. The programs of formula share `support/`: the generator, the memory, an arena and the line of the result.

## The rules

- **The same algorithm and the same input.** Each input comes from one linear congruential generator of 64 bits with the seed 42, in the program: no program reads a file. The sorts and the hash tables are written in each program, not taken from a standard library, so the bench compares the code generators and not the libraries.
- **Idiomatic code, written for speed.** Each program uses the normal forms of its language: slices and iterators in Rust, `make`, `[dynamic]` and `fmt` in Odin, `malloc` and `printf` in C. The hot loops of Odin and formula use `#no_bounds_check`; the Rust programs keep their bounds checks, and their iterators let the compiler remove most of them.
- **The memory of `trees`** is the normal allocator of each language: `malloc` and `free` for each node in C; a `Box` for each node in Rust, which is `malloc` and `free` of the C library; a growing arena of `core:mem/virtual` in Odin, freed at once with `arena_free_all`; the arena of `support/` in formula, reset at once. So the column of C and Rust holds the cost of `malloc`, and the columns of Odin and formula do not.
- **No input or output in the timed work.** Each program computes, then prints one line. The cost is the cost of the whole process, with its start and the generation of its input.
- **The optimised build of each language**: `clang -O2 -march=x86-64`, `rustc --edition 2021 -C opt-level=3 -C target-cpu=x86-64`, `odin build -o:speed`, and `formula --release` with the compiler built by `clang -O2`. The target is the x86-64 baseline in each language: no AVX, no FMA, so each float result has the same bits.
- **The least cost of N runs** (5 by default, `bench --runs N`): a loaded host adds cost to a run, never removes it.
- **Wall time or user cycles.** By default the cost is the wall time of the process. `bench --cycles` counts the cycles of the processor in user mode with `perf stat -e cycles:u`, the process fixed on one processor with `taskset`: the other processes of a loaded host and the kernel add no cycles to that count.
- **A float result is equal to 9 significant digits**; another result is equal byte for byte.
- `bench sort lz` runs only the benchmarks that it names.

## The two columns of formula

- **formula**: the executable that `build.fm` writes with `formula:elf`, built by `formula --release build`: its workspace takes the release mode of the build.
- **formula run**: `formula --release run <name>.fm`, which compiles in the release mode and runs the code in memory. Its cost holds the compile, a few milliseconds.

## A footnote

A benchmark of languages measures programs, not languages: another program in the same language, or another version of a compiler, gives other numbers.
