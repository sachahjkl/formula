# Benchmarks

Four programs, each written in formula, C, Rust and Odin. They show where the code of the release mode of formula is slower than the code of mature compilers. `odin run tools/formula -- bench` builds them, checks that the four languages give the same result, and times them ([../src/md/infrastructure/benchmarks.md](../src/md/infrastructure/benchmarks.md)).

## The programs

| Program | Work | Result |
|---|---|---|
| `sort` | Sorts 5,000,000 random `u32` with a quicksort: the median of three as pivot, an insertion sort below 16 elements, recursion into the smaller part only | A checksum of the sorted array |
| `nbody` | The n-body simulation of the Computer Language Benchmarks Game: the Sun and the four giant planets, 5,000,000 steps of 0.01, in `f64` | The energy, with 12 decimals |
| `matmul` | The product of two random 512x512 matrices of `f64`, in the order i-k-j, which reads and writes by rows | The sum of the product. The elements are integers from 0 to 15, so the sum is exact in each order of additions |
| `hash` | A hash table with open addressing and linear probing: 2,000,000 random keys in 4,194,304 slots, then 4,000,000 lookups, half of them misses | The sum of the values found and the count of misses |

Each folder holds `<name>.fm` with its `build.fm`, `<name>.c`, `<name>.rs` and `<name>.odin`. The programs of formula share `support/`: the generator, the memory and the line of the result.

## The rules

- **The same algorithm and the same input.** Each input comes from one linear congruential generator of 64 bits with the seed 42. The sort is written in each program, not taken from a standard library, so the bench compares the code generators and not the libraries.
- **Idiomatic code, written for speed.** Each program uses the normal forms of its language: slices and iterators in Rust, `make` and `fmt` in Odin, `malloc` and `printf` in C. The hot loops of Odin and formula use `#no_bounds_check`; the Rust programs keep their bounds checks, and their iterators let the compiler remove most of them.
- **No input or output in the timed work.** Each program computes, then prints one line. The time is the wall time of the whole process, with its start and the generation of its input.
- **The optimised build of each language**: `clang -O2 -march=x86-64`, `rustc -C opt-level=3 -C target-cpu=x86-64`, `odin build -o:speed`, and `formula --release` with the compiler built by `clang -O2`. The target is the x86-64 baseline in each language: no AVX.
- **The least time of N runs** (5 by default, `bench --runs N`): a loaded host adds time to a run, never removes it.
- **A float result is equal to 9 significant digits**; another result is equal byte for byte.

## The two columns of formula

- **formula**: the executable that `build.fm` writes with `formula:elf`.
- **formula run**: `formula --release run <name>.fm`, which compiles in the release mode and runs the code in memory. Its time holds the compile, a few milliseconds.

The build program compiles its workspaces in the debug mode today, even under `formula --release build`: the two executables are the same bytes. Until the workspace takes the mode of the build, the column "formula run" is the one that measures the release mode.

## A footnote

A benchmark of languages measures programs, not languages: another program in the same language, or another version of a compiler, gives other numbers.
