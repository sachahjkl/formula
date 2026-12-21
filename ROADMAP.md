# Roadmap

Each step adds one capability to a compiler that works, and has the measures that decide it. The budget is [src/md/infrastructure/speed_budget.md](src/md/infrastructure/speed_budget.md).

## Now

- **Separate source data from compiler state.** Give editors and tools one structural model in the standard library. Keep the text reader and direct compilation through the same checker. See [source architecture](src/md/features/source_architecture.md).
- **Size source operations from their inputs.** Check each reader, query, editor and writer for fixed buffers that reject valid input. Test allocation failure and unchanged parent data at each boundary. See [source architecture](src/md/features/source_architecture.md).
- **Measure interactive editing.** Measure input, projection, validation, undo and publication separately on the compiler itself. Report peak memory, median and tail latency for the [working copy](src/md/features/structured_source.md#working-copy-and-named-changes).
- **Isolate build inspection from compiler internals.** Move capture adapters into the compiler. Let external programs read reports with standard library imports alone. See [module ownership](src/md/features/source_architecture.md).

- **0.24: freeze the language.** Document ownership, lifetimes, aliasing and concurrency in the [language reference](site/guide/index.html). Classify each disputed case as defined, target-specific, rejected or undefined and test each guarantee.
- **0.24: make compiler failures reproducible.** Run [differential fuzzing](src/md/infrastructure/fuzzing.md) continuously and retain minimized regressions for every compiler fix. Require two million distinct completed seeds, stress tests for malformed and deeply nested inputs, and no open wrong-code or internal compiler errors.
- **0.24: reproduce the compiler.** Compare debug and release [fixed points](src/md/infrastructure/selfhost.md) on two independent hosts for the same target and inputs. Compare program bytes and diagnostics across thread counts.
- **Choose optimizations by measured cost.** Compare legal alternatives using [dependency, register and loop costs](src/md/infrastructure/optimizer_cost.md). Keep the release self-build above one million lines per second at the median.
- **Share the native library with Modus.** Move the native compiler and its pinned toolkit to the same [type descriptors](src/md/features/type_data.md) as the host compiler.

## Next

- **Share unchanged declarations across revisions.** Store immutable objects, publish branch heads atomically and carry the same objects in a standalone file. See [source storage](src/md/data/source_store.md).
- **Save drafts automatically.** Group keystrokes on the worker. Keep explicit checkpoints and report the last successful save. See [draft recovery](src/md/data/source_database.md#draft-recovery).
- **Reuse the latest draft index.** Advance the authenticated catalog after each save. Keep the locked comparison and bound memory across repeated saves. See [worker measurements](src/md/features/structured_source.md#worker-measurements).
- **Check unfinished edits asynchronously.** Attach each result to the draft identity and input sequence. Reject stale diagnostics. See [working copy](src/md/features/structured_source.md#working-copy-and-named-changes).
- **Merge branches in one file.** Check the expected head before publication. Retain both branches on conflict. See [source storage](src/md/data/source_store.md).
- **Compact a source database.** Preserve pinned readers, drafts and reachable revisions. Verify identical exports and executables after compaction. See [source database](src/md/data/source_database.md).

- **Qualify Linux amd64 executables.** Build on a recent host and test on Linux 4.18 with glibc 2.28. Verify [hosted imports and standalone binaries](src/md/infrastructure/outputs.md#linux-amd64-compatibility-target) separately.
- **0.25: audit the standard library.** Review every public module for naming, ownership, failure cleanup, platform support, tested examples and input fuzzing. Resolve gaps that force applications to duplicate foundational operations.
- **0.26: enforce performance budgets.** Automate comparisons of peak memory, throughput, generated code and incremental LPF latency against a pinned baseline. Track individual outliers on real consumers alongside the [benchmarks](benchmarks/README.md).
- **0.27: verify developer tools.** Test diagnostics, formatting, refactoring, completion, navigation and signature help on real projects. Verify source breakpoints, stepping and local values on Linux and Windows.
- **Check vector widths against tile size.** Use the [eight-element column](src/md/infrastructure/optimizer_cost.md#eight-element-column-and-explicit-vector-width) to test a diagnostic before a raw vector access exceeds a known extent. Keep v4 out of AoSoA timing until the benchmark satisfies the precondition.
- **The native chain on Modus**: run the Formula compiler directly as a native Modus module built by the pure-Formula compiler; the Modus image it builds equals the image built on Linux ([src/md/infrastructure/bootstrap.md](src/md/infrastructure/bootstrap.md)).

## Later


- **0.28: publish the reference and test onboarding.** Check all examples and search results against the shipped compiler. Have a new user create, build, debug and distribute an application with pinned dependencies from a clean checkout.
- **0.29: qualify the ecosystem.** Record the exact compiler, dependencies, platforms and results for Formula, Modus, Trame and all Froment applications. Include Wren memory checks, Plume editing, Classeur asynchronous file operations and Ivoire audio.
- **1.0 RC: qualify one immutable revision.** Require three consecutive releases without breaking language changes and a complete ecosystem pass on each candidate. Block promotion on missing evidence, open correctness defects or unresolved language rules.
- **1.0: commit to compatibility.** Publish the source compatibility, platform support, deprecation, security reporting and maintenance policies before declaring stability. Additional backends and ARM64 are independent of this decision.
- **Every nest at any depth**: a walk for each nest that keeps its pending work in a list, so blocks, statements, types and calls of `#run` code have no limit. It waits for a program that reaches a limit ([src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "The job system").

## Maybe

- **Link native objects and archives.** Wait for a program that needs a specific self-contained Linux library. Start with [explicit static inputs](src/md/infrastructure/static_link.md) rather than a general system linker.

- **A division by a constant with a multiplier of 65 bits** (`x / 7` of a `u64`, the product and its add-back, where the code divides; a comment in `tests/release_gauntlet_opts.fm`): the AST backend had it. Waits for a program where it measures: on 2026-12-10 no benchmark divides by such a constant in a loop, and the divisions are 0.01% of the cycles of a release build of `src/driver`.
- **Products of 8-bit and 64-bit lanes with SSE2 sequences** (`pmullw` on the even and the odd bytes, three `pmuludq`), where the legalization computes each lane: the AST backend had them. Waits for a program where they measure: on 2026-12-10 no benchmark multiplies such lanes.
- **The step of a probe in the register of its phi** (`(slot + 1) & 63` as `add r, 1` and `and r, 63`, where the code takes a `lea`, an `and` and a move; a comment in `tests/release_paths.fm`): the AST backend had it. Waits for a program where it measures: on 2026-12-10 no benchmark probes this way.
- **A chain of comparisons that gives a value, or with a link that two of its blocks reach** (`return c == ' ' || c == '\t' || c == '\n'`, `(c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'`): `opt_compare_chains` reads neither ([src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md)). Waits for a program where it measures: no benchmark has either form in a branch; the lexer of the library has them as values.
- **The counter of a loop beside its pointer adds 1** in the loop of `bitfield_packet` (one of its 115 instructions for each packet). Waits for a loop where it measures more.

- **Native execution of compile-time code**: `#run` runs in an interpreter of the IR, and opt-in `--impure` builds a build program as a program of the host and runs it ([src/md/features/metaprogramming.md](src/md/features/metaprogramming.md)). Compiling `#run` to machine code in the compiler process waits for a measure that shows the interpreter above 10% of a Modus build.
- **ARM64**: the module contract of Modus names it as a second target. Waits for a decision of the owner after the x86-64 switch; the stub of [src/md/infrastructure/backends.md](src/md/infrastructure/backends.md) keeps the shared stages ready for it.
- **A debug backend in one pass** (the form of TPDE, 2025) or **copy-and-patch stencils**: contradicts [src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Refused forms". Waits for a measure showing code generation above half of a 16-thread Modus debug build.
- **The checker writes the IR** (the form of SemIR of Carbon): waited for a measure showing lowering above 15% of a debug build. The measure of 602dc1e gives 27% (`perf record`, one thread, a debug build of `src/driver`); the decision waits for the owner.
- **Align the hot loops on 32 or 64 bytes**: each loop header starts on 16 bytes, and the cycles of a loop depend on where its code falls past that. `scan_json` of `json_scan` keeps its bytes and runs 5.5% more cycles when it starts 48 bytes earlier (2026-12-11). Waits for a measure over `benchmarks/` of the padding in bytes against the cycles, at each alignment.
