# The benchmarks

## Purpose

The benchmarks find where the optimiser and the backend of formula make code slower than C, Rust and Odin. The goal of the release mode is code at most 1.5 times the time of LLVM ([speed_budget.md](speed_budget.md)); clang, rustc and Odin all use LLVM, so each ratio to C is a distance to that goal. The programs and their rules are in [../../benchmarks/README.md](../../benchmarks/README.md).

## The programs and what each one stresses

Each program stresses one part of the code generator that the others do not, so a ratio points at a part:

| Program | The part that it stresses |
|---|---|
| `sort` | Branches that the processor cannot predict; loads and stores in place |
| `nbody` | Float registers across a loop, square roots and divisions |
| `matmul` | One loop of loads, products and stores |
| `hash` | Products and loads at random places |
| `nqueens` | Recursion: the prologue, the epilogue and the arguments of millions of small calls |
| `trees` | Allocation and recursion: an arena in formula and Odin, `malloc` in C and Rust |
| `fannkuch` | Small integer arrays on the stack: reversals, rotations and copies |
| `spectral` | A call, a conversion of an integer and a float division for each element |
| `mandelbrot` | A short float loop with an early exit |
| `sha256` | Rotations, shifts and additions of 32 bits, with many values live in registers |
| `words` | A loop over bytes with a state, and a string search |
| `knucleotide` | A hash table with string keys: hashes over bytes and comparisons of keys |
| `bfs` | A queue and loads near each other in memory |
| `interp` | A `switch` on the operation of an instruction in a hot loop |
| `lz` | Unaligned loads, byte comparisons and a table of places |
| `regpressure` | 24+ simultaneous live variables across inner loops and function calls: spilling, live-range splitting, and register coalescing |
| `sroa_alias` | Small (`<= 16B`) and large (`> 16B`) value structs, struct returns, slice-of-structs, and aliasing pointer stores: SROA, copy/load forwarding, and alias analysis |
| `cfg_dfa` | Dense `switch` state-machine transitions, multi-exit loops, and bitset dispatch: jump tables, phi lowering, and block layout |
| `bitpack` | Dense bit-packing/unpacking, varint/LEB128 decode, `bswap`, `popcnt`, `clz`, `ctz`, and rotates: bit-twiddling instruction selection and carry chains |
| `simd_scan` | `#simd` and `for #simd` byte scanning and reduction against `clang` auto-vectorization |
| `json_scan` | Zero-copy branchy JSON tokenizer/scanner with escaped strings and integer/float scanning: bounds-check elimination and branch layout |
| `chacha20` | 16-register ARX quarter-round cipher kernel over a multi-megabyte buffer: exact 16-register pressure, 32-bit rotates, loop unrolling, and inlining |
| `ecs_soa` | Structure-of-Arrays entity physics and collision pass with generational handle indirection: induction variables, LICM, and bounds checks |
| `expr_vm` | Tagged `union` bytecode VM with dense `switch` dispatch and value stack: tagged union layout, switch tables, and hot loop regalloc |
| `ray_bvh` | 3D ray-AABB slab intersection and BVH traversal in `f32`/`f64`: branchless FP min/max, if-conversion/cmov, and FP register pressure |
| `graph_dijkstra` | Binary-heap priority queue and CSR adjacency graph shortest path: nested indexing and heap sift-down branches |
| `bigint_mul` | Multi-limb big integer multiplication and carry chains using `u128`: `mul`/`adc` 128-bit codegen |

## The decisions

- **Whole programs with real algorithms.** A difference of time then comes from code that a user writes, not from one operation.
- **One algorithm, idiomatic programs.** The first 15 benchmarks have four languages (C, Rust, Odin, formula). The 12 adversarial gauntlet benchmarks (`regpressure`, `sroa_alias`, `cfg_dfa`, `bitpack`, `simd_scan`, `json_scan`, `chacha20`, `ecs_soa`, `expr_vm`, `ray_bvh`, `graph_dijkstra`, `bigint_mul`) compare formula directly against C (`clang`), and `bench` skips missing `.rs` or `.odin` files automatically. A difference of time is then a difference of code generation, not of algorithm. A program in a language uses the normal forms of that language, so the bench does not measure formula against C written as formula. Where the normal form of a language is a different allocator (`trees`), the README of the benchmarks says which one each language uses.
- **The inputs come from the program.** One generator with one seed, in each program: no input file, and the same input in each language.
- **The same result is a condition.** `bench` stops when a language gives another result: a fast wrong program measures nothing.
- **The least cost of N runs.** The noise of a host only adds cost.
- **User cycles on one processor, on demand.** `bench --cycles` counts `cycles:u` with `perf stat`, with the process fixed on one processor by `taskset`. The other processes of a loaded host add wall time to a run, and the kernel adds its cycles; neither adds user cycles. A process on the other hardware thread of the same core still slows the run, so the least of N runs stays the measure. The wall time stays the default, because `perf` needs a kernel that allows counters to a user (`perf_event_paranoid` at most 2).
- **Opt-in.** A timing depends on the host and its load, so `bench` is not part of `test` or of `nix flake check`.
- **Two columns for formula.** The executable of the build program, and `formula --release run`. Both have release code; the second adds the compile, and shows a difference between the code in memory and the code of the executable.

## Refused forms

- **Micro-benchmarks of single operations** (one addition in a loop). The optimisers of LLVM remove or vectorise such a loop, and the measure then says nothing about real code. A small program that shows one cause of a ratio is a reproduction, written next to the fault, not a benchmark.
- **The sorts and hash tables of the standard libraries.** They compare libraries, and formula has none. The program writes the algorithm.
- **A time measured inside the program.** Each language needs its own clock, and formula has no clock yet; the cost of the process is the same measure for each language.
- **Hardware counters as the default.** A host where the kernel refuses them would have no bench.
