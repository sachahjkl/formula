# Self-hosting compiler (`src/`)

## Purpose

The compiler in `src/` uses Formula and its standard library. The [bootstrap chain](bootstrap_seed.md) starts from hexadecimal text.
It needs no C compiler, assembler or external linker.

Build the compiler twice in each mode. Compare the executable bytes within each pair.
The debug and release fixed points establish that each compiler can reproduce itself with the same inputs.
Run each stage from the target repository with `src/driver` and `std=library`, even when the compiler comes from another checkout.
Source locations can enter the executable, so the spelling of `--root` must never reach the driver input.
Use the self-hosted compiler for the test suite, examples, documentation, benchmarks and release archives.
Report test counts per revision. The suite changes independently of the bootstrap chain.

## Pipeline and module layout

Each compiler module directory contains a `doc.fm` file with a `/* ... */` Markdown module doc block directly after `#module <name>`, which `formula docs` extracts as `"summary"` (first line/paragraph) and `"doc"` (full Markdown body) and `formulatool site` renders into the hierarchical `#module-tree` and `compiler:*` reference pages.

1. **`library/lang/lexer/` (`std:lang/lexer`)** — Freestanding tokenizer exposed in the standard library and used directly by the compiler: 8-byte SWAR scans for whitespace runs, identifiers, line comments, and quoted strings, first-byte + inline-word keyword dispatch, uninitialized token allocation with arena tail trimming, source byte spans, SWAR `line_offsets` binary-search line/column lookup, all Formula keywords (`union`, `bit_set`, `distinct`, `in`, `not_in`, `or_else`, `or_return`, `or_break`, `or_continue`, `cast`, `context`, `push_context`, `fallthrough`, contextual `interface`/`is`), hash directives (`#module`, `#import`, `#foreign`, `#if`, `#asm`), saturating (`+|`, `-|`, `*|`), checked (`+?`, `-?`, `*?`), floored modulo (`%%`, `%%=`), `.?` unwrap operators, `#+build`/`#+private` file tags, 64-bit and 128-bit integer literals and decimal/scientific floating-point literals with `_` separators, string and character escapes, and line + nested block comments.
2. **`library/lang/parser/` (`std:lang/parser`)** — Freestanding data-oriented recursive-descent + precedence-climbing parser exposed in the standard library and used directly by the compiler, storing flat AST node arrays in explicit arenas: `#module`, `#import` / `alias :: #import`, `#foreign` / `alias :: #foreign`, `#collection`, `#add_context`, top-level `#if` and `#run`, structs (named, anonymous inline `struct { ... }`, `#packed`, `#raw_union`, `#align(N)`, polymorphic `struct($A, $B: typeid)` and value-parameterized `struct($N: int)`), `interface` structural constraints, enums, tagged unions (`#no_nil`, `#align(N)`), `bit_set`, `distinct`, `type_of(expr)`, `^volatile T`/`[^]volatile T`, `#soa[N]T`/`#soa[]T`, `#sparse[Enum]T`, enumerated `[Enum]T` arrays and inferred-length `T.[...]` literals, 128-bit `#simd[N]T` vectors, constants (top-level and local `name :: expr`), globals, procedures (polymorphic `$T` and `$T/Spec`, variadic `..T`, defaulted parameters, `where` clauses, multiple and named returns, `"c"`/`"contextless"`/`"win64"` conventions, procedure literals, `@(test)`/`@(static)`/`@(private)`/`@(require_results)`), inline `#asm(...)` procedures, `proc{...}` groups, statements (`if`/`else`, `for`, `for &v in`, `for #reverse`, `for #simd` with `#reduce`, iterator `for v in call()`, labeled loops/switches with labeled `break`/`continue`, `switch` with init, ranges, pattern matching with `is` and guards, `fallthrough`, `#partial`, and `switch [&]v in u`, `push_context`, `using`, `defer`, `#secure`, multi-RHS declarations and assignments, `return`, `#assert`), and expressions (short-circuit `&&`/`||`, `or_*`, `#run`, `is`, `in`/`not_in`, `u.(T)`, `m.?`, `cast(T)x`, `transmute(T)x`, C-style `c ? a : b` and `a if c else b`, keyed compound literals, `#config`/`#defined`/`#load`/`#location`/`#caller_location`/`#line`/`#file`/`#procedure`, builtins).
3. **`src/checker/`** — Multi-module loader, type checker, `#run` interpreter, and `base:compiler` workspace engine split into 15 focused `#module checker` files: `doc.fm`, `program.fm` (owning `distinct u32` handle types `Type_Id`, `File_Id`, `Module_Id`, `Scope_Id`, `Abi_Id` and tagged `node_symbols` helpers), `host_fs.fm` (using `std:os`, `std:sys/linux`, `std:sys/windows`), `loader.fm` (parallel multi-file + intra-file chunked lex/parse), `abi.fm`, `types.fm`, `const_eval.fm`, `decls.fm`, `expr.fm`, `stmt.fm`, `pattern.fm`, `poly.fm`, `pass4.fm` (deterministic parallel Pass 4 + demand-driven BFS), `comptime.fm`, and `workspace.fm`.
4. **`src/ir/`** — Pure freestanding Braun SSA intermediate representation and `--release` optimizer split into 16 focused `#module ir` files: `doc.fm`, `ir.fm` (owning `Value_Id` and `Block_Id` `distinct u32` handles), `cfg.fm`, `lower.fm`, `lower_expr.fm`, `lower_stmt.fm`, `opt_sroa.fm`, `opt_fold_cfg.fm`, `opt_inline.fm`, `opt_gvn.fm`, `opt_alias_loads.fm`, `opt_loops.fm`, `opt_pipeline.fm`, `vectorize.fm` (SSE2 128-bit and AVX2 256-bit), and `slp.fm`. The register allocation (a linear scan with LCSSA loop-exit splitting and spill-slot coloring, which reads the registers of the machine) and the places of the stack slots are in `src/backend/` (`formula:backend`, [backends.md](backends.md), "Step 4: the modules as built"). Covers `Call_Indirect`, 128-bit div/mod/shifts, loop & dominator bounds-check elimination, base-pointer/slot alias disambiguation, inner-loop unrolling, and x86-64-v3 FMA3/BMI1/BMI2/AVX2/POPCNT/LZCNT/TZCNT codegen.
5. **`src/codegen/`** — The outputs, one for debug and `--release`: the image of the program from the procedures that `src/backend/` generates (its output `state.fm` and its jobs and seam `parallel.fm`, which call the amd64 selection of `src/backend/amd64/`: `select.fm`, `abi.fm`, `asm_procedure.fm`, `emit.fm`, `module_export.fm`, which encode with `std:arch/amd64`), and the call of the writer of each format in `std:binary`, split into 11 `#module codegen` files: `doc.fm`, `reachability.fm`, `rtti.fm`, `outputs.fm`, `pe.fm` (the Windows executable through `pe.windows_file`), `workspace_img.fm`, and the WebAssembly backend `wasm_call.fm`, `wasm_emit.fm`, `wasm_enc.fm`, `wasm_expr.fm`, `wasm_stmt.fm`. Emits static Linux ELF64, relocatable ELF64 `ET_REL` (`--emit obj`), Windows PE32+ and COFF `.obj` (`--target windows`), position-independent Modus v9 `.module` (`--target modus`), and flat relocatable workspace images. Uses SysV-style GPR/XMM register internal calling convention on Linux and Modus, out-of-line cold bounds stubs, and LPT-scheduled parallel procedure emission with byte-identical `--threads 1` vs `--threads N` output.
6. **`src/commands/`** — The commands as procedures (`formula:commands`, [../features/command_line.md](../features/command_line.md)): `commands.fm` (the records of options, the `Streams` of a command, one procedure for each command, `--cpu native` via `std:simd.host_levels()`), `system.fm`, `build.fm`, `cache.fm` (content-hashed build cache, `--cache auto|always|never|verify`) with `compiler_identity_linux.fm` and `compiler_identity_windows.fm` (the file status of the executable of the compiler, for its identity: [../features/modules.md](../features/modules.md), "The identity of the compiler"), `test_runner.fm`, `test_code.fm` and `test_harness.fm` (`formula test`: the files of a folder, annotations, IR patterns, the harness of `@(test)` procedures; [tests_as_code.md](tests_as_code.md)), `docs.fm` (`formula docs` with `/* ... */` Markdown module doc blocks, `"summary"`, and structured `Json_Writer`), `tokens.fm`, `measure.fm` (using `os.monotonic_nanoseconds()`), `ir_dump.fm`, `fmt.fm`, `upgrade.fm`, `pins.fm` and `lpf.fm`.
7. **`src/driver/`** — The command line: `std:command_line` parses `argv` from the records of `formula:commands`, `std:term` draws the help and the errors, and one call runs the command. `formula <command> --help` lists the flags of each command.
8. **`src/bootstrap/`** — The minimal command line that the seed builds: `[--threads N] build <root> -o <path>` and the flags of the fixed points, over the same `commands.build` ([bootstrap_seed.md](bootstrap_seed.md)).

## Bootstrap verification (zero-C seed + debug and release fixed points)

For native Windows qualification, dispatch `ci.yml` with `windows_only` on the candidate branch.
Run the same Windows job as a full build, including the seed chain, both fixed points and the linker test.
Keep the release objects from the worker retry step for byte comparisons with Linux hosts.
This dispatch skips the Linux job and both fuzz jobs so it consumes no campaign seeds.

1. **Zero-C Seed -> Bootstrap**: `bootstrap/` (`hex0 -> hex2 -> m0 -> proto -> bridge -> seed`) compiles `src/bootstrap` into `build/bootstrap/stages/bootstrap[.exe]` with zero C compiler, assembler, or linker.
2. **Debug Fixed Point**: `bootstrap --threads 1` compiles `src/driver` into `debug-1`, and `debug-1` compiles `src/driver` into `debug-2`. `debug-1` and `debug-2` MUST be identical byte for byte, then copied to `build/formula-debug[.exe]`.
3. **Release Fixed Point**: `debug-1 build --release` compiles `src/driver` into `release-1`, and `release-1 build --release` compiles `src/driver` into `release-2`. `release-1` and `release-2` MUST be identical byte for byte, then copied to `build/formula[.exe]`. Their size is no check: debug selects the IR with no pass, and release inlines, unrolls and vectorises, so its code can be larger than the debug code.
4. **Target checks and test discovery.** On Linux, `formulatool selfhost-test` runs the positive and negative compiler cases.
   It checks `--release --no-simd` for implicit SSE2 `movdqu` instructions and compares Windows PE32+ images.
   It executes exports of a Modus v9 module and links and runs ELF64 objects.
   It also builds and runs `formulatool` in debug and release modes.
   The release compiler runs `test tests` and `test tests/language`. Both commands discover the files and run both modes.
   When the full suite calls the same checks, its own steps run those two directories. Count the files once.
- **Windows PE32+ stack probes & project tool invariants**: `codegen/pe.fm` sets `PE_STACK_RESERVE_DEFAULT :: u64(0x800000)` (`8 MiB`) and `PE_STACK_COMMIT_DEFAULT :: u64(0x1000)` (`4 KiB` initial commit) with prologue guard-page probes so multi-page stack frames grow safely on Windows. `tools/formulatool/` and `tools/module_run/` use `os.heap_allocator()`-backed `memory.Growing_Arena` working memory, and `formulatool check` enforces `stdlib_check` (forbidding fixed `^memory.Arena` outside `library/memory/`) and `repo_hygiene_check`.

## A compiler of build/ records its sources

Decided by the owner on 2026-12-11.

- **The verified compilers record the sources that they were built from.** `build/bootstrap/stages/source.stamp` holds a line for each folder of `SELFHOST_SOURCES` (`src`, `library`, `bootstrap`): its name and its `MODTREEC` tree hash (`std:hash/tree`). The hash is taken before the build: a file that changes during the build makes the record old, and the next command builds again. A build removes the record first, so a build that stops leaves stages that no record names.
- **Each command that needs the compiler checks the record** (`ensure_selfhost_release`, which `fuzz`, `test <file>`, `docs-verify`, `measure`, `bench` and the other commands call). When the record is not that of the sources now, it says why in one line and builds the chain again: `formulatool: build/formula is older than src/: building it again`, with the first folder of `SELFHOST_SOURCES` that differs, or `has no record of its sources`. `selfhost-test` and `build` write the record once their release fixed point holds.
- **A step of the suite does not check** (`selfhost_built_by_suite`, set by `test-step`). The step `seed` of the suite built the stages from the sources of its start, and each step tests them, also when a file changes during the suite: the steps run at the same time, and two of them would build the chain at once in one folder.
- **Why**: a command reused any `stage3_release` there. On 2026-12-11 a run of `fuzz` tested the compiler of the night before, which lacked two fixes of the day, and reported 1,825 findings of faults fixed hours before; any command could test an old compiler in silence.
- **Cost**: the check hashes 10.1 MiB in 494 files. Measured on 2026-12-11, warm: 29 ms, the least of 10 runs (507 million instructions, with the BLAKE3 that compresses in place; 40 ms before it), against 0.52 s for `formulatool test tests/bit_sets.fm` and 10 to 60 s for a step of the suite. A build of the chain takes 12 to 28 s.

## The full suite (`formulatool test`)

In `tests/compiler/metaprog_insert_code.fm`, both generators must keep the generated text alive until `#insert` reads it.
Copy the text before the local builder goes out of scope. The dangling pointer tests must still report E7087.

The `self_tool` step builds each command module as a test program in debug and release.
A file-by-file test cannot resolve the shared command helpers.
Test the compiler's cache keys and LPF snapshots inside `src/commands`. The CLI cannot expose a discarded key.
Run the tool's statistics and archive checks on fixtures so the suite needs neither a quiet host nor a campaign archive.

Decided on 2026-12-10: the suite took 7 min 14 s with 11 min of CPU on 16 threads, one step after another.

- **The seed chain runs first, then every step at once.** Each step needs `stage3_release`, and the seed chain (hex0 to the release fixed point) takes 4 s, so the seed chain is the step `seed`, first in the list, and each other step needs it. Each step runs as a child process of the tool, `formulatool --root <root> test-step <name>`, with its output in `build/test_steps/<name>.log`; a thread waits for each child. A step starts when the steps that it names have passed: `module_run` needs `examples` and `selfhost`, `elf_symbols` needs `examples`, the steps that read `build/modus` need `modus_stage`. A step whose need did not pass does not run.
- **A process for each step**, not a thread: a step writes on the standard streams and keeps its own arena, so a process keeps its output apart with no change to the step.
- **A step is one line, as a file of `formula test` is** ([../features/command_line.md](../features/command_line.md), "formulatool"): `✓` with its time, `✗` with its exit code, `·` with the step that it needed and that did not pass. On a terminal, each line goes above a live region of `std:term` (the bar of the steps, then the oldest step that runs with its time and how many run) as its step ends; with no terminal, the lines print in the order of the list, each when the steps above it have ended, so the log is the same in each run. Then the counts and the time of the suite, and the log of each step that failed, under the badge `FAIL`. The log of a step that passed stays in its file: on 2026-12-10 the suite printed 615 lines, 522 of them a file that passed, and a failure was a line in that flow.
- **The order of the list is the order of the start**: `modus_stage` first, as four steps wait for it, then the longest steps, as they bound the suite.
- **The check of determinism is 16 steps**, each a shard of `tests/*.fm`: with one step it ran 1,896 compiles one after another.
- **The battery of `selfhost` reads the stages that the seed chain built** and checked (`selfhost_test_impl` with `rebuild_seed` false): the suite built the seed chain twice. `formulatool selfhost-test` alone still builds it. On Windows the battery is only the seed chain and the fixed points, so the suite has no `selfhost` step there.
- **Each step writes in a folder of its own**, `build/test/<step>/` (or a folder that names its step, such as `build/worker_retry` or `build/examples/http_server`), never in a folder that another step writes, as the steps run at the same time. On 2026-12-10 `efi`, `windows_pe`, `examples` and `modus_boot` wrote `build/examples/debug`, `debug2` and `release`; `efi` and `windows_pe` created the folder at the same moment on the Windows job of CI, `os.make_directory_all` looked whether it existed before it created it and returned `.Invalid_Dir` for the folder that the other step had just made, and `windows_pe` stopped. A step reads the folder of another step only when it needs that step (`elf_symbols` and `module_run` read `build/test/examples`). An example runs in its folder of outputs, so a file that it writes stays there (`examples/linux_system`, `examples/windows_system`).
- **Each failure names what failed.** A step that fails writes one line `formula: ...` that names the file, the folder or the command: `windows_pe` of that run printed nothing. The helpers of `tools/formulatool/src/commands/common.fm` write their own cause (`read_file_bytes`, `write_file_bytes`, `make_directory_all`, `run_capture`, `join_path`, the appends to a builder) unless a probe asks `quiet = true`; `fail`, `fail_status` and `out_of_memory` write the line of any other failure and return.
- **The steps share a processor-slot budget.** Each `Suite_Step` declares the processor `slots` it reserves (1 by default; 2 for multi-thread single-process steps and `determinism_*` shards; `max(cpus - 2, 1)` for full-machine batches such as `tests`, `list_walks`, `arm64_reach`, `ir_dump`, and `modus_modules` so two full-machine batches never run at once while a light step fills tail gaps; `max(cpus / 2, 1)` for shorter batches `library_targets` and `warnings`). `suite_run` starts ready steps in list order while `used_slots + step_slots <= max_slots` (or when `running == 0`), keeping all cores busy without spawning hundreds of competing worker threads. Batch steps (`ir_dump`, `modus_modules`, `warnings`, `library_targets`) pass `--threads 1` per child (`arm64_reach` passes `--threads 2` for `tests/*.fm` and keeps `--threads 1` and `--threads 16` on `src/driver`) and merge debug and `--release` into one batch with no barrier between modes.

## Evidence for a revision

The suite discovers the test files in the checkout. A fixed count can hide missing tests after a file moves.
Keep the revision, the two fixed-point digests and the logs under `build/test_steps/` together.
Check the debug and release results for `tests/` and `tests/language/` separately from the determinism shards.
Record skipped steps with their prerequisites. A successful fixed point alone says nothing about a skipped target.

`packages.default` in `flake.nix`, `formulatool package`, and GitHub Releases bootstrap from `bootstrap/` with zero C compilers, verify the pure-Formula debug (`build/formula-debug`) and `--release` (`build/formula`) fixed points, and ship the pure-Formula self-hosted binary as `formula` / `formula.exe`.

### Compatibility across published releases

Freeze the consumer history before selecting revisions. For each release, use its GitHub publication time in UTC.
Follow the first parents of each consumer. Select the last commit at or before that time and keep its dependency pins.
This tests the source a user had when the compiler shipped. A later migration can hide a break.

The reconstruction on `workhorse` used 15 consumers and two builds per consumer: the tool and the application entry point.
For Modus, the second build used `tools/modustool/build.fm`.
An object build checks compilation only. Test linking and execution separately.

| Compiler | Revision | Published (UTC) | Passed | Failed | Blocked before build | Both builds passed |
|---|---|---|---:|---:|---:|---|
| 0.21.0 | `9c619568` | 2026-12-14 10:22:46 | 30 | 0 | 0 | All 15 |
| 0.22.0 | `749b764b` | 2026-12-17 09:22:16 | 2 | 28 | 0 | Trame |
| 0.23.0 | `f7f5bb66` | 2026-12-17 21:00:07 | 4 | 24 | 2 | Modus and Trame |

For 0.23.0, Wren's JavaScript engine failed to build with E3168 at `src/wasm/wasi.fm:98:13`.
Both extra builds with a prepared engine also failed. Keep those runs separate from the two blocked builds.
Only 0.21.0 passed all 30 builds. These releases do not meet the three-release requirement.

Record a build of adapted sources separately, even if it keeps the original Git revision.
Include the source diff and any change to a dependency pin. Repeated build modes and thread counts count as one release.
