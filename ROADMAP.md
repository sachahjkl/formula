# Roadmap

Each step adds one capability to a compiler that works, and has the measures that decide it. The budget is [src/md/infrastructure/speed_budget.md](src/md/infrastructure/speed_budget.md).

## Now

- **The lexer under its plan**: names and line comments are scanned 8 bytes at a time (81 ns per line, 2026-12-02). The spaces, the strings and the dispatch on the first byte are next, and the end of each token is not stored: it is scanned again when a reader needs it. Measure: under 150 cycles per line on the corpus.

## Next

- **The messages of the build program**: `#run`, `#insert`, `#code`, workspaces and the reading of declarations exist on one thread; the messages exist on one thread; the messages in waves of the parallel compiler, the inputs by hash and `#load` of declared inputs come next ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md)). Measure: the same outputs and log with 1 thread, 16 threads and shuffled schedules.
- **The first module**: the translator converts `modus:contract/module` and `modus:contract/module_file_writer`; the build program runs that writer and writes a module whose export returns 42. The loader of modus runs it through the call from the host, and the ELF wrapper runs the same module file on Linux ([src/md/infrastructure/outputs.md](src/md/infrastructure/outputs.md)). Measures: `module.validate` passes; the export gives 42 on both; the two runs use one file.

## Later

- **The type system of modus**: unions, bit sets, distinct types, polymorphism with `where`, vectors, atomics, volatile access, `i128`, and the intrinsics that modus uses. Measure: the share of the source modules of modus that compile and pass their host tests, from the report of the translator ([src/md/infrastructure/translator.md](src/md/infrastructure/translator.md)).
- **The cache of modules and the pins**: a build that finds the key of an output in the cache does not build it again; each outside source module comes by a pin of the form of `pins.lex` ([src/md/features/modules.md](src/md/features/modules.md)). It needs the reader of pins of modus in `src` (`modus:contract/pins`, an entry of the roadmap of modus), translated. Measures: the test of the key (an input of `#load`, an included source module, the compiler) misses each time, and `--cache-verify` finds the same bytes.
- **The modification mode of the build program**: the build program replaces a body or a declaration in its two windows, for instrumentation over a whole program, and the build record shows each change ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md), "The modification mode"). Measure: its test with 100 shuffled schedules gives one build record and one output.
- **The system imports of the ELF wrapper**: the Linux procedures behind the imports that reach the system, and the ELF symbol table for `gdb` and `perf`. It gives formula programs on Linux that use files and memory ([src/md/infrastructure/outputs.md](src/md/infrastructure/outputs.md)).
- **The release mode and the debug objects**: inlining, scalar replacement, constant propagation, value numbering, dead code, loop-invariant motion, and the linear scan with splitting; the debug object of modus written by its writer ([src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "The two modes"). Measures: the time of the code against LLVM; the growth factor of inlining; release lines per second against the plan of 90,000 on one thread; the same bytes with and without debug information.
- **The parallel compiler**: the job system and the parallel phases. Measures: on 16 threads, debug lines per second against the goal of 1,000,000 and the floor of 300,000, and release lines per second against the goal of 300,000; the parallel speedup; determinism under shuffled schedules.
- **All of modus**: each module of `src` built by formula, and the machine tests of the full check pass on the image. Measure: in release mode, the measure runs of `modustool screenshots` at most 1.5 times the time of LLVM, with no missed frame budget. The tools of modus stay in Odin ([src/md/infrastructure/translator.md](src/md/infrastructure/translator.md), "The scope").
- **The native chain**: the compiler as a module of modus, built by the chibicc of the chain; the image that it builds equals the image of the compiler built by clang ([src/md/infrastructure/bootstrap.md](src/md/infrastructure/bootstrap.md)).
- **Demand-driven checking**: only the declarations that the roots of the build reach are checked and generated, as Zig and Jai do. Measure: the time of a build of a program that imports a large source module and uses little of it.
- **AVX-512 selection**, when a vector loop of modus measures a gain over AVX2.

## Maybe

- **Native execution of compile-time code**: waits for a measure that shows the interpreter above 10% of a build of modus ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md), "Refused forms").
- **ARM64**: the module contract of modus names it as a second target. Waits for a decision of the owner after the switch on x86-64.
- **Self-hosting**: the compiler rewritten in formula, built by the C compiler, once the C compiler builds all of modus and runs in the native chain through a lexicon of modus ([src/md/infrastructure/bootstrap.md](src/md/infrastructure/bootstrap.md)). Measure: the formula compiler built by the C compiler builds itself to the same bytes.
- **Inline assembly**: blocks with declared inputs, outputs and clobbers, as the `asm()` of the fork of Odin, so a new instruction needs no change of the compiler. Waits for the backend and its allocator, and for a use that an intrinsic does not cover ([src/md/features/language.md](src/md/features/language.md), "Procedures").
- **A debug backend in one pass** (the form of TPDE, 2025): the selection, the allocation and the encoding in one walk of the IR. It contradicts a decision of [src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Refused forms": the debug mode is the release pipeline with passes turned off, and a second backend is refused because two backends drift apart. Waits for a decision of the owner, and for a measure: the code generation above half of a debug build of modus on 16 threads.
- **Copy-and-patch stencils** for the code of the debug mode. The same contradiction as the backend in one pass; waits for the same decision.
- **Incremental builds by declaration**: a hash of each declaration, and a rebuild of the changed ones. It contradicts [src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Refused forms": no incremental compilation, a cache of module files by exact key instead ([src/md/features/modules.md](src/md/features/modules.md)). Waits for a decision of the owner, and for a measure: a debug build of modus above 2 s on 16 threads.
- **The checker writes the IR** (the form of SemIR of Carbon): no separate lowering pass over the tree. Waits for a measure that shows the lowering above 15% of a debug build after the one-pass backend.
- **The project tool in formula**: the build program of the project replaces the tool, when formula compiles the tool.
