# The architecture of the compiler

## Purpose

- **The compiler** reads Formula source and writes x86-64 machine code for Linux, Windows and Modus, and WebAssembly modules.
- **The targets of speed**: debug at 1,000,000 lines per second (floor 300,000), release at 300,000 lines per second with code at most 1.5 times the time of LLVM on the measure runs of modus ([speed_budget.md](speed_budget.md)).
- **This file describes the self-hosted compiler** in `src/`: `src/checker`, `src/ir`, `src/codegen`, `src/commands` (the commands as procedures), `src/trace` (the trace of the compiler: its spans and its events) and `src/sinks` (what reads the trace: the display for a terminal, a pipe and JSON, `formula measure`, the timeline of `--trace`) and `src/driver` (the command line), with the lexer and the parser in `library/lang` ([selfhost.md](selfhost.md)). The seed chain has its own design ([bootstrap_seed.md](bootstrap_seed.md)).

## Constraints

- **Formula and its library only.** The compiler is Formula code on `std:*`. It links no C library and runs no external assembler or linker.
- **Two compilers build it.** The seed compiler `fm2` builds `stage1`; then the compiler builds itself. So the code of `src/` must stay inside what `fm2` compiles. A fault of `fm2` shows as a difference between the fixed points ([selfhost.md](selfhost.md)).
- **The same bytes for the same inputs**, for each count of threads and each schedule ("Determinism").
- **One compile builds many outputs** for modus ("One workspace, many outputs").

## The two modes

- **One pipeline and one IR.** Both modes lower each procedure to the SSA IR (`ir.lower_procedure`), allocate its registers (`ir.x64_allocate`, `src/ir/x64_ra.fm`) and select its instructions (`ssa_emit_procedure`, `src/codegen/ssa_emit.fm`). Every other phase is the same code in both modes.
- **Debug runs no pass.** The lowering folds constants as it builds each instruction; nothing else changes the IR before the allocation. The lowering does not read the mode: it gives the same IR to each mode.
- **Release runs `ir.optimize_release`** (`src/ir/opt_pipeline.fm`) between the lowering and the allocation ("The optimisations").
- **The allocator and the selector are the same in both modes.** Debug code gets the weights, the hints and the block order of release. If the debug build misses its floor, [one_ir.md](one_ir.md) ("Refused forms") gives the answer.
- **One code generator, no fallback.** `emit_procedure` (`src/codegen/parallel.fm`) is the one seam: an `#asm` procedure is written as it is (`asm.fm`), and every other procedure goes through the IR. A procedure that the lowering, the check of its calling convention or the allocator refuses is an internal compiler error: `procedure_refusal_report` names the procedure, the construct and the line of the compiler that refused it, in symbol order, and the build fails. `--no-simd` is a flag of the passes and of the selection, not of a path ([one_ir.md](one_ir.md), "Step 2, conventions, the startup and `--no-simd`").
- **The semantics are the same.** The bounds checks, the integer rules and the float results do not change with the mode ([../features/language.md](../features/language.md), "Semantics"). A test that passes in one mode and fails in the other is a fault of the compiler. `selfhost_test` runs each test in debug, `--release` and `--release --cpu=x86-64-v3`.
- **Debug adds checks of the program.** `lower_debug_check` checks overlapping `#no_alias` slice parameters, and relative pointers that do not fit their width. Each one reports its message and its place through the handler of the context, as the checks of each mode do. The lowering marks them, and the first pass of release removes them (`opt_debug_checks_remove`).
- **Each mode is deterministic.** The two modes give different bytes; each one gives the same bytes at each build.

## The pipeline

| Phase | Code | Unit of work | Parallel | Output |
|---|---|---|---|---|
| Load: read, lex, parse | `checker/loader.fm`, `std:lang/lexer`, `std:lang/parser` | File, or chunk of a large file | Yes | The `Ast` of each file, in `Program.files` |
| Declarations (passes 1 to 3) | `checker/decls.fm`, `checker/types.fm` | Module, declaration | Procedure signatures only | Symbols, types, layouts, constants, signatures |
| Bodies (pass 4) | `checker/pass4.fm`, `expr.fm`, `stmt.fm`, `poly.fm` | Procedure body | Yes, in waves | `node_types`, `node_symbols`, locals, instances |
| Context closure (pass 5) | `checker/stmt.fm` | Program | No | `uses_context` of each procedure |
| Top-level `#run` (pass 6) | `checker/comptime.fm`, `checker/workspace.fm` | Directive | No | Constants, generated code, the work of build programs |
| Reachability | `codegen/reachability.fm` | Output | No | The procedures, globals and constant arrays that the roots of the output reach |
| Generate | `codegen/parallel.fm`, `src/ir`, `codegen/ssa_emit.fm` | Procedure | Yes | Bytes, patches and deferred read-only data of each procedure |
| Merge | `codegen/parallel.fm` | Program | No | One code buffer in symbol order, read-only data, patches |
| Write | `codegen/executable.fm`, `elf_obj.fm`, `pe.fm`, `coff_obj.fm`, `modus.fm`, `workspace_img.fm`, `wasm_*.fm` | Output | No | The file |

- **The data between the stages**: `Ast` (`library/lang/parser/parser.fm`), `Program` (`src/checker/program.fm`), `Ir_Function` (`src/ir/ir.fm`), `X64_Allocation` (`src/ir/x64_ra.fm`) and `Codegen` with its `Byte_Buffer` (`src/codegen/state.fm`). [one_ir.md](one_ir.md) gives the contract of each stage.
- **Bodies on demand.** A program with no top-level `#run` checks only the bodies that its roots reach: the entry, the exports, the `#init` procedures and the tests (`check_pass4_demand_driven`). A breadth-first walk finds them, with a Bloom filter of the names of each module. Code generation emits the reachable procedures only.
- **The build cache** (`src/commands/cache.fm`) skips the whole pipeline on a hit by key ([../features/modules.md](../features/modules.md)).

## Memory

- **Arenas only.** An arena reserves a range of address space (`os.arena_reserve`) and gets its pages as it grows: Linux backs a page when it is first touched, and Windows commits the next 4 MiB when an allocation passes the committed end. So the compiler reserves for its worst case (4 GiB for the driver, 2 GiB for a workspace) on any machine, and a machine with a small commit limit pays only for what a compile uses. A phase resets an arena; it never frees one object.
- **The arena of the `Program`** holds the trees, the tables of the checker and the merged code until the end of the compile.
- **Each worker of code generation owns an arena** from the system (`codegen_worker_init`). A worker with less than 2 MiB left gives its next procedures to the main thread (`PARALLEL_WORKER_LOW_WATERMARK`).
- **`ssa_arena` holds the work of one procedure.** `ssa_emit_procedure` marks it before the lowering and resets it after the selection. The IR, the CFG, the liveness and the allocation of a procedure live only while that procedure is generated. The inliner lowers a callee into the same arena, and rewinds the arena when it refuses the callee.
- **Indexes, not pointers.** A type, a symbol, a file, a module, a node, an IR value and a block is a `u32` index. `Type_Id`, `File_Id`, `Module_Id`, `Value_Id` and `Block_Id` are distinct types. Reason: half the memory of a pointer, and tables that grow by a copy.
- **Structure of arrays** where a pass reads in a loop, as in `Ir_Function` ("The IR").
- **The value arrays of a procedure take their size from its source** (one value for 4 bytes), so they grow once at most ([one_ir.md](one_ir.md), "Step 3, first round: debug through the IR").

## Interning

- **Types are interned.** `type_intern_table` (`checker/types.fm`) holds one `Type_Id` for each shape of a structural type: a pointer, a slice, an array, a procedure type, a `#simd`. A comparison of types is a comparison of integers.
- **Polymorphic instances are interned by their key**: the template, the type arguments and the value arguments (`poly_cache_lookup_full`, `checker/poly.fm`). One key gives one instance.
- **An instance is a symbol with its own copy of the tree** of its template (`clone_subtree_for_expand`), with its own facts of nodes. Two instances share no facts.
- **Names are not interned.** Each module keeps a hash table of its symbols by name (`Module_Info.sym_hash`). A lookup compares the hash, then the name.
- **A type number is no key of order unless the program can see it.** A type number reaches an output only through `typeid`, `std:reflect` and `#run`. When a program has none of them (`program_can_parallel_intern_types`), the workers of pass 4 intern types under one lock (`Program.type_lock`), and the numbers follow the schedule. Otherwise the numbers are the ones of one thread ("The parallel check of bodies").

## The lexer and the parser

- **The lexer** (`std:lang/lexer`) reads 8 bytes at a time with operations of 64-bit integers (SWAR): whitespace, names, comments and strings. It finds a keyword by a switch on its first byte. A token is its kind (`u16`), its start and its length (`u32`).
- **The parser** (`std:lang/parser`) is a recursive descent with precedence climbing for expressions. Each file gets one flat array of `Ast_Node`, linked by `u32` indexes.
- **No symbol lookup during the parse.** The grammar, with `::`, does not need one.
- **The files of the modules load on workers**, in waves (`load_worker_run`). The files of a folder are sorted by the bytes of their names (`sys_list_fm_files`), and the join takes them in that order.
- **A large file loads in chunks.** On 2 threads or more, a file of 128 KiB or more splits into chunks of about 64 KiB, at most one for each thread. A cut is at the start of a top-level declaration, never after an attribute on its own line (`find_top_level_chunks`). Each chunk lexes and parses on a thread into its own range of the node array. The join links the declaration chains in source order, with no rewrite of indexes.
- **A node index depends on the count of threads**: the count of chunks follows it, and the ranges leave holes. So no output and no order of work that reaches an output depends on a node index. The weight of a procedure for the schedule (`estimate_proc_work`) reads node indexes; the schedule does not reach the output.

## Typecheck

- **Six passes** (`check_program`, `checker/pass4.fm`): 1 registers the symbols of each module; 2 expands `#if` and `#insert` in waves and resolves types, layouts, signatures and constants; 3 checks `#assert` and the default parameters; 4 checks the bodies; 5 closes `uses_context` over the call graph; 6 runs the top-level `#run` directives.
- **Pass 2 resolves the procedure signatures on workers**, and a join on one thread interns their pending types in symbol order ([units.md](units.md), "The state of layer 2 in pure Formula").
- **Pass 4 checks the bodies on workers** ("The parallel check of bodies").
- **Polymorphic instances are made on demand** by the check of a call, through a cache that all threads share ("Interning"). A body on a worker that needs a new instance leaves the parallel check, so instances get their symbols on the main thread, in an order free of the schedule.
- **`#run` is a tree-walking interpreter of the typed AST today** (`checker/comptime.fm`). It has its own pool of values, bounded steps and a bounded depth. It runs the first 16 nested calls on the stack of its thread (`CT_NATIVE_CALLS`) and each deeper call from a list of activations (`ct_run_activations`): a call there stops the statement that makes it, and the caller resumes from records of its progress, with the values of the calls that it already made. So the depth of a recursion is bounded by memory, up to 1,000,000 calls (`CT_MAX_DEPTH`), the bound of a recursion that never stops ([../features/metaprogramming.md](../features/metaprogramming.md), "Its frames are a list"). Its nested expressions and statements, and the calls inside the rare forms that run a nested loop, stay on the stack of the thread, so it counts the size of these frames and stops at 6 MiB of them (`CT_NATIVE_BUDGET`) with an error. A count, not the stack pointer, so the limit is the same on each thread and in each build. The count is in the `Program` of the thread, so an evaluation that starts inside another one shares its budget. The interpreter of the IR keeps its frames in a list ([one_ir.md](one_ir.md), step 5). A foreign call or a system call needs `--impure` ([../features/metaprogramming.md](../features/metaprogramming.md), "Determinism and `--impure`").
- **When `#run` runs.** A `#run` in a constant runs when the checker evaluates that constant (`eval_comptime_run`). In a body on a worker it fails the parallel check, so it runs on the main thread. The top-level directives run in pass 6. Step 5 of [one_ir.md](one_ir.md) moves `#run` to an interpreter of the IR, the form that [../features/metaprogramming.md](../features/metaprogramming.md) ("The interpreter") describes.
- **Units that wait and yield** are the design of [units.md](units.md); the checker of today has passes and waves of bodies.
- **No list of the checker cuts in silence.** A list that a valid program can make long grows in the arena of the program: the parameters and the results of a signature (`signature_fields_grow`), the arguments of a call (`parameter_marks`), the variants of a union (`union_variant_list`), the cases of a switch on a union or an enumeration, the members of a procedure group, the names in scope (`body_binding_push`), the `context = value` in force (`body_scope_ctx_push`, `tests/error_context_after_many_assignments.fm`). A list that stays fixed refuses its next entry with an error at its place: 64 constants, 32 types and 32 `using` in scope of a body, 16 nested `#threaded switch`, 16 bindings of a case, 16 type parameters of a polymorphic procedure or record, 32 parameters of a polymorphic, `#expand` or baked procedure, 64 notes of a declaration, 256 fields added to the context. Reason: these lists live in the `Program` and in `Body_Checker` by value, and the checker copies them to save and restore a scope, so a growing form changes each copy; the counts are far above the code of modus. Refused: a cut with no error, which gave an undeclared name, a wrong error or a check that did not run (`tests/error_body_limits.fm`, `tests/checker_long_lists.fm`).
- **A local constant is in two lists, and its scope removes it from each list that holds it.** `Body_Checker.local_consts` holds each local constant; the list of the program (`p.local_const_names`), which `eval_const_int` reads where no body is at hand (an array length, `#assert`), holds the constants with a value. An alias of a procedure, a `#bake_arguments`, a procedure literal and a value parameter of `#expand` are only in the first, so `Local_Const.in_program` says which entries the end of the scope removes from the second. Before 2026-12-09 the end of a scope removed one entry of the program for each local constant, so a constant of an outer scope left the list: `[N]int` then read `N` of the module, with no error (`tests/local_constants_after_scope.fm`).
- **No table of the `Program` cuts in silence.** The edges of the calls for the closure of the context grow in the arena (`context_call_push`): the main thread alone adds to them, and a worker of pass 4 that fills its own list defers its procedure. Before 2026-12-09 the 131,073rd edge was lost, so a `"c"` procedure that reached a read of the context through it got no error. The other tables keep a fixed capacity (`CAP_*` of `program.fm`), as their entries are held by pointer across the adds: each one that a program can fill gives an error that names the limit at the entry that needs it, measured with a generated program for each (`tests/program_tables_full.fm`): 512 modules, 16,384 imports, 65,536 members of enumerations, 32,768 closures and 65,536 captures; the file table (`#expand` and polymorphic instances), the compile-time values and notes, the procedure groups, `#bake_arguments` and the locals already did. Still open: a program with more than 524,288 types or symbols or 1,048,576 fields stops with an internal error of a bounds check, as 93 places add to these tables.

## The IR

- **One SSA form**, from the lowering to the selection of instructions.
- **Built in SSA directly** by the algorithm of Braun et al. (2013, "Simple and Efficient Construction of Static Single Assignment Form"), with no pass over dominance frontiers (`lower_write_variable`, `lower_read_variable`, `lower_seal_block`, `lower_try_remove_trivial_phi` in `ir/lower.fm`). Each phi keeps the list of the phis that use it, so the removal of a trivial phi visits its own users only.
- **The layout** (`Ir_Function`): for each value, an operation (`Ir_Op`, `u8`), a type (`Ir_Type`, `u8`), flags (`u8`), three operands (`u32`), a 64-bit constant, its block and its replacement. A call and a phi keep their other operands in `extra`, as a count and then the items. A block is a list of values with a list of predecessors.
- **The types are machine types**: integers of 8 to 64 bits, signed or unsigned, `Float_32`, `Float_64`, `Vector_128`, `Vector_256` and `Vector_512`. An `i128` is two 64-bit values.
- **A constant is a value**, with its bits in `constants`.
- **A pass replaces a value through `replacements`**: `ir_resolve_operands` forwards the operands, and `ir_compact` makes the arrays dense before the allocation.
- **One table of operations**: `IR_OP_INFOS` gives the field kinds and the flags of each operation (effect, result, terminator, call), and `ir_op_info` reads it.
- **One analysis of the control flow**: `ir_cfg_compute` (`ir/cfg.fm`) gives the reverse postorder, the dominators by the algorithm of Cooper, Harvey and Kennedy, and the natural loops with their depths. The passes and the allocator share it.
- **Records do not live in values.** A local record is a `Slot`. `sroa_promote` moves its fields into values when its address does not escape ("The optimisations").
- **Vectors** have their own design ([ir_vectors.md](ir_vectors.md)), and so do the places of large locals in the frame ([ir_stack_slots.md](ir_stack_slots.md)).
- **The lowering of a procedure depends only on its symbol and the `Program`.** The inliner and the code of the procedure lower it the same way ([one_ir.md](one_ir.md), "Subtleties").
- **`formula ir <file> [proc]`** prints the IR, and with `--release` the IR after each phase of `optimize_release` ([one_ir.md](one_ir.md), "The measure").

## The optimisations

A small set, chosen for the code that modus is: many small procedures, records passed by address, explicit vectors. Release runs these phases on each procedure, after the legalization of its machine ([backends.md](backends.md), "The legalization"); debug runs none.

| Phase | Passes | What it does |
|---|---|---|
| A | `sroa_promote`, `opt_fold_and_cfg` with no if-conversion, `opt_devirtualize_calls` | Slots to values, folding, a call through a constant procedure value to a direct call |
| B | `opt_inline_calls` (3 rounds at most, each followed by phase A with if-conversion), `opt_tail_recursion` | Inlining, if-conversion, self tail calls and accumulators to loops |
| C | `opt_insert_loop_preheaders`, `opt_alias_analyze`, `opt_loads_forward`, `opt_values_number`, `opt_invariants_hoist`, `opt_bounds_eliminate`, `opt_ivs_strength_reduce`, `opt_rotations_fold`, `opt_addresses_fold` | Redundant loads, value numbering on the dominator tree, loop-invariant motion, bounds checks that loops and dominators prove, induction variables, rotations, address forms |
| D | `loops_vectorize`, `values_pair`, `opt_loops_unroll`, `opt_operations_fuse` | Vector loops, pairs of f64 lanes, unrolling of small inner loops, the fused multiply-add and the and-not where the machine has them (`Machine.operations`: `--cpu=x86-64-v3` on amd64) |
| E | `opt_dead_remove`, `ir_resolve_operands`, `ir_compact` | Dead values out, dense arrays for the allocator |

`opt_fold_and_cfg` runs rounds of folding, cleanup of the control flow (jump threading, merging of blocks), if-conversion when allowed, and removal of dead values, until a round changes nothing.

- **Inlining lowers the callee again in each caller.** `opt_inline_calls` lowers the callee into the arena of the caller (512 values at most), legalizes it for the machine of the caller, then runs SROA, folding and one level of inlining in it. So a job of code generation reads only the `Program`, and no job waits for the IR of another job.
- **The cache of inlining is shared by the workers with no lock.** Each bit is a fact of the callee alone: it is never inlined (its lowering fails, `#force_no_inline`, `@(cold)`, `push_context`, foreign, `#asm`), or it is too large at depth 0 or at depth 1. A lost or late bit costs one more lowering, never another result. The bit of depth 0 is set only when the callee does not call the caller, because the inlining inside the callee skips the caller.
- **Recursion is not inlined.** A call to the procedure itself, or to the caller from depth 1, stays a call. `opt_tail_recursion` turns a self tail call into a loop.
- **If-conversion waits for inlining.** Phase A folds with no if-conversion. Before inlining, a flag is the result of a call, and a `select` hides the branch that jump threading needs after inlining.
- **A float keeps its bits.** The compiler folds a float operation with the SSE2 operation that the code runs, so the result has the same bits. A comparison of two float constants folds in the type of its operands, so the rules of NaN hold. A division by zero does not fold.
- **No reassociation of floats.** In a vector loop and in a pair of lanes, each lane runs the scalar operation of its element, in the order of the body. So a reduction into a phi stays scalar.
- **The alias facts hold for one epoch.** `opt_alias_analyze` gives the slot of each address, the slots that escape and the `#no_alias` groups for one `Ir_Function.epoch`. Each new value raises the epoch (`ir_value_new`), and so does `ir_compact`, which numbers the values again. `ir_may_alias` and `opt_access_is_nonescaped_slot` stop the compiler on facts of an older epoch, and `opt_alias_current` analyses again when the epoch changed. The cause: the strength reduction makes a pointer `Phi` from a slot, and with the facts of before, that `Phi` had no slot and the slot had not escaped, so a store through it "could not alias" a load of the slot (`tests/alias_facts_after_strength_reduction.fm`). A replacement of a value by an equal value, or a rewrite in place that computes the same value, keeps the facts sound, so it keeps the epoch. A root that the facts never saw can address anything. The second analysis after the strength reduction changes no byte of `src/driver` or of the benchmarks, and no measurable time of a release build. Refused: an epoch that each pass raises by hand, which a new pass forgets with no message; and an answer of "may alias" on old facts, which hides a stale read instead of naming it.
- **Loop vectorisation** (`loops_vectorize`, `ir/vectorize.fm`) takes a counted loop with one body block that works element by element on arrays. It gives three loops: 4 vectors a turn, 1 vector a turn, and the scalar loop for the rest. The vectors have the widest width of the machine (`Machine.vector_bytes`: 256 bits under `--cpu=x86-64-v3`), and the loop takes only the lane types and the operations that the table of the machine names.
- **The bounds checks of a vector loop stay exact.** The count of vector turns stops at each length, so the scalar loop traps at the same element, after the same stores, as the loop with no vectors.
- **Overlap is checked at run time.** The 1-vector loop needs two accesses at the same address or at least one vector apart. The unrolled loop needs them at least 4 vectors apart, because it loads the 4 copies of an instruction before it stores. Each rule gives its own count of turns. `#no_alias` parameters, distinct `#soa` columns, slots and globals need no check.
- **Pairs of f64 lanes** (`values_pair`, `ir/slp.fm`) join two like f64 chains of one block into one chain of 2-lane vectors, from two stores 8 bytes apart. A pair changes the block only when it saves instructions.
- **Not in the set**: vectorisation of other loops (reductions, conditions, strides, several blocks), interprocedural alias analysis and profile-guided layout. Each one is a step only if the measure of the code of modus against LLVM names a loss that it removes ([speed_budget.md](speed_budget.md), "The measures").

## The backend

- **Five parts**: `src/ir/x64_ra.fm` (the allocation), `src/ir/x64_slots.fm` (the places of slots in the frame), `src/codegen/ssa_emit.fm` (the selection, prologues, calls, parallel moves and traps), `src/codegen/encoder.fm` (the encoding), and `Abi_Descriptor` in `src/checker/abi.fm` and `src/codegen/abi.fm` ([../features/calling_conventions.md](../features/calling_conventions.md)).
- **The register allocator is a linear scan on SSA**, after Wimmer and Franz (2010, "Linear Scan Register Allocation on SSA Form"). It gives each value one location: a register or a slot of the frame.
- **Before the scan**, `x64_allocate` splits the critical edges to blocks with phis, so the moves of a phi go at the end of a block that ends with a jump. At the exit of a hot loop with no call, followed by a call, it adds a phi of one operand (`x64_split_call_free_loop_exits`). The values of the loop then do not cross the call, and they can take caller-saved registers.
- **The order of the blocks** is the reverse postorder, with the blocks of each loop after its header and the cold blocks (traps, unlikely paths) at the end of the procedure (`x64_order_blocks`).
- **Liveness covers only the values that cross blocks.** A value used only in its own block takes its interval from its definition and its uses, so the sets stay small on large procedures ([one_ir.md](one_ir.md), "Step 3, first round: debug through the IR").
- **One interval for each value**: from its first to its last position in the order of the blocks, over each block where it is live. A phi and a parameter start at the start of their block: the prologue moves every parameter on entry.
- **Weights**: each definition and use weighs 16 times more for each loop around it, and 1 in a cold block. When no register is free, the value with the least weight for each position of its remaining length goes to the frame: an active value, or the new value. A value that crosses a loop with no use in it gives way to the values of the loop.
- **Hints**: a phi and its operands prefer one register, and the result of a two-operand instruction prefers the register of its first operand. Each hint that holds saves a move.
- **The registers**: 12 general registers, caller-saved first: r10, r11, r8, r9, rsi, rdi, rdx, then rbx, r12, r13, r14, r15 under SysV (Win64 has its own order). r15 holds the context instead when the procedure uses it or makes a call ([../features/context.md](../features/context.md)). 14 vector registers: xmm2 to xmm15. rax and rcx are the scratch of the selection; rbp is the frame pointer, because the stack traces of modus walk it.
- **A value that crosses a call** takes no caller-saved register: a callee-saved register or the frame. A value that crosses a division takes no rdx, and a value that crosses a string copy takes no rsi or rdi.
- **rdx is a register of the allocation and a scratch of the selection.** Outside a call or an intrinsic, the selection writes rdx only in a `Divide`, a `Remainder`, a `Mul_High` (and the `Multiply` fused before it, with the same operands) and a `Count_Ones` with no `popcnt`. The allocator records these positions, and a value live across one takes no rdx; an operand is read before the write and the result is written after it.
- **The frame**: two spilled values whose intervals do not meet share one slot; two large locals that are never live at the same time share one place ([ir_stack_slots.md](ir_stack_slots.md)).
- **The selection** walks the blocks in the order of the allocation. The count of uses of each value decides the fusions, for example a comparison into its branch.
- **Alignment**: each procedure starts on 16 bytes (`int3` between procedures), and each loop header on 16 bytes after multi-byte NOPs. So the padding depends only on the procedure, not on the code before it or on the worker that made it.
- **A dense switch is a table of jumps** (`Ir_Op.Switch`, chosen by the lowering). The table is in read-only data, as 32-bit offsets from its own start, so it needs no relocation.
- **The CPU levels**: baseline x86-64 uses SSE2. `--cpu=x86-64-v3` adds the VEX forms, AVX2, FMA3, BMI1, BMI2, POPCNT, LZCNT and TZCNT; `x86-64-v4` adds 512-bit vectors; `native` reads the host.
- **Refused: interval splitting in the form of Wimmer** (a location for each range of an interval, with moves at each split and on the edges). With it, each read of a location in the selection depends on the position. A new SSA value gives the effect of a split where it matters: the moves on a split edge and the phis at the exits of loops.

## Outputs and debug information

- **The compiler writes**: static ELF64 executables and relocatable `ET_REL` objects (`elf_obj.fm`, `--emit obj`), PE32+ executables and COFF objects (`pe.fm`, `coff_obj.fm`, `--target windows`), Modus `.module` files (`modus.fm`, `--target modus`), the images of a workspace for build programs (`workspace_img.fm`) and WASM modules (`--target wasm64p32`).
- **A build program writes the other formats** from the image of a workspace, with a writer of the library: `examples/efi_hello` writes its EFI application with `std:binary/pe` ([outputs.md](outputs.md)).
- **WASM is a second AST backend today** (`src/codegen/wasm_*.fm`). Step 6 of [one_ir.md](one_ir.md) makes it a second selector of the IR.
- **The code of a procedure reaches other symbols only through patches.** The merge copies its bytes and moves its patches, so its bytes do not depend on the worker or on the code before it.
- **Debug information never changes the code.** The rows of lines are collected from the symbols after the code of every procedure exists (`cg_collect_proc_debug_lines`), then written as DWARF v4 in ELF objects and as CodeView in COFF objects. No pass reads them.

## One workspace, many outputs

A build of modus is one workspace with 188 outputs, not 188 compiles.

- **A source module is parsed and typechecked once** in a workspace, whatever the count of outputs that import it. `modus:system` is in most modules of modus: one typecheck instead of one for each module.
- **An output names its root**: a source module with its exports and its entry. The output gets each procedure and each datum that its roots reach.
- **A procedure is generated once, and placed many times.** Its code reaches other symbols only through patches ("Outputs and debug information"), so it does not depend on the output. A polymorphic instance follows the same rule.
- **The options of the code are the options of the workspace** (target, mode, CPU level). Two outputs that need other options are two workspaces, which share nothing.
- **The state today**: not built. Each `workspace_compile` loads and checks its own `Program` (`src/checker/workspace.fm`), and gives one image.

## Determinism

The output is a function of the inputs. The rules:

1. **The order of an output is the order of the symbols**: ascending symbol index. The checker numbers the symbols in the order of the sources: the modules in the order of the inputs and the imports, the files of a folder by the bytes of their names, the declarations in the order of the file. Never the order of completion, of an address, or of a hash table.
2. **A hash table is never walked to make an output.** A table whose entries reach an output has an array in the order of rule 1 beside it.
3. **Each job writes its result in its own slot**, chosen by its stable index (`Proc_Emit_Task`, `Pass4_Proc_Result`). A join on one thread reads the slots in symbol order.
4. **Every join is in symbol order**: the signatures of pass 2, the pending types and the context calls of pass 4, and the code, the patches and the read-only data of the merge.
5. **No address and no time** in an output.
6. **No key of order from the schedule**: not a worker index, not a node index ("The lexer and the parser"), not a type number that the program cannot see ("Interning").
7. **The tests.** `formulatool test` compares the code of each `tests/*.fm` at `--threads 1` and `--threads 16`, in debug and in release. `--schedule-seed N` shuffles the order of the claims of passes 2 and 4. The fixed points `stage2 == stage3` and `stage3_release == stage4_release` compare two builds of the compiler by itself ([selfhost.md](selfhost.md)). [../features/metaprogramming.md](../features/metaprogramming.md), "Determinism and `--impure`", gives what compile-time code can read.

## The state machines

The unit, the workspace, the wave, the windows of modification, a run of the interpreter and the arenas each follow a table of transitions: [state_machines.md](state_machines.md). That file gives the design, not the code of today ("Typecheck").

## The job system

- **No pool and no stealing.** Each parallel phase starts its threads with `threads.thread_spawn` (`std:threads`) and joins them at its end. The main thread is worker 0. A phase has at most `MAX_COMPILER_THREADS` (16) workers.
- **One counter for each phase.** A worker claims the next index, or a batch of them, with an atomic add on `next_index`. The order of the indexes is fixed before the phase: the largest first (LPT) for bodies and for procedures, so a long procedure does not end the phase alone.
- **The parallel phases**: the load of files and chunks, the signatures of pass 2, the bodies of pass 4, and code generation. A small phase stays on one thread: code generation with fewer than 8 procedures, and the small waves at the end of pass 4.
- **A job that cannot finish on its worker goes to the main thread.** A body that needs a write to shared state leaves its pass-4 wave. A procedure whose worker has less than 2 MiB of arena, or whose code overflows the buffer, gets `retry_on_main_thread`. The main thread generates it again at its place in symbol order, so the output does not change. This retry is no second path: the main thread runs the same IR path. `--worker-code-bytes N` gives each worker N bytes of code space instead of 16 MiB, so a test reaches the retry: `formulatool test` builds `src/driver` with 1,000,000 bytes on 16 threads, where a few hundred procedures stay on the workers and the main thread redoes the others, and compares the bytes with a build on one thread, in debug and in release.
- **What the jobs of code generation share they only read**, except the record of their own symbol and the cache of inlining ("The optimisations"). A job records its read-only data as operations (`Rodata_Op`); the merge replays them through the tables of the main thread, so two procedures with one string share one copy, as on one thread.
- **A polymorphic instance is generated on any worker**, as any other procedure. It has its own symbol and its own tree ("Interning"), so its lowering writes nothing that another instance reads.
- **The options**: `--threads N` (0, the default: one for each processor) and `--schedule-seed N` (a shuffled order of the claims in passes 2 and 4).
- **A walk whose depth the input controls uses an explicit stack, not recursion** (decided by the owner on 2026-12-10). The depth of an expression, a block, a type or a literal is a fact of the program, so a walk over it keeps its pending work in a list that grows from the arena of its phase: its depth is bounded by memory, never by the stack of a thread. Each thread of the compiler has the default stack (the main thread the one of the system, 8 MiB on Linux; a worker the default of std:threads, 8 MiB on Linux), and no stack is raised. Reason: the stack of a thread is fixed when the thread starts, and the compiler gives a body to whichever thread is free, so a limit set by a stack makes the result of a compile depend on its schedule; a list in the arena grows with the program. A walk with work after its children (post-order) keeps it with a two-state entry (enter, leave), and keeps the order of its visits, so the output is the same bytes. Refused: a large stack for each thread (1 GiB in round 2 of 2026-12-09, removed), and a stack that grows in segments: each one only moves the limit, and a limit then depends on the thread that gets the work. The walks that are still recursive, with their depth today, are in `ROADMAP.md`.
- **A walk recurses while it is shallow, then goes on with its list.** Past a fixed depth of 64 levels (`PARSE_RECURSION_DEPTH`, `CHECK_RECURSION_DEPTH`, `LOWER_RECURSION_DEPTH`, `DCE_RECURSION_DEPTH`), a walk hands the rest of the nest to its list form, so the native stack of a walk holds at most 64 of its levels and the common, shallow code costs what it cost before. The list form is the reference: both forms visit in the same order, and with a depth of 0 the compiler gives the same bytes for each file of the repository. The pre-scan of the lowering only sets marks, so the point where it goes to its list changes nothing: it tests the stack address against `PRESCAN_STACK_BYTES`, because the code generator keeps a count of depth in memory across each call and that cost 10% of the walk. Reason: a walk that always used its list cost 8% more instructions in a debug build of `src/driver`; the hybrid costs 0.3%. Refused: a depth that the stack address decides for a walk that reports errors or makes nodes, as its output would then depend on the build of the compiler.
- **A walk of a chain of n terms costs n.** `eval_const_int` reads the right operand of a level first, the short one in a chain that the parser builds to the left, and its type only when the operator needs it, so a chain that is no constant fails at each level at once. A walk that asks a question of each level of a chain takes the answer of a level from the level below it: `check_expr` learns on its way up whether each level is an untyped integer constant (`Untyped_Answer`), `expr_is_untyped_const_int` keeps the spine that its last walk proved, and the lowering computes the constant of each level of a deep chain once, from the bottom up (`lower_chain_constant`, `checker.eval_const_int_level`). A chain of 1,000,000 terms whose right operands are constants (`x + 1 + 2 + ...`) checks in 0.24 seconds and builds in 0.8 seconds; before, 10,000 terms took 7.7 seconds to build in debug and 14 in release. Still n * n: a chain of floats (`x + 1.0 + 2.0 + ...`, 10,000 terms in 1 second), whose lowering asks `is_untyped_const_numeric_expr` and `eval_const_float` at each level.
- **A procedure reserves 4 GiB of address space for its work** (`SSA_ARENA_SIZE`, `os.arena_reserve`): a page gets memory when it is first touched, so the reservation is the worst case of one procedure and costs nothing. A debug build needs about 500 bytes for each term of an expression: 256 MiB refused a chain of 600,000 terms.

## The parallel check of bodies

- **A wave** (`run_pass4_parallel_wave`, `checker/pass4.fm`) checks a list of bodies on the workers, the largest first. A worker writes its locals, its context calls and its pending types to its own ranges.
- **A body leaves the wave** when it needs a write to shared state: a new polymorphic instance, an `#insert`, a `#run`, a nested scope or an `#asm` body. Its marks are cleared (`clear_ast_node_annotations`), and the join checks it on the main thread at its place.
- **The join is on one thread, in symbol order** (`check_bodies_list`). It commits the pending types and the `any` coercions of each body, and checks each body that left the wave. When many bodies left on templates with no instance yet, the join checks a first part of them, then starts a second wave for the rest.
- **Pending types.** When the program can see type numbers ("Interning"), a worker makes each new structural type in its own range of `Program.types` and `Program.fields`. The join interns it in symbol order and rewrites the types of the nodes of that body only. The numbers are then the ones of a check on one thread.
- **The measures and the layers** are in [units.md](units.md).

## Refused forms

- **An IR for each level** (an AST IR, a high IR, a low IR). Each IR is a translation and a set of passes to keep. One SSA form, then machine instructions.
- **A tree of pointers for the syntax.** Each node then costs pointers and a call of an allocator; the flat array of nodes costs one record for each node, linked by indexes.
- **Graph colouring for the registers.** Better allocation on some procedures, at many times the cost. The bound of the code is 1.5 times LLVM, not equality.
- **One workspace for each module.** Each workspace parses and typechecks its imports again: `modus:system` 188 times. The workspaces of Jai are isolated in this way; a build of a whole system needs the sharing.
- **Incremental compilation** (a cache of the results of each declaration, invalidated by the changes). A cache of a compiler is a second state to keep true, and each fault of its invalidation gives a build that the source does not explain. Jai has none either. The cache of modules by key is not incremental ([../features/modules.md](../features/modules.md)).
- **One mode for both targets.** An optimising build at 1,000,000 lines per second is past what any optimising compiler measures; a build with no optimisation misses 1.5 times LLVM. Two modes of one pipeline keep both targets.
- **A second backend for debug** (as the backend of Jai beside LLVM). Two backends drift apart, and a fault of one is not a fault of the other. The debug mode is the release pipeline with no pass. The AST backend of x86-64 was such a second backend, kept as a fallback until step 4 of [one_ir.md](one_ir.md) removed it.
- **Text of an assembler as the output of the backend.** It costs a print and a parse of each instruction, and the in-memory runner of the tests needs the bytes, not a text ([outputs.md](outputs.md)).
