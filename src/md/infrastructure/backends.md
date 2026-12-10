# Backends and the compiler as a library

Status: **Decided on 2026-12-09 (the choices of the owner in a session on the target architecture), amended the same day (the lowering reads no machine fact, the register allocator is a library of the register machines, the two open questions decided). Step 2 implemented on 2026-12-09: the amd64 scope of x86 code and the rules of file names; modus waits for the renames of its files ("The command line and the x86 code of modus"). Steps 3 to 7 not implemented.** It starts after step 4 of [one_ir.md](one_ir.md), the deletion of the AST backend, and before its step 6, WASM from the IR.

## Purpose

- **The machine is in one place.** A `Machine` table, and the legalization and the selection of each backend, know the instruction set. The lowering emits generic operations and reads no machine fact. The passes that must know the machine, the register allocation, the stack slots and the writers read the table and name no instruction.
- **An arm64 stub keeps it so.** An arm64 build runs each shared stage for real and stops at the selection with `Not_Implemented`. A shared stage that depends on x86 fails that build.
- **The compiler is a library.** Its modules form a collection that other programs import. The name of the collection and its documentation state that it changes with each release.

## Today

Measured on the merge of the fallback branches (`fb-merge`, 2026-12-09):

- `src/ir` names x86 outside its `x64_*` files: `vectorize.fm` (20 occurrences), `ir.fm` (9), `doc.fm` (6), `opt_pipeline.fm` (4) and the `lower*` files (11).
- The lowering asks whether SSE2 has one instruction for a vector operation (the `Vector_Op` query of `ir.fm`). `ir_type_from_checker` reads `cpu_x86_64_v3` and `cpu_x86_64_v4`; 15 files read these flags, the checker included.
- `Intrinsic_Kind` names fixed registers (`rdtsc`: `edx:eax`). `x64_allocate` keeps `rax` and `rcx` for itself, and knows the fixed operands of `div` and of the shifts.
- The writers name x86 relocations and machine types: `elf_obj.fm` (22), `coff_obj.fm` (6), `state.fm` (6), `pe.fm` and `encoder.fm`.
- `base:target` knows `arm64`, and the loader accepts `#+build arm64`. The driver sets `target_arch = "amd64"` in 3 places.
- Before step 2 (counted on 2026-12-09 on master): `src/`, `tools/`, `examples/` and `benchmarks/` called no `x86_*` intrinsic and declared no `#asm` procedure. `library/` declared one `#asm` procedure (`threads/fiber/fiber.fm`). `tests/` held 54 calls in 7 files and 85 `#asm` procedures in 9 files, 15 files in all. Modus held 7 calls (all `x86_cpuid`) and 34 `#asm` procedures; its name proved the scope of 1 call and 26 procedures (`modulus/instructions_amd64.fm`).
- Before step 2, the loader read the two tags at the end of a file name in any order (`file_name_matches_target`), `file_name_is_test` knew only `_test` and `_test_<os>`, and an unknown term of `#+build` was a tag that never holds. `#+build` has no `&&`, so `library/devenv/lpf/transport/shm_other.fm`, with `#+build !linux && !windows`, never built, and the module failed on Modus with an unknown type (fixed on 2026-12-09).

## Decisions

### The `Machine` table

- **A backend is data and one selection.** `formula:backend` defines `Machine`: the architecture, the general, float and scratch registers, the mask of the registers that a call clobbers, the register of the context, the vector widths, the native vector operations of each lane type, the fixed operands of each `Ir_Op` and `Intrinsic_Kind`, the stack alignment, and the machine types of ELF and PE.
- **`Program` holds one `^Machine`**, chosen once from `--target` and `--cpu`.
- **The lowering reads no machine fact.** It emits generic operations: a vector operation of each lane type and each width of the source, a wide multiply, a block copy, a count of bits. Their IR types are the widths of the source (`Vector_256` with or without AVX2).
- **A legalization pass of each backend** runs after the shared passes. It expands each operation that its machine lacks into the forms that the machine has: lane by lane, two halves of a wide vector, a loop for a block copy. The lane forms of [ir_vectors.md](ir_vectors.md) become the amd64 legalization. Reason: the interpreter of `#run` (step 5 of [one_ir.md](one_ir.md)) has no machine and runs the generic operations; WASM SIMD128 and arm64 NEON have other native sets than SSE2, and each would otherwise add branches to the lowering.
- **The table has these readers**: the legalization pass, the cost model of the vectorizer (a release pass that must know which widths and operations are native), the checker for `has_target_feature`, the register allocator and the selection. "Has SSE2 one instruction" becomes `machine.native_vector`. `cpu_x86_64_v3` and `cpu_x86_64_v4` become `machine.vector_bytes` and the features that `has_target_feature` reads.
- **The seam is one switch on the architecture for each procedure**: `switch machine.architecture { case .amd64: amd64.emit(...) case .arm64: arm64.emit(...) case .wasm64p32: wasm.emit(...) }`. Each case runs its legalization, then, for a register machine, the register allocator, then its selection.
- Refused: **the lowering asks the table** (the first form of this file). The IR that `#run` and the shared passes see would then differ for each machine, and each native set would branch the lowering.
- Refused: **an interface of procedure pointers.** With one implementation, its shape copies x86: two operands, fixed registers, flags. The first real port rewrites it. The call through a pointer gives nothing that the switch does not give.
- Refused: **waiting for a second backend before the table.** Meanwhile the x86 facts keep spreading into the shared stages. The arm64 stub is the second user that checks the table.

### What is shared and what belongs to an architecture

- **A library of `formula:backend` for the register machines**: the liveness, the stack slots (`x64_slots.fm` becomes `stack_slots.fm`) and the linear scan (`x64_ra.fm` becomes `register_allocate.fm`). The amd64 and arm64 backends call it; it is no stage that each backend passes through. WASM is a stack machine: it allocates no register, and its locals are the locals of WASM.
- **Shared by each backend**: the patches with neutral kinds (`Pc_Relative_32`, not `Proc_Rip32`), and the helpers of legalization (the lane forms of a vector operation).
- **For each architecture**, in `formula:backend/amd64`, `formula:backend/arm64` and `formula:backend/wasm`: the legalization, the selection and the data of its `Machine`.
- Refused: **the linear scan as a shared stage of the pipeline.** It would give WASM registers that it does not have, and the shape of the seam would follow two register machines.
- **The encoders** are library code with no knowledge of the compiler: `std:arch/amd64`, then `std:arch/arm64`. `asm.fm`, the assembler of `#asm` procedures, goes with the amd64 encoder.
- **The writers** (`std:binary/*`) take the machine type from the table and map the neutral patch kinds through the relocations of the architecture.

### x86 intrinsics need a scope that only amd64 builds

- **Two sets of intrinsics.** The portable ones (the cycle counter, pause, fence, the atomics) exist on each machine. Only their x86 encoding has fixed registers, and those go into `Machine.fixed_operands`. They need no guard. The `x86_*` intrinsics (`cpuid`, `rep_movsb`, `div`, the control, debug and model-specific registers, port I/O, `lidt`, `ltr` and the others) and the `#asm` procedures (x86 syntax) need an amd64 scope.
- **The checker proves the scope from the syntax alone.** These places prove it:
  - a file whose name has the architecture tag `amd64` (`_amd64.fm`, `_linux_amd64.fm`, `_modus_amd64.fm`);
  - a file whose `#+build` line has a term `amd64`, not negated, in each of its clauses;
  - the true branch of `#if target.ARCH == .amd64`, alone or as a term of `&&`;
  - the else branch of `#if target.ARCH != .amd64`.

  Any other condition proves nothing. The error: "x86_cpuid needs a scope that only amd64 builds: put it under #if target.ARCH == .amd64"; for a declaration, "the #asm procedure name needs a scope that only amd64 builds: ...".
- Reason: each amd64 build checks the rule at the call.
- **The `x86_*` intrinsics** (`intrinsic_lookup`, `src/checker/expr.fm`): `x86_cpuid`, `x86_rdrand`, `x86_rdseed`, `x86_xgetbv`, `x86_xsetbv`, `x86_rep_movsb`, `x86_div`, `x86_in_8`, `x86_in_16`, `x86_in_32`, `x86_out_8`, `x86_out_16`, `x86_out_32`, `x86_rdmsr`, `x86_wrmsr`, `x86_read_cr`, `x86_write_cr`, `x86_read_dr`, `x86_write_dr`, `x86_cli`, `x86_sti`, `x86_stac`, `x86_clac`, `x86_invlpg`, `x86_clflush`, `x86_lidt`, `x86_ltr`, `x86_gs_load`: 28. The portable ones: `read_cycle_counter`, `cpu_relax`, `atomic_thread_fence`, `atomic_signal_fence` and the other `atomic_*` operations.
- **The checker checks the call and the declaration.** The call: the check of the arguments of each `x86_*` intrinsic, so a constant that names the intrinsic is checked where it is called. The declaration: the check of an `#asm` procedure (`check_single_proc_body`). A body that the checker does not check (an unreachable procedure in a build that checks on demand) gives no error, as it gives no other error.
- **`target` is the import of `base:target`.** The checker resolves the name before `.ARCH`: a module of the user named `target` proves nothing (`tests/data/fake_target`). The operands keep their order, so `.amd64 == target.ARCH` proves nothing; the form `a #if c else b` of an expression and an `if` of the run time prove nothing.
- **A file named on the command line** builds whatever its tags say (`tests/explicit_file_windows.fm`), but its tags still prove the scope: they state where the file belongs, and a build of it for another architecture is the choice of its user. A test file of `tests/` takes `#+build amd64`, not the suffix: the runner of tests reads the `#+build` lines of a test file and not its name, so the line also keeps the test off another architecture. A file of a module folder takes the suffix (`library/threads/fiber/fiber_amd64.fm`).
- **The text that `#insert` writes stands where its directive stands.** It proves its scope by the tags of its file, by its own `#if`, or by the `#if` around the directive. Its text has no place in the file, so the generated file keeps the place of the directive (`Source_File.insert_file`, `insert_token`), and the proof goes on from there: a declaration that a top-level `#insert` writes under `#if target.ARCH == .amd64` is in scope.
- **The proof costs nothing where there is no x86 code** (`src/checker/architecture_scope.fm`). The body checker counts the statement `#if` whose checked branch builds only for amd64 (`amd64_scope_depth`). Only a call or an `#asm` declaration outside such a branch reads the tags of its file, then walks the declarations of its file by their spans and the statements of its declaration: that walk finds the `#if` around a declaration, and the `#if` around a procedure literal, which the checker checks apart from the body around it. Measured on `src/driver` with `--threads 1`: +0.003% instructions in debug, +0.001% in release.
- Refused: **letting the arm64 build find the call**, where the intrinsic does not exist. Nobody builds for arm64, so the fault shows late.
- **The prefix stays `x86_`.** It names the family (i386 has `cpuid` too), which is a concept other than the architecture `amd64`.

### File names and build tags

- **The loader reads up to two tags at the end of a file name, and both must hold** (`std:lang/build_tags`, `name_tags`). `_linux_amd64.fm` builds only for Linux on amd64, and `_modus_amd64.fm` only for the kernel of modus on amd64. The first part that is not a known tag ends the scan.
- **The order is the system, then the architecture, with at most one of each**, as in Go and Odin. Any other pair is a loader error that names the file. Before step 2, `_amd64_linux.fm` built, and `_linux_windows.fm` or `_amd64_arm64.fm` never built, with no message.
- **A name joins its tags with AND only.** An OR goes in `#+build`, where a comma is OR and a space is AND: `#+build linux amd64, windows amd64`. When the code fits each system, `_amd64.fm` alone is enough.
- **`_other` and `_unix` are names, not tags.** Such a file carries its own `#+build` line, as `library/os/other.fm` does (`#+build !linux !windows`).
- **A test file takes the same tags**: `file_name_is_test` accepts `_test`, `_test_<os>`, `_test_<arch>` and `_test_<os>_<arch>`.
- **An unknown term in `#+build` is a loader error.** Before step 2, the loader read it as a tag that never holds, so its clause was always false and the file silently never built.
- **The tags are the systems and the architectures of `base:target`, in lower case**, in one table (`build_tags.tag_kind`) for the names and the `#+build` lines: `windows`, `darwin`, `linux`, `essence`, `freebsd`, `openbsd`, `netbsd`, `haiku`, `wasi`, `js`, `orca`, `freestanding`, `modus`; `amd64`, `i386`, `arm32`, `arm64`, `wasm32`, `wasm64p32`, `riscv64`. `wasm` and `wasm64`, which `base:target` never had, are no tags any more; no file used them.
- **A fault of a name is an error at the file, with no line**: `dir/a_amd64_linux.fm: error: the system tag comes before the architecture tag: name the file a_linux_amd64.fm`, and "a file name has at most one system tag" or "... one architecture tag" for the other pairs. The loader reports each fault of the names of a folder, then stops. It checks the name of a file named on the command line too. Its annotation in a test stands on any line of that file, with no column ([tests_as_code.md](tests_as_code.md), "Error annotations"). The language provider gets it as a diagnostic at the start of the document, with the path in its message, as each error with no file (`tests/lpf_provider_test.fm`).
- **An unknown term is an error at the term**: `a.fm:1:15: error: the #+build term amd46 names no system and no architecture of base:target`, with the term underlined. The loader checks the `#+build` lines of each file that it reads, also a file that another line excludes and a file named on the command line, whose lines it does not apply. Its annotation stands on the `#module` line with `, line: -1`: the lexer skips a `#+build` line, comment included.
- **One rule, one copy: `std:lang/build_tags`.** The loader, the runner of tests and `formulatool modus_tests` read the tags with it. A tool that picks the files of a module picks the ones that the compiler loads: `modus_tests` collects the `@(test)` procedures of the test files whose name tags and `#+build` lines hold for its runs (`build_tags.name_is_test`, `tests/modus_collect_test_procs.fm`), and its staging omits the same test files.
- **No file of this repository or of modus had a name that the new rules refuse**, and none was a test file by `_test_unix` or `_test_other` (checked on 2026-12-09 over 2,830 files).

### The arm64 stub

- **`formula:backend/arm64` has a complete `Machine`**: x0 to x28, v0 to v31, and x8 for the address of an indirect result. Its `emit` returns `.Not_Implemented`. The driver prints "arm64: instruction selection is not implemented" and exits with a code of its own.
- **`src/checker/abi*.fm` gets an AAPCS64 descriptor** ([calling_conventions.md](../features/calling_conventions.md)). If the form of the descriptor cannot state homogeneous float aggregates or the x8 rule, the form grows now: the stub exists to find such gaps.
- **`--impure` on a host that is not amd64** returns `Not_Implemented` too.
- **The real arm64 backend** stays in the `## Maybe` section of the roadmap until the owner decides it.

### Enforcement

- **The module graph.** `formula:checker` and `formula:ir` never import `formula:backend/*`; only the seam does. A module cannot name a symbol of a module that it does not import, so the compiler enforces the boundary.
- **The arm64 reach test**, in `formulatool test`: each `tests/*.fm` and `src/driver` builds with `--target linux-arm64`, in debug and release. Each build:
  - checks, lowers, optimizes, legalizes and allocates each procedure;
  - passes a verifier of the allocation: each register in its class, each fixed operand honored;
  - stops only with the exit code of `Not_Implemented`;
  - gives the same result with `--threads 1` and `--threads 16`, up to the seam.
- **`backend_boundary_check`**, in `formulatool check`: x86 register names, `cpu_x86_64`, `SSE` and `AVX` in the comments and names of the shared files, the lowering included. It covers what the module graph does not see.
- **The arm64 stub is the guard, WASM is the proof.** The stub keeps the shared stages free of x86 at each build; step 6 of [one_ir.md](one_ir.md), the first real second backend, checks that the seam and the table fit a machine with no registers. Each fact that WASM needs and the table lacks grows the table in that step.

### Collections and names

| Collection | Contents | Contract |
|---|---|---|
| `std:` | Formats and encoders that each tool needs: `std:lang/*`, `std:arch/*`, `std:binary/*` | The rules of the library (`Allocator` parameters, `stdlib_api_check`). Stable after 1.0. |
| `formula:` | The compiler: `formula:checker`, `formula:ir`, `formula:backend` and its architectures | Changes with each release. Arenas allowed: they are the memory model of the compiler ([compiler_architecture.md](compiler_architecture.md)). |
| `base:compiler` | The workspaces and messages of build programs | Stable. Built on `formula:`. |

```
std:lang/lexer  std:lang/parser                                     front end
std:arch/amd64  std:arch/arm64                                      encoders, assemblers
std:binary/elf  std:binary/pe  std:binary/coff  std:binary/modus    writers

formula:checker                                                     the checker
formula:ir                                                          lowering, passes, #run interpreter
formula:backend                                                     Machine, register allocation, stack slots, the seam
formula:backend/amd64  formula:backend/arm64  formula:backend/wasm  selection and Machine data

base:compiler                                                       workspaces, messages
```

- **`formula:` maps to `src/`**, as `std:` maps to `library/`. No file moves, the imports inside the compiler stay relative, and the seed does not change. The release archive ships `src/` next to `library/`, and `formula upgrade` replaces both.
- **`src/driver` stays private**: the command line and its globals (`g_release_mode` and the others) are no API.
- **The dependencies go one way**: `std:` ← `formula:` ← `src/driver`. `std:` never imports `formula:`.
- **The docs site lists `formula:`**, with its contract on each page.
- Refused: **the compiler in `std:`.** The compiler passes `^memory.Arena` with marks and resets in its hot paths. `stdlib_api_check` forbids that in `std:`, and an `Allocator` adds an indirect call to each allocation. After 1.0, `std:` is stable; the compiler cannot promise that.
- Refused: **`compiler:`**, because `base:compiler` already names the stable workspace API: one word would name two things. **`internal:`**: it states the risk, not the content. **An import restriction** (the `internal/` of Go): it blocks the outside programs that the collection exists for.
- Refused: **`target` for the backends**: `base:target` means the target of the build, and `Target_OS` means the system in `src/codegen`. **`x64`**: the language says `amd64` (`target.Arch.amd64`, `#+build amd64`, `_amd64.fm`), and a third name for one concept is noise.
- Refused: **moving the compiler into `library/formula/`**: one tree of reusable code, but the seed and each import path change for the same result.

### The command line and the x86 code of modus

- **`--target <os>-<arch>`** names the whole target: `linux-amd64`, `windows-amd64`, `linux-arm64`, as `-target:linux_arm64` of Odin. `--target <os>` alone keeps the architecture of the host, or the only architecture of that system (`modus` is `modus-amd64`). `--cpu` stays apart.
- Reason: `--target wasm64p32` today already names an architecture, not a system. One value for the whole target makes it regular; two flags would leave that value an exception.
- Refused: **`--arch` next to `--target <os>`.** It keeps the meaning of `--target` of today, but the value `wasm64p32` stays an architecture in the flag of the system.
- **The kernel files of modus that call `x86_*` take the suffix `_amd64.fm`.** They are x86 by nature, the rule of the project already puts platform code in files with a system suffix, and the scope check of the checker stays trivial.
- Refused: **the translator wraps each call in an `#if`.** The guards would spread through files that only amd64 builds anyway.
- **What the rule refuses in modus** (counted on 2026-12-09 with the rule, on the source that `MODUS_SOURCE` names): 6 calls and 8 `#asm` procedures in 6 files. The owner renames them in modus before `modus_tests` passes: a file that is x86 as a whole takes the suffix; a file whose rest is portable gives its x86 procedures to a new `_amd64.fm` file of its module. No exemption: a file of modus is no more amd64 than a file of this repository.

  | File | Refused | Seen by |
  |---|---|---|
  | `library/modus/instruction_sets/instruction_sets.fm` | 2 `#asm` (`processor_identification_read`, `extended_control_register_read`) | package 10 of `modus_tests` |
  | `boot/trust.fm` | 2 `#asm` (`serial_port_write_in_registers`, `serial_port_read_in_registers`) | the build of `boot` in `modus_tests` |
  | `library/driver/bootscreen/bootscreen.fm` | 2 `x86_cpuid` (`processor_name`) | the build of `boot` in `modus_tests` |
  | `library/modus/random/entropy.fm` | 2 `#asm` (`processor_seed_value`, `processor_random_value`), 3 `x86_cpuid` (`processor_features`) | a build that imports `modus:random` |
  | `modules/system/compositor/main.fm` | 1 `x86_cpuid` | a build of the compositor |
  | `modules/demonstrations/fault_ring/main.fm` | 2 `#asm` (`divide_in_registers`, `interrupts_off`) | a build of the demonstration |

  A test file can take the suffix too (`instruction_sets_test_amd64.fm`): `modus_tests` collects the test files that the compiler loads.

## Steps

Each step is one commit, with the tests of both modes and the fixed points. Steps 3 to 5 change no byte of the x86-64 output: the same `stage3`, the same fixed points, the same test binaries. Compile time stays within the noise of [speed_budget.md](speed_budget.md).

**Order with the other work** (the owner, 2026-12-09): steps 2 to 4 come right after the tests as code ([tests_as_code.md](tests_as_code.md)) and before the round of performance. Most release optimizations that the IR path lost land in a stage that exists only after step 4: the magic division in the amd64 legalization, `lea`, the fusion of `test` and the load folded into a compare in the amd64 selection. Each then lands once, in its final place. Steps 5 to 7 come after that round.

1. This file, its line in the index, and the roadmap entries.
2. The scope rule of `x86_*` intrinsics and `#asm`, with `tests/error_x86_scope.fm`. Guard the 5 test files; count and guard the calls of modus. The rules of file names: the order of the tags, the tags of test files, and the error on an unknown `#+build` term. Changelog: Changed. **Done on 2026-12-09** in this repository: `#+build amd64` on 10 test files that are x86 as a whole, `#if target.ARCH == .amd64` in 5 portable ones, and `fiber_swap_context` in `library/threads/fiber/fiber_amd64.fm`; the tests `error_x86_scope`, `error_file_name_tags`, `error_build_term`, `error_build_term_import`, `file_name_tags`, `stdlib_build_tags` and `modus_collect_test_procs`; `formula docs` says the scope of each `x86_*` intrinsic. The amd64 output keeps its bytes. Modus waits for the renames of its 6 files ("The command line and the x86 code of modus").
3. `Machine` in `src/backend/`, the path of `formula:backend`, with the amd64 data. The lowering emits the generic operations, and the amd64 legalization takes the lane forms and the native-form tests out of it; the vectorizer, the checker and the allocator ask the table. No read of `cpu_x86_64_*` and no SSE2 test stays outside the table and the amd64 backend. This step changes the IR of the lowering but no byte of the amd64 output.
4. The modules: the shared allocator and stack slots in `src/backend/`; the selection of `ssa_emit.fm`, `x64_opcodes.fm` and the emit helpers of `state.fm` in `src/backend/amd64/`; the encoder and `asm.fm` in `std:arch/amd64`. Decide in this step, from the import graph, where the rest of `src/codegen` goes (`parallel.fm`, RTTI, workspace images).
5. The writers: neutral patch kinds, and `std:binary/*` replaces `elf_obj.fm`, `pe.fm`, `coff_obj.fm` and `modus.fm` (the roadmap entry "One writer for each output format").
6. `--target <os>-<arch>`, the arm64 `Machine`, the AAPCS64 descriptor, the stub, the reach test and `backend_boundary_check`. The release archives, the `platform:` of their signatures, `formula upgrade` and the download links of the site take the same names (`formula-<version>-linux-amd64.tar.gz`, `formula-<version>-windows-amd64.zip`); the archive of Linux stays a `.tar.gz` (the owner, 2026-12-09). Changelog: Changed (the values of `--target` and the names of the archives) and Added.
7. The `formula:` collection: the driver maps it to `src/`, the release ships `src/`, `formula upgrade` replaces it, and the docs site lists it. Changelog: Added.

Step 6 of [one_ir.md](one_ir.md) writes `formula:backend/wasm` against `Machine`: its legalization (vectors of 16 bytes, the native operations of SIMD128), its selection, and no register allocation.
