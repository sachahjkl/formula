# Roadmap

Each step adds one capability to a compiler that works, and has the measures that decide it. The budget is [src/md/infrastructure/speed_budget.md](src/md/infrastructure/speed_budget.md).

## Now

- **Complete C FFI and native vendored libraries**: SysV x86-64 eightbyte struct-by-value ABI (`proc "c"`), Win64 ABI parity, C variadic calls (`#c_vararg` / `...`), zero-linker `elf.write_dynamic`, relocatable `ET_REL` `elf.write_object`, Windows x86-64 COFF `.obj` `pe.write_object`, reachable foreign-symbol auto-discovery, and real Raylib 5.5 (`vendor/raylib/` + `examples/raylib/`) are implemented. Large or platform-provided libraries (SQLite, GPU drivers, video codecs, QUIC/HTTP/3) stay as `vendor/` bindings rather than entering `library/`. Next: add native `std:os` / `std:threads` Windows runtime CI execution.
- **Release codegen parity in the pure-Formula compiler (`src/`)**: the pure-Formula compiler in `src/` passes all 256 `tests/*.fm` and 9 `tests/language/*.fm` in debug and `--release`, reaches byte-exact fixed points (`stage2 == stage3` and `stage3_release == stage4_release`), and now includes a full Braun SSA release backend (`src/ir/` + `src/codegen/ssa_emit.fm`) with SROA, GVN, LICM, load forwarding, IV strength reduction, rotate recognition, SSA inlining, 4x-unrolled SSE2 loop auto-vectorization, 2-lane `f64` SLP pairing, and 12-GPR + 14-XMM linear-scan register allocation (`matmul` 0.97x, `fannkuch` 1.02x, `nbody` 1.04x, `sort` 1.13x, `sha256` 1.35x vs `clang -O2 -mno-avx -mno-fma`; 27/27 `benchmarks/` passing with 1.83x geomean; 393 ms self-host `--release` build). Next: broaden SSA eligibility (`u128`, switches with jump tables, multi-return calls, and indirect calls) and improve loop block layout to bring remaining benchmarks below 1.2x of `clang -O2` ([src/md/infrastructure/selfhost.md](src/md/infrastructure/selfhost.md)).

## Next

- **Froment Software attribution across CLI and site**: show "by Froment Software" consistently in CLI `--help`/`--version` usage output, the generated static site footer, and package metadata (matching Lex and Trame).
- **The typecheck by units and parallel declarations**: the declarations of the files resolve on the threads in waves, with the same bytes at any thread count, and a missing name waits instead of a check of the whole module again. The pending types of the bodies and missing names as waits exist; next a cheaper join and a checker that yields in place if a measure asks for it ([src/md/infrastructure/units.md](src/md/infrastructure/units.md)).
- **The messages of the build program on parallel waves**: `#run`, `#insert`, `#code`, workspaces, and `message_next` work on one thread; next come parallel waves, inputs by hash, and `#load` of declared inputs ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md)). Measure: the same outputs and log with 1 thread, 16 threads, and shuffled schedules.
- **Compile Modus directly with the pure-Formula compiler (`src/`)**: validate compiling the native Formula Modus kernel and userland modules through `src/` on Linux and Windows, matching the Modus image built by the C11 bootstrap seed byte for byte ([src/md/infrastructure/bootstrap.md](src/md/infrastructure/bootstrap.md)).

## Later

- **The native chain on Modus**: run the Formula compiler directly as a native Modus module built by the `chibicc` bootstrap chain; the Modus image it builds equals the image built on Linux ([src/md/infrastructure/bootstrap.md](src/md/infrastructure/bootstrap.md)).
- **Constructs over the intrinsics**: `^volatile T`/`[^]volatile T`, `Atomic(T)`, saturating (`+|`, `-|`, `*|`) and checked (`+?`, `-?`, `*?`) operators, `bit_set` `.first`/`.last`, `#secure x = {}`, endian `read`/`write`, `#simd` comparisons/`select`/`reduce`/`min`/`max`/`bits`, and `for #simd` contract checking (`#reduce`, `#no_vectorize`) are implemented; remaining later items are element-wise slice operations, `#soa` vector loops, and `#simd[auto]` ([src/md/features/constructs.md](src/md/features/constructs.md)).
- **The cache of modules and the pins**: a build that finds the key of an output in the cache does not build it again; each outside source module comes by a pin of the form of `pins.lex` ([src/md/features/modules.md](src/md/features/modules.md)). Measures: the test of the key misses on every changed input, and `--cache-verify` finds the same bytes.
- **The modification mode of the build program**: the build program replaces a body or a declaration in its two windows for whole-program instrumentation, and the build record shows each change ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md), "The modification mode"). Measure: 100 shuffled schedules produce one build record and one output.
- **The rest of the release mode and the debug objects**: preheaders for multi-entry loops, live-range splitting around loops, and the Modus debug object writer ([src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md)). Measures: identical code bytes with and without debug information.
- **Demand-driven checking**: only the declarations that the roots of the build reach are checked and generated. Measure: build time of a program that imports a large source module and uses little of it.
- **AVX-512 selection**: enable when a vector loop of Modus measures a gain over AVX2.

## Maybe

- **Native execution of pure compile-time code**: opt-in `--impure` already JIT-compiles `#run` to native x86-64 under W^X for interactive host tools such as `examples/visualiser/`; accelerating pure `#run` waits for a measure that shows the SSA interpreter above 10% of a Modus build ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md)).
- **ARM64**: the module contract of Modus names it as a second target. Waits for a decision of the owner after the x86-64 switch.
- **A debug backend in one pass** (the form of TPDE, 2025) or **copy-and-patch stencils**: contradicts [src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Refused forms". Waits for a measure showing code generation above half of a 16-thread Modus debug build.
- **Incremental builds by declaration**: contradicts [src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Refused forms". Waits for a measure showing a 16-thread Modus debug build above 2 s.
- **The checker writes the IR** (the form of SemIR of Carbon): waits for a measure showing lowering above 15% of a debug build.
