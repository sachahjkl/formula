# Backends and the compiler as a library

Status: **Decided on 2026-12-09 (the choices of the owner in a session on the target architecture), amended the same day (the lowering reads no machine fact, the register allocator is a library of the register machines, the two open questions decided). Step 3 is implemented (2026-12-10, "Step 3: the table as built").** It starts after step 4 of [one_ir.md](one_ir.md), the deletion of the AST backend, and before its step 6, WASM from the IR.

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
- `library/`, `src/` and `examples/` call no `x86_*` intrinsic; 5 test files call them. The kernel of modus calls them often; nobody has counted them yet.
- The loader reads the two tags at the end of a file name in any order (`file_name_matches_target`). `file_name_is_test` knows only `_test` and `_test_<os>`. `#+build` has no `&&`, so `library/devenv/lpf/transport/shm_other.fm`, with `#+build !linux && !windows`, never built, and the module failed on Modus with an unknown type (fixed on 2026-12-09).

## Decisions

### The `Machine` table

- **A backend is data and one selection.** `formula:backend` defines `Machine`: the architecture, the general, float and scratch registers, the mask of the registers that a call clobbers, the register of the context, the vector widths, the native vector operations of each lane type, the fixed operands of each `Ir_Op` and `Intrinsic_Kind`, the stack alignment, and the machine types of ELF and PE.
- **`Program` holds one `^Machine`**, chosen once from `--target` and `--cpu`.
- **The lowering reads no machine fact.** It emits generic operations: a vector operation of each lane type and each width of the source, a wide multiply, a block copy, a count of bits. Their IR types are the widths of the source (`Vector_256` with or without AVX2).
- **A legalization pass of each backend** runs on the IR that the lowering gives, before the shared passes (amended in step 3). It expands each operation that its machine lacks into the forms that the machine has: lane by lane, two halves of a wide vector, a loop for a block copy. The lane forms of [ir_vectors.md](ir_vectors.md) become the amd64 legalization. Reason: the interpreter of `#run` (step 5 of [one_ir.md](one_ir.md)) has no machine and runs the generic operations; WASM SIMD128 and arm64 NEON have other native sets than SSE2, and each would otherwise add branches to the lowering.
- **The release passes clean what the legalization writes**: SROA keeps the lanes of a lane form in registers, as it did when the lowering wrote that form. A pass that writes vector operations (the vectorizer, SLP) asks the table, so it writes only native operations. Refused: the legalization after the shared passes, the first form of this file. A lane form through a slot then keeps its slot, as no SROA runs after it, and step 3 must keep each byte of the output.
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

  Any other condition proves nothing. The error: "x86_cpuid needs a scope that only amd64 builds: put it under #if target.ARCH == .amd64".
- Reason: each amd64 build checks the rule at the call.
- Refused: **letting the arm64 build find the call**, where the intrinsic does not exist. Nobody builds for arm64, so the fault shows late.
- **The prefix stays `x86_`.** It names the family (i386 has `cpuid` too), which is a concept other than the architecture `amd64`.

### File names and build tags

- **The loader reads up to two tags at the end of a file name, and both must hold** (`file_name_matches_target`). `_linux_amd64.fm` builds only for Linux on amd64, and `_modus_amd64.fm` only for the kernel of modus on amd64. The first part that is not a known tag ends the scan.
- **The order is the system, then the architecture, with at most one of each**, as in Go and Odin. Any other pair is a loader error that names the file. Today `_amd64_linux.fm` builds, and `_linux_windows.fm` or `_amd64_arm64.fm` never builds, with no message.
- **A name joins its tags with AND only.** An OR goes in `#+build`, where a comma is OR and a space is AND: `#+build linux amd64, windows amd64`. When the code fits each system, `_amd64.fm` alone is enough.
- **`_other` and `_unix` are names, not tags.** Such a file carries its own `#+build` line, as `library/os/other.fm` does (`#+build !linux !windows`).
- **A test file takes the same tags**: `file_name_is_test` accepts `_test`, `_test_<os>`, `_test_<arch>` and `_test_<os>_<arch>`.
- **An unknown term in `#+build` is a loader error.** Today the loader reads it as a tag that never holds, so its clause is always false and the file silently never builds.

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

## Step 3: the table as built

### What the shared stages asked

Measured on 9fd2704 (2026-12-10). Each line is a read of a machine fact outside the amd64 selection (`src/codegen/ssa_emit.fm`, `x64_opcodes.fm`, `encoder.fm`, `abi.fm`):

| File | Procedure | Fact |
|---|---|---|
| `checker/expr.fm` | `eval_has_target_feature` | `cpu_x86_64_v3`, `cpu_x86_64_v4`, the names `sse` to `avx512cd`, `bulk-memory` for WASM |
| `checker/types.fm` | `resolve_type_node`, `#simd[auto]` | the vector width from `cpu_x86_64_v3` and `cpu_x86_64_v4` |
| `checker/workspace.fm` | the program of a workspace | copies the two flags |
| `ir/lower.fm` | `ir_type_from_checker` | `Vector_256` with `cpu_x86_64_v3`, `Vector_512` with `cpu_x86_64_v4` |
| `ir/lower_expr.fm` | `lower_expr_scalar`, binary `*` | the packed product: 16-bit lanes in 16 bytes, 32-bit lanes with `cpu_x86_64_v3` |
| `ir/lower_stmt.fm` | `lower_assign_combine`, `*=` | the same test |
| `ir/lower_vector.fm` | `lower_vector_unary`, `lower_vector_compare`, `lower_simd_builtin` | `vector_integer_operation_native` for subtract, equal and add |
| `ir/ir.fm` | `vector_integer_operation_native` | the packed operations of SSE2 for each lane width |
| `ir/vectorize.fm` | `lane_scalar_type`, `lane_vector_op`, `loops_vectorize` | byte lanes and the 32-bit product with `cpu_x86_64_v3`; the width from both flags |
| `ir/slp.fm` | `values_pair` | pairs of `f64` in 16 bytes, with no question |
| `ir/opt_pipeline.fm` | `optimize_release`, `opt_x86_64_v3_fuse` | FMA3 and BMI1 `andn` with `cpu_x86_64_v3` |
| `ir/x64_ra.fm` | `x64_allocate` | `Count_Ones` takes `rdx` without `cpu_x86_64_v3` (no `popcnt`) |
| `codegen/state.fm`, `parallel.fm`, `elf_obj.fm`, `coff_obj.fm`, `executable.fm`, `modus.fm`, `workspace_img.fm` | `Codegen` | carry the two flags to the selection |
| `driver/main.fm`, `build.fm`, `cache.fm`, `measure.fm`, `ir_dump.fm` | `--cpu`, the programs, the key of the cache | set, copy and hash the two flags; `formula ir` passed no flag to the passes |

### The table

`formula:backend` (`src/backend/machine.fm`) defines it:

```
Machine :: struct {
	architecture:      Architecture,                   // amd64, arm64, wasm64p32
	level:             u8,                             // read only by the backend of the architecture
	vector_bytes:      u32,                            // the widest vector register
	vector_operations: [3][VECTOR_OPERATION_COUNT]Lanes, // for 16, 32 and 64 bytes
	vectorizer_lanes:  Lanes,
	operations:        Operations,                     // Count_Ones, Fused_Multiply_Add, And_Not
	features:          string,                         // the names of `has_target_feature`
}
```

- **`vector_operations`** gives, for each width and each `Vector_Op`, the lane types for which one instruction computes a `Vector_Value`. The legalization and the vectorizer read it with `machine_vector_native`. It holds what the selection implements, not what the processor has: `pcmpeqq` exists from SSE4.1, but the amd64 selection has no 64-bit `Equal`, so the table has none.
- **`vector_bytes`** gives `#simd[auto]` its lanes, the vectorizer its width, and the lowering the widest vector that is an IR value (below, "The machine fact that stays in the lowering").
- **`vectorizer_lanes`** is the cost model of the vectorizer: amd64 takes byte lanes only from x86-64-v3, as the code before it did.
- **`operations`** names the scalar forms that the passes may write and the allocator must know: the fusion pass (`opt_operations_fuse`) writes `Fma` and `And_Not` only on a machine that has them, and the allocator keeps `rdx` free at `Count_Ones` on a machine without a count instruction, whose selection writes `rdx`.
- **`features`** holds the names that `has_target_feature` accepts, separated by spaces. The checker asks `machine_has_feature`; the names belong to the data of each architecture.
- **`level`** is the level of the instruction set in its architecture: amd64 1, 3 and 4 for x86-64, x86-64-v3 and x86-64-v4. Only the backend of the architecture reads it: the amd64 selection chooses the VEX forms with it.
- **One value for each target, chosen once.** The driver makes the `Machine` from `--cpu` (`amd64.machine_make`), the baseline under `--no-simd`, the machine of WASM under `--target wasm64p32`, and each `Program` points at it (`Program.machine`). A workspace takes the machine of its parent.
- **Not yet in the table**: the registers and their classes, the clobbers of a call, the fixed operands of `Ir_Op` and `Intrinsic_Kind`, the register of the context, the stack alignment and the machine types of ELF and PE. No shared stage reads them through a table yet: `x64_ra.fm` keeps its constants until step 4 makes it the allocator of each register machine, and the writers until step 5. Each enters the table with its first shared reader.

### The legalization

- **`backend.legalize` is the seam of the legalization**: one switch on `machine.architecture`. amd64 runs `amd64.legalize`; the other architectures have none yet.
- **It runs on each lowered procedure**: in `ssa_emit_procedure` before the release passes and the allocator, on each callee that the inliner lowers, and in `formula ir` before the passes. `formula ir` prints the IR before the legalization as the IR of the lowering.
- **`amd64.legalize` rewrites each `Vector_Value` that the table lacks** into its lane form (`backend.vector_lanes_expand`, shared by each backend): each operand into a slot of the vector size, the scalar operation of each lane, each lane into a result slot, then one `Vector_Load` in place of the operation. A product of lanes is a `Multiply` of the lane type. An equality gives a lane of all ones or zero: `0 - Convert(Equal)`, as the lane form of `simd_lanes_eq`.
- **What the lowering emits now**: `a * b` and `a *= b` on integer lanes are one `Vector_Value` `Multiply`, for each lane width; `simd_lanes_eq` on integer lanes is one `Equal`; `-v` on integer lanes is one `Subtract`. On amd64 the legalization expands the product of 8-bit and 64-bit lanes, the product of 32-bit lanes below x86-64-v3, and the equality of 64-bit lanes.
- **The lane forms that stay in the lowering** are constructs for which the IR has no vector operation, on any machine: a shift, an integer division with its check for each lane, a remainder, a saturating operator, a comparison other than `==` of sixteen byte lanes, an equality of float lanes, and a vector with no IR type. `&~` and `&~=` also stay lane forms: the lowering does not write them as `And_Not` yet, which is no machine fact either. They give the meaning of the construct; they are no machine fact.
- **The bytes**: the table holds the decisions that the lowering and the vectorizer made before, so the legalization expands exactly the operations that the lowering wrote as lane forms. The lane form of the legalization stores its operands as vectors, where the lowering of `a * b` lowered each operand into a slot: a program with such a product gets other bytes, with the same results and the same count of instructions in the release IR. `src/driver` and the programs of `benchmarks/` give the same bytes, in each mode and at each level of `--cpu`.
- **One fix changes bytes at x86-64-v3 and v4**: the lane forms of the lowering took a slot of 16 bytes for a vector of 32 or 64 bytes (`op=`, the result of a call), which overwrote the frame; each slot now has the size of its vector ([ir_vectors.md](ir_vectors.md), `tests/vector_legalization_wide.fm`).

### Measures (2026-12-10)

- **Bytes.** The compiler of master (`build/fm`) and the compiler of this step compile the same sources to the same bytes: `src/driver` in debug, in release, at x86-64-v3 in both modes, at x86-64-v4 and under `--no-simd`; each of the 32 programs of `benchmarks/` in release, at x86-64-v3, at x86-64-v4, in debug and under `--no-simd`. `--threads 1` and `--threads 16` give the same bytes.
- **Cost.** `perf stat -e instructions:u` of a `--threads 1` build of `src/driver`, the least of 5 runs, both compilers built by the same compiler from their sources: debug 4,114.3 M to 4,115.6 M instructions (+0.033%), release 19,234.2 M to 19,238.2 M (+0.021%). The first form of the legalization walked each instruction of each block: +0.24% in debug. A search of the byte of `Vector_Value` in the operations of the procedure (`strings.index_byte`) finds the candidates, so a procedure with no vector operation costs no walk of its blocks.

### The machine fact that stays in the lowering

- **`ir_type_from_checker` reads `machine.vector_bytes`**: a `#simd` of 32 or 64 bytes is a `Vector_256` or `Vector_512` value only when the machine has registers of that width; otherwise it is memory, with the lane forms of [ir_vectors.md](ir_vectors.md), "Vectors with no IR type".
- Reason: the decision above (the widths of the source as IR types) needs a legalization of a wide vector on a narrower machine: two halves, or the value in memory. Either changes the code of each 32-byte vector at baseline, and step 3 keeps each byte. That legalization is a step of its own, with a measure of the two forms.
- Until then, the IR that `#run` will interpret (step 5 of [one_ir.md](one_ir.md)) has the vector types of the machine of the build.

### The modules

- **`formula:backend`** (`src/backend/`): `Machine` and its queries, the seam of the legalization, and the lane forms. **`formula:backend/amd64`**: the three levels (`amd64.Level`, which the driver chooses from `--cpu`) and `legalize`. **`formula:backend/wasm`**: the machine of `wasm64p32`, for `has_target_feature` and `#simd[auto]`.
- **`checker` and `ir` import `formula:backend`**: `Program` holds the `^Machine`, and the table speaks the words of the IR (`Vector_Op`, `Ir_Type`). The imports `checker` → `backend` → `ir` → `checker` form a cycle, which the language and the seed accept. The boundary of the enforcement stays: only the seam (`backend`, `codegen`) and the driver import `formula:backend/*`.

### Enforcement in step 3

- **`backend_boundary_check`** in `formulatool check`, its first part:
  - no file of `src/` outside `src/backend/amd64/` names `cpu_x86_64`;
  - no file of `src/checker/`, `src/ir/` and `src/backend/` (outside its architecture folders) names an x86 instruction fact in its code, its strings or its comments: a word that starts with `sse` or `avx`, `fma3`, `bmi1`, `bmi2`, `f16c`, `popcnt`, `lzcnt`, `tzcnt`, `andn`, a level `x86-64-v3` or `x86_64_v4`, or the mnemonic of an SSE or AVX instruction (`pmullw`, `pcmpeqb`, `movmskps`, `minsd` and their families, with the `v` of the VEX form). A word ends at `_`, so `has_avx2` holds `avx2`.
- **`src/codegen/` is the amd64 backend of this step**, with the writers: the selection, the encoder, the opcodes and the classification of the calling conventions. Steps 4 and 5 split it, and the check then covers the shared parts.
- **The x86 facts that step 3 leaves**, for step 6 and its register names: `ir_type_is_xmm` names a register class; `opt_addresses_fold` folds the addresses of x86 (`[base + index * scale + displacement]`, `IR_MAX_DISP`); an atomic load is a volatile `Load`, as x86 loads are acquire loads (`lower_expr.fm`); the comments of `Intrinsic_Kind` name its registers.

## Steps

Each step is one commit, with the tests of both modes and the fixed points. Steps 3 to 5 change no byte of the x86-64 output: the same `stage3`, the same fixed points, the same test binaries. Compile time stays within the noise of [speed_budget.md](speed_budget.md).

**Order with the other work** (the owner, 2026-12-09): steps 2 to 4 come right after the tests as code ([tests_as_code.md](tests_as_code.md)) and before the round of performance. Most release optimizations that the IR path lost land in a stage that exists only after step 4: the magic division in the amd64 legalization, `lea`, the fusion of `test` and the load folded into a compare in the amd64 selection. Each then lands once, in its final place. Steps 5 to 7 come after that round.

1. This file, its line in the index, and the roadmap entries.
2. The scope rule of `x86_*` intrinsics and `#asm`, with `tests/error_x86_scope.fm`. Guard the 5 test files; count and guard the calls of modus. The rules of file names: the order of the tags, the tags of test files, and the error on an unknown `#+build` term. Changelog: Changed.
3. `Machine` in `src/backend/`, the path of `formula:backend`, with the amd64 data. The lowering emits the generic operations, and the amd64 legalization takes the lane forms and the native-form tests out of it; the vectorizer, the checker and the allocator ask the table. No read of `cpu_x86_64_*` and no SSE2 test stays outside the table and the amd64 backend. This step changes the IR of the lowering but no byte of the amd64 output. Done on 2026-12-10 ("Step 3: the table as built"): `src/driver` and the programs of `benchmarks/` give the same bytes; the vector width stays a fact of the lowering.
4. The modules: the shared allocator and stack slots in `src/backend/`; the selection of `ssa_emit.fm`, `x64_opcodes.fm` and the emit helpers of `state.fm` in `src/backend/amd64/`; the encoder and `asm.fm` in `std:arch/amd64`. Decide in this step, from the import graph, where the rest of `src/codegen` goes (`parallel.fm`, RTTI, workspace images).
5. The writers: neutral patch kinds, and `std:binary/*` replaces `elf_obj.fm`, `pe.fm`, `coff_obj.fm` and `modus.fm` (the roadmap entry "One writer for each output format").
6. `--target <os>-<arch>`, the arm64 `Machine`, the AAPCS64 descriptor, the stub, the reach test and `backend_boundary_check`. The release archives, the `platform:` of their signatures, `formula upgrade` and the download links of the site take the same names (`formula-<version>-linux-amd64.tar.gz`, `formula-<version>-windows-amd64.zip`); the archive of Linux stays a `.tar.gz` (the owner, 2026-12-09). Changelog: Changed (the values of `--target` and the names of the archives) and Added.
7. The `formula:` collection: the driver maps it to `src/`, the release ships `src/`, `formula upgrade` replaces it, and the docs site lists it. Changelog: Added.

Step 6 of [one_ir.md](one_ir.md) writes `formula:backend/wasm` against `Machine`: its legalization (vectors of 16 bytes, the native operations of SIMD128), its selection, and no register allocation.
