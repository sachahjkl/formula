# One IR: one lowering, every consumer reads the IR

Status: **Decided by the owner on 2026-12-09, not implemented.** This file gives the target architecture of the self-hosted compiler (`src/`), the gap with the code of today, and the plan that closes the gap. [compiler_architecture.md](compiler_architecture.md) already states the rule ("One pipeline and one IR", and "A second backend for debug" in "Refused forms"). The self-hosted compiler does not follow it yet.

## Purpose

- **One place gives the semantics of the language**: the lowering from the typed AST to the SSA IR. Each construct of the language (`switch` with patterns, the ternary, `defer`, `using`, `or_return`, closures) is written once, there.
- **Debug, release, `#run` and each target read the same IR.** A difference between two of them comes from a pass or from an instruction selector, never from a second reading of the source.
- **A new construct costs one change**, in the lowering. Today the ternary `Expr_Ternary` appears at 35 places in 17 files.

## The gap today

| Path | Implementation today | Size (lines) |
|---|---|---|
| Debug x64 | Only the AST backend: `codegen/ast_expr.fm`, `ast_stmt.fm`, `ast_call.fm`, `ast_proc.fm` | ~15,200 |
| AST passes | `codegen/optimize.fm`, `sroa.fm`, `regalloc.fm`, `float_opt.fm`, `simd_opt.fm`: folding, SROA, register allocation and SSE paths on the AST | ~8,600 |
| Release x64 | The IR (`ir/lower*.fm`, the passes, `ir/x64_ra.fm`, `codegen/ssa_emit.fm`), with a **silent fallback to the AST backend for each procedure** (`codegen/ast_proc.fm:163` and `:488`) | ~17,000 |
| `#run` | A tree-walking interpreter of the AST (`checker/comptime.fm`) | ~8,200 |
| WASM | A second AST backend (`codegen/wasm_call.fm`, `wasm_emit.fm`, `wasm_expr.fm`, `wasm_stmt.fm`) | ~7,100 |

The release fallback happens when:

- `ir.lower_procedure` fails: 131 `failed = true` points in `ir/lower.fm`, `ir/lower_expr.fm` and `ir/lower_stmt.fm`;
- `ssa_is_standard_abi` or `ssa_check_abi_eligibility` refuses the calling convention, or the return is not a plain `.Return`;
- `ir.x64_allocate` fails;
- `--no-simd` is set: then each procedure takes the AST backend.

`Codegen.ssa_proc_count` and `Codegen.ast_proc_count` (`codegen/state.fm:251`) count the two paths, but no command prints them. Nobody knows the share of release code that the IR compiles.

The language has four readings of its semantics: AST x64, IR x64, AST interpreter and AST WASM. The differential fuzzer (`debug == release == #run`, [fuzzing.md](fuzzing.md)) finds a divergence after the fact. It does not prevent one.

## The target

```mermaid
flowchart TD
    SRC["Source files .fm<br/><i>[]u8</i>"]

    SRC -->|"[]u8"| LEX["Lexer"]
    LEX -->|"[]Token"| PAR["Parser"]
    PAR -->|"Ast<br/>(syntax nodes, no types)"| CHK["Checker<br/>names, types, polymorphism,<br/>patterns, completeness"]
    CHK -->|"Program<br/>(typed AST + symbol table)"| LOW["Lowering AST → IR<br/>Braun SSA, one pass<br/>★ only place that knows the semantics"]

    CHK -.->|"#run: procedure to evaluate"| LOW
    LOW -->|"Ir_Function<br/>(SSA, typed operations)"| IR[("SSA IR<br/>no switch, pattern,<br/>ternary, defer, using")]

    IR -->|"Ir_Function"| INTERP["IR interpreter<br/>(#run)"]
    INTERP -.->|"Ct_Value<br/>(constants)"| CHK

    IR -->|"Ir_Function"| PASSES["Release passes<br/>inline, SROA, GVN, LICM,<br/>if-conversion, vectorisation"]
    PASSES -->|"optimised Ir_Function"| SEL
    IR -->|"Ir_Function<br/>(debug: no pass)"| SEL

    SEL["x64 selection<br/>+ linear scan<br/>(debug: first free register<br/>release: weights, hints, splits)"]
    SEL -->|"Byte_Buffer<br/>(bytes + relocations)"| OBJ

    IR -->|"Ir_Function"| WASM["WASM selection<br/>(stackifier)"]
    WASM -->|"Byte_Buffer<br/>(bytes + relocations)"| OBJ

    OBJ["Container writers<br/>ELF · PE32+ · COFF · Modus · EFI · .wasm"]
    OBJ -->|"[]u8"| OUT["Executable / object"]
```

### The contracts between the stages

| Stage | Input | Output | It does not know |
|---|---|---|---|
| Lexer (`std:lang/lexer`) | `[]u8` | `[]Token` | the grammar |
| Parser (`std:lang/parser`) | `[]Token` | `Ast` | the types |
| Checker (`src/checker`) | `Ast` | `Program`: typed AST and symbols | the target machine |
| Lowering (`src/ir/lower*.fm`) | `Program` and one symbol | `Ir_Function` | the target machine |
| IR interpreter | `Ir_Function` and arguments | `Ct_Value` | the syntax of the language |
| Release passes (`src/ir/opt_*.fm`) | `Ir_Function` | `Ir_Function` | the syntax of the language |
| x64 and WASM selection | `Ir_Function` | `Byte_Buffer` and patches | the syntax of the language |
| Container writers (`elf_obj`, `coff_obj`, `pe`, `modus`, `.wasm`) | code buffers and symbols | `[]u8` | the instructions |

The names are the types of today: `Token` (`library/lang/lexer/lexer.fm`), `Ast` (`library/lang/parser/parser.fm`), `Program` and `Ct_Value` (`src/checker/program.fm`), `Ir_Function` (`src/ir/ir.fm`), `Byte_Buffer` (`Codegen.code`, `src/codegen/state.fm`).

## Decisions

- **The lowering is the only reader of the typed AST after the checker.** A pass, a selector or the interpreter that reads an AST node kind is a fault.
- **No fallback.** If the lowering or the selection cannot handle a procedure, the compile fails with an internal error that names the procedure and the construct. A silent second path is what this design removes.
- **Debug is the release pipeline with no pass.** The two modes differ only in the passes and in the quality of the linear scan, as [compiler_architecture.md](compiler_architecture.md), "The two modes", says.
- **`--no-simd` is a flag of the passes and of the selection.** It forbids vector instructions. It does not choose a backend.
- **Each calling convention goes through the IR**: SysV, Win64, the stack ABI, the indirect return, the entry procedure and the Modus exports ([../features/calling_conventions.md](../features/calling_conventions.md)). `Abi_Descriptor` stays the one source of truth.
- **`#run` interprets the IR.** The interpreter keeps the properties of [../features/metaprogramming.md](../features/metaprogramming.md), "The interpreter": its own arena, virtual addresses (memory at `1 << 32`, rodata at `2 << 32`, data at `3 << 32`, procedure `i` at `(4 << 32) + 16 i`), bounded steps and depth, and the procedures of `base:compiler`. Only the reader of the program changes.
- **The native `#run` of `--impure` goes through the x64 selection of the same IR.** It stays opt-in.
- **WASM is a second selector of the IR.** Its structured control flow comes from a stackifier on the CFG of the IR ("Beyond Relooper", Ramsey, 2022). The selector stays a selector: it does not lower a construct of the language.
- **The trap messages (bounds, `unreachable`, assertions) come from the IR.** Their file, line and procedure name are operands of the trap instruction, so each path prints the same text.

## Subtleties

- **`#run` needs the IR during the typecheck.** The checker asks the lowering for a procedure before the end of the typecheck. A procedure can be lowered only after its body and the bodies that it calls are checked. A cycle (a `#run` that calls the procedure that contains it) is a diagnostic of the checker, as today.
- **Polymorphic instances lower on the calling thread** ([compiler_architecture.md](compiler_architecture.md), "The job system"). The interpreter keeps this rule.
- **Determinism.** The lowering of a procedure depends only on its symbol and the `Program`. A lowering on demand for `#run` and a lowering for the code give the same `Ir_Function`. A test compares the two.
- **The bootstrap chain.** `stage1` from `bootstrap/seed/` compiles `src/` in debug mode. After this change, that build goes through the IR. The fixed points `stage2 == stage3` and `stage3_release == stage4_release` must hold at each step of the plan.
- **The speed of debug.** The AST backend writes code in one walk. Lowering then selection is two walks. The debug floor stays 300,000 lines per second, with the goal of 1,000,000 ([speed_budget.md](speed_budget.md)). The measure decides before the AST backend is removed (step 3).

## Plan

Each step leaves a compiler that works and passes `./build/formulatool test`.

1. **Measure.** `formulatool measure` and `formula build --verbose` print `ssa_proc_count` and `ast_proc_count`, and the cause of each fallback, grouped by cause. *Exit:* the counts for `build/corpus.fm`, `src/driver` and the tests are in this file.
2. **No fallback in release.** Close each cause of step 1, the largest first. Then the release build fails on a fallback. *Exit:* `ast_proc_count == 0` in release for the corpus, the compiler and each `tests/*.fm`.
3. **Debug through the IR.** The debug mode lowers each procedure and runs no pass. *Exit:* `formulatool measure` shows the debug build of the corpus at or above the floor of [speed_budget.md](speed_budget.md), and the fixed points hold.
4. **Remove the AST x64 backend** and the AST passes: `ast_*.fm`, `optimize.fm`, `sroa.fm`, `regalloc.fm`, and the AST parts of `float_opt.fm` and `simd_opt.fm`. *Exit:* no file of `src/codegen` reads an `Ast` node kind, except `asm.fm` for the body of an `#asm` procedure.
5. **`#run` on the IR.** Write the IR interpreter, then remove `checker/comptime.fm`. *Exit:* the fuzzer (`formulatool fuzz`) and the `#run` tests pass, and `debug == release == #run` holds on the same IR.
6. **WASM from the IR.** Write the stackifier and the WASM selector, then remove the AST WASM backend. *Exit:* the WASM tests pass, and no file of `src/codegen` reads an `Ast` node kind.

## The test that breaks this design

A check in `formulatool test` fails if any procedure of any test, of the corpus or of the compiler is compiled by a path other than lowering, then passes, then selection. From step 2, it covers release. From step 3, it covers debug. A second check fails if a file outside `src/checker` and `src/ir/lower*.fm` reads an `Ast` node kind.

## Refused forms

- **Keep the AST backend for debug speed.** It is the second backend that [compiler_architecture.md](compiler_architecture.md) refuses: two readings of the semantics drift apart. If step 3 misses the debug floor, the answer is a faster lowering or a faster selection, measured. The other answer, a one-pass debug backend in the form of TPDE, is in `ROADMAP.md`, "Maybe", with its own condition.
- **A fallback with a warning.** A warning does not stop a divergence. A path that compiles nothing is removed.
- **A high IR beside the SSA IR** (a structured IR for WASM, an AST IR for the interpreter). Each IR is a translation and a set of passes to keep ([compiler_architecture.md](compiler_architecture.md), "Refused forms").
- **`#run` on the AST to start faster.** A run must execute the code that the program executes. A second interpreter is a second semantics.
