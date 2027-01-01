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

Two drivers call the same build command. The seed builds `src/bootstrap` with the options needed for the fixed points.
The resulting compiler builds `src/driver`, which handles command-line parsing, help and diagnostics.
Both connect the checker's compile-time execution hooks to `src/ir`.
This keeps the bootstrap and the installed compiler on the same path for generated code.

- **Inputs.** `std:lang/lexer` and `std:lang/parser` read text. For a [captured graph](../features/source_architecture.md), `install_syntax_snapshot` installs the recorded syntax in a fresh program.
  A graph build must work after the original files move. Reconstructing source text or reading a host configuration breaks that guarantee.
- **Checking.** `src/checker` owns the program, declarations, type information and diagnostics. Both inputs reach `check_program`.
  The checker folds constants. When a compile-time expression needs a procedure, the interpreter executes its checked IR.
- **Lowering.** `src/ir` gives native code, WebAssembly and compile-time execution [one set of semantics](one_ir.md).
  Target legalization, release optimization and instruction selection have distinct roles. Keep machine constraints out of lowering.
- **Backends.** `src/backend` coordinates native workers, allocates registers and assigns stack slots.
  The amd64 backend emits instructions. The arm64 target checks register allocation and stops. The WebAssembly backend encodes a module from the shared IR.
- **Outputs.** `src/codegen` determines reachability and assembles native images for [the format writers](outputs.md).
  Preserve symbol order when combining worker results. Otherwise the compiler can produce different bytes with a different schedule.
- **Commands.** `src/commands` takes options and streams from its caller. The command-line driver and embedded tools can request the same operation without sharing process state.

The generated [reference](documentation.md) describes the compiler modules under `formula:`.
Keep the module overviews focused on their responsibilities. File counts and lists of language constructs change independently of the bootstrap.

## Bootstrap verification (zero-C seed + debug and release fixed points)

For native Windows qualification, dispatch `ci.yml` with `windows_only` on the candidate branch.
Run the same Windows job as a full build, including the seed chain, both fixed points and the linker test.
Create the destination of the inherited policy with an empty, unprotected DACL inside the private test directory.
Set the parent DACL after the destination exists. [NTFS propagates inheritable ACEs](https://learn.microsoft.com/en-us/windows/win32/secauthz/automatic-propagation-of-inheritable-aces) and marks the inherited entries.
The protected destination keeps its explicit DACL when the parent DACL changes.
Report the NTFS policy before the first IR write separately from the policy after replacement.
The [LLVM 20.1.8 Windows x64 release build](https://github.com/llvm/llvm-project/blob/llvmorg-20.1.8/llvm/utils/release/build_llvm_release.bat) links LLDB to x64 CPython 3.10.
Use GitHub's Python setup action to put that runtime on the job's path.
Record the debugger path, its DLL imports and its native exit status if it cannot start. A startup failure yields no PDB transcript.
Keep the release objects from the worker retry step for byte comparisons with Linux hosts.
This dispatch skips the Linux job and both fuzz jobs so it consumes no campaign seeds.

1. **Zero-C Seed -> Bootstrap**: `bootstrap/` (`hex0 -> hex2 -> m0 -> proto -> bridge -> seed`) compiles `src/bootstrap` into `build/bootstrap/stages/bootstrap[.exe]` with zero C compiler, assembler, or linker.
2. **Debug Fixed Point**: `bootstrap --threads 1` compiles `src/driver` into `debug-1`, and `debug-1` compiles `src/driver` into `debug-2`. `debug-1` and `debug-2` MUST be identical byte for byte, then copied to `build/formula-debug[.exe]`.
   Compare the uncached bootstrap builds of `src/driver` at 4 and 16 threads with the serial `debug-1` build.
   Give each worker count and cache step a separate output path. A successful command can otherwise leave an earlier result in place.
   The driver's dependencies contain `#run`, so even `--cache verify` skips the cache.
   Use the import-free `bootstrap/tests/seed_assertion` program in a private cache on every host.
   The hello example imports `std:os`. On Windows, that imports `std:text/utf16`, whose `#run` excludes the program from the cache.
   A valid manifest skips loading. An invalid manifest forces loading before the object hit.
   Verification must reject a damaged object and reproduce the original bytes after restoration.
   If a worker join fails, wait for the worker's completion flag before reading its job or releasing borrowed storage.
   Record the same completion time, CPU accounting and activity spans on both paths.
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

- **The seed chain runs first, then ready steps share the slot budget.** Each step needs `stage3_release`, and the seed chain (hex0 to the release fixed point) takes 4 s, so the seed chain is the step `seed`, first in the list, and each other step needs it. Each step runs as a child process of the tool, `formulatool --root <root> test-step <name>`, with its output in `build/test_steps/<name>.log`; a thread waits for each child. A step starts when the steps that it names have passed: `module_run` needs `examples` and `selfhost`, `elf_symbols` needs `examples`, the steps that read `build/modus` need `modus_stage`. A step whose need did not pass does not run.
- **A process for each step**, not a thread: a step writes on the standard streams and keeps its own arena, so a process keeps its output apart with no change to the step.
- **A step is one line, as a file of `formula test` is** ([../features/command_line.md](../features/command_line.md), "formulatool"): `✓` with its time, `✗` with its exit code, `·` with the step that it needed and that did not pass. On a terminal, each line goes above a live region of `std:term` (the bar of the steps, then the oldest step that runs with its time and how many run) as its step ends; with no terminal, the lines print in the order of the list, each when the steps above it have ended, so the log is the same in each run. Then the counts and the time of the suite, and the log of each step that failed, under the badge `FAIL`. The log of a step that passed stays in its file: on 2026-12-10 the suite printed 615 lines, 522 of them a file that passed, and a failure was a line in that flow.
  If the Linux CI suite fails and the runner can still execute steps, keep the step logs. Ordered output can hide the results of later steps when the suite ends before its summary.
  Record the runner's processor count, memory limit and free disk space before the suite. A runner shutdown can prevent log collection.
  In GitHub Actions, a minute without a child completion triggers a report on standard error.
  List the active steps and their elapsed times. Keep the ordered results on standard output.
  Only a completion signal lets the scheduler take an index from the queue. The report never expires or restarts a child.
- **The order of the list is the order of the start**: `modus_stage` first, as four steps wait for it, then the longest steps, as they bound the suite.
- **The check of determinism is 16 steps**, each a shard of `tests/*.fm`: with one step it ran 1,896 compiles one after another.
- **The battery of `selfhost` reads the stages that the seed chain built** and checked (`selfhost_test_impl` with `rebuild_seed` false): the suite built the seed chain twice. `formulatool selfhost-test` alone still builds it. On Windows the battery is only the seed chain and the fixed points, so the suite has no `selfhost` step there.
- **Each step writes in a folder of its own**, `build/test/<step>/` (or a folder that names its step, such as `build/worker_retry` or `build/examples/http_server`), never in a folder that another step writes, as the steps run at the same time. On 2026-12-10 `efi`, `windows_pe`, `examples` and `modus_boot` wrote `build/examples/debug`, `debug2` and `release`; `efi` and `windows_pe` created the folder at the same moment on the Windows job of CI, `os.make_directory_all` looked whether it existed before it created it and returned `.Invalid_Dir` for the folder that the other step had just made, and `windows_pe` stopped. A step reads the folder of another step only when it needs that step (`elf_symbols` and `module_run` read `build/test/examples`). An example runs in its folder of outputs, so a file that it writes stays there (`examples/linux_system`, `examples/windows_system`).
- **Each failure names what failed.** A step that fails writes one line `formula: ...` that names the file, the folder or the command: `windows_pe` of that run printed nothing. The helpers of `tools/formulatool/src/commands/common.fm` write their own cause (`read_file_bytes`, `write_file_bytes`, `make_directory_all`, `run_capture`, `join_path`, the appends to a builder) unless a probe asks `quiet = true`; `fail`, `fail_status` and `out_of_memory` write the line of any other failure and return.
- **The steps share a processor-slot budget.** The planner and scheduler use the same positive processor count.
  Each `Suite_Step` reserves one slot by default. Multi-thread single-process steps and `determinism_*` shards reserve two slots.
  A full-machine batch (`tests`, `list_walks`, `arm64_reach`, `ir_dump`, or `modus_modules`) reserves `max(processors - tail_step_slots, processors / 2 + 1)`.
  The normal spare budget fits one two-slot step. The strict majority ensures that two full-machine batches cannot both fit, even on smaller hosts.
  Shorter batches `library_targets` and `warnings` reserve `max(processors / 2, 1)` slots.
  When another step runs, `suite_run` starts a ready step only if it fits in the remaining slots. When no step runs, a ready step can start regardless of its reservation.
  Batch steps (`ir_dump`, `modus_modules`, `warnings`, `library_targets`) pass `--threads 1` per child (`arm64_reach` passes `--threads 2` for `tests/*.fm` and keeps `--threads 1` and `--threads 16` on `src/driver`) and merge debug and `--release` into one batch with no barrier between modes.

### Linux CI batches

Linux CI prepares the seed and stages the Modus sources once per revision.
It compares the bytes of `src/driver` with and without list walks in both modes during preparation.
Each batch checks the compilers, the tool, the bootstrap stages and stamp, and the staged Modus sources.

The hidden `ci-test` command requires Linux and `MODUS_SOURCE`.
Its `plan` action writes one compact JSON line with the batch names. Its `prepare` action runs the preparation steps.
The command entry point dispatches to `suite_ci_linux.fm` on Linux and reports an error on other targets.
The Linux file owns the batch plan, JSON output and product checks.
The local suite and CI batches share the scheduler in `suite_cmd.fm`.
The plan derives from the local suite. Eight batches run the ordinary test files.
Four batches run the debug test files with list walks. Only these batches pass a shard to `formula test`.
Each determinism batch runs two existing steps. The other batches keep the existing steps and processor reservations.
The batch that consumes example outputs also builds those outputs.
Use one list of C ABI witnesses for `test-step c_abi` and `test-step apple_abi`.
Linux and Windows run the variadic and generic import witnesses. The Windows job needs the x64 development environment for Clang.
On Linux, build the Darwin objects at both worker counts. Keep one copy of each matching pair in the development archive.
On the Mac, compare both native builds with that independent copy before linking. Check both optimization modes on each host.

The scheduler accepts the prepared seed and staged Modus tree as external prerequisites for batches.
All other prerequisites must pass in the same batch. A missing or failed prerequisite fails the batch.

Preparation and each batch check the required files before accepting these prerequisites. The plan does not check products.
The compiler and stage executables must be regular, nonempty files with execute permission.
The source stamp must be a regular, nonempty file.
One source walk defines both staging and validation for `boot`, `library` and `modulus` under `MODUS_SOURCE/src`.
Each staged tree must contain a usable Formula source and all the files and directories selected by that walk.
The check rejects symbolic links and unexpected file types at required destination paths.
It checks structure and permissions. The workflow checks the archive digest and revision separately.

## Evidence for a revision

The suite discovers the test files in the checkout. A fixed count can hide missing tests after a file moves.
Keep the revision, the two fixed-point digests and the logs under `build/test_steps/` together.
Check the debug and release results for `tests/` and `tests/language/` separately from the determinism shards.
Record skipped steps with their prerequisites. A successful fixed point alone says nothing about a skipped target.

The Linux jobs share one archive from the preparation job of the same workflow run.
Tar preserves executable permissions and the directory layout of the compiler stages and the Modus sources.
The preparation job publishes the archive name and digest with the test matrix.
Each batch checks the digest and the source revision before running any tool from the archive.
Use the preparation job's archive name again when retrying failed batches. The retry has its own attempt number.
Keep the other batches running after a failure. The Linux check requires preparation and the entire matrix to pass.

`packages.default` in `flake.nix`, `formulatool package`, and GitHub Releases bootstrap from `bootstrap/` with zero C compilers, verify the pure-Formula debug (`build/formula-debug`) and `--release` (`build/formula`) fixed points, and ship the pure-Formula self-hosted binary as `formula` / `formula.exe`.

The [Darwin builds](darwin.md) start on Linux and reach both fixed points on Apple Silicon.
The release workflow calls the same workflow that checks the ABI and Metal on `master`.
The Mac job consumes the exact artifact that the Linux job identified. Verify its digest before extraction.
A retry must keep the original revision. Check the architecture and signature before running any program from the archive.
Only after the native checks pass can that job package the optimized compiler with the sources of that revision.
Test the ordinary archive and the archive with structured source after extraction. Both must identify the same compiler.
Keep the test programs and the debug compiler in the development artifact. The release archives use the standard package layout.

### Compatibility across published releases

Freeze the consumer history before selecting revisions. For each release, use its GitHub publication time in UTC.
Follow the first parents of each consumer. Select the last commit at or before that time and keep its dependency pins.
This tests the source a user had when the compiler shipped. A later migration can hide a break.

For each new candidate, also replay the preceding qualified release on the same frozen consumer sources and dependencies.
Record the compiler revision, executable digest and standard library root for each build step that invokes Formula.
If a prerequisite uses a different compiler, record its result separately. Do not assign its diagnostic to the candidate.
Check the tool and application prerequisites separately. A failed application prerequisite does not establish a tool build failure.

Run the consumer's normal diagnostic policy first. If an optional rule stops the build, replay the same inputs with that rule disabled.
Record the replay separately. It distinguishes a diagnostic policy change from a source program that the compiler rejects.

The reconstruction on `workhorse` used 15 consumers and two builds per consumer: the tool and the application entry point.
For Modus, the second build used `tools/modustool/build.fm`.
An object build checks compilation only. Test linking and execution separately.

| Compiler | Revision | Published (UTC) | Passed | Failed | Blocked before build | Both builds passed |
|---|---|---|---:|---:|---:|---|
| 0.21.0 | `9c619568` | 2026-12-14 10:22:46 | 30 | 0 | 0 | All 15 |
| 0.22.0 | `749b764b` | 2026-12-17 09:22:16 | 2 | 28 | 0 | Trame |
| 0.23.0 | `f7f5bb66` | 2026-12-17 21:00:07 | 4 | 24 | 2 | Modus and Trame |

For 0.22.0, E5087 rejects dropped error results, and Modus still uses the old `[?]T` and `#fields(T)` syntax.
E5087 persists in 0.23.0 with optional analysis disabled. An explicit discard accepts the same call on all three releases.
For 0.23.0, both Tower object builds pass a separate replay with `-Wno-A1016`.
The original policy promotes A1016 to an error for an explicit success value. The replay does not replace the original failures.
The Ardoise snapshot for 0.23.0 uses `Pool_Options.submission_capacity`, absent from its pinned Trame.
The same field initializer fails on 0.22.0 and 0.23.0 with that pin.

The 0.23.0 reconstruction stopped both Wren entries after the JavaScript engine failed with E3168 at `src/wasm/wasi.fm:98:13`.
The engine derivation takes Formula from Wren's pinned Trame (`1893ef8e`), so this log does not show a 0.23.0 parser failure.
A direct 0.23.0 tool build without a prepared engine reaches E5087 in Trame. Both extra builds with a prepared engine also failed.
Keep those runs separate from the original entries.
Only 0.21.0 passed all 30 builds. These releases do not meet the three-release requirement.

Record a build of adapted sources separately, even if it keeps the original Git revision.
Include the source diff and any change to a dependency pin. Repeated build modes and thread counts count as one release.
To start a new sequence, qualify an immutable release on all consumers with the normal policy, including links and tests.
Repeat the full check for each of the next two releases. Keep missing or skipped steps open.
