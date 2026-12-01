# Roadmap

Each step adds one capability to a compiler that works, and has the measures that decide it. The budget is [src/md/infrastructure/speed_budget.md](src/md/infrastructure/speed_budget.md).

## Now

- **The report of the translator**: an Odin program reads the `src`, the tests and the tools of modus with `core:odin/parser` and counts each construct, intrinsic and `core:` import, by file. Its counts decide the parts of the language before the first code of the compiler ([src/md/infrastructure/translator.md](src/md/infrastructure/translator.md)).
- **The project tool**: one command checks the changelog fragments and this roadmap, builds the compiler with clang and with chibicc, and runs the tests. It gives each later step a check in `nix flake check`; chibicc is pinned in the flake.
- **The first program**: `main :: proc() -> i32 { return 42 }` becomes native code that the in-memory runner of the tests calls, and it returns 42. It goes through the lexer, the parser, a minimal typecheck, the SSA IR, the selection and the encoder ([src/md/infrastructure/outputs.md](src/md/infrastructure/outputs.md), "The in-memory runner of the tests"). Measures: the compiler built by clang and by chibicc gives the same code bytes; lines per second of the lexer and the parser on a generated corpus of 1,000,000 lines.

## Next

- **The scalar core**: integers, pointers, records, procedures, control flow, slices, arrays, enumerations, and the linear-scan allocator; the tests of the compiler are formula programs that the in-memory runner calls. Measures: lines per second of the debug pipeline on one thread against the plan of 410,000; time of small benchmarks against clang `-O2`.
- **Compile-time execution**: the interpreter of the IR, `#run`, `#insert`, the build program, its messages in waves, and the inputs by hash ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md)). Measure: the same outputs and log with 1 thread, 16 threads and shuffled schedules.
- **The first module**: the translator converts `modus:contract/module` and `modus:contract/module_file_writer`; the build program runs that writer and writes a module whose export returns 42. The loader of modus runs it through the call from the host, and the ELF wrapper runs the same module file on Linux ([src/md/infrastructure/outputs.md](src/md/infrastructure/outputs.md)). Measures: `module.validate` passes; the export gives 42 on both; the two runs use one file.

## Later

- **The type system of modus**: unions, bit sets, distinct types, polymorphism with `where`, vectors, atomics, volatile access, `i128`, and the intrinsics that modus uses. Measure: the share of the source modules of modus that compile and pass their host tests, from the report of the translator ([src/md/infrastructure/translator.md](src/md/infrastructure/translator.md)).
- **The cache of modules and the pins**: a build that finds the key of an output in the cache does not build it again; each outside source module comes by a pin of the form of `pins.lex` ([src/md/features/modules.md](src/md/features/modules.md)). It needs the reader of pins of modus in `src` (`modus:contract/pins`, an entry of the roadmap of modus), translated. Measures: the test of the key (an input of `#load`, an included source module, the compiler) misses each time, and `--cache-verify` finds the same bytes.
- **The modification mode of the build program**: the build program replaces a body or a declaration in its two windows, for instrumentation over a whole program, and the build record shows each change ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md), "The modification mode"). Measure: its test with 100 shuffled schedules gives one build record and one output.
- **The system imports of the ELF wrapper**: the Linux procedures behind the imports that reach the system, and the ELF symbol table for `gdb` and `perf`. It gives formula programs on Linux that use files and memory ([src/md/infrastructure/outputs.md](src/md/infrastructure/outputs.md)).
- **The context**: `#add_context`, `push_context`, and the analysis that reserves `r15` only where it is used ([src/md/features/context.md](src/md/features/context.md)). Measure: the translated code of modus has the same bytes with and without the analysis of the context turned on.
- **The release mode and the debug objects**: inlining, scalar replacement, constant propagation, value numbering, dead code, loop-invariant motion, and the linear scan with splitting; the debug object of modus written by its writer ([src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "The two modes"). Measures: the time of the code against LLVM; the growth factor of inlining; release lines per second against the plan of 90,000 on one thread; the same bytes with and without debug information.
- **The parallel compiler**: the job system and the parallel phases. Measures: on 16 threads, debug lines per second against the goal of 1,000,000 and the floor of 300,000, and release lines per second against the goal of 300,000; the parallel speedup; determinism under shuffled schedules.
- **All of modus**: each module of `src` built by formula, and the machine tests of the full check pass on the image. Measure: in release mode, the measure runs of `modustool screenshots` at most 1.5 times the time of LLVM, with no missed frame budget. The tools of modus stay in Odin ([src/md/infrastructure/translator.md](src/md/infrastructure/translator.md), "The scope").
- **The native chain**: the compiler as a module of modus, built by the chibicc of the chain; the image that it builds equals the image of the compiler built by clang ([src/md/infrastructure/bootstrap.md](src/md/infrastructure/bootstrap.md)).
- **AVX-512 selection**, when a vector loop of modus measures a gain over AVX2.

## Maybe

- **Native execution of compile-time code**: waits for a measure that shows the interpreter above 10% of a build of modus ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md), "Refused forms").
- **ARM64**: the module contract of modus names it as a second target. Waits for a decision of the owner after the switch on x86-64.
- **The project tool in formula**: the build program of the project replaces the tool, when formula compiles the tool.
