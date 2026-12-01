# The architecture of the compiler

## Purpose

The compiler reads formula source and writes machine code for x86-64. In debug mode it targets 1,000,000 lines per second on the development machine. In release mode it targets 300,000 lines per second, with code at most 1.5 times slower than LLVM on the measure runs of modus. The budget of each phase is in [speed_budget.md](speed_budget.md).

## The two modes

- **One pipeline and one IR.** The release mode adds the passes of "The optimisations" and the full register allocator. Every other phase is the same code in both modes.
- **Debug** runs the folding at construction only, and the linear scan with no splitting of intervals: an interval that does not get a register lives in its stack slot for its whole life.
- **Release** runs each pass of the table, and the linear scan with weights, hints, splitting at calls and holes at loops ("The backend", "The release form, as built").
- **The semantics are the same.** The bounds checks, the integer rules and the float results do not change with the mode ([../features/language.md](../features/language.md), "Semantics"). A test that passes in one mode and fails in the other is a fault of the compiler.
- **Each mode is deterministic.** The two modes give different bytes; each one gives the same bytes at each build.

## Constraints

- C that chibicc compiles ([bootstrap.md](bootstrap.md), "The C of the compiler"): no intrinsics of the processor, no inline assembly, no thread library of a C standard.
- The output is the same bytes for the same inputs, for every count of threads ("Determinism").
- One compile builds many outputs: the 188 modules of modus share their source modules.

## The pipeline

| Phase | Unit of work | Parallel | Output |
|---|---|---|---|
| Read | File | Yes | The bytes of each file, in one arena, with 64 bytes of zero after the end |
| Lex | File | Yes | Tokens as arrays: kind (`u8`), offset (`u32`) |
| Parse | File | Yes | The flat tree of the file |
| Collect | Source module | Yes | The scope of each source module: name to declaration |
| Typecheck | Declaration | Yes, by dependencies | Types of each node, constants, instances |
| Lower | Procedure | Yes | SSA IR |
| Optimise | Procedure, then the call graph for inlining | Yes | SSA IR |
| Select | Procedure | Yes | Machine instructions on virtual registers |
| Allocate | Procedure | Yes | Machine instructions on registers |
| Encode | Procedure | Yes | Bytes, relocations, line rows |
| Place | Output | One thread for each output | Offsets of each procedure and datum, relocations resolved |
| Write | Output | One thread for each output | The output file |

## Memory

- **Arenas only.** Each thread has its own arenas for each phase. An arena is a reserved range of address space, committed by pages as it grows. The compiler never frees one object: it resets an arena when a phase ends.
- **Indexes, not pointers.** A node, a type, a symbol and an IR value are `u32` indexes into arrays. Reason: half the memory of a pointer, and a structure that can move or be written to a file.
- **Structure of arrays** for each table that a phase reads in a loop: the kinds of the tokens in one array, their offsets in another.

## Interning

- **Each identifier and each string is interned** once: its index is then its identity, and a comparison is one compare of integers.
- **One table for all threads**, with open addressing and insertion by compare-and-swap of the slot. It is sized from the bytes of the source before the lexer starts, so it never grows during a compile.
- **The index of an interned name is not stable between compiles** (two threads race for slots). So no output and no order of work depends on it ("Determinism").

## The lexer and the parser

- **The lexer** reads 8 bytes at a time with operations of 64-bit integers (SWAR): the classification of identifier bytes, the search of the end of a comment or a string, the count of new lines. It needs no vector instruction, so chibicc builds it.
- **The parser** is a recursive descent with precedence climbing for expressions. It writes nodes in post-order in one array for each file: a node has a kind (`u8`), its token, and two `u32` fields whose meaning depends on its kind (children, or a range in an extra array).
- **No symbol lookup during the parse.** The grammar of Odin, with `::`, does not need it.

## Typecheck

- **A unit is a top-level declaration.** Units run on the job system. A unit that needs the type of a declaration that is not ready records the dependency and yields; the job system runs it again when the dependency is ready.
- **A unit is a state machine.** Its place in the tree and its stack of work are in its own record, not on the stack of the C function, so it can yield without coroutines. Reason: C that chibicc compiles has no coroutines and no `setjmp` across threads that is safe.
- **A cycle of units** that wait on each other is an error that names the declarations of the cycle, after the job system has nothing else to run.
- **Types are interned** too: a structural type (a pointer, a slice, an array, a procedure type) has one index for each shape, so a comparison of types is a comparison of integers.
- **Polymorphic instances** are interned by their key. Two threads that ask for one instance get one unit.
- **`#run`** asks for the IR of the procedures it calls, lowers them, and runs the interpreter ([../features/metaprogramming.md](../features/metaprogramming.md), "The interpreter").

## The IR

- **One SSA form**, from the lowering to the selection of instructions. The interpreter of compile-time code runs it too.
- **Built in SSA directly** by the algorithm of Braun et al. (2013, "Simple and Efficient Construction of Static Single Assignment Form"), with no pass over dominance frontiers.
- **The layout:** one array of instructions for each procedure. An instruction has an opcode (`u8`), a type (`u8`, an index of a small table of machine types: `i8` to `i128`, `f32`, `f64`, vectors), and up to two operands as `u32` indexes. Calls and phi nodes keep their other operands in an extra array. Blocks are ranges of the array, with their predecessors in an extra array.
- **Records do not live in values.** A local record is a stack slot. The optimisation "Scalar replacement" moves the fields that fit into values.

## The optimisations

A small set, chosen for the code that modus is: many small procedures, records passed by address, explicit vectors.

The release mode runs these passes; the debug mode runs pass 1 only. The costs are plan values of the release mode; their sum, with the growth of the code after inlining, is the row "Optimisations" of [speed_budget.md](speed_budget.md).

| Order | Pass | What it does | Plan cost (cycles per line, before the growth of inlining) |
|---|---|---|---|
| 1 | Folding at construction | Constants, algebraic identities, while the lowering builds each instruction | 100 |
| 2 | Inlining | Bottom-up on the call graph: `#force_inline`, leaf procedures under a size, procedures called once | 1,500 |
| 3 | Scalar replacement and promotion to registers | Locals and small records whose address does not escape become SSA values | 1,000 |
| 4 | Sparse conditional constant propagation | Constants through branches; dead branches removed | 800 |
| 5 | Global value numbering | Equal expressions computed once; loads with no store between them merged | 1,200 |
| 6 | Dead code elimination and the cleanup of the control flow | Removes unused values, empty blocks, jumps to jumps | 500 |
| 7 | Loop-invariant code motion | Moves invariant expressions and address computations out of loops | 700 |
| 8 | Local load and store forwarding | Inside a block: a load after a store to the same place | 400 |

Not in the set: automatic vectorisation, loop unrolling (except `#unroll`), interprocedural alias analysis, profile-guided layout. Each one is a step only if the measure of the code of modus against LLVM names a loss that it removes ([speed_budget.md](speed_budget.md), "The code").

## The backend

- **Instruction selection by hand** for x86-64: a pass over each block that matches small trees of the SSA. It folds address forms (`base + index * scale + displacement`), compares into jumps, loads into the operand of an operation, and the zero extensions that the processor makes for free.
- **Vectors**: SSE4.2 as the base, AVX2 when the options name it, AVX-512 when the options name it. The VEX form of each SSE instruction when AVX is on, so the code does not mix the two.
- **The register allocator: linear scan on SSA**, after Wimmer and Franz (2010, "Linear Scan Register Allocation on SSA Form"): lifetime intervals from the order of the blocks, one location for each value. The debug form takes the first free register; the release form adds weights, hints, splitting at calls and holes at loops (below).
- **The debug form, as built.** The linear scan runs on the SSA IR itself: one interval for each value, from its definition to its last use, widened over each block where the value is live. Nine registers hold values: rbx, r12 to r15 (callee-saved) and rsi, rdi, r8, r9 (caller-saved); a value whose interval holds a call takes a callee-saved register or a slot of the frame. rax, rcx, rdx, r10 and r11 hold no value: the code of each instruction uses them, so a division, a shift, the moves of a call and the moves of the phis need no care. Constants and the addresses of stack slots are no values with a place: the code writes them where they are used. A critical edge to a block with phis gets a block of its own for the moves. Each procedure keeps rbp as its frame pointer, because the stack traces of modus walk it.
- **The release form, as built.** The same linear scan on the same intervals, with these changes, each one under the release mode only, so the debug code keeps its bytes:
  - **Weights.** Each value weighs its definition and its uses, each one 8 times heavier for each loop around it (the loops come from the back edges of the order of the blocks). When each register is taken, the lightest value that holds one goes to the frame for its whole interval, if it weighs less than the new value. Without weights, the values of an inner loop came last and found no register: each one was a store and a load in the frame.
  - **Splitting at calls.** The values live across each call come from the liveness, not from the single interval, which held calls in its holes. A value that a call crosses takes a callee-saved register; else a caller-saved one (rsi, rdi, r8, r9, an xmm register) when a store and a load at each call it crosses weigh less than its uses: the code stores it to its slot before the call and loads it after. Else the frame.
  - **Hints.** A value takes, when free, the register of the phi that reads it, of the first operand of a two-operand instruction that ends there, or of an operand of its own phi. The increment of a loop counter takes the register of the phi of the counter even while the interval of the phi holds it: the phi is dead from the increment to the end of its block, and not live out of it (a hole). Each of these saves a move.
  - **Holes at loops.** When each register is taken, a holder that the loop around the new value does not read lends its register for that loop: the new value takes it, as in a hole of a phi, and the holder keeps it before and after the loop. The holder still has one register and one slot: its definition stores it to the slot, and each exit of the loop where it is live loads it back (`hole_loads`). An SSA value never changes, so the slot is right at each load, and no move goes on an edge. The loop is the outermost one around the new value that the holder does not read and that starts after the holder; its cost, the store and the loads each by the depth of its block, must weigh less than the new value and than the victim of a whole spill. The values inside the loop that come after take the register for free. A call in the hole does not save the holder: its register holds another value there.
  - **What a hole does not do**: a value that lives after the loop (an accumulator) cannot take a register in a hole, since the holder needs it back there; a parameter, a vector, and a value that must leave its register where no loop is around the new value (before a loop, where its values and the constants of the loop are live at once) still go to the frame for their whole life. These need the splitting of the form of Wimmer, refused below.
  - **No place for a value that nothing reads**: a call with no used result writes rax only. Nor for an integer comparison whose flags the next instruction takes (a branch, or a select): it writes no register, and in a loop with nine live values it took the ninth register.
  - **The order of the blocks** visits the false side of a branch first, so the body of a loop follows its header: a turn takes one jump, not two.
  - **The jump to a test runs the test.** A jump to a block that, after its phis, is only an integer comparison and its branch (the header of a `for`) emits that comparison and that branch in its own place, after the moves of the phis: the state is the one the block starts with. A turn of the loop then takes one branch back to the body, not a jump to the header and a branch out of it. Measure (perf, user instructions and cycles): matmul 1,224 M to 1,089 M instructions, the same cycles; sort 1,247 M to 1,197 M instructions and 1,514 M to 1,480 M cycles; nbody 3,845 M to 3,740 M instructions.
  - **Refused: loop headers on 16 or 32 bytes** (long nops before the header, each procedure on the same bound). No benchmark measured a gain: sort ran 316 ms with no alignment, 322 ms on 16 bytes and 321 ms on 32, the others the same to 1 ms. The nops run each time the loop is entered from above, and an inner loop is entered at each turn of the outer one. The time of sort moves by 3% with the place of `insertion_sort` alone, the same bytes at another address: the measure of a change of the code of sort holds this noise.
  - **Selection.** A load or a store takes its displacement and its index (`addresses_fold`) into one memory operand, and writes or reads the register of its value, an xmm register for a float. A float operation works in the register of its result (d = a, then d op= b, a and b swapped when b holds d and the operation commutes), and `sqrt` reads and writes registers.
- **Refused: interval splitting in the form of Wimmer** (a location for each range of an interval, moves at each split and at the edges). Each read of a location in the selection would depend on the position, and the edges would need moves at the end of a block or the start of its successor. The weights, the hints, the holes of the phis, the splitting at calls and the holes at loops gave the measures of "The state of the optimisations" with one location for each value, its register and its slot. What a hole does not do (above) stays in [../../../ROADMAP.md](../../../ROADMAP.md).
- **Encoding** writes the bytes from tables of the forms of each instruction, with relocations to the symbols of the output.

## Outputs and debug information

The compiler gives the code, the symbols, the relocations and the debug facts. The formats of modus are written by the writer of modus, which the build program runs ([outputs.md](outputs.md)).

- **Debug information never changes the code.** The debug facts are a side table that the passes keep, and no pass reads it to decide. The check: each output built with and without debug information is the same bytes.

## One workspace, many outputs

A build of modus is one workspace with 188 outputs, not 188 compiles.

- **A source module is parsed and typechecked once** in a workspace, whatever the count of outputs that import it. `modus:system` is in most modules of modus: one typecheck instead of one for each module.
- **An output names its root**: a source module with its exports and its entry. The output gets each procedure and each datum that its roots reach, computed on the call graph after `Typechecked_All`.
- **A procedure is generated once, and placed many times.** Its machine code reaches other symbols only through relocations, so the code does not depend on the output. Each output copies the bytes and resolves the relocations at its own offsets. A polymorphic instance follows the same rule.
- **The options of the code are the options of the workspace** (target features, mode). Two outputs that need other options are two workspaces, which share nothing.
- **The messages `Output`** come in the order of `output_add`, one for each output.

## Determinism

The output is a function of the inputs. The rules:

1. **The order of an output is the order of the source**: source modules in the order of the inputs, files by path, declarations by offset, instances by the order of their first use in that same order. Never the order of completion, of an interned index, of an address, or of a hash table.
2. **A hash table is never walked to make an output.** A table whose entries reach an output has an array in the order of rule 1 beside it.
3. **Each unit writes its result in its own slot**, chosen by its stable index. The place phase reads the slots in order.
4. **No address and no time** in an output.
5. **No order of the evaluation of C.** The arguments of a C call run in an order that the compiler of the compiler chooses. A call with two arguments that each make a value gives other numbers of values under clang and chibicc, so other registers. Each value is made by its own statement; the test of the two builds finds a fault of this kind.
6. **The test**: [../features/metaprogramming.md](../features/metaprogramming.md), "Determinism": 1 thread, 16 threads, and shuffled schedules give the same bytes.

## The state machines

The unit, the workspace, the wave, the windows of modification, a run of the interpreter and the arenas each follow a table of transitions: [state_machines.md](state_machines.md).

## The job system

- **One queue for each thread**, with stealing from the others. A job is a record with a procedure and a unit.
- **Threads** come from the system file of each platform: `threads_linux.c` (`clone` with a stack from an arena), `threads_modus.c` (the threads of a process of modus).
- **Atomics**: compare-and-swap and exchange only, the builtins that chibicc gives (`atomic.h` names them for clang and chibicc).

### The state of the job system

- **The first form is one shared counter, not queues with stealing** (`src/jobs.c`). A batch is a count of jobs; each thread claims the next index with `lock xadd`. Jobs of the code of procedures are small and of even cost, so stealing would add work and no balance. Stealing comes with the units of the typecheck, whose costs differ.
- **A pool that lives**: the workers start at their first batch and sleep on a futex between batches. A thread started for each batch cost more than the work of a batch of 1,024 procedures.
- **Threads and atomics are assembly** (`system_linux.s`): `clone` with a stack from `system_reserve`, `lock xadd`, and `fs:0` as the thread pointer. chibicc has no inline assembly and no atomic builtin that clang shares, so `atomic.h` was refused for this file. The thread pointer is the `Thread_Context` of the thread: `scratch_begin` reads it, so each worker has its scratch arenas.
- **The code is the first parallel phase: lowering, the passes and the encoding.** A job lowers one procedure and encodes it. Its data (strings, constants of bytes, places of bounds checks) goes to a piece in the arena of its worker, in `SECTION_PIECE`, with the pointers inside it in a list; its errors wait in the piece. After the jobs of a batch of 4,096 procedures, the pieces go to rodata and the errors to the diagnostics, then the code is joined with its calls and references moved, each in the order of the procedures.
- **What the jobs share they only read.** The globals that lowering may address (the variables of the files, the constants in memory) get their places before the first batch, in the order of the entities; `data_global` faults if a job asks for one that has none. Strings are not interned across procedures in this phase: two procedures with one string have two copies, the price of no shared table.
- **An instance of a polymorphic procedure lowers on the calling thread**, before the jobs of its batch: its lowering copies its snapshot into the facts of the nodes that all of its instances share. For the same reason the release mode does not inline an instance, at any thread count.
- **The parse of a large file in chunks.** After the lexer, a scan of the tokens cuts the declarations of a file at a semicolon of depth 0 past 16,384 tokens (`--chunk-tokens`), so the cuts depend on the tokens only. Each chunk parses on a thread into a range of nodes and of `extra` that its count of tokens bounds (2 nodes for a token, 12 words for a node; past the bound the compiler stops with a fault). The ranges leave holes: nodes of kind NONE that nothing names, and words of `extra` that nothing reads. The join takes the declarations of the chunks in order, and reports only the first error of the first chunk that failed, as the parse on one thread does. Two files parse one after the other: a program of many small files gains nothing yet, which the parse of the files on the jobs gives later.
- **The parse in chunks gives the same output bytes** as the parse in one piece: the corpus and each test file compile to the same code with and without chunks, which the project test checks with chunks of 64 tokens.
- **The files of a source module lex and parse on the jobs** (`lex_files`, `parse_files`): the files of a folder are read in order, then each lexes into a buffer of its own and parses into ranges of nodes and of `extra` that its count of tokens bounds. The join, in the order of the files, copies the tokens, records the ranges of the nodes, checks the name of the module (shared by the files, so the jobs do not write it), and reports the first error, as files parsed one after the other. A lexer error lexes the files again one by one, for its diagnostic. A module of one file keeps the chunks of the file: the jobs do not nest. Measure (2026-12-05, the corpus cut into 64 files of one module, load 30 to 35): 0.36 to 0.88 s on 16 threads, 0.67 to 1.9 s on 1, the same output bytes as the single file.
- **`extra` grows to twice its room at least**: the parse in chunks grew it to the bound of each file, so a module of 64 large files copied all of `extra` 64 times, 6 to 12 s for the corpus in 64 files.
- **A cut never follows an attribute on its own line**: the new line ends the attribute with a semicolon, and the declaration after it owns the attribute.
- **The lexer of a large file in chunks**: a chunk ends after a new line past 256 KB (4 bytes for each token of `--chunk-tokens`) whose next byte starts a name, so the first token of a chunk reads nothing of the tokens before it (the semicolon at a new line and `.5` after `.` read the token before). Each chunk lexes on a thread into its own buffer; the buffers join in order, with no change, since a token holds offsets in the text and names nothing. A chunk that a token runs over (a block comment, a raw string) or that fails makes the file lex again in one piece, so the tokens and the errors are always the ones of one piece.
- **`extra` keeps room after the ranges**: one growth after the parse copied the holes too, 480 MB on the corpus, and doubled the time of the parse.
- **`--threads N`** (0, the default: one for each processor) and **`--schedule-seed N`** (a shuffled order of the claims). The project test compiles each test file with the default, with 1 thread, and with 16 threads in a shuffled order, and wants the same bytes.
- **Measure** (2026-12-05, the corpus of 1,000,000 lines, a host at load 35 to 65 on 16 processors, three runs, `formula --threads N measure`): the code phase 434 to 544 ms on 1 thread, 235 to 360 ms on 4, 176 to 204 ms on 16; lex to code 0.97 to 1.08 s on 1 thread, 0.71 s at best on 16, so 1,410,000 lines per second. With the parse in chunks (2026-12-05, load 55): the parse 170 to 300 ms on 1 thread, 41 to 58 ms on 16. With the lexer in chunks too (load 32, three runs): lex to code 0.53 to 0.71 s on 1 thread and 0.327 to 0.345 s on 16, so 2,900,000 to 3,060,000 lines per second; the check, 145 to 190 ms on one thread, is half of it.

### The parallel check of bodies

- **A typeid is the index of its type + 1**, and the check of a body interns the types that it names first (a slice, a pointer, an instance). Bodies that intern on many threads into one table would number the types by the schedule, and `typeid` values, so the output, would change.
- **The check of bodies is speculative** (`bodies_speculate`, `src/check_declaration.c`). Once every declaration of the files has its type, each body that no check started gets ranges of entities and of constants from its count of nodes (a quarter and a half of it), and checks on a thread with the shared state frozen. Its first write to shared state fails it: a new type or field (`types->frozen`), a new procedure, an instance, a `#run` or an `#insert`, a diagnostic, the resolution or a flag of a declaration that it does not own, a range that is full. The failure is a flag of the thread (`speculation_fail`); the check goes on to the end of the body and writes the last entity, constant, type or fields, which nothing reads.
- **A failed body leaves nothing**: its ranges, its marks of the context and of the breaks are cleared, and the loop on one thread checks it again, in the order of the procedures, as before. A body that passed read only what existed before the jobs. So the types are made on one thread only, in the order of the procedures, and their numbers are the ones of a check on one thread: the output of the corpus and of each test file is the same bytes as before the speculation.
- **Refused: pending tables for each body, joined with a rewrite of their indices.** They would let a body that makes a type pass too, at the price of a rewrite of the facts of its nodes. On the corpus every body passes the speculation (230,769 of 230,769), so the rewrite would gain nothing yet.
- **The context calls** of a body that passed go to a list of its worker, and join the list of the program in the order of the procedures.
- **The declarations of the files stay on one thread.** To resolve `foo :: proc() {...}` registers a procedure, a write to shared state, so each declaration of a procedure would fail a speculation. A registration deferred to the join would pass, but the order of the procedures, and so the bytes of the code, would change against the check on one thread. The resolution takes 61 to 92 ms of the corpus and the scopes of the files 35 to 51 ms; they wait for the units of the typecheck.
- **Measure** (2026-12-05, the corpus, load 20 to 46): the speculative check of the bodies 211 to 339 ms on 1 thread, 83 to 99 ms on 16. The rest of the check, the declarations of the files (the signatures of 230,769 procedures), stays on one thread: 150 to 240 ms.

## The state of the optimisations

- **`--release` runs the first passes** (`src/optimize.c`), after the lowering of each procedure, in rounds until nothing changes (8 at most):
  - the folding of integer operations on constants, with the identities `x + 0`, `x * 1`, `x * 0` and their neighbours;
  - `select` on a constant, and the bounds checks that the constants prove;
  - a branch on a constant becomes a jump; the edge that goes leaves the predecessors of its block and the operands of its phis;
  - the blocks that no edge reaches, and the phis of one value;
  - then the values that nothing uses. A volatile or atomic load (`LOAD_VOLATILE`), a division and each instruction with an effect stay; a plain load goes, as in LLVM.
- **Inlining** (`src/inline.c`): a direct call whose callee, lowered and folded, has 24 instructions at most and no `push_context` becomes a copy of the blocks of the callee. The block of the call splits, the parameters become the arguments, and each return jumps to the block after the call, with a phi for each result when there are several returns. The calls go in rounds by depth: the first takes the calls of the lowered body, each next one the calls in the copies of the round before, in the order of their values, 3 rounds at most, and no copy once the procedure grew by 1,024 values plus 4 times its own count: a recursion stops there. A procedure called once in the program (`procedure_call_counts`, from the calls that the closure of the context records) is copied up to 160 instructions; its own code then goes unused. A call in a `push_context` is not in that record, so a procedure called there and once outside is copied once and called elsewhere: only its size grows. The folding runs again after. Measure (hash, the least wall time of 9 runs): `random_next` in the copies of `key_next`, 0.220 s to 0.187 s; `insert` and `find`, called once, 0.189 s to 0.166 s.
- **Scalar replacement** (`src/optimize.c`, before the folding): a stack slot whose uses are loads, stores and a zeroing of the whole slot, at constant offsets with one type for each offset, becomes SSA values, one variable for each offset, with phis where the edges join (Braun et al.). An address that goes anywhere else keeps the slot in memory. Before it, a copy from a slot that only its own block wrote, and that nothing else reads, becomes the same writes to its target: a compound literal copied into a variable stops holding the variable in memory.
- **If-conversion**: a branch whose two sides meet at one join, each side being the join itself or a block of at most 4 instructions that can run on any path (no effect, no trap, no load), becomes those instructions, a `select` for each phi of the join, and a jump. Phis of floats keep their branch: the `select` of the backend works in integer registers. Measure (perf, 20,000,000 calls of an inlined clamp): on random inputs 712 M cycles before and 501 M after, branch misses 12.9 M before and 4 thousand after; on inputs that the predictor learns, about 3% more cycles, from the loads of the three operands of each `select` in the backend.
- **Merging of blocks**: a block that ends with a jump to a block with no other predecessor takes its instructions. Inlining and if-conversion leave such chains; the backend already drops a jump to the next block, so the merge changes the IR that later passes see, not the bytes.
- **The phis of a block lead it**, but a pass can make one NOP in the middle of a round; each walk over the phis skips the NOPs, and the NOPs leave the blocks before the if-conversion.
- **The selection works in the registers of the linear scan**, in both modes: an integer operation writes the register of its result (d = a, then d op= b, with b swapped or moved to rcx when it holds the register of d), a constant of 32 bits becomes an immediate, a shift by a constant under the width an immediate shift, a comparison that only the next branch reads leaves its flags to a `jcc`, and a `select` a `cmov` into the register of its result. Measure (perf, cycles, before and after): debug 833 M to 701 M and release 466 M to 235 M on the inlined calls, release 724 M to 237 M on the random clamp, release 320 M to 149 M on the local record; the code of the corpus of 1,000,000 lines falls from 9.15 MB to 6.23 MB, and the debug build is not slower (978 ms before, 868 ms after, the best of 3).
- **Vectors and SSE** (`vector` of the IR): an operation on a `#simd` of 16 bytes that SSE2 has (add, subtract, and, or, xor, and_not on integer lanes; the product of 16-bit lanes; the four operations on f32 and f64 lanes) is one instruction of memory to memory: `movdqu`, the operation, `movdqu`. The interpreter runs it lane by lane. The values stay in memory, as the debug mode keeps every vector: an IR of values of 128 bits would need them in the interpreter too. Integer division, shifts and the product of 32-bit lanes (`pmulld` is SSE4.1) keep their lanes one by one.
- **The writes that a load of 16 bytes reads are of 16 bytes**: a literal of constant lanes is 16 bytes of rodata, and a copy of 16-byte pieces up to 128 bytes is `movdqu`. Lanes stored one by one and loaded whole wait for the stores (no store forwarding): the first form ran slower than the lanes.
- **The release mode keeps vectors in xmm registers** (`vectors_promote`): after a first folding (so the addresses of lanes are slot + constant), each SSE operation becomes its value form (`vector_load` of its operands, `vector_value`, `vector_store`), and a slot of 16 bytes that only vectors use (whole loads and stores, copies of 16 bytes, its zeroing, loads and stores of its lanes) has each use as a whole load or store: a lane read is a `vector_extract` of a load, a lane write a load, a `vector_insert` and a store. Scalar replacement then makes the slot values of `v128`, one field at offset 0, with its phis. The interpreter never sees these values: a run runs the IR of the debug mode.
- **The backend keeps a `v128` where a float goes** (xmm8 to xmm15, xmm2 to xmm7 when no call touches it), or in 16 bytes of the frame. A lane goes in and out through 16 bytes of scratch in the frame: SSE2 has no insert and extract of each width. The phis of vectors move before the others, in parallel, with xmm1 to break a cycle.
- **Measure** (perf, 20,000,000 turns, release, the least of 3 runs taken in turn with the compiler before): 4×i32 276 M to 143 M cycles, 8×i16 425 M to 232 M; 4×f32 464 M before and after, bound by the latency of its chain of a multiply, an add and a divide.
- **i128 and vectors in registers**: the debug lowering keeps an i128 and a `#simd` value in a slot, word by word or lane by lane; scalar replacement turns those slots into one SSA value for each word or lane, so a loop on them holds no load and no store in the release mode.
- **The product of two words** is `multiply` for the low word and `multiply_high` for the high word, one `mul` of x86; the form with four products of 32 bits took 15 instructions more. Measure (perf, a loop of 20,000,000 products of i128): debug 1,400 M to 804 M cycles, release 392 M to 250 M.
- **Floats in xmm registers**: the linear scan gives a float that no call crosses one of xmm8 to xmm15, in both modes. No argument goes to those registers, so the moves of a call never write over a source; each xmm register is caller-saved, so a float that a call crosses stays in the frame (the release mode may keep it in its register and save it around each call). The integer paths see no xmm register (`register_of`): they read and write a float through `movq`. A float operation of the debug mode computes in xmm0 and reads its second operand from its own register. Measure (perf, 20,000,000 turns of a float series): 594 M cycles before, about 270 M to 330 M after on the noisy host, with 661 M instructions in both modes.
- **Value numbering** (`values_number`): the dominators come from the algorithm of Cooper, Harvey and Kennedy over the reverse postorder; then, in that order, a pure instruction (one that cannot trap) equal to one whose block dominates its own gives way to it. Equal: the same operation, type, flags and operands after the replacements before it; an operand that is a constant counts by its type and its bits, as each constant is a value of its own. The table is open addressing on a hash of those, and stops taking values when half full.
- **The cause of the slow release code of nbody** (1.45 s against 0.92 s in debug): value numbering compared constants by their value, so `add v0, 8` never met another `add v0, 8`. The motion of invariants then moved 16 copies of each address to the entry, each one live over the whole loop: the integer values of the loop found no register, and each one went through the frame. With the constants by their bits, the copies merge.
- **The loads of a parameter in memory are pure** (`pure_loads_find`): a parameter takes no assignment, and a body that takes the address of one writes a copy (lower), so no body writes the memory of an argument. The lowering marks such a parameter (`PARAMETER_IN_MEMORY`); a load from it or from it plus a constant numbers and moves out of loops as a pure instruction, when each use of the address is a load, the source of a copy, an addition of a constant, or the parameter itself as an argument in memory of a direct call. A slice parameter reads its header once, not after each store.
- **Addresses in the instruction** (`addresses_fold`, after the numbering): a load or a store whose address is a word plus constants, then plus an index times 1, 2, 4 or 8, takes them as its displacement and its index; the additions and the products then have no use and go. The motion of invariants then no longer holds an address for each field over a loop.
- **Divisions by a power of 2**: an unsigned one is a shift or an and; a signed division of 64 bits adds 2^k - 1 to a negative dividend, then shifts. A narrower signed one keeps `idiv`: the logical shift of its sign bits would read past its width.
- **Motion of invariants** (`invariants_hoist`): for a loop header with one block from outside that ends with a jump to it, each pure instruction of the loop whose operands all come from outside the loop (or are constants, data, slots) moves to the end of that block, 16 at most for a loop, inner loops first. Only instructions that cannot trap move: the loop may run no turn. A header with two blocks from outside keeps its instructions: there is no preheader to make yet.
- **Measure** (perf, release, the least of 3 runs taken in turn with the compiler before): a loop with an invariant and a repeated product, 263 M to 209 M cycles and 1,152 M to 802 M instructions; the other benchmarks the same.
- **Constants out of loops**: after the last folding, a constant that costs more than an immediate (a float other than 0, an integer past 32 bits) and that a block on a cycle reads gets one copy (`convert` to its own type) in the entry; the loop reads the register of the copy. The blocks on a cycle are the ones that reach themselves; a procedure of more than 4,096 blocks keeps its constants. At most 6 float and 4 integer copies, the ones that the loops read most: with no bound, 12 copies of a loop of vector lanes took xmm8 to xmm15 and its values went to the frame, 1.8 times the cycles.
- **Floats take xmm2 to xmm7 too** when no call is in their interval, not even as an argument, and they are no parameter; xmm0 and xmm1 stay the scratch of the float operations. The release mode computes in the register of the result ("The backend", "The release form, as built").
- **Measure of the release allocation** (2026-12-01, the executables of `benchmarks/`, the least wall time of 5 runs taken in turn; debug, release before, release after, C): nbody 0.92 s, 1.45 s, 0.25 s, 0.21 s; matmul 0.32 s, 0.29 s, 0.05 s, 0.03 s; sort 0.52 s, 0.53 s, 0.32 s, 0.30 s; hash 0.30 s, 0.29 s, 0.23 s, 0.14 s. In steps on nbody: the constants in the numbering 1.45 s to 0.80 s; the pure loads of the parameter and the addresses in the instruction to 0.33 s; the float operations in their registers to 0.25 s. On matmul, the weights 0.23 s to 0.11 s, the index in the instruction 0.09 s to 0.06 s, the order of the blocks 671 to 431 million cycles. The compile of the corpus in release mode on 16 threads: 0.78 to 0.84 s before, 0.86 to 0.89 s after; the debug compile is the same.
- **Measure of the inlining in copies, the holes at loops and `r15`** (2026-12-01, the executables of `benchmarks/`, the least wall time of 7 runs taken in turn on one core; before, after, C): hash 0.220 to 0.242 s, 0.165 to 0.172 s, 0.144 to 0.150 s; matmul 0.054 s, 0.054 s, 0.030 s; nbody 0.248 s, 0.247 s, 0.213 s; sort 0.325 s, 0.322 s, 0.300 s. User cycles (perf, the least of 5): hash 740 M to 547 M, matmul 239 M to 240 M, nbody 1,157 M to 1,152 M, sort 1,497 M to 1,481 M; C 477 M, 128 M, 994 M, 1,378 M. The loops of matmul now hold each value in a register, with one branch for each turn: the rest of the gap is the vectors of SSE2 that clang uses (two lanes for each `mulpd`). In sort, `#no_bounds_check` gives `r15` to `quick_sort` ([../features/context.md](../features/context.md), "The state of the compiler"), and the bounds of the partition keep their registers outside its loop: the accesses to the frame fall from 38 to 12, but the time moves less than the noise of the place of the code. nbody had no value in the frame before. `formula --threads 16 --release code build/corpus.fm`, both compilers built with `-O2`: 0.32 s before and after.
- **A comparison next to its select**: a comparison that one select of its block reads, and nothing else, moves just before it. The backend makes the two one `cmp` and one `cmov` on the opposite condition: the values of the select load after `cmp` with moves that keep the flags (0 is `mov r, 0`, not `xor`). A clamp becomes two `cmp`, two `mov` and two `cmov`. Measure (perf, 20,000,000 turns, release): the random clamp 256 M to 172 M cycles and 522 M to 322 M instructions; the inlined calls 209 to 247 M to 171 to 185 M cycles; the float series 662 M to 542 M instructions, the same cycles: its chain of float operations bounds it.
- **Floats do not fold**: their rounding is the one of the processor at run time, and a fold in C on the host can differ.
- **The interpreter runs the IR of the debug mode**, so `#run` gives the same values in both modes.
- **Each test runs in both modes**: `formula test` checks each `run` line on the debug build and on the release build.
- **Measure** (2026-12-04, host load 70 to 240, the best of 3 runs): a loop of 200,000,000 calls of two small procedures, 2.79 s in debug and 1.30 s in release; a loop of 300,000,000 turns on an array, 3.62 s in debug and 2.28 s in release. A loop of 300,000,000 turns on a local record of two fields: 1.52 s in debug and 0.79 s in release, the record in registers. The jumps between the copies stay, until a pass merges the blocks.

## Refused forms

- **An IR for each level** (an AST IR, a high IR, a low IR). Each IR is a translation and a set of passes to keep. One SSA form, then machine instructions.
- **A tree of pointers for the syntax.** Each node then costs 3 to 5 pointers and a call of an allocator; the flat array costs 12 bytes for each node.
- **Graph colouring for the registers.** Better allocation on some procedures, at many times the cost. The bound of the code is 1.5 times LLVM, not equality.
- **One workspace for each module.** Each workspace parses and typechecks its imports again: `modus:system` 188 times. The workspaces of Jai are isolated in this way; a build of a whole system needs the sharing.
- **Incremental compilation** (a cache of the results of each declaration, invalidated by the changes). A cache of a compiler is a second state to keep true, and each fault of its invalidation gives a build that the source does not explain. At the debug target, the whole `src` of modus compiles in about 0.6 s. Jai has none either.
- **One mode for both targets.** An optimising build at 1,000,000 lines per second is past what any optimising compiler measures; a build with no optimisation misses 1.5 times LLVM. Two modes of one pipeline keep both targets.
- **A second backend for debug** (as the backend of Jai beside LLVM). Two backends drift apart, and a fault of one is not a fault of the other. The debug mode is the release pipeline with passes turned off.
- **Text of an assembler as the output of the backend.** It costs a print and a parse of each instruction, and the in-memory runner of the tests needs the bytes, not a text ([outputs.md](outputs.md)).
