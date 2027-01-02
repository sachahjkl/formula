# The architecture of the compiler

## Assignment to a parameter

Check each named target against the resolved local, including each target of a list or a returned tuple.
The parameter flag belongs to that binding. A shadowing local can have the same name, and a probe can allocate different slots.
Use the live local ranges in both allocation directions. An expansion binds its arguments to ordinary locals in the caller.
Writing a field or a slice element leaves the binding intact. Classify bulk slice writes before checking for rebinding.

## Reuse of the body checker

A declaration can borrow a stack slot that another check just used. Start each body with empty state.
The same file and node numbers can denote a different operand on the next call.
An old assignment target can turn an indexed read into a write or send the checker outside the new syntax tree.
Clear the state as a unit so a new field cannot inherit the earlier check's value.
Keep the inline scope storage at the end of the record. The counts guard the arrays and the hash index initializes its buckets on activation.
On amd64 the reset writes 2,000 bytes instead of 29,392. On the 230,779-procedure corpus, three alternating checks on one core used
1.91 billion user cycles at the median with separate storage and 1.98 billion with a full reset. The compiler source gave overlapping ranges.

## Completion work

Dispatch node visits and lists in the walk that owns the pending stack.
A list schedules its remainder before it visits the current statement or expression.
Visit the sole child of a transparent node directly when the parent needs no truth result or continuation.
Bare identifiers, scalar literals and `context` need no visit unless the walk requests their truth.
Control operations still use the pending stack so a branch, call or cleanup cannot change the order of visits.

## Defaults of fields and named results

A named result is a local. Initialize it once on entry, before the body can read it.
Each initializer sees parameters and earlier results. Reserve all result slots before checking the expressions.
This keeps temporary values outside the contiguous range used for returns.
A worker publishes local references only inside a body. Check procedures with result defaults on the coordinator
because those expressions belong to the signature. Include their calls when checking effects and reachability.
A partial return takes the remaining named results from those locals, after the explicit expressions run.
Only results with declared defaults can be omitted from a nonempty list. A final error also permits implicit success.
Count the values of a forwarded call separately. Capture the tuple before updating locals for deferred statements.
This keeps a swap valid and prevents a deferred assignment from changing the captured result.

A field default is a constant of the declaration, with the type arguments of that instance.
Build the initial value in layout order using the constant object writer. It preserves relocations and column storage.
A declaration without an initializer and an empty literal use the same value.
Only a bare `{}` takes its type from the destination. `Item {}` still constructs an `Item`.
Apply the declared conversion to that value before storing a field default.
In particular, an `any` field initialized with `Item {}` exposes the type ID and data of `Item`, even when every member is zero.
Explicit fields replace their defaults, including when the supplied value is zero.
An uninitialized declaration skips this step. A field marked `---` suppresses the nested default.
Thread-local storage must start at zero. Reject a type that requires a default object there.
Overlapping views cannot own defaults because two views can specify different bytes for the same location.

An array declaration describes repetition. Keep its element default once.
For native storage, fill repeated cells with an IR loop. In column storage
each column repeats its own field. Only a constant or an interpreted value
needs the full array in compiler memory. For an interpreted global, repeat
the first initialized cell directly in the destination. A second array in
the checker's arena would outlive the evaluation.

## Purpose

- **The compiler** reads Formula source and writes x86-64 machine code for Linux, Windows and Modus, and WebAssembly modules.
- **Release self-build**: exceed 1,000,000 lines per second at the median on `workhorse` with 16 threads and no compiler cache. Keep the [measurement and code quality limits](speed_budget.md).
- **This file describes the self-hosted compiler** in `src/`: `src/checker`, `src/ir`, `src/codegen`, `src/commands` (the commands as procedures), `src/trace` (the trace of the compiler: its spans and its events) and `src/sinks` (what reads the trace: the display for a terminal, a pipe and JSON, `formula measure`, the timeline of `--trace`) and `src/driver` (the command line), with the lexer and the parser in `library/lang` ([selfhost.md](selfhost.md)). The seed chain has its own design ([bootstrap_seed.md](bootstrap_seed.md)).

## Constraints

- **Formula and its library only.** The compiler is Formula code on `std:*`. It links no C library and runs no external assembler or linker.
- **Two compilers build it.** The seed compiler `seed` builds `src/bootstrap`; then the compiler builds itself. So the code of `src/` must stay inside what `seed` compiles. A fault of `seed` shows as a difference between the fixed points ([selfhost.md](selfhost.md)).
- **The same bytes for the same inputs**, for each count of threads and each schedule ("Determinism").
- **One compile builds many outputs** for modus ("One workspace, many outputs").

## The two modes

Both modes lower checked procedures with `ir.lower_procedure`.
For native targets, `backend.legalize` expands operations that the target cannot select directly.
Debug uses the legalized IR. Release runs `ir.optimize_release` before register allocation.
Both modes use the same register allocator and target selector.

`emit_procedure` in `src/backend/parallel.fm` sends explicit `#asm` bodies to the amd64 assembler.
For other native procedures, a refusal during lowering, legalization or allocation stops the build.
Report the procedure and the reason in symbol order. A second implementation of a rejected construct can hide disagreements between modes.
See [one IR](one_ir.md).

The modes share the [language rules](../features/language.md), including bounds checks and arithmetic.
Debug also checks some programmer promises, such as disjoint slice arguments to `#no_alias`.
Lowering marks these checks so `opt_debug_checks_remove` can remove them in release.
Compare results on programs that meet their promises. Compare executable bytes within each mode across thread counts and schedules.

## The pipeline

| Phase | Code | Unit of work | Parallel | Output |
|---|---|---|---|---|
| Load text | `checker/loader.fm`, `std:lang/lexer`, `std:lang/parser` | File or file chunk | Yes | Syntax in `Program.files` |
| Load a verified graph | `checker/frozen.fm`, `checker/syntax_snapshot.fm` | Captured file | Parallel decoding | Syntax in `Program.files` |
| Declaration collection and resolution | `checker/decls.fm`, `checker/types.fm` | Module, declaration | Procedure signatures only | Symbols, types, layouts, constants, signatures |
| Procedure body checking | `checker/body_checking.fm`, `expr.fm`, `stmt.fm`, `poly.fm` | Procedure body | Yes, in waves | `node_types`, `node_symbols`, locals, instances |
| Context closure | `checker/stmt.fm` | Program | No | `uses_context` of each procedure |
| Top-level `#run` | `checker/decls.fm`, `checker/comptime.fm`, `ir/interpret.fm` | Directive | No | Compile-time effects and workspace operations |
| Reachability | `codegen/reachability.fm`, `codegen/reachability_batch.fm` | Symbol | Workers can scan batches | Procedures, globals and constant arrays reachable from the roots |
| Generate native code | `backend/parallel.fm`, `ir/lower.fm`, `backend/amd64/select.fm` | Procedure | Yes | Bytes, patches and deferred read-only data |
| Merge native code | `backend/parallel.fm` | Program | No | Code in symbol order, read-only data and patches |
| Write a native output | `codegen/workspace_img.fm`, `codegen/outputs.fm`, `codegen/pe.fm`, `commands/build.fm`, `std:binary` | Output | No | Image or file |
| Emit WebAssembly | `backend/wasm/emit.fm` | Module | No | WebAssembly module |

- **The data between stages.** Both inputs supply syntax for a `Program`. Lowering produces an `Ir_Function` for each checked procedure.
  Native selection uses `Register_Allocation` and records output in `Codegen` (`src/backend/state.fm`). See [one IR](one_ir.md).
- **Reachability.** Workers can collect references in parallel. The coordinator applies their marks in queue order.
  Keep the queue order independent of the worker count. It determines which references the compiler follows next.
- **Declaration waves.** A pending top-level condition or insertion can supply a name to an earlier declaration.
  Choose the wait policy before resolving symbols. Changing it during a wave makes unrelated declarations depend on source order.
  A closed build uses the same waits as a workspace until no declaration advances. Then it reports unresolved dependencies.
  An alias of a builtin can still name a declaration from a pending insertion in the same module.
  Resolve the alias and its uses against that declaration when it arrives. Preserve aliases of unshadowed builtins.
  Do not postpone the builtin calls that supply the insertion itself.
  At a fixed point, a generator can need the builtin through an alias. Let it use that alias.
  If the generator then replaces the alias target, report a circular dependency.
  Rebinding an already evaluated alias can change an earlier constant and repeat the effects of a `#run`.
  The program that resolves declarations owns the pending names for this wave. Nested checks must restore the previous wave.
  Keep this state out of the implicit context. The seed must build the checker before that context can be extended.
  A workspace can still receive additions. Both branches of a condition are declaration lists. An `else #if` has one item.
  An `else` block that starts with `#if` can have more items, all in the same scope.
- **Bodies on demand.** A build without a top-level `#run` checks the root module, owned modules, exports, initializers, tests and runtime roots. A graph walk finds dependencies with a Bloom filter of the names of each module. `formula check` still checks all concrete bodies.
  - Checking a body and emitting it are separate decisions. The checker can demand a body from a name before overload resolution. Keep diagnostics for checked bodies even when no instruction calls them.
  - A type query or expression probe contributes no runtime references. Stop at the query before reading its operands. Probes clear their bindings, so a lookup by spelling can otherwise invent a call.
  - `#procedure_of_call` binds a procedure value on the directive. Keep that target when the value escapes the inspection. The inspected call, its arguments and its omitted defaults do not execute.
  - A procedure constant can name an operator that has no identifier in the source. Follow its resolved symbol when checking dependencies. The file that owns the constant can otherwise have no body in the next wave.
  - Workers claim roots from one list. The first worker to mark a symbol scans its dependencies on a private stack. A mark assigns ownership, not a result, so relaxed atomics suffice. No worker waits for another stack. After the join, collect procedures in symbol order. Use the same walk with one worker for small inputs.
  - Before probing a module hash table, the token walk uses name lengths and initial bytes to reject unqualified names early. Qualified names still go through import lookup, which records use of the import. The token and AST walks then use the same membership test.
  - After each wave, direct references use their existing symbol. Only alias references walk the alias chain.
- **The build cache** (`src/commands/cache.fm`) skips the whole pipeline on a hit by key ([../features/modules.md](../features/modules.md)).

## Host paths

On Windows, lexical normalization reduces `D:.` to `D:`. Both name the current directory of drive D.
Join the first child or search pattern directly after the colon. A slash after the colon selects the drive root.
Use the same join for directory searches and for the source paths that test jobs open or rewrite.
On Unix, the compiler still joins a folder named `D:` to its child with a slash.

## Call expressions

- **A call identifies the callee before checking arguments.** A type conversion, a builtin and a procedure call each check their own arguments. Keep direct procedure lookup and builtin dispatch in their existing order.
- **The expression checker owns the common finish.** Calls and references return a type and a separate flag to continue there. An invalid type alone does not determine whether to record it. A failed check can leave the call type untouched. Expansions and compile-time note calls write their own type. `compiles` uses the expression finish without the check for a call that gives no value.
- **Check procedure effects after binding arguments.** An expansion returns before those checks. Keep the parser's expression depth limit and split call rules so unrelated argument checks do not share one stack frame.
- **Isolate borrowed captures before expression dispatch.** A probe in a procedure borrows the caller's closure state.
  Open its private journal in a small entry path. Only the checker that owns the journal enters the large expression switch.
  Otherwise each nested call holds two dispatch frames for one node and exhausts a 2 MiB stack before the parser limit.
- **Keep path-specific state out of expression dispatch.** A call can contain a unary or left arithmetic chain for each level the parser counts.
  A chain keeps its dispatch frame live while it checks operands. Route calls from the entry path after capture isolation.
  This avoids a second large dispatch frame per level and preserves deferred integer checks.
  Keep the state for directives, procedure literals, runs and fallible expressions in the procedures that check them.
  Test alternating probes and operators at the parser limit with a 2 MiB stack. A chain of calls alone misses the second frame.

## Memory

- **Arenas only.** An arena reserves address space with `os.arena_reserve`. Linux backs each page on first touch. Windows commits pages in 1 MiB increments. A phase resets an arena; it never frees one object.
- **Nested workspaces inherit the parent arena capacity.** A build program must accept the same project as direct compilation and inspection (4 GiB command arenas). A smaller host budget also applies to each child. The input source controls access only: a closed table still forbids disk fallback.
- **Nothing takes its largest size at the start** (decided by the owner on 2026-12-10). Windows counts each committed page against the commit limit of the machine, even a page that nothing touches; Linux counts only touched pages. A check of `tests/arithmetic.fm` took 1,675 MiB of its arena, as the tables of the checker (425 MiB), the pool of `#run` (a quarter of the arena, 820 MiB) and the arenas of the load workers (16 × 24 MiB) took their largest size: Windows committed 1,363 MiB for one thread, and the parallel tests committed 41.5 GiB in all and passed the limit of the CI machine. Each of them now commits as it fills, and a check of that file commits 40 MiB under Wine, 17 MiB of which is Wine.
- **The arena of the `Program`** holds the trees, the strings and the merged code until the end of the compile.
- **Source tables grow in the program arena.** Only the loader appends modules and imports. Keep IDs or values across
  import resolution because the next import can move both arrays. The checker adds files during expansion, insertion
  and unrolling while the enclosing check still holds a file pointer. Grow the file pointer array and keep the records
  at stable addresses. A speculative check can restore the count without moving a live file. Workers retry on the main
  thread before creating files. Size the loader wave and registration plans from the modules they visit.
- **Keep the `Program` header compact.** Workers copy the entire header. In each group, place table slices together and pair their counts to reduce padding. Keep flags together where their uses are related. Field offsets are internal to the compiler.
- **Reserve stable addresses for types, fields, symbols and locals.** The checker retains pointers into these tables across nested checks.
  The tags of `Source_File.node_symbols` leave 28 bits for a type or symbol, 29 bits for a field and 31 bits for a local.
  Zero means no symbol. Keep the all-ones index sentinel (`NO_INDEX_U32`) outside the tagged local range.
  The last local index is 0x7FFF_FFFE. Workers use the same bound before the join.
  Closure cells use untagged indices starting at the length of the local slice. Their exclusive end can equal `NO_INDEX_U32`.
  Reserve those ranges once. Commit pages on demand. A refused append must leave the count and every existing entry intact.
  The program owns the virtual memory reservation. Its worker copies borrow it. Both dense and sparse commits use offsets in that reservation.
  A Modus memory object holds at most 4 GiB. Keep that boundary in `std:os` so it cannot change the table layout or the index space.
  Never redirect a failed append to a spare slot. A caller can request many consecutive entries.
  The body checker keeps two disjoint waves of temporary types and fields outside the permanent ranges.
  A temporary type fits in `node_types` until the join rewrites it. In `node_symbols` it overlaps the expansion tag.
  A field offset can have any binding tag in its high bits. Keep the checked operand type for `offset_of`.
  The constant evaluator can then read the layout after the local scope has closed. Never cache an offset as a symbol.
  If a binding needs a temporary type, discard the attempt and check the body on the coordinator before publishing the binding.
  `program_destroy` releases the reservation and the program's private arenas.
  A command destroys its local program on every return, including a failed load. Releasing the command arena alone leaves the tables mapped.
  An observed build transfers ownership to its workspace. Keep its diagnostics and checked tables alive until the workspace owner releases them.
  A build that replaces its program first releases the old one. The final cleanup applies to the current program.
- **Grow the other tables by demand.** Reserving all possible 32-bit offsets for each table costs over 1 TiB of address space per program.
  Some hosts allocate bookkeeping memory for the whole reservation. Size the auxiliary tables from their live prefixes instead.
  Grow geometrically in an arena owned by the program. Old slices remain readable while a nested operation appends to the same table.
  Store an index across such operations. Look up the current slice again before writing, including after note evaluation and closure layout.
  Workers borrow published prefixes. A worker that needs more entries retries on the coordinator.
  A speculative expansion can write only to its own plan. Reserve the complete result before publishing its files or bindings.
- **Append a complete record or report failure.** Bound each count by its stored width and any tags in `Source_File.node_symbols`.
  Compute the end in a wider integer before narrowing it. A compile-time value and an expansion each use a 28-bit index.
  Index zero means no compile-time value. Bind a syntax node only after the value has a nonzero index.
  A failed append leaves the previous binding intact, even for a descriptor property checked inside `#for`.
  All three polymorphic argument columns share one count. Reserve each column and the instance before publishing a key.
  If an allocation fails, leave the live prefixes readable and report the failure at its source.
  A speculative worker can retry with the coordinator's storage. Only the coordinator records a terminal failure.
  A failed allocation says nothing about whether an expression compiles. Preserve its diagnostic across a probe and stop the check.
  Keep one diagnostic slot in reserve. The checker must explain a storage failure even when its own arena is full.
  A storage error uses a static message. This includes failures while checking contracts, replacements and lexical bindings.
  Report the first such failure once. Do not start another analysis with incomplete input.
  Each nested probe saves the error count and the state of the preceding diagnostic. Discard its ordinary errors together.
  If the probe runs out of storage, keep one error at every enclosing level. Never retry a failed allocation as a missing name.
  Each active expression probe borrows a separate checker. Keep its annotation, syntax and ABI buffers with that checker.
  Save the enclosing procedure symbol there too. A nested call can change the same symbol before the outer probe resumes.
  Nested probes keep all three buffers live until rollback. Restore annotations and release spills before returning the checker to the free list.
- **Keep dense table growth aligned.** On Linux, align the base addresses of the type and symbol tables to 2 MiB. After the first 2 MiB, grow each committed prefix in 2 MiB steps. Request transparent huge pages only for newly committed, full 2 MiB spans beyond that threshold. Keep small tables, field slabs, sparse worker ranges and Windows on the original policy. A declined hint cannot change the contents or the capacity of a table.
  - **An uncommitted page faults on Linux too.** Reserve the range without access. Commit each page before the first write.
    A read past the count can still reach unused space on a committed page. Check the index against the count before access.
  - **Keep sparse commits separate.** A body worker commits its own temporary pages through its copy of `Table_Memory`.
    It never advances the permanent prefix. A failed commit requests a serial retry before the worker touches a page.
    The signature resolver keeps temporary signatures in worker arenas. Only the coordinator adds their fields to the permanent table.
  - Refused: a commit at the first touch of a page, by a handler of the access fault (round of 2026-12-10). The kernel raises no fault for its own writes, so `ReadFile`, `recv` and each other call that writes into a buffer of an arena fail with `ERROR_NOACCESS` on a page that the program did not touch first; and a debugger stops at each first touch.
- **Each compiler worker owns its allocators.** `Compiler_Worker` in `checker/profile_jobs.fm` is caller-owned storage, stable until the join, and holds the handle, a contextful `proc(rawptr)` callback, its data, an optional `Profile_Job` and an atomic `finished` flag. The contextless trampoline starts from a fresh program context, makes one `memory.Growing_Arena` per worker from `os.page_allocator()`, installs `os.heap_allocator()` and `memory.growing_arena_allocator()` for the callback, and destroys the arena on every exit. After that destruction and the last read of the worker, it publishes `finished` with a release store. A successful join publishes the callback writes; if the native join fails, `compiler_worker_join` consumes the handle and waits for `finished` before it releases borrowed worker storage. The same join path runs with and without a profile; the job stays in `Native_Profile.jobs` and measures only the callback. Worker entries and callbacks do not push a fresh context. This keeps workers safe when the image has neither context defaults nor thread-local storage, as the seed ([bootstrap_seed.md](bootstrap_seed.md)). Linux declaration pages and the reachability batches use the same worker storage. Do not add a pool or heap-allocate a worker or job.
- **Each worker for loading, signature resolution or body checking owns an arena of the `Program`** (`program_worker_arena`), reserved at its first use and released by `program_destroy`. What a worker makes there (trees, names, signatures) lives until the end of the program. A fixed window cut from the arena of the `Program` took its whole size at once, 24 MiB for each load worker, of which 0.06 to 10 MiB is used. The chunks of one large file still get a window of the arena, whose size comes from the length of the chunk.
- **Each worker of code generation owns an arena** from the system (`codegen_worker_init`). A worker with less than 2 MiB left gives its next procedures to the main thread (`PARALLEL_WORKER_LOW_WATERMARK`).
- **Size the ordered merge from the worker results.** Reserve code space for aligned worker output before copying it. Keep normal buffer growth for code emitted on the main thread. Size the read-only data remap for the largest worker result. Release worker SSA scratch before reserving merge space; keep the shared inline forms and cache input alive through merge and cache publication.
- **Finish the image in the code buffer when it fits.** The ordered merge owns the buffer. After patching, the code already occupies the image prefix. Align new and grown encoder buffers to 16 bytes and clear all padding because the buffer can contain old bytes. Sort rebase offsets in place with `std:sort`, as the PE writer needs them in ascending order.
- **Check procedure patches from the symbol first.** A checked procedure with emitted code already satisfies the target check. Read the declaration only to distinguish a missing body from a missing emission.
- **Keep the ordered merge records compact.** The symbol walk consumes the next worker task for each checked procedure without an assembly body. Allocate a worker report only for a refusal, an explanation or a vectorization requirement. Replay read-only data operations directly from the worker log.
- **Store only the operands of each deferred read-only data operation.** The operation kind selects the active fields. Large compile-time values live in the same worker arena as the log.
- **Keep offsets distinct from worker indices.** A constant array already has its final read-only offset when the workers start.
  A literal in the same procedure still needs an entry in the worker log. Use the patch kind to identify that entry.
  All 32 bits of an offset belong to the image. Only the writer can decide if a relative reference reaches its target.
- **Reuse the last procedure name when writing check places.** Adjacent records often name the same procedure. Write each record as one block, and use an offset plus one to mark occupied table slots.
- **Reserve worker output without touching unused pages.** Growing a buffer in an arena keeps each old copy until the merge. Size the initial code, patch and read-only data buffers together. The normal worker budget covers one MiB of code before growth. Small explicit budgets still exercise the serial retry path.
- **The output walk keeps the current source file.** Most children stay in the same file. Change files for cross-file children and when resuming pending items from another file. Keep the same order of visits and marks.
- **`ssa_arena` holds the work of one procedure.** `ssa_emit_procedure` marks it before lowering and resets it after selection. The IR, CFG, liveness and allocation of a procedure live only while the compiler generates it. The inliner rewinds the work space of every shared preparation. Private preparations use their own arena.
- **Indexes, not pointers.** A type, a symbol, a file, a module, a node, an IR value and a block is a `u32` index. `Type_Id`, `File_Id`, `Module_Id`, `Value_Id` and `Block_Id` are distinct types. Reason: half the memory of a pointer, and tables that grow by a copy.
  Built-in type IDs never denote distinct types. Only a distinct declaration needs a walk through its underlying types.
- **Structure of arrays** where a pass reads in a loop, as in `Ir_Function` ("The IR").
- **The value arrays of a procedure take their size from its source** (one value for 4 bytes), so they grow once at most ([one_ir.md](one_ir.md), "Step 3, first round: debug through the IR").

## Interning

Repeated references to the entire `#load` resource share one writable image offset,
even after inlining. An empty file still needs an address and a trailing NUL.
Use the checked file identity to avoid scanning the resource at each use.
Resolve references from code and static data after procedure emission has fixed the size of the writable globals.
Put loaded bytes before the writable globals so zero-initialized globals can still use the zero-filled tail.
Neither host addresses nor worker order can choose the layout. Respect the alignment of each typed slice view.
Keep the file identity in constant aggregate fields that hold a direct view of the resource.
`::` fixes the address and length of a view. It does not copy the resource bytes.
An address-ordered index identifies the file and byte offset of a checked range.
Reserve a byte before and after each resource so empty views cannot meet at allocation boundaries.
Only the lookup uses host addresses. Resource IDs and the ordered emission still determine image layout.
An aggregate specialization uses the resource ID and view offset instead of serializing the backing bytes.
Concatenation owns its bytes. A static `cstring` view can share a resource only if it ends at the resource terminator.
`#run` results capture their run's bytes through the usual constant object rules.
Keep ordinary strings in read-only data.

Index ordinary immutable strings by content, including embedded zero bytes.
A fixed probe limit silently duplicated strings when a large image filled the
index. Grow it instead. Keep offsets, not pointers into a buffer that can move.
Only the ordered writer owns this index. Workers record the text for replay.
String fields of constant objects use the same index, including names in type
descriptors. Explicitly mark their backing bytes: a zero at the end of an
arbitrary array does not make it an immutable string. Track object offsets at
the capacity of the object table. Descriptors add objects during emission;
growing exactly to the current count copies the entire index each time.

- **Types are interned.** `type_intern_table` (`checker/types.fm`) holds one `Type_Id` for each shape of a structural type: a pointer, a slice, an array, a procedure type, a `#simd`. A comparison of types is a comparison of integers.
  The index doubles before a new entry takes its load above half. A bounded linear probe uses the insertion hash.
  Rebuilding the index copies hashes and IDs only. Type layout can change after insertion. No rebuild moves a type or assigns an ID.
  A worker reads its copy of the index with acquire loads. The writer publishes each ID after the hash and type are ready.
  On a miss, a worker that can intern checks the current parent index again under the type lock.
  A dedicated growing arena keeps old arrays readable until program destruction. A reset of checker scratch memory cannot discard them.
  Only the owner grows this arena. During a wave the parent lock covers the second probe, growth and publication.
  Workers that cannot publish either record pending types or request a serial retry.
  Each allocation clears the entries, even on reused memory. A failed allocation stops compilation through `program_table_refused` before the index changes.
- **Polymorphic instances are interned by their key**: the template, the type arguments and the value arguments (`poly_cache_lookup_full`, `checker/poly.fm`). One key gives one instance. A string argument is the index of its entry in the table of strings of the program, which deduplicates by content; the mangled name holds the hash of the content, not the index ([../features/string_value_parameters.md](../features/string_value_parameters.md)).
  The serial checker reserves a whole argument list and an instance before publishing either. Baked procedures share the argument tables.
  Double the index before it reaches half occupancy. Rebuild it from permanent keys and publish it only after every key fits.
  Bound each probe by the bucket count. Workers retain the hash and template on a miss, without borrowing temporary arguments.
  Probe the current table before scheduling a retry. Growth alone does not make an instance available.
  A matching template on the probe path permits a retry. Only a full key comparison establishes identity.
  Procedure probes for `#compiles` keep their recursive bindings private.
- **An instance is a symbol with its own copy of the tree** of its template (`clone_subtree_for_expand`), with its own facts of nodes. Two instances share no facts.
  Reuse the template node count across macro calls, just as for polymorphic procedures. Each call still copies the tree before checking it.
  Keep the copy cursor in one walk record. The next sibling follows the complete subtree, including its attribute metadata.
- **Names are not interned.** Each module keeps a hash table of its symbols by name (`Module_Info.sym_hash`). A lookup compares the hash, then the name.
  Keep symbol addresses fixed. Only the module index moves. Size it for two slots per symbol up to the first compile-time ID.
  Limit every probe to one circuit. Rebuild in declaration order so duplicate diagnostics and file visibility survive growth.
  Reserve the whole group before assigning IDs. A refused allocation leaves the old index and symbol chain intact.
  Workers fill disjoint, preallocated ranges. Only the coordinator can grow an index or publish the wave.
  A closure or thunk becomes visible only after its procedure has a symbol. A failed insertion must leave no orphan locals.
  Check the full capture list before publishing a closure. If a capture fails, leave no procedure or environment to check with an incomplete scope.
  The enclosing check still reports errors independent of the rejected closure.
- **A type number is no key of order unless the program can see it.** A type number reaches an output only through `typeid`, `type_info` and `#run`. When a program has none of them (`program_can_parallel_intern_types`), body workers intern types under one lock (`Program.type_lock`), and the numbers follow the schedule. Otherwise the numbers are the ones of one thread ("The parallel check of bodies").

## The lexer and the parser

The parser reads the same token kind several times before it advances.
Keep the end check against the current token limit, including for a bounded subrange.
Inline the current token read so callers can share the cursor and the limit without adding mutable parser state.
Reuse the current kind to exclude contextual `or` and ternary suffixes.
Only a candidate postfix ternary needs a scan for a newline.
An identifier mask already locates the first delimiter. Only a short tail needs the scalar byte test.

A callback parameter or result can introduce the only type variable in the enclosing signature.
Pass the same polymorphism flag through named and unnamed types, including nested callbacks and return tuples.
Inference must not depend on an unrelated generic parameter.
The flag identifies a generic declaration. The checker still decides which arguments supply a type.

- **The lexer** (`std:lang/lexer`) reads 8 bytes at a time with operations of 64-bit integers (SWAR): whitespace, names, comments and strings. It finds a keyword by a switch on its first byte. A token is its kind (`u16`), its start and its length (`u32`).
- **Size line tables before writing offsets.** Count line feeds before allocating so a file needs one exact-size table and no scratch storage. Share byte counting with `std:strings` through `std:simd`. Both passes need exact masks: a borrow from an adjacent byte can otherwise add a false match. Read only complete blocks, then scan the remaining bytes.
  A file worker builds the table while its source is hot. The file owns it with the AST. Deferred files and failed allocations still use the lazy path before code generation shares the tables.
  A clone borrows the immutable line offsets for as long as it borrows the source text. A splice that replaces the text clears the table in the edited copy.
  Prepare missing tables for reachable symbols before choosing serial or parallel emission. Image generation disables lazy preparation, and parallel emission prevents writes to tables that workers share.
  Without a table, each location lookup scans the source prefix again.
- **The parser** (`std:lang/parser`) is a recursive descent with precedence climbing for expressions. Each file gets one flat array of `Ast_Node`, linked by `u32` indexes.
- **Keep rare syntax data out of the common node.** A syntax node occupies 48 bytes. Keep notes, contracts, ABI expressions, modification blocks and attribute tokens in optional metadata in the same node array. A plain node needs no extra allocation. Cloning and relocation remap node references exactly once, never token indexes or contract bits. Grouped declarations share the source notes. Each cloned subtree owns its copy of those notes.
- **No symbol lookup during the parse.** The grammar, with `::`, does not need one.
- **The files of the modules load on workers**, in waves (`load_worker_run`). The files of a folder are sorted by the bytes of their names (`sys_list_fm_files`), and the join takes them in that order.
- **Start larger files first in a wide wave.** The first two waves of `src/driver` contain hundreds of files. A large file at the end of the work queue can leave most workers idle. Use file size as a scheduling estimate. Keep the task records in folder and file order for identity, diagnostics, and import resolution. If a size is unavailable, the ordinary read still decides whether the file loads.
- **A large file loads in chunks.** On 2 threads or more, a file of 128 KiB or more splits into chunks of about 64 KiB, at most one for each thread. A cut is at the start of a top-level declaration, never after an attribute on its own line (`find_top_level_chunks`). Each chunk lexes and parses on a thread into its own range of the node array. The join links the declaration chains in source order, with no rewrite of indexes.
- **Skip ordinary bytes in the balance scan.** A block mask identifies potential delimiters, quotes and comment starts. Only the scalar scanner interprets them. Discard positions already consumed inside a literal or comment, and never read beyond a chunk.
- **Size chunk storage from the token type.** The lexer reserves one token per source byte plus two slots. A fixed byte multiplier made large chunks run out of memory and restart on one thread. Keep the extra slots within the existing scratch allowance.
- **File workers must preserve chunking.** A wave can contain one large input and several small implicit dependencies. If one file has enough chunks for all threads, keep its bytes until the file workers finish. Run the chunk loader in source order. Smaller files stay with their workers because a separate pool for each file slows down multi-file builds.
- **A node index depends on the count of threads**: the count of chunks follows it, and the ranges leave holes. So no output and no order of work that reaches an output depends on a node index. The scheduler uses the parser's block count and the local count. Pack the inverse weight and task index into a numeric key so the in-place library sort can order it without reading the full task records. The merge still follows symbol order.

## Typecheck

- **Compute simple comparison with the layout.** A record can repeat a field type at every level.
  Following each path separately takes exponential time. A single path can exhaust the native stack.
  Publish the result with each completed layout so workers only read it during code generation.
  Ordinary arrays and distinct types inherit the result. A pointer ends the dependency.
  A record qualifies only if every field used by equality qualifies and those fields cover its storage without gaps.
  A placed field is a view. It does not contribute to this proof. A raw union has no ordinary equality.
  For a column array, prove coverage over its columns and their actual alignment. Ignore padding between fields of the row type.
  Record direct alignment padding during layout, so the padding query reads a flag too.
  Count gaps before primary fields and the final alignment rounding. A placed field cannot hide a gap in primary storage.
  Count gaps created by placed fields only where they extend past primary storage.
  The prelude keeps eight-byte slots for allocator and logger pointers. On a target with narrower pointers, those slots contain padding.
  A failed layout publishes no result.

- **Compute the layout before publishing it.** A type records its size, alignment and offsets in bytes as `u32`.
  The count of an array also fits in `u32`, even if each element occupies zero bytes.
  Multiply in `u64`. Align a checked offset in a wider integer. Check the end of each field and the final padding.
  The largest valid size is 4,294,967,295 bytes. A larger value once became zero in `size_of`.
  An invalid layout is a source error. A probe can reject it without losing the next declaration.
  Only a refusal of working storage stops the checker. A worker retries on the coordinator before reporting an error.
  Named and anonymous records share the same layout rules. Order hot and cold fields before measuring the record.
  Count the full extent of overlaps, union tags, column arrays, return tuples and closure captures.
  Resolve pending signature types before measuring result tuples. This keeps the worker independent of the target layout.
  A pointer can defer its pointee. A single forward scan includes types that a walk appends.
  Preserve the instantiation depth across that delay. Otherwise `^Box(^T)` can generate a different instance on every visit.
  A value cycle has no finite layout. Name the first repeated type at its declaration.
  An explicit size query or an enum range can close the cycle without a recursive field.
  A request for a size, alignment or offset also needs a complete layout. Never fold a provisional zero.
  An assertion that reads a rejected layout has no value. Other assertions still report their own errors.
  A probe checks the deferred types it introduces before it restores diagnostics. A failed trial stays outside the final scan.
  Remove new specialization keys after a failed probe, including records that succeeded before a pointee failed.
  The index grows in insertion order. Removing the suffix in reverse preserves every earlier lookup, even after growth.
  Keep the argument storage because a type descriptor can still refer to it.
  A chain of declarations can exceed the native stack even when each declaration contains one field.
  Keep pending dependencies in scratch storage and complete the deepest value first.
  A reference through a pointer or a procedure does not require the layout of its pointee or result.
  The checker must retain the variants of a deferred anonymous union or `Maybe` until the enclosing type is complete.
  A single pointer variant uses its null representation also when a distinct type names the pointer.
  A `#soa` array needs the layout of its row. A `#soa` slice needs only the list of fields.
  Stop the dependency walk after collecting those fields. This permits `Node :: struct { children: #soa[]Node }`
  and a slice whose row contains its owner by value. A size query during field collection still forms a cycle.
  Retain the identity of a distinct row. Use the underlying record for the column count and offsets.
  Fold a constant column array into a constant object. The static writer for contiguous elements cannot use a row stride here.
  Copy each field and its relocations between the record and its column. Use the same column offsets as the runtime code.
  Keep the table of constant objects and the list of referenced types in the private growing arena of the program.
  The caller owns the bytes. Publish an object ID only after the bytes exist. A worker cannot extend a shared table.
  An aggregate constant can have a type before it has a value. Keep the active evaluation separate from its result.
  Mark the constant settled only when the static writer can write its initializer or when the checker has stored its value.
  A probe can use a folded value while checking its operand. Restore the declarations that it evaluated when the probe ends.
  Clear the temporary symbols before releasing their slots. Declaration registration fills only the fields it needs in a zeroed slot.
  A temporary procedure and a later constant share a payload layout. A leftover local index can select an unrelated constant value.
  Save the operand annotations before checking a candidate. Restore them even when the candidate fails.
  Clearing the operand on exit loses work that the caller already completed, including the effects of a nested expansion.
  Keep the saved annotations local to the probe. A call needs no separate map of evaluated arguments.
  A failed trial must leave the final check free to report the error.
  Checking a static initializer can read an independent element of the same literal. Folding keeps the cycle guard.
  A declaration that waits for a dependency must retry its initializer even when its type is already known.
  An unresolved unqualified name read by a computed array element causes a wait during a workspace wave.
  If the final evaluation still needs that name, report it at the reference. Keep an existing error from a nested evaluation.
  A computed array has the same size limit as an ordinary array. A second limit on its element count rejects small values.
  A workspace slice stores its length in 64 bits. Only the backing byte count and offsets must fit in 32 bits.
  Check the count by division before multiplication. Zero-size elements need no backing bytes.
  Return a constant result only after all fields and relocations succeed. Stop at the first failure and keep its diagnostic.
  Reserve the storage of all reachable globals and aggregate constants before writing a single address.
  A constant can refer to an object declared later, including a zero-initialized variable at the end of the data section.
  Keep the target symbol and the addend until the writer knows the final section and offset.
  During interpretation, reserve the address before following references back to the same constant.
  Read a field or element of a stored constant from its typed object. The integer slot of a local binding cannot represent a record.
  If a reached index has no constant value, stop that fold. Trying the literal or settling the root cannot make the index constant.
  Retrying the same index at each level doubles the work for each nested read of a local array.
  Keep an indexed column row as a view of its container and position. A field read uses the cell in that column directly.
  Materialize a row only when an aggregate needs contiguous storage. Copy the cells into that destination with their relocations.
  Workers, probes and code generation read published constant storage. A projection does not add an object to that storage.
  A read-only projection of call arguments keeps the syntax of the call. An argument index reads the corresponding syntax node.
  A column selection shares its type and offset with the expression checker. Convert an enum key to a position before reading storage.
  Publish a projected value and a result of `#run` through the same operation. The type determines how to read the value.
  A literal can keep its syntax. Carry the field type and both words of an integer through a chain of literal projections.
  Fold a declared float directly. An integer probe can reach a cycle before the float fold visits the other operand.
  After a cycle, keep the result invalid and visit each remaining strict operand in its usual order.
  Skip unselected branches. Execute a reached call once when all its arguments are available. An invalid argument prevents the call.
  A constant slice owns a reference to its backing array. Use the same array layout and element writes as for a fixed array.
  Keep the header separate. A second reference to the slice must still reach the first array.
  An enum has the size and alignment of its backing type before its values are known.
  A member can query that size. The range of an array indexed by the enum needs every member.

- **A type alias does not hide nested constructors.** A named record ends the structural walk.
  An alias for a pointer, array, procedure signature or application keeps the depth of the type it names.
  Otherwise reversing the declarations can move a stack overflow from type resolution to name generation.
  The same `TYPE_NEST_LIMIT` applies in either order. Count parameters and results as children of one procedure type.
  Cache the depth of a shared type once. Traversing both fields of every `Pair(T, T)` can take exponential time.
  A simple alias adds no level. A chain of named value dependencies uses the separate layout walk.

- **Decide whether constant bytes need a scan during value layout.** A zero-sized record can contain two copies of the same child.
  Walking both paths at commit time doubles the work at each level. Use the completed child layouts once per field instead.
  Arrays (including column arrays) and distinct types inherit the answer. Ignore placed views of record storage.
  A union always needs inspection. Stop at pointers and slice headers, even when the target layout is incomplete.
  Publish the result with the layout so a retry starts from fresh local state and workers only read the result.

- **A scope owns its additions.** Keep each local `using` declaration with its local ID, scope and depth.
  Search the active declarations from newest to oldest and check scope ancestry before resolving a field.
  A copied checker can share the active prefix. It must own its writes beyond that prefix.
  Restore the count on scope exit. A worker allocates from its own arena.
  The number of declarations, including type and value parameters, follows the input.
  When installing a new set of bindings, preserve the outer slice as well as its length.
  A new scope cannot overwrite entries that a caller, a probe or a specialization must restore.

- **An alias names the end of its chain.** A forward declaration can pass through any number of constants before the target kind is known.
  Resolve the chain before checking bodies. Publish the final kind and target together.
  A fixed hop count can leave a procedure with the kind of a constant and send invalid data to lowering.
  Keep the declaration that each reference names for source navigation. Detect cycles without a depth limit.
  A reader outside a cycle must not acquire an error for a declaration inside it.
  A graph rename changes the name in the first alias. Later aliases still refer to their immediate predecessors.
  A type alias has an editable declaration. Aliases of procedures and values have no separate rename target.
  This also applies when an explicit type lets an aggregate name share the storage of a constant.

- **A worker and the coordinator see the same scope types.** Follow the whole type graph, including relative pointers, relative slices and procedure results.
  A cycle ends that edge alone. Visit each type once per search, with private storage for a worker.
  Never publish a negative cache entry while a reachable layout is incomplete.
  A positive result can also depend on a provisional field. Cache it only if the path to Scope is complete.
  A worker that cannot finish requests a retry. The coordinator reports storage exhaustion instead of certifying the type.

- **Keep the statement dispatch small.** A statement changes the active checker and invalidates local facts once. The large cases run in separate procedures so recursive calls do not reserve stack slots for unrelated statement kinds.
- **Reuse the current body for nested `#run` operands in the same file.** Each operand still isolates its jump targets and checks its own inputs.
  Only a check without a matching body needs a new `Body_Checker`. Keep its inline tables out of the recursive stack frame.
- **Return local binding indices directly.** A negative index marks a miss. Expression checking and other local reads share the same search without a multiple-result return on the common path.
- **Reserve a name before assigning its local slot.** A failed spill must consume neither a replay slot nor a binding order.
  Callers use the newest binding to record a captured static's order or a variable's first write.
  On refusal, stop the declaration with one E5004 and leave the previous binding intact. A discard needs no binding.
- **Check bounds only for integer literals that can exceed them.** The token length bounds the magnitude before decoding. Longer tokens follow the full range check and keep its diagnostics.
- **Limit closure registration to conversions.** Only closure types and distinct types can require this check. Equal types need no conversion.
- **Read binary operands only when the expected type needs them.** Most destinations cannot require a check of the integer constant before checking the operands.

- **The checker converts array keys to positions.** Keep name lookup, range bounds and inferred counts together in `checker/array_keys.fm`.
  Evaluate each key in its own constant operand failure scope, so E4039 keeps priority in module and body scopes.
  Subtract the lowest enum index before narrowing the position. A positional element after a range follows its last index.
  A key can read an earlier element of the same literal. That read ends at the active key.
  Other reads see the last write. Without an earlier write, the request graph must still detect a cycle.
  A key request keeps its answer on the requesting frame. A computed element keeps its own projections until it finishes.
  Sharing them across iterations gives the next element the previous value. Dropping them at a wait repeats a read after a mutation.
  An inferred array needs all keys to determine its type. A slice already has a type, so evaluate its keys and values in order.
  Keep only explicit writes until the last key determines the backing length. A length query needs no storage for holes.

- **Semantic checks** (`check_program`, `checker/body_checking.fm`). Name each stage for its responsibility so scheduling changes leave its name intact. Declaration collection registers module symbols. Declaration resolution expands `#if` and `#insert` in waves and resolves types, layouts, signatures and constants. Assertion checking covers active `#assert` declarations. Initializer checking covers parameter defaults, globals and context defaults. Body checking verifies procedure bodies. Context closure propagates `uses_context` through calls before the checker executes top-level `#run` directives.
- **Prepare declaration names while the syntax is hot.** File workers and chunk workers use the same procedure to collect ordinary procedure indexes, name spans and hashes in source order. Registration reads these dense records instead of chasing a linked list across the entire syntax tree. The ordinary registration code still owns symbol IDs, duplicate checks and all diagnostics. If storage is unavailable, the original chain remains authoritative.
- **Large file reads use full pages.** On Linux, request huge pages only for the aligned interior of the read buffer. Adjacent arena allocations keep their own policy.
- **Prepared names use the reserved module table.** A batch that fits at the current load factor can fill vacant home slots directly. Collisions still use the ordinary duplicate checks.
- **Use one load limit for module indexes.** Reserve two slots per estimated symbol. Apply the same limit to individual and grouped insertions so the first generated symbol does not force an early rebuild.
- **A name hash belongs to its index.** Keep it in the module hash slot, not in every symbol. When the index grows, hash names in declaration order to preserve lookup order.
- **Keep external names off ordinary symbols.** Foreign declarations and explicit link names own a link record. Other symbols use their declared name without allocating a record.
  - A constant can hold text or the high word of a wide integer, never both. Only read the high word for wide integers.
- **Reserve symbols by prepared group.** When both tables fit, reserve consecutive IDs and link the module once. Check collisions in declaration order. Near the symbol limit, register one name at a time to keep the exact error location.
- **Startup visits dependencies before their importers.** Walk all module IDs in descending order, including implicit modules and distinct parameter instances.
  Follow resolved imports in file and declaration order with an explicit stack. Skip an edge to a module already on the stack or finished.
  This breaks cycles at the first return to an active module. Each module gets its slices once, when its last import is done.
  Run all global initializers, then context defaults, then all `@(init)` procedures.
  Order global initializers by source position within each module. The checker can register a selected `#if` branch after later declarations.
  Keep the registration order for `@(init)` procedures within each module.
  Plain procedures cannot be initializers or exports. Skip their run unless the image needs the entire root module.
- **Local statics join the module's global startup.** Retain a static declaration in reachable code even if no expression reads it.
  Follow the checked expression of an omitted default in the file that declares the profile, for direct and indirect calls.
  A static runs at its lexical declaration, after any statics inside its initializer. A reader before that point sees zero.
  Place each concrete specialization at the source declaration. Keep separate storage for each copy and preserve registration order for ties.
  The native entry and the Wasm start function use the same plan.
  The interpreter still initializes a static on first use during `#run`.
- **Workers resolve procedure signatures**, and a join on one thread interns their pending types in symbol order ([units.md](units.md), "The state of layer 2 in pure Formula").
  - Enqueue a contiguous run of plain procedures by ID without rereading their symbols on the coordinator. Workers skip retired and previously resolved entries. The serial resolver checks the same conditions on retry.
  - Keep the fields of a signature private until the worker has a complete result. Append them once, in symbol order, at the join.
    A worker that cannot finish requests serial resolution. The attempt consumes no permanent field index.
    Reserving shared slabs ahead of time leaves holes after a retry. Those holes can exhaust the field index on one schedule only.
    A temporary field can refer to a pending type of its worker. Resolve that reference before publishing the signature.
    An inferred default can resolve a later procedure at the join. Discard its worker result if the procedure already has a signature.
  - A field takes 48 bytes. Its name, notes and default share a source file. Store hot and cold placement with the other flags. The largest backing integer has 128 bits, so one byte each holds the offset and width. Only tags, notes and synthetic pointer paths need extra storage. Copy each path into the arena instead of keeping a second table with a fixed limit.
  - Reserve two waves of temporary types and fields after the permanent tables and their overflow slack. Only the workers commit these pages, on demand. A later signature can grow through the entire permanent table without reusing a temporary slot. The extra virtual address space costs no physical pages until a worker writes to it.
  - Grouped parameter names can share a type node. Reuse its resolved type within the signature when the node is identical and resolution has no pending work.
  - Keep the longest consecutive run in each append-only table. Plain procedures have no contracts, declaration notes or aliases. Joined procedure types have a finished layout. A gap ends a run, so a deferred declaration cannot hide another kind of entry. Shorter runs still use the ordinary checks.
  - Propagate indirect context calls even without a context read. Only procedures that read context need the final ABI and purity checks.
- **Demand checking starts with the roots in symbol order.** Follow context defaults first. If these and the roots reach every checkable body, token and reference scans cannot discover another one. Still check symbols created by the wave.
  - After each wave, scan the symbol column in node order. Reject zero, tagged and already reachable references before reading the AST. Keep alias resolution and the body checks on the candidate path.
- **Remember empty note lists.** A signature worker already reads the procedure and its parameters. If neither has notes, the join can mark the symbol complete without fetching its declaration again. Keep evaluation of actual notes in symbol order.
- **Keep type-specific data out of ordinary signatures.** Share storage for disjoint type kinds. Only read an active member, including in type names, reflection and structural comparisons. Inactive members must still contribute zero to those views. Keep polymorphic origin data separate where a specialization can carry another layout.
  - Group the fields written together by the signature join: the ABI, size, alignment, parameter range and kind-specific data.
- **Share storage for disjoint symbol kinds.** Keep identity and the fields needed to find bodies in the first cache line. A procedure does not need the payload of a constant or an overload group. When an alias changes kind, initialize the new payload before reading it. Keep offsets shared by weak imports and globals independent of procedure data.
  - Keep the signature type, ABI and note status together in bytes 32 through 63. A 160-byte stride alternates the cache line offset by 32 bytes.
- **Keep local bindings in 40 bytes.** The iterator local already carries the type of the collection used by a reference into a structure of arrays. Keep one copy. Group binding attributes in a flag set without narrowing parameter indices or source locations.
- **Prepare declaration pages while registering names.** Prepared chunks estimate the symbol and type space for a large wave. On Linux, commit both ranges before registration. A worker asks the kernel to back them in first-use order without reading or writing entries. If the worker or hint is unavailable, normal page faults supply the memory.
- **Probe local names once.** Ordinary lookup uses the newest visible binding. For explicit scopes, compute the bucket once and search its candidates in lexical parent order. An empty bucket excludes the name in every scope.
- **Collect small body roots during registration.** A contiguous run of plain, short procedures from owned modules needs no second scan of the symbol table. Keep the same root order and let the existing worker check whether each body still needs work. Defer all body checking until signatures, assertions and defaults are ready.
  - Reserve root queue positions in source order. Fill the skipped range only if an imported body requires a reachability walk. An early serial body check invalidates the shortcut because it can change which procedures are candidates.
- **Keep procedure signatures dense.** Keep the canonical type table and identifiers. Move declaration and specialization data out of ordinary procedure entries. Missing data reads as zero. Copy mutable data only when ownership changes; retries must never mutate another type.
- **Register independent procedure modules in parallel.** Reserve symbol ranges and module tables in source order. Each worker owns its module and file annotations. Use the same registration code for serial and parallel paths. Publish results and diagnose duplicates in canonical order.
  - Publish the small body range only if all procedures in the module qualify.
- **Skip procedures in declaration-only checks.** Reuse the plain procedure range after inserts and conditional declarations expand. Neither group membership nor constant initializers need those symbols. The value check can skip them only while no procedure has default parameters.
  - Keep all context call edges. Only the final diagnostic scan skips plain procedures: they are not pure and the default Formula convention carries context. An explicit ABI is never plain.
- **Carry signature attributes into the join.** The worker reads the calling convention and purity from the declaration symbol. The join can use the same values without fetching the last cache line of that symbol. Pending indices fit in 16 bits because each worker owns a bounded list.
  - A single return needs a type ID. Multiple returns need the tuple size instead. Share their slot so two results fit in 64 bytes.
- **Workers check procedure bodies** ("The parallel check of bodies").
- **Check expansion callers with private file numbers.** The previous index predicts the sequence of templates and the argument count for each unchanged caller.
  Its worker clones those templates on demand, so the template queue skips them. Only complete positional calls to non-generic macros qualify.
  Files follow entry order, arguments precede the macro body, and instances follow return order. Nested calls can give three different orders.
  Keep the call node with each instance. Validate the entire body before publishing files, bindings and context edges at its serial turn.
  A changed sequence, a pending type or conversion, or a failed check sends the caller back to the serial checker.
- **Assign local IDs at publication.** Reserving a permanent range per worker counted unused entries and made the last ID depend on the schedule.
  Start each body at local zero in private storage. Grow from actual use and keep only the completed slice.
  A retry, an empty range and an idle worker consume no permanent IDs.
  At the serial position of each procedure, reserve the exact count and relocate its bindings once.
  Include private expansions, variadic backing arrays, named returns and temporaries for `any`. A direct lvalue has no temporary.
  Checking the same conversion twice must still create only one temporary. Allocate private slots on the first conversion.
  Index those slots by the node's position in this body. The join can use them directly, without a second list of conversions.
  A conversion outside that body requires the coordinator. A failed attempt leaves the file's temporary slots unchanged.
  A closure's captures and a synthetic `using` field require shared writes. Check these bodies on the coordinator.
- **Publish each body once.** A completed job remains unavailable to lowering until the coordinator publishes its locals, types and context calls.
  A `#run` can ask for a later body before the normal join reaches it. Publish it on that first request, as in a serial check.
  A second wave replaces only the jobs it retried. Workspace checks use the same publication path.
- **Reuse the result of local lookup.** A local variable cannot be an untyped integer constant. Pass that answer to the enclosing operator after checking the binding, so the first lookup still records the read.
- **Reachability only needs new edges.** Seed the roots and collect candidate names in one pass over the symbol array. Extra names can only cause extra lookups. A symbol already in the queue cannot add another entry. If a module has no remaining candidates and a file has no import aliases, skip the token scan for its queued declarations. Keep the resolved-reference scan after body checking.
- **Evaluate literal divisors in reachability batches.** Without a computed binding, the integer evaluator only reads the literal or its checked value. Reserve serial evaluation for computed bindings.
- **Bound the reachability team.** Use at most eight participants for a queue prefix of up to 512 symbols.
  Each participant claims four symbols at a time so long bodies can overlap.
- **Measure reachability across waves.** A new OS thread for every small queue prefix can cost more than the walk.
  Start a bounded team on the first useful batch. The caller also walks bodies.
  A release on the batch number publishes the queue prefix. Each worker acknowledges one number before the next publication.
  Keep queue commits in symbol order and keep the serial retry for a batch invalidated by constant evaluation.
  A default parameter alone does not force a serial body walk. Process defaults in order before committing body marks.
  If a default can change the checked program, discard the current body marks too.
- **Skip division checks that cannot add a reachability edge.** Once the trap reporter is marked, a walk without computed bindings does not need operator tokens to find divisions or remainders.
- **Reject common expression leaves before dispatch.** The contiguous literal kinds and resolved local names cannot add edges. Keep this check on the child path to avoid a call for each leaf.
- **Keep the scheduler on dense arrays.** Let the body checker test for an absent body when it reads the declaration. If a wave has only small procedures, the original order already satisfies the size policy.
  - Count larger bodies and remember their index range when collecting a wave. Only that range needs a second look at the symbols. Entries on either side go directly to the small bucket in source order.
- **Keep repeated reads local.** Group the symbol fields that identify a declaration and determine reachability. Keep constant payloads outside that group. Signature workers borrow immutable syntax nodes instead of copying each node into their stack frame. A symbol or type ID keeps one meaning across all passes.
- **Polymorphic instances are made on demand** by the check of a call, through a cache that all threads share ("Interning"). A body on a worker that needs a new instance leaves the parallel check, so instances get their symbols on the main thread, in an order free of the schedule.
- **Compile-time execution uses the same IR as native code.** The checker folds constants and checks each procedure that execution reaches.
  `ir/interpret.fm` keeps call frames in an explicit stack and reads target bytes. [One IR](one_ir.md#calls-as-data) records the execution limits.
  A worker that encounters `#run` returns the body to the coordinator. File directives run after the program checks succeed.
- **Message workspaces keep completed checks.** A waiting declaration resumes after an addition or a completed dependency.
  See [message rounds](units.md#message-rounds) for the progress rule and the final check.
- **The checker must account for each declaration.** Size a list from its inputs or grow it in the arena.
  Signatures, calls, variants, switch cases, procedure groups and names in scope can all grow.
  Collect `#add_context` and `#context_default` together before reserving the fields. See [context](../features/context.md).
  Check storage before changing a count. A missing entry can change a binding or skip a check.
  See `tests/checker_long_lists.fm` and `tests/error_context_after_many_assignments.fm`.
  Some fixed lists still reject inputs at their declaration. When replacing one, check every place that saves or restores its contents.
- **A parameter check owns its work lists.** Calls, signature probes and baking release their work when the operation returns.
  Nested checks can publish types, files and symbols in the program arena while their caller still reads its lists.
  Use a scoped growing arena with a backing allocator that can free chunks. Never rewind the program arena to release these lists.
  Copy masks and repeated inference keys when publishing them. Keep replay records, prepared expansions and baked scopes in storage that outlives the operation.
- **A scope removes a constant only from lists that contain it.** `Body_Checker.local_consts` holds every local constant.
  `Program.local_consts` groups the name, value and compile-time ID that an array length or `#assert` needs outside a body.
  A procedure alias, a `#bake_arguments`, a procedure literal and a value parameter of `#expand` use only the first list.
  `Local_Const.in_program` identifies the constants to remove from the second list.
  An early `#run` can check another procedure. Replace the caller's bindings for the duration of that check.
  See `tests/local_constants_after_scope.fm` and `tests/local_binding_storage.fm`.
- **Preserve all call edges.** Only the coordinator grows the call list (`context_call_push`).
  If a worker fills its private list, retry its procedure. Losing one edge can hide a context read from a `"c"` procedure.
  `tests/program_tables_full.fm` checks that edge and compiles programs that cross the former table capacities.

## The check guards the lowering

- **Use one normal completion check.** A procedure with results and a failure handler both forbid a path to their closing brace.
  Answer the same question for expanded bodies, `#modify`, closures and value blocks. Check after resolving calls and selecting compile-time branches.
  The warning pass can stop before the body ends. Its reachability state cannot prove a mandatory return.
- **Attach a jump to its lexical target.** A sequence visits its next statement only on a continuing path.
  A reachable `break` marks the nearest matching loop or switch. A `continue` reaches the loop step, never the loop exit.
  A jump to a target outside the region leaves it. A closure join can also need the outgoing bindings on a jump.
  A later return cannot erase an earlier transfer. A `fallthrough` reaches the next case or the switch exit in the last case.
  Track the active targets of this walk. No separate limit on labels or scan of each loop body is necessary.
- **Count transfers during expression evaluation.** A return evaluates its operands first. `return read() or_break` can leave a loop.
  A failure handler can jump, even inside another expression. Its success path skips the handler.
  The read-only failure binding in `or err { ... }` already denotes failure. Ordinary operands can still succeed.
  Shared default arguments form a graph. A default belongs to a concrete parameter and has its own control-flow scope.
  Remember its normal exit once per walk. Reuse that result on each omission, including a non-returning default.
  A repeated active field cannot prove divergence. Do not retain the result of a walk across a probe or a retry.
  Read only checked values. A field index and a declaration can share a number. Check the qualifier before reading a constant.
  A boolean conversion preserves truth on both sides of a switch comparison. Follow only checked boolean operands.
  Keep the boolean result of a copied subject once per switch walk. Compare each value alternative on its normal paths.
  Use the condition walk for negation and short-circuit operators. A skipped operand contributes neither writes nor transfers.
  A mutable variable's initializer does not prove its value at a read. A reference can change between tests.
  Keep these reads unknown. Bindings and wildcards still match independently of the subject's truth.
  This selection proof does not change the coverage rules for a switch without a default.
  A call with a boolean result can return either value. Leave its effects and transfers to the ordinary walk.
  A generated iteration can bind a record from a constant array. Its checked field can supply a boolean or enum status.
  Require the identity of the constant object and of each projected field. An ordinary local supplies neither proof.
  Do not compute a layout, evaluate an annotation or publish a new constant to answer the question.
  Join the values of reachable switch arms with the same rule as conditional expressions. Keep transfers from all evaluated arms.
  Use the boolean polarity of a condition and the success polarity of a single status. A tuple can still take either path.
  A value block runs its statements before its final expression. An unevaluated operand contributes no jump.
  An expansion owns its returns. Only a checked `-> !` signature proves that an expansion call cannot continue.
  An inserted statement runs in its caller. An iterator expansion evaluates its receiver once and owns its loop targets.
  An internal switch of an expansion does not capture `fallthrough` or `continue switch` from the inserted body.
  Follow the evaluated arguments of that expansion. Its original `Code` argument has no checked bindings at the call site.
  Follow only the selected `#if` branch and generated code for `#for` or `#insert`. Never re-evaluate a compile-time condition.
  Keep flat chains and long expression walks off the native call stack.
  Visit the current item of a sequence directly. Save the remaining items first so child work still runs before the next sibling.
  Stop before visiting the item if saving the continuation fails.
  Borrow the checked node across dispatch and visit. Copy pending work before dispatch because a child can grow the stack.
  Leave empty lists and absent value operands off the work stack. Keep empty conditions because they set the test result.
  When only normal completion matters, scan the direct statements of the current evaluated block.
  An evaluated return rules out normal completion. Each path stops earlier, leaves in an operand or leaves at the return.
  No target resumes this list past the return. A nested expansion can resume its caller, so never descend into it.
  Read the current links and flags on each attempt. Keep the full walk for return locations, targets, cleanup effects and replay.
  Compose normal completion as the checker finishes an ordinary block or an if chain.
  A sequence needs a normal exit from each statement. A reachable alternative can supply a normal exit on its own.
  An unknown child stays unknown unless another child settles the result. Leave `#next` groups to the walk.
  Reuse condition selection only when it agrees with the completion walk and does not depend on the array proof mode.
  Leave omitted defaults to the full walk. A recursive omission can depend on which defaults the walk has started or finished.
  Use the result only for the standalone normal-exit query with checked array lengths. It carries no cleanup or jump state.
  Pass the result directly to its caller. Do not retain it across an interrupted check or a retry.
  Schedule cleanup work only in a walk that can register cleanups. Every walk still finishes control transfers.
  Carry the resolved instance through a call's argument list. Keep the runtime argument order before omitted defaults.
- **Check a non-returning signature against its body.** Share the call classification between switch arms and normal completion.
  A closure, indirect call or expansion can have the same `-> !` contract as a direct call.
  Track a reachable return separately from the closing brace. Neither exit is valid for this signature.
  Preserve the type and arity errors of a return that already failed checking.
- **Use checked coverage.** The checker knows the actual cases, guards and bindings of a switch.
  The normal completion check and closure analysis use this fact. The type alone cannot prove coverage.
  Query coverage only if the search can still leave the switch without a match.
  Distinguish the path to the default from the existence of a default. Only the other cases can rule out the first path.
  Preserve the edge from an explicit jump even if no direct search can reach the default.
  See [switch completeness](../features/match.md#completeness).

- **A compile-time conditional expression keeps its first completed choice.** Type inference, checking and constant folding share one choice per concrete expression.
  Reachability and IR use that choice without reading the condition or the discarded branch.
  Probes cannot publish a choice for the enclosing evaluation. An unresolved condition leaves no choice.
  A scalar initializer resolves its outer `#if` before it tries the value readers, even during a probe.
  Let a condition suspend on a pending declaration before the expression checker can diagnose it as nonconstant.
  A probe can need a scalar before it can publish a checked value. Preserve the scalar walk's operand order.
  An operand type probe identifies the exact condition or key that prevents a type from settling.
  A scoped replay follows the same declarations and selected branches before it settles that input.
  A local procedure captures the initializer node of a deferred constant by value.
  Only a read of the selected binding in a required call requests that initializer.
  Replay it at its declaration, before the call. A shadowing name at the call cannot change the binding.
  Never store a pointer to a probe or a body checker in the captured scope.
  The probe exports no local binding or temporary type. A replay retains only its completed input.
  Restore the replay's declarations with the operand probe. Repeated inputs must not add storage for the same block.
  If execution publishes a body, preserve the declaration indices that its annotations reference.
  Outside probes, use the checked conditional type when storing the selected value.
  Specializations, default copies and unrolled loop bodies have their own annotations.
  Each computed array element owns its choices, runs and bindings inside operands and expansions.
  A retry in the same compile-time evaluation keeps a completed choice. A discarded worker check clears its annotations.
  Ordinary conditionals retain runtime evaluation.

- **Native constant folding reads checked namespace bindings.** A generic record selector can name a constant, an enum member or a field.
  Read the bound declaration, the enum type or the checked receiver to distinguish these cases.
  Resolving the selector again can apply a generic record and push bindings in the program that all backend workers share.
  Keep the constant value and its full integer width. Keep transient operator walks in worker-owned storage.
  Checker evaluation, including probes and early `#run`, still resolves expressions that have no checked bindings.

- **Constant strings keep all their bytes.** A named string and the expression that produced it must give the same length and comparisons.
  The evaluator used a fixed scratch arena for some integer results. A failed append could leave a valid prefix and report success.
  A chain of additions can exceed the native stack. Collect its pieces in evaluation order and join them once.
  Keep an already evaluated node as one piece. Do not retain successive copies of a growing prefix.
  Keep temporary bytes private to the evaluation. Check allocation before publishing a result. Never return a partial string.
  Preserve the distinct rules for the length of a string and the first zero byte of a C string.

- **A promoted field follows its complete path.** A direct field wins. Search embedded fields in declaration order.
  Stop at an incomplete record. Its offsets can change and its fields can take precedence over a later sibling.
  Visit a type once per search. A pointer back to an ancestor ends only that edge.
  Several fields can share a subtree without a cycle. Visiting that subtree once per path made a failed lookup exponential.
  A value field adds an offset. A pointer field records a load and starts the next offset at zero.
  Keep the pending walk and the loads in storage that can grow. Restore both when a path fails.
  Use the same search order for a selector, a bare name from `using` and a field required by a structural interface.
  A procedure field keeps its owner when called by its promoted name. Load its current value for each indirect call.
  The builtin range ends before pattern tags. Use the same test for checking, semantic queries and lowering.
  Base conversions only follow embedded values at offset zero. Storage exhaustion must never mean that a field is absent.

- **A range key selects consecutive elements of a fixed array.** The checker resolves both constant bounds and
  stores the inclusive last index. The next positional element follows that index. Constant lookup, static data
  and local initialization use the same bounds. A local evaluates the value once, then copies the first element.
  A range without an assigned value is still a member range of a bit set only.

- **A declared global uses the same assignment rule as a local.** An expected type guides the check of an initializer but does not force its result type. Check that result before recording any conversion. Only an inferred global needs the default concrete type.

- **A layout can read a global before the global type pass.** A procedure in `#run` needs the same type as a later reader.
  The expression inference rule requests each operand that supplies its result type. A cast supplies its own type.
  A binary sum can need both operands. A missing global type suspends inference at that operand.
  Keep the operands and declarations on one checked stack. A repeated active declaration is a cycle.
  For type annotations and inferred bracket literals, let the expression checker request the global types it needs.
  A query inside an array, pointer or slice type uses the same stack. A probe that reads a global owns a separate stack.
  Resolve the requests on the declaration stack before the next attempt. This keeps local names, probes and
  unselected `#if` branches out of the dependency list. A separate walk of the syntax cannot make these decisions.
  Discard diagnostics from an incomplete attempt. Keep storage failures and completed `#run` results.
  A probe can reach a global outside the syntax of its operand. Restore the type at the root of the query
  and at each nested `#run` input on every exit, including a rejected probe.
  Otherwise a later check can skip an inferred literal and delay its `#run` until after a constant reads its effects.
  Report the declaration that closes a cycle once. The limit on nested types counts constructors in the result.
  A chain of indexed singleton arrays does not add a constructor. A chain of arrays does.
  A completed dependency can serve both operands. Discard provisional types after a probe, a wait or a failed attempt.
  Resolve the initializer in file scope. A constant local to the reader must never set a global array length.
  A probe owns its provisional types. If a workspace still lacks a declaration, retry the type before checking the value.
  Otherwise a guessed integer can survive the addition of a string.

- **A compound constant needs a check of its elements.** The outer type of an array of records says nothing about the values assigned to each field. Check the literal even when the expression gives the type. Otherwise a failed constant evaluation can leave a call that uses the result of `#run` unresolved.

  A static literal resumes its storage check at the first unfinished entry. The previous entries can contain completed runs.
  A numeric expression with a deep operator stack keeps the already evaluated operands while it resolves a declaration.
  A projection of a checked scalar element reuses its value when the static writer emits the literal. Following the source expressions again can repeat the entire chain.
  A settled aggregate can still have only literal syntax. If a projection names a wide bit field in that syntax, check the projected type and fold both words before publishing it.
  Keep the packed byte order. A suspended dependency leaves the projected declaration unpublished.

- **A range in a literal denotes members of a bit set.** The parser does not know the type of an inferred literal. Once the type is known, `check_compound_next` rejects a range before treating it as a single field or element. Only the bit set case checks both bounds (`tests/error_literal_range.fm`).

- **The invariant: the lowering never meets a program that the check accepted and cannot lower.** Each refusal of the lowering (`lower_fail`, `lower_reject`, `lower_refuse` in `src/ir/`, 431 sites on 2026-12-11) is an internal error: "formula can't compile ... because of a bug in formula". A site is right only when a rule of the check refuses each source that reaches it, or when it guards a state that no source makes (an arena, a table, a type that the check never gives). A program that the check accepts and the lowering refuses is a fault of one of the two: a hole of the check, or a case that the lowering lacks.
- **A hole of one site is the hole of its group.** The sites ask a few questions, and each question has one rule of the check, which a fix extends instead of adding a rule at the site:
  - **The count of arguments**: one table of each builtin and intrinsic whose lowering reads a fixed count (`builtin_argument_count`); the x86 kernel intrinsics (`x86_kernel_argument_count`), the atomic intrinsics (`check_atomic_form`), `len` and `simd_shuffle` keep their own count; a conversion takes one value. A new builtin adds its row.
  - **The kind of an operand**: each form of an operator (binary, compound assignment, shift, element-wise on an array) asks `operator_takes`, which reads `binary_operator_takes`; an index and a bound ask `check_index_type`; `min`, `max` and `clamp` ask `check_ordered_arguments`; `raw_data` asks `raw_data_operand`; an atomic place asks `atomic_place_check`; a condition and a case of a switch with no subject ask `condition_check`; a case of values asks `case_value_check`. An integer takes each operator, so each rule tests `.Int` first: the rules of this list cost 0.2 % of `check src/driver`.
  - **A name that gives no value**: `_`, a builtin out of a call (`check_builtin_name`), a polymorphic procedure out of a call or of a place of a procedure type (`maybe_instantiate_poly_proc_value`), `&` of a type, of a procedure or of a `#soa` element (`check_address_of`).
  - **A constant**: check a module constant with its declaration. The initializer walk and the expression check share the result of that declaration (`check_module_constant_initializer`, `check_typed_constant_value`). A local constant checks its expression before evaluation. Also check the default of `#config` (`config_default_constant`), set range bounds (`set_range_bound_constant`), literal keys and names (`const_value_name_declared`).
  - **The shape of a literal or a conversion**: one value for each field, a key in the bounds of its array, a conversion that the lowering makes (`conversion_shape_allowed`).
  - **A cycle**: a `#run` that calls the procedure that holds it (`ct_fail_run_cycle`), and a `#modify` block that calls its own procedure (`SYMBOL_MARK_MODIFY_RUNNING`).
  - **A valid program that the lowering lacks**: the fix is the case in the lowering, not a rule of the check (arrays of 128-bit integers, sets of 16 bytes from any form, a range of members of an enumeration in a set literal, a bound of 128 bits).
- **The audit of 2026-12-11** read each of the 431 sites: a model proposed the shape that reaches it and up to three programs, and each program was built in debug and `--release`. 92 programs stopped the lowering; the rules above close 46 of them, and the 46 others are in `ROADMAP.md`. 66 sites guard an internal state, 188 had each program refused by a rule of the check, and the programs of 85 compiled. The fuzzer is the other oracle: each signature of an internal error that `formulatool fuzz` finds is a hole of one of these groups ([fuzzing.md](fuzzing.md)).
- **Refused: a site that the check does not guard turned into an error of the program.** An error of the lowering names no rule of the language, has no test of its own, and the check would let the next stage meet the same program; each rule lives in the check, which a user reads in `language.md`.
## The IR

- **Each exit sees the same pending defers** (`ir/lower_stmt.fm`). While the lowering emits a deferred statement, only earlier entries remain active. Keep the records for other exits intact. A nested `defer` or a context restore must go above them. Restoring only the count let a context assignment on an early return replace the cleanup on the final return (`tests/defer.fm`).
- **One SSA form**, from the lowering to the selection of instructions.
- **Built in SSA directly** by the algorithm of Braun et al. (2013, "Simple and Efficient Construction of Static Single Assignment Form"), with no pass over dominance frontiers (`lower_write_variable`, `lower_read_variable`, `lower_seal_block`, `lower_try_remove_trivial_phi` in `ir/lower.fm`). Each phi keeps the list of the phis that use it, so the removal of a trivial phi visits its own users only.
- **The layout** (`Ir_Function`): for each value, an operation (`Ir_Op`, `u8`), a type (`Ir_Type`, `u8`), flags (`u8`), three operands (`u32`), a 64-bit constant, its block and its replacement. A call and a phi keep their other operands in `extra`, as a count and then the items. A block is a list of values with a list of predecessors.
- **Reserve the value columns together.** Lowering estimates the initial capacity from the source span without rounding to a power of two. Later growth doubles the capacity, or takes a larger request directly. Growth and copies share the column layout and copy only live entries into the new slab. Create a value before indexing a column to store its ID. Otherwise the assignment can write through an address in the old slab.
- **Reserve copied block lists together.** Each list gets its own range sized from its count. A change to one block can grow its list without moving the others.
- **The types are machine types**: integers of 8 to 64 bits, signed or unsigned, `Float_32`, `Float_64`, `Vector_128`, `Vector_256` and `Vector_512`. An `i128` is two 64-bit values.
- **A constant is a value**, with its bits in `constants`.
- **A replaced value keeps its successor in `operand_a`.** Only `.Nop` uses this field as a replacement link. A discarded value stores `NO_VALUE`. No live instruction needs a separate link column. `ir_resolve_operands` forwards the operands before `ir_compact` makes the arrays dense.
  Compaction writes one byte per live value and block. Count those marks with `std:simd.count_byte` before allocating the maps. A dense function needs neither map.
  Move the live values while assigning their IDs. Remap operands in the same order once both maps are complete.
- **One table of operations**: `IR_OP_INFOS` gives the field kinds and the flags of each operation (effect, result, terminator, call), and `ir_op_info` reads it.
  The dead-code walk starts with zero marks. Retained leaves already have that mark. Only roots with inputs need a queue entry.
  An instruction without a value input cannot expose a slot address. Skip it before classifying escapes.
  Alias analysis visits value inputs directly. Exclude memory bases, but keep indexes, stored values, lengths and variable argument lists.
  Search the opcode column for slots. Only flags on parameters and column loads can start the other alias groups.
  A base that is not an `Add` remains the root even when the index changes.
  Check whether that root is read-only before decoding the access.
  A non-`Add` base with no index needs no address walk. Keep the displacement, access type and byte size for the same overlap checks.
  Forwarding replaces only scalar loads. Without one, no store or dominator walk can change the function.
- **One analysis of the control flow**: `ir_cfg_compute` (`ir/cfg.fm`) gives the reverse postorder, the dominators by the algorithm of Cooper, Harvey and Kennedy, and the natural loops with their depths. The passes and the allocator share it.
  Header discovery records the first predecessor that proves a natural back edge. Loop construction reuses that proof because neither predecessors nor dominators change. The member list doubles as a queue. Only the membership set affects the result.
  The depth-first walk records when a block has no successor left. It can then finish that block without reading its terminator again.
  When every block is reachable, the reverse postorder assigns every block index. Only a function with unreachable blocks needs the missing-index sentinel.
  The walk fills the reverse postorder from the end and records each block index as it finishes.
  Only a function with unreachable blocks shifts that order to the start and adjusts the block indices.
  A natural loop header is the target of an edge to an active depth-first frame. Only these targets need the dominance test.
  After the first pass, only back-edge targets can see a new predecessor until a dominator changes. From that point, reconsider all later joins in reverse postorder.
  Finished frames release the top of the DFS stack. Store back-edge targets there in reverse postorder for dominator retries and loop discovery.
  A block with a single predecessor uses that predecessor as soon as its dominator is known. It does not scan the predecessor list.
  The walk reuses the most recent switch successor list when it returns to that switch.
- **Records do not live in values.** A local record is a `Slot`. `sroa_promote` moves its fields into values when its address does not escape ("The optimisations").
- **SROA resolves addresses on demand.** The walk returns a slot and displacement, with `NO_VALUE` for an address it cannot peel. It calls `ir_resolve` only for `Nop` values.
- **SROA analyzes escapes before promotion.** The analysis skips field registration after a slot becomes ineligible. A store still checks whether the stored value makes another slot escape. Check calls first. If every tracked slot reaches a call directly, neither pass needs to walk the other instructions. Ignore calls in discarded blocks.
- **Escape analysis reads operands in place.** It checks the operand mask and resolves only operands that can name a slot. The analysis does not need an operand buffer.
- **Escape analysis peels an unmapped operand outside the instruction loop.** It reuses recorded slot indices and checks the opcode only when the map cannot answer.
- **Phase C uses a dominating length guard for constant element indices.** Its bounded walk uses the same SSA length after load forwarding.
  The edge that establishes an exact nonnegative length is also a lower bound. The other edge gives no lower bound.
  An element index must be smaller than the exact length. Slice endpoint checks and variable indices do not use equality facts.
- **Escape analysis writes directly to the access arrays.** The caller reserves one entry per value and one start per block, plus the final count.
- **Escape analysis remembers which slots an add can name.** A load, store or zero skips the address walk for a direct slot or an add with no tracked slot. The rewrite uses the map only for slot IDs because replacements can change an add.
- **SROA records the field of each load and store during escape analysis.** A registered address uses only slots, adds, constants and fixed replacements. Promotion reuses its field index because it cannot change these values. Keep registered accesses and unresolved addresses that a replacement can change, in block order.
- **SROA records the field size when it registers the field.** The overlap check then reads each registered field's size directly.
- **Every field of a promoted slot in a one-block acyclic function is local.** A load or store in that block registered the field. The pass needs no second scan to classify it.
- **Move a block once when inserting several values** (`ir_block_open_front`). SROA allocates only the phis still needed at a join. Their consecutive value IDs give the exact prefix length. Insert them in reverse field order, in one move.
- **SROA shares incoming definitions across blocks with one predecessor.** Copy the predecessor's row only on the first write to a field that needs phis. Unvisited and unreachable blocks share a row of missing definitions. This preserves the definitions seen before loop back edges are filled.
- **Phi cleanup skips functions that have no phi opcode.** It keeps the value columns between visits. Creating a zero definition can move those columns.
- **Vectors** have their own design ([ir_vectors.md](ir_vectors.md)), and so do the places of the slots in the frame ([ir_stack_slots.md](ir_stack_slots.md)).
- **The lowering of a procedure depends only on its symbol and the `Program`.** The inliner and the code of the procedure lower it the same way ([one_ir.md](one_ir.md), "Subtleties").
- **`formula ir <file> [proc]`** prints the IR, and with `--release` the IR after each phase of `optimize_release` ([one_ir.md](one_ir.md), "The measure").

### Named results on `or_return` failure

`or_return` zeros the return tuple before it writes the current named results and the failure value.
An ordinary procedure can leave a field zero when its result has no initializer and the prescan finds no write or address use.
An initializer can set a nonzero value before the first statement. Preserve that value even when the body never reads the local.
Use the declaration to distinguish named fields from unnamed ones. A group such as `first, second: int = 44` initializes both results.
An unnamed result has no local. Skip that field without advancing the local index.
The address check covers indirect writes through an alias.
Record implicit borrows in the same prescan: `raw_data` on arrays, by-reference zip bindings and lvalues boxed into `any`.
Visit both bounds of a switch range because a bound can call a procedure with an alias to the result.

Keep the local initialization for reads in the body and for bare returns.
Copy each named field for an active defer, a pending default argument or an expansion.
The same default body can serve several exits with different active cleanups.

## The optimisations

- **The last fold after unrolling can remove edges.** Forwarded loads can make a switch constant. Remove unreachable blocks before allocation so a loop without an entry cannot leave a use of its own induction value.
  Clearing the block list alone leaves its instructions in the value table. When a loop loses its entry, its phi can resolve to its own increment.
  Retire the dead instructions before discarding the list. Stack slot analysis follows addresses through the whole value table, including forward references.

A small set, chosen for the code that modus is: many small procedures, records passed by address, explicit vectors. Release runs these phases on each procedure, after the legalization of its machine ([backends.md](backends.md), "The legalization"); debug runs none.

| Phase | Passes | What it does |
|---|---|---|
| A | `sroa_promote`, `opt_fold_and_cfg` with no if-conversion and with `opt_compare_chains`, `opt_devirtualize_calls` | Slots to values, folding, each chain of comparisons of one value with constants to one test, a call through a constant procedure value to a direct call |
| B | `opt_inline_calls` (3 rounds at most, each followed by phase A with if-conversion), `opt_tail_recursion`, `opt_field_writes` | Inlining, if-conversion, self tail calls and accumulators to loops, one mask for the writes of the fields of a word |
| C | `opt_insert_loop_preheaders`, `opt_alias_analyze`, `opt_loads_forward`, `opt_values_number`, `opt_invariants_hoist`, `opt_bounds_eliminate`, `opt_ivs_strength_reduce`, `opt_rotations_fold`, `opt_addresses_fold` | Redundant loads, value numbering on the dominator tree, loop-invariant motion, bounds checks that loops and dominators prove, induction variables, rotations, address forms |
| D | `loops_vectorize`, `values_pair`, `opt_loops_unroll`, `opt_operations_fuse` | Vector loops, pairs of f64 lanes, unrolling of small inner loops, the fused multiply-add and the and-not where the machine has them (`Machine.operations`: `--cpu=x86-64-v3` on amd64) |
| E | `opt_dead_remove` after a rewrite, `opt_slot_stores_sink` after inlining, `ir_compact`, `opt_compares_sink` | Live inputs resolved, dead values removed, the stores of each argument at its call, dense arrays for the allocator, each comparison next to the select that reads it |

Phase C uses the [length proof](program_properties.md) after load forwarding and value numbering.
For two accesses with the same known root, compare the offsets and strides directly.
Slot identity, escape groups and distinct columns can only separate different roots.
Keep the epoch and root range checks first. A new root has no alias facts.
The existing dominator walk follows a branch outcome only through a single-predecessor successor.
For an element check on the same resolved length, `K <= length` proves `index < K` safe.
With `K < length`, equality with `K` is safe too. Both constants must be nonnegative.
Comparing them directly avoids overflow. A different length after a descriptor change needs its own proof.

`opt_fold_and_cfg` runs rounds of folding, cleanup of the control flow (jump threading, merging of blocks), if-conversion when allowed, and removal of dead values, until a round changes nothing.

After a branch loses an edge, defer further phi folds until CFG cleanup. A disconnected loop can retain only its back edge.
Replacing its phi with the next iteration's value then makes that value depend on itself. For example, folding a double
complement can link a replacement to itself. Cleanup removes disconnected loops before the next round. Each deferred
round converts at least one branch to a jump, and replacement chains stay acyclic.

If only the dead-code sweep changes a round, the next round starts with CFG cleanup. The sweep removes no input of a live fold. It can expose a jump trampoline or make an arm short enough for if-conversion.
After a commutative swap, only subtraction and identical operands can simplify without a constant on the right.
The binary fold rejects other pairs without a right constant before the swapped and unchanged operands join.
The swap updates the cached operand opcodes. Folding uses those opcodes for the remaining constant checks.
The instruction scan advances a cursor over the block list.
Only a fold that inserts instructions needs the current list index or must reload the cursor and list end.

A branch with identical targets needs no condition. A bounds check with a variable index needs no length lookup.
Branches and bounds checks inspect each required operand once unless they must follow a replacement.
Constant division and remainder share one strength-reduction path outside the instruction loop.
The loop skips instructions inserted before the current instruction until the next round.
Successful folds set a shared change flag. The loop needs its value only at the end of the scan.
The quotient and remainder allocate their values before inserting them, in the order they appear in the block.

A one-block function skips CFG cleanup. Comparison-chain merging and if-conversion need at least three blocks.

CFG cleanup reuses reachability marks across rounds. Merging and threading clear the marks of blocks they empty. A branch fold that removes an edge or if-conversion invalidates the marks. Comparison-chain merging runs before the first cleanup.

Known-branch threading uses the CFG order only to visit blocks. Each proof uses the current terminators and predecessor lists.
A distinct branch edge proves its outcome. Follow at most eight preceding single-predecessor edges to find another proof.
Stop at a join, the entry or the block under test. A loop header cannot pass a fact from one predecessor to another.
Each redirect updates the source terminator, the predecessor lists and the destination phi inputs before the next proof.
Use bounded predecessor lists and count instruction uses once, on demand, so a series of redirects does not rescan the procedure.

The dead-code root scan derives initial marks from the opcode table. Only operations with conditional effects call
`ir_has_effect`. Each mark carries the operand mask so the queue walk does not read the opcode again.
Only listed instructions get initial marks. Unlisted values keep their default mark and stay out of the queue.
Each live instruction enters the queue once, except roots without inputs. Count those roots separately.
If the two counts cover every listed instruction, no dead instruction or no-op needs removal.

After unrolling, CFG cleanup follows replacement chains itself. Resolve operands once after the first cleanup.
After slot promotion, remove no-ops before counting instructions in a branch. Folding follows replacement chains, and the dead-code walk already resolves every live input.
After the last inlining round, retry slot promotion. If it leaves the IR intact and folding reached a fixed point, only if-conversion can start another round. Keep the full pass after a round limit.
After if-conversion, reuse its dead-code sweep until folding or control flow changes an input.
Folding with if-conversion disabled neither creates slots nor adds small copies. Prepare the slots and split small copies once for both promotion attempts.
Before the retry, exclude slots passed directly to surviving calls. Only a scalar load or store can register a field. Skip the analysis if all remaining addresses are outside the candidate slots.
After inlining, slot analysis follows replacements in addresses, stored values and escaping operands. Remove dead list entries without rewriting every input before promotion.
Value numbering follows forwarded loads through replacements. Resolve both sets of operands once before loop passes. The later dead-code sweep resolves its own inputs.
The final dead-code sweep resolves replacements from the second fold. The IR trace resolves them before printing its
snapshot.

The fold reuses each binary operand's opcode for replacement and constant checks. CFG cleanup tests directly for a final jump before a merge. It checks predecessor counts before it scans a block for jump threading.

- **The folding knows which bits a value can have** (`ir_possible_bits`, `ir/opt_fold_cfg.fm`). For an integer value it gives the bits that can be 1 in its canonical 64-bit form (`ir_canonical`), from constants, `&`, `|`, `~` of two values, shifts by a constant, conversions, comparisons (0 or 1) and selects, up to 6 operands back; any other value can have each bit of its type. `x & c` folds to `x` when `c` holds each bit that `x` can have: a `bit_field` write masks its value again, and a read masks after a shift that already cut the bits. The fold never makes a value live longer than the mask was.
- Measured on 2026-12-10: `benchmarks/bitfield_packet` loses 7 masks in each packet, and its loop runs 178 instructions instead of 185 (818 M to 785 M instructions in all, `bench --cycles`); `matmul` runs 0.1% fewer. In release the bytes change for these two and for `src/driver`, and for no other program of `benchmarks/`; debug keeps each byte. The cost, `perf stat -e instructions:u` of a `--threads 1` build of `src/driver`: +0.16% in release; −0.18% in debug, where no pass runs and the compiler, built with the fold, runs fewer instructions. The fold is a procedure of its own (`opt_mask_keeps_value`): such code inlined into `opt_fold_instructions` made each round slower, +0.29% of a release build with no fold that fires.
- Refused: **a table of the bits of each value over the procedure** (phis to a fixed point). The masks of bit fields need a few operands back, a walk costs nothing where no `&` with a constant exists, and a table must follow each change of the values.
- **A value that keeps its bits needs no extension** (`ir_value_keeps_bits`, `ir/opt_fold_cfg.fm`). Each integer value of fewer than 64 bits lives in its canonical 64-bit form, so the selection extends the result of an operation that can leave bits above its type. Some operations never can, on canonical operands: a bitwise operation, a shift to the right of the width of its type, a sum or a difference that the bits of its operands keep in the type, and a conversion that changes no bit of its operand (a widening that keeps the sign, or bits that `ir_possible_bits` and `ir_sign_bits` prove to fit). The amd64 selection writes no `movzx`, `movsx` or `mov r32, r32` for them (`ssa_emit_canonical`), and the allocator hints a conversion to the register of its operand, so a conversion that keeps its bits is no instruction. The printer names such a value `keeps-bits`, which the patterns of `tests/extensions_that_change_no_bit.fm` read.
  - **A conversion to an unsigned type of fewer than 64 bits passes on no sign bit of its operand.** Its canonical form holds zeros above its type, so `u32` of the `i32` -79 is 4294967217, with 32 sign bits, not the 33 of its operand; only `ir_possible_bits` of the conversion tells more. A conversion to a signed type, or to 64 bits, keeps the value of an operand that fits it, and so its sign bits. Before 2026-12-10 `ir_sign_bits` passed the 33 on, `i32` of that `u32` kept its bits with no `movsxd`, and `i64(i32(u32(x)))` gave 4294967217 for -79 in debug and release; `formulatool fuzz` found it ([fuzzing.md](fuzzing.md)).
- **`ir_sign_bits`** gives how many high bits of a canonical value copy its sign, from the type, constants, shifts to the right, bitwise operations, sums, selects and conversions, up to 6 operands back as `ir_possible_bits`. A signed field of a `bit_field` (`shl`, then `sar` by 60) has 61 such bits, so it fits an `i8` and an `i32` with no extension, and so do the field plus or minus 1.
- Why the selection reads the fact and no pass rewrites the IR: the IR is typed, so a conversion stays where the type changes, and it costs nothing once the selection writes no extension for it. The fact is a property of the canonical form, not of amd64: another backend reads it the same way.
- Measured on 2026-12-10 (`bench --cycles`, instructions): `bitfield_packet` −18.6%, its loop 144 instructions for each packet where it ran 185; `bitpack` −7.2%, `cfg_dfa` −6.7%, `simd_scan` −3.9%, `hash` −3.5%, `sha256` −1.8%; the geometric mean of the instructions of the 32 programs −1.5%. The cycles of the shared machine moved by up to 50% from one run to the next, so the instructions are the measure. The cost of a `--threads 1` build of `src/driver`, compilers built by the same compiler: debug +0.068%, release +0.023%, `check` +0.000%; the compiler that builds itself with it runs 0.47% fewer instructions in debug and 1.30% fewer in release.
- Refused: **the fold of `Convert(Convert(x, M), T)` as `Convert(x, T)`**, when `M` keeps the value of `x`. It saved the instructions of the middle conversion, which a conversion that keeps its bits no longer costs. What it still changes is the life of the values: without a count of uses it kept both `x` and the middle conversion live (`cfg_dfa` +5.2%: `token := u32(stream[cursor])`, then `u64(token)`), and with one it would remove a value that the allocator already gives one register.
- **Inlining prepares each callee once for a build** (`Inline_Cache`, `ir/opt_inline.fm`). A callee has two forms. The base form is lowered with 512 values at most, legalized for the machine, with its debug checks removed, then SROA, folding and devirtualization: depth 1 inlines it. The deep form is the base form with one level of inlining in it, then SROA and folding: depth 0 inlines it. Before, each caller lowered and optimized each of its callees again: that was 29% of the instructions of a release build of `src/driver`, of which 21% was the inlining inside the callee.
- **Limit code growth around shared procedures.** In both build modes, the checker marks a callee when its recorded call edges come from two distinct callers. Repeated calls from one body and self-recursion do not count as sharing. This cost estimate uses the edges already recorded for context propagation.
- A shared procedure can duplicate its own callees in several callers. Apply the smaller budget when either endpoint has the mark. Reject a callee with more than four locals, including parameters, before lowering it. This local limit also applies to straight-line callees. Apply the shared value limit only to forms with multiple blocks. An explicit `#force_inline` keeps the original limits.
- The pass report replays release optimization on the bodies already checked for the build. It uses their sharing marks and does not check the other branch of a `target.DEBUG` condition. Register allocation still follows the build mode.
- **A form is a function of its callee alone.** Its IR depends on the `Program` and on the symbol of the callee, not on the caller, the depth or the budget of the caller. The caller only decides if it inlines the form: a result buffer for a callee that returns through one, and `INLINE_MAX_CALLER_INSTS`. There is one exception: the inlining inside a callee skips each call to its caller, so recursion is never inlined. A deep form is made with no caller to skip, and keeps the callees whose calls its inlining met (`Inline_Form.met`). If that list holds the caller, the form of that caller would differ, so the caller prepares the callee itself, with itself skipped (43 times in a release build of `src/driver`). Else the inlining met no call to the caller, and made each decision that it makes for that caller: the output has the bytes of a preparation for each caller.
- **An inline split gives the continuation the tail of the caller's instruction list.** The two lists have disjoint capacities, and only the moved values need new block IDs. Callee block IDs form a contiguous range in the caller, and the caller's value budget bounds the temporary value map.
  A split replaces the call in its list with a jump. Its replacement link is already outside the list. Only no-ops present on entry require a sweep.
- **Deep preparation reads the base form until it finds a call to inline.** A caller that prepares its own form also delays the copy until the first rewrite. If no call qualifies, the prepared form shares the base IR. The deep form still records the callees it met.
- **The inliner stops the fit scan as soon as a block exceeds the budget.**
- **The inliner checks eligibility before it prepares a form.** It checks the form's fit, the result slot and the caller budget before it copies or splits the caller IR.
  Record each callee met by a deep form before checking eligibility. Report the first refusal before updating the refusal cache. Report success only after replacing the call.
- **Call discovery searches the dense opcode column.** Use the same byte search for calls, slots, selects, bitwise operations, copies and phis. Visit each block once, including appended continuations and callee blocks. The caller budget can only shrink. Folding and promotion do not introduce new direct calls. Only devirtualization starts another walk.
- **Cloning grows the caller's value arrays only for values it creates.** Callee value IDs still count against the budget, even when the clone skips them.
- **The workers share the forms with no lock and no wait.** A worker that finds no form prepares it in its own arena, then publishes its address in a table with one `Atomic(u64)` for each symbol (`compare_exchange`). If two workers prepare the same form, both use the one published first: it is the same IR. The code generation makes the tables before its workers start. A form lives in the cache arena of the `Codegen` that made it, released with its arena of procedures at the end of the code generation of the module, after the merge and the retries on the main thread. Its peak, for `src/driver`: 16 MB with 1 thread, 15.9 MB for all the workers with 16 threads.
- **A deep form that does not fit keeps no IR**: no caller inlines it. These forms were 76 MB of the cache. A base form that does not fit keeps its IR, because its deep form and the callers that the deep form met start from it.
- **The inliner keeps one byte of refusals per symbol and worker** (`Inline_Cache.refused`: `#force_no_inline`, `@(cold)`, `push_context`, foreign, `#asm`, the value limit and target restrictions). A refusal must hold for every caller.
  A missing form costs another preparation. If local preparation runs out of storage, the caller cannot publish a different result.
  Keep local preparations in a separate arena for the inlining pass. Reuse its space from one callee to the next.
  Reserve it only for the first private form. Use the checker's worker reservation and apply the program's scratch limit.
  With 4,096 bytes left in the caller, a published deep form once succeeded while the same private preparation failed.
  The caller's remaining space must not limit private preparation. A failed publication must leave the same IR and space for later passes.
  Copy each new literal into the caller, including literals from a cached form. Loaded files already belong to the program.
  A local preparation once used the caller's remaining space. GVN then kept two multiplications on a cache miss and one on a hit.
  An unsupported construct keeps its own diagnostic when the compiler lowers the callee.
  - Check the callee on its first call in each worker. The serial and parallel paths share the same eligibility rules. Prechecking every declaration reads bodies that no call reaches.
- Measured on 2026-12-10 with `perf stat -e instructions:u`, a release build of `src/driver` at aa46883, the least wall time of 3 runs (5 with 16 threads) at a load of about 20 on 16 threads:
  - 1 thread: 23.60 G to 22.02 G instructions (−6.7%), 1.97 s to 1.91 s.
  - 16 threads: 31.3 G to 22.2 G instructions (−29%), 0.45 s to 0.36 s.
  - The peak of resident memory: 175 MB to 190 MB with 1 thread, 347 MB to 367 MB with 16 threads.
  - Debug and `check` do not change.
  - The bytes do not change for `src/driver` with 1 and 16 threads, for the 32 programs of `benchmarks/`, and for `formulatool`, `http_server` and `image_gen`.
- Refused: **no deep form for a callee whose base form does not fit.** It saves 16 points more: 18.3 G instructions for a release build of `src/driver` with 1 thread. But the deep form of 23 such callees fits, so they would never be inlined again. `src/driver` would lose 49 KB and change its bytes, and `ray_bvh`, the only benchmark whose bytes change, would run 37% more instructions (1.37 G to 1.87 G) and 9% more cycles.
- Refused: **a cache for each worker, with no shared table.** Each worker prepares the same forms again: 29.4 G instructions with 16 threads, against 22.2 G.
- **The stores of an argument move to its call** (`opt_slot_stores_sink`, `ir/opt_slot_stores.fm`). Lowering builds an aggregate argument, including an omitted `#caller_location`, in a slot of its own (`FLAG_SLOT_ARGUMENT`). If inlining puts the only reader on one path, the stores can move to that path. One block must write the slot and dominate the block that reads it. The reader must not be in a deeper loop. A store reads SSA values that dominate the reader; a `Copy` reads memory when it runs, so it never moves. The pass runs only after a procedure inlines a callee and computes the CFG only if a candidate slot spans two blocks. If a call stays shared, its caller still builds the place before the call. `tests/ir_caller_location.fm` isolates the optimization with a forced-inline helper and checks both callers in release mode. In the 2026-12-11 measurement, a release build of `src/driver` took 21,486 million instructions with one thread. Running the pass for every procedure added 1.2%.
  - Refused: **the place as a constant in the read-only data**, whose address the call passes. It costs one instruction on each path, also where no inlining happens, but each writer of the image needs a constant record with the addresses of two strings, and `#run` a cell for it.
- **Recursion is not inlined.** A call to the procedure itself, or to the caller from depth 1, stays a call. `opt_tail_recursion` turns a self tail call into a loop.
- **If-conversion waits for inlining.** Phase A folds with no if-conversion. Before inlining, a flag is the result of a call, and a `select` hides the branch that jump threading needs after inlining.
- **A linear merge without phi replacements does not restart folding.** It moves the same instructions and removes a jump. If the preceding fold made no changes, each remaining instruction still has the same inputs. After a full sweep, this merge also preserves liveness. The removed jump had no value inputs. Run the first sweep unless the preceding pass already removed dead instructions.
- **An IR value ID survives growth. A table address does not.** Creating a constant can replace all operand tables.
  Create the constant before indexing the destination. Otherwise the bit test of a comparison chain can lose its
  mask or its comparison with zero. Skipping the fold in the backend leaves the same invalid IR.
  The same rule applies before optimization, including vector broadcasts and the sentinel for a wide index.
- **A chain of comparisons of one value with constants is one test** (`opt_compare_chains`, `ir/opt_chains.fm`). `||`, `&&` and `else if` lower a chain of blocks, each with one comparison and its branch. The pass reads the set of values that the chain sends to each of its two targets, and writes one test for it:
  - an interval from the lowest or to the highest value of the type: one comparison;
  - two points that differ in one bit: one comparison after `or` (`'{'` and `'['`: `or r, 32`, `cmp r, 123`);
  - from 3 comparisons, another interval: the value less its low end, compared without sign with the span, in 64 bits (`x == 5 || (x >= -3 && x <= 4)`: `add r, 3`, `cmp r, 8`, `ja`);
  - from 3 comparisons, a set of points within 64 values: the range test, then the bit of a mask at the offset (the white space of `json_scan`: `cmp r, 23`, `ja`, `mov eax, 0x800013`, `bt rax, r`, `jae`), 6 instructions where the chain has 2 for each comparison.
  - The general IR pass leaves two ordered comparisons intact. Its earlier subtraction rule slowed `words` by 3.3% and `json_scan` by 0.5%.
    The amd64 selector can combine an inclusive unsigned byte interval after allocation when both failures share a target.
    See [byte interval branches](optimizer_cost.md#byte-interval-branches-on-amd64) for flag dependencies and cycle measurements.
  - A pass of the IR and not the selection: the chain is several blocks, and the selection reads one block at a time. The form of each test is one that the folding keeps (`Add` of the negated constant, not `Subtract`): a form that the folding rewrites costs one more round of `opt_fold_and_cfg` in each procedure with a chain, 0.4% of a release build of `src/driver`.
  - A chain whose target holds a phi stays: the values of the phi from each block of the chain must agree. So a chain that gives a value (`return c == ' ' || c == '\t' || c == '\n'`) stays, and if-conversion makes it a select of its comparisons, which the pass does not read (`ROADMAP.md`).
  - Each link has one predecessor: the links under a head form a tree. A link that two blocks of the chain reach stays, as the test of `'A'` in `(c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'` (`ROADMAP.md`).
- **A division by a constant that cannot fault has no effect** (`ir_has_effect`). An integer `Divide` or `Remainder` faults on a divisor of zero, and a signed one also on the least value divided by -1, so each has an effect: no pass removes, moves or merges it. With a constant divisor that is not 0, and not -1 when signed, it cannot fault, so it is as pure as a product: the motion of invariants takes one out of a loop, and one that nothing reads goes. In `fannkuch`, the folding reads `index % 2 == 0` as `index & 1 == 0`, and the `idiv` that nothing read stayed in the loop.
  - The lowering marks such a division (`FLAG_DIVISION_NO_FAULT`, in `lower_checked_division`, which writes the checks of the other divisors), and `IR_OP_FAULTS` names the operations whose effect is only a fault: `ir_has_effect` reads both from bits that it has loaded, with no test of the divisor. A division whose divisor becomes a constant only later, after inlining, keeps its effect.
  - Refused: **the test of the divisor in `ir_has_effect`** (0.35% of a release build of `src/driver`; 0.93% out of line, as the call in the loop of `opt_dead_remove` kept its values out of the registers that a call clobbers), and **the flag set by the folding** (0.39%: `opt_fold_instructions` then inlined fewer of its callees). The flag of the lowering costs 0.046%; `ir_has_effect` also reads the table of the operations with no decoding now, which saves 0.16%.
- **The writes of the fields of one word share one mask** (`opt_field_writes`, `ir/opt_fields.fm`, after phase B). The lowering writes each field of a `bit_field` on its own: a mask clears its bits, then an `or` sets them. The pass makes two changes, in this order:
  - a read of some bits of a word that a later write masks (a mask, a shift, a mask after a shift, a shift after a shift) passes under an `or` or a `xor` whose other operand holds none of them, and under a mask that keeps them all: the read of `meta.flags` between two writes of `bitfield_packet` reads the word from before them, so the word between the writes has one use;
  - a mask over an `or` that only it reads, whose other operand keeps its bits under the mask, passes under the `or`, and the masks merge: `(((m & c1) | x1) & c2) | x2` is `((m & (c1 & c2)) | x1) | x2`. The lowest mask holds them all, each other mask gives way to the `or` that it read, and each `or` keeps its place. A conversion to a narrower unsigned type and back that keeps each bit passes: the lowering writes a `bit_field u32` in 64 bits.
  - When a signed read bypasses an insertion, both shifts must use the right shift count to sign-extend the original field. Reuse its constant. Creating a constant can move the operand columns and invalidate a pending write to the left shift count.
  - A merge can remove the first mask below the result. Transfer the result's uses to the surviving instruction after following all replacements.
    Counting them on the removed mask left a shared word with one use. A second merge then cleared bits for both readers.
  - A pass of the IR, and not the folding: both changes need the count of the uses of each value, which the folding does not keep. The pass counts them only in a procedure where an `or` reads a constant mask of a word that an `or` made (`field_chain_exists`).
  - Refused: **reading each field from the value that its write set**, after the last write too. The final word lives anyway for its store; the written values then lived to the end of the loop of `bitfield_packet`, which moved its counter and two other values to the frame. Refused: **new `or` values at the place of the last mask**: each written value then lived up to it, with the same effect.
  - Measured on 2026-12-10: `bitfield_packet` runs 115 instructions for each packet where it ran 121 (C runs 111): one `and` with `movabs 0x3ffc00003ffffff`, the mask of C, where 5 `and` and 3 `movabs` were. It runs 4.9% fewer instructions and 9.2% fewer cycles (the least of 30 runs on one core); no other program of `benchmarks/` changes. The cost of a `--threads 1` release build of `src/driver`: 0.33% when the pass counted the uses in each procedure with an `or`, 0.012% with the test (the least of 5 builds); the code of `src/driver` does not change.
  - The pass runs once on each lowered body, in the first round of its first folding, before if-conversion makes selects of the tests: phase A of each procedure, and the base form of each callee, whose merged chains the inliner copies. It finds the heads in one reading of the blocks, and walks only the tree of links under each head.
  - Refused: **a run at each call of `opt_fold_and_cfg`**, 0.47% more of a release build of `src/driver` for 0.06% less code; **a run after phase C**, where the forwarding of loads gives the same value to more comparisons (`n.kind == .A || n.kind == .B`), 0.12% more, and the compiler that it built ran 0.07% more instructions than the one without it; **a walk in depth of the whole control flow** to find the chains, 0.45% more. Each measure: `perf stat -e instructions:u` of a `--threads 1` release build of `src/driver`.
- **A float keeps its bits.** The compiler folds a float operation with the SSE2 operation that the code runs, so the result has the same bits. A comparison of two float constants folds in the type of its operands, so the rules of NaN hold. A division by zero does not fold.
  Carry the operand precision with each folded value, including across a suspended chain.
  When either operand gives the operation type `f32`, convert both operands before arithmetic or comparison.
  Keep the rounded result for the next operation. A distinct type keeps the precision of its base type.
  An untyped expression retains full precision until conversion. The destination alone does not type its intermediate operations.
  An ordinary conditional converts the selected value to the common branch type before the next operation.
  The other branch can supply a type without supplying a value. In a `#if` expression only the selected branch supplies a type.
  A forward reference in the other branch uses the declaration type stack. The number of declarations does not limit precision.
  Keep the inferred type separate from the constant value. A second reader can reuse the type without running an initializer.
  Use the same stack for the operands of the unselected expression. A division needs the divisor's type here, never its value.
  A repeated type request cannot establish a value cycle. Leave value diagnostics to the evaluation that needs the value.
  A probe owns its provisional types. Discard them when its scope ends.
- **No reassociation of floats.** In a vector loop and in a pair of lanes, each lane runs the scalar operations of its element. A reduction into a phi keeps its scalar additions in order, even when SIMD computes the terms of the sum.
- **The alias facts hold for one epoch.** `opt_alias_analyze` gives the slot of each address, the slots that escape and the `#no_alias` groups for one `Ir_Function.epoch`. Each new value raises the epoch (`ir_value_new`), and so does `ir_compact`, which numbers the values again. `opt_accesses_may_alias` and `opt_root_is_nonescaped_slot` stop the compiler on facts of an older epoch, and `opt_alias_current` analyses again when the epoch changed. The cause: the strength reduction makes a pointer `Phi` from a slot, and with the facts of before, that `Phi` had no slot and the slot had not escaped, so a store through it "could not alias" a load of the slot (`tests/alias_facts_after_strength_reduction.fm`). A replacement of a value by an equal value, or a rewrite in place that computes the same value, keeps the facts sound, so it keeps the epoch. A root that the facts never saw can address anything. The second analysis after the strength reduction changes no byte of `src/driver` or of the benchmarks, and no measurable time of a release build. Refused: an epoch that each pass raises by hand, which a new pass forgets with no message; and an answer of "may alias" on old facts, which hides a stale read instead of naming it.
- **Load forwarding reads the cached access in place.** Equality and alias checks read both access records by address. Checks for read-only memory and escaped slots take the root alone. One scan invalidates entries and finds the first free entry for a store. Loads still append, so the table order and forwarding choices stay the same.
  - A bit mask tracks live entries without changing their positions. Walk its set bits in table order. Keep the table extent across branches, including empty entries, because it controls where a load can append and how far forwarding propagates.
  - The local forwarding walk records the first and last surviving scalar loads and whether the block can clobber memory. The merge walk uses those bounds and skips the separate summary scan. A load replaced during the merge walk can still lie inside those bounds, so each candidate must still be a load.
  - A vector store marks the block as a writer even with no local loads. At a join, check the whole vector against each scalar read from a dominator.
  - Local forwarding, merge checks and loop motion use the same rule for volatile reads and writes. The operation must support volatile access because other operations reuse the flag bit.
  - A volatile access can run a handler that changes another location. Discard mutable reads even for a disjoint destination. A record store can lower to a copy or a zero fill.
  - Keep a volatile copy intact. Splitting it into ordinary word stores loses the access before forwarding checks its flag.
  - A zero fill has the same ordering rule as a store. Argument sinking cannot move it to only one branch. Append loop fusion cannot discard it with the scratch array.
  - Alias analysis resolves a plain load's base only when it can derive a parameter group or a column group. A slot never derives through a load.
- **Loop vectorisation** (`loops_vectorize`, `ir/vectorize.fm`) takes a counted loop with one body block that works element by element on arrays. It gives three loops: 4 vectors a turn, 1 vector a turn, and the scalar loop for the rest. The vectors have the widest width of the machine (`Machine.vector_bytes`: 256 bits under `--cpu=x86-64-v3`), and the loop takes only the lane types and the operations that the table of the machine names.
- **The bounds checks of a vector loop stay exact.** The count of vector turns stops at each length, so the scalar loop traps at the same element, after the same stores, as the loop with no vectors.
- **Overlap is checked at run time.** The 1-vector loop needs two accesses at the same address or at least one vector apart. The unrolled loop needs them at least 4 vectors apart, because it loads the 4 copies of an instruction before it stores. Each rule gives its own count of turns. `#no_alias` parameters, distinct `#soa` columns, slots and globals need no check.
- **Pairs of f64 lanes** (`values_pair`, `ir/slp.fm`) join two like f64 chains of one block into one chain of 2-lane vectors, from two stores 8 bytes apart. A pair changes the block only when it saves instructions.
  Keep the first store until the pair has read its address. Dropping an instruction releases its first operand for the replacement link.
- **Counted loops under register pressure** can test the next index at the latch when the first test is known to pass. The exit reads the latch values, so the header phis need not live through the body just to reach the exit. Every body instruction must meet the same scalar rules as for unrolling. At most two rotation attempts per procedure can inspect its uses, including attempts that find another use of the compare. The use check resolves Nop replacements. Rewriting an operand list makes a copy so that other instructions can keep the original list.
- **Not in the set**: vectorisation of other loops (reductions, conditions, strides, several blocks), interprocedural alias analysis and profile-guided layout. Each one is a step only if the measure of the code of modus against LLVM names a loss that it removes ([speed_budget.md](speed_budget.md), "The measures").

## The backend

- **Five parts** ([backends.md](backends.md), "Step 4: the modules as built"): `src/backend/register_allocate.fm` (the allocation, which reads the registers of the machine), `src/backend/stack_slots.fm` (the places of slots in the frame), `src/backend/amd64/select.fm` (the selection, prologues, calls, parallel moves and traps), `std:arch/amd64` (the encoding), and `Abi_Descriptor` in `src/checker/abi.fm` and `src/backend/amd64/abi.fm` ([../features/calling_conventions.md](../features/calling_conventions.md)).
- **The register allocator is a linear scan on SSA**, after Wimmer and Franz (2010, "Linear Scan Register Allocation on SSA Form"). It gives each value one location: a register or a slot of the frame.
- **Before the scan**, `register_allocate` splits the critical edges to blocks with phis, so the moves of a phi go at the end of a block that ends with a jump. At the exit of a hot loop with no call, followed by a call, it adds a phi of one operand (`split_call_free_loop_exits`). The values of the loop then do not cross the call, and they can take caller-saved registers.
- **The order of the blocks** is the reverse postorder, with the blocks of each loop after its header and the cold blocks (traps, unlikely paths) at the end of the procedure (`x64_order_blocks`).
- **Liveness covers only the values that cross blocks.** A value used only in its own block takes its interval from its definition and its uses, so the sets stay small on large procedures ([one_ir.md](one_ir.md), "Step 3, first round: debug through the IR").
- **One interval for each value**: from its first to its last position in the order of the blocks, over each block where it is live. A phi and a parameter start at the start of their block: the prologue moves every parameter on entry.
- **Reuse the order and activity already known.** Without loops or cold blocks, the allocation uses the CFG order directly. The active register masks tell the scan which entries it can read, so it leaves inactive entries uninitialized. The save list visits only the set bits of the float register mask, in hardware register order.
- **Weights**: each definition and use weighs 16 times more for each loop around it, and 1 in a cold block. When no register is free, the value with the least weight for each position of its remaining length goes to the frame: an active value, or the new value. A value that crosses a loop with no use in it gives way to the values of the loop.
- **In release, the scan runs a second time with the eviction by whole weight, and the allocation whose values in the frame weigh less stays.** A value has one location for its whole life, so to evict it sends each of its uses to the frame, the past ones too. The eviction by density fails on one shape: a short value of a loop evicts a value used everywhere. In `check_stmt`, the `Body_Checker` (weight 90,727) gave its register to a value of weight 2,304, and one more argument of an error call in a cold path sent `p := bc.program` to the frame: +1.9 M instructions on `check src/driver`. The eviction by whole weight alone fails on the opposite shape: the temporaries of a loop under pressure go to the frame one after the other (`chacha20` +45 %, `threaded_vm` +45 %, `regpressure` +30 % of instructions). The two rules decide the same until the first scan evicts a value heavier than the new one, so the second scan runs only then: in 922 of the procedures of `src/driver`, and it wins in 408. Measured against the scan by density alone: `check src/driver` −0.67 %, `words` −5.15 %, no benchmark loses, and the release build of `src/driver` costs +0.26 %. A debug build keeps the scan by density alone. Refused: the normalized spill weight of LLVM (`weight / (size + 25 instructions)`), which keeps `p` in the frame and loses on `regpressure`, `words` and `chacha20`; a demand bounded by the innermost loop, which loses 12 % on `threaded_vm`; the second scan resumed at the first disagreement, which costs more than a whole scan because its state slows the hot loop of the scan. Since 2026-12-11 the scan by density splits a value that it evicts in a nested loop that the value passes through: a store before the loop and a load before the uses after it, two values in the IR, so each value keeps one location, and the scan then runs again by density with the intervals of the splits ([interval_splitting.md](interval_splitting.md)). That does not remove the conflict: 95 % of the evictions where the two rules differ are of values that the loop of the eviction reads.
- **Hints**: a phi and its operands prefer one register, and the result of a two-operand instruction prefers the register of its first operand. Each hint that holds saves a move.
- **The use pass skips instructions without value operands.** The opcode table identifies operands. The pass reads the result's interval only for instructions that can prefer an operand's register. Phi operands still use predecessor positions.
- **The allocation initializes its sentinel arrays in bulk.** The register map and unset positions and intervals each use a repeated byte.
- **The registers**: 12 general registers, caller-saved first: r10, r11, r8, r9, rsi, rdi, rdx, then rbx, r12, r13, r14, r15 under SysV (Win64 has its own order). r15 holds the context instead when the procedure uses it or makes a call ([../features/context.md](../features/context.md)). 14 vector registers: xmm2 to xmm15. rax and rcx are the scratch of the selection; rbp is the frame pointer, because the stack traces of modus walk it.
- **A value that crosses a call** takes no caller-saved register: a callee-saved register or the frame. A value that crosses a division takes no rdx, and a value that crosses a string copy takes no rsi or rdi.
- **rdx is a register of the allocation and a scratch of the selection.** Outside a call or an intrinsic, the selection writes rdx only in a `Divide`, a `Remainder`, a `Mul_High` (and the `Multiply` fused before it, with the same operands) and a `Count_Ones` with no `popcnt`. The allocator records these positions, and a value live across one takes no rdx; an operand is read before the write and the result is written after it.
- **The frame**: two spilled values whose intervals do not meet share one slot; two slots of any size that are never live at the same time share one place ([ir_stack_slots.md](ir_stack_slots.md)).
- **Every edge to a phi block ends in an unconditional jump before allocation.** Split edges from branches and switches even if the destination has one predecessor. Late CFG folding can remove a predecessor without removing its phi. The single remaining operand can still need a copy, for example when the phi lives across a call.
- **AMD64 phi copies on one edge run in parallel** (`ssa_emit_phi_copies`). General and vector registers have separate identities. Spill slots of the same size can be reused across register classes, and different slots cannot overlap. A copy can write its destination only after the other copies have read its old contents. To break a cycle, save a source in a reserved scratch register of the source's type, then redirect its readers. `RCX` and `XMM1` keep that source while other copies use `RAX` and `XMM0`. This needs no extra slot in the frame.
  The Build view replays this resolver on the allocated jump edges in the build's mode. The inspection instance records the original copies, their read-before-write dependencies, and the operations in emission order. It uses the resolver's location identity test, so an integer and a float can depend on the same spill slot. Record a scratch save at the cycle break and show which later copies read scratch. Ordinary builds instantiate the resolver without observation. The worker groups the evidence by edge before the view draws visible rows.
- **The selection** walks the blocks in the order of the allocation. The count of uses of each value decides the fusions, for example a comparison into its branch.
- **AMD64 arithmetic on `u32` can encode every 32-bit constant directly.** The operation keeps the low 32 bits and clears the high half.
  When an addition needs a separate destination, use a 32-bit `lea` with the constant as its displacement.
- **In release, a jump back to a small loop header runs a copy of the header** (`ssa_header_rotates`, `ssa_emit_header_copy`, `src/backend/amd64/select.fm`). The header ends with a comparison and a branch that the selection fuses, and holds at most 4 other instructions (`HEADER_COPY_LIMIT`), each an operation of registers, a conversion or a load. The copy follows the phi copies of the jump, so each register holds what it holds at the start of the header: the copy computes each value into the register of that value, and its branch goes back into the loop or out of it. A turn then ends with one conditional jump, not a jump to the test and the branch of the test.
  - Why the selection and not a pass of the IR: the passes that read loops (preheaders, invariants, induction variables, unrolling, vectorisation) read a loop with its test in its header. A rotated IR has a second test, its blocks and its phis. In the selection the copy is a second walk over the instructions of the header, and the allocation does not change.
  - Debug writes no copy: each line of source keeps one place in the code, and the compile pays nothing.
  - Each block computes its fused comparison once, before the walk (`Ssa_Emitter.fused_compares`). A call for each block in the walk cost 0.045% of a debug build of `src/driver`: the walk keeps many values live across the call.
  - Measured on 2026-12-10 (`bench --cycles`, instructions): `sort` −7.5%, `fannkuch` −7.2%, `lz` −4.7%, `slice_simd_saxpy` −4.6%, `knucleotide` −4.3%, `mandelbrot` −4.2%, `bfs`, `matmul` and `words` −4.1%; the geometric mean of the 32 programs −2.7%. `interp` does not change: its loop is a `switch`. The cost of a `--threads 1` build of `src/driver`, compilers built by the same compiler: debug +0.017%, release +0.054%, `check` +0.000%. The compiler that builds itself with it runs 1.42% fewer instructions in debug and 2.18% fewer in release, and its code grows by 94 KB (1.4%).
- **In release, a comparison reads a load as its memory operand** (`ssa_load_folds`, `ssa_emit_compare_flags`): `cmp r11d, [r10 + r8 * 4]`, `cmp byte ptr [r10 + r11], 250`. The load is just before the comparison in its block, the comparison is its only use, it is not volatile, and the other operand is in a register of the allocation or is a constant that fits an immediate of the size of the load. The comparison then has the size of the load: the low bytes of two canonical values compare as the values, with the signedness of the comparison. A constant in first place swaps the comparison.
  - Nothing runs between the two, so the comparison reads what the load would read, and the registers of the address still hold it: a value whose last use is the load gives its register to no value before the comparison. The address takes the scratch registers `rax` and `rcx`, which no other operand then needs.
  - The selection decides it: the IR keeps the load as a value, and the allocator still gives it a register, which nothing writes.
  - The walk that counts the uses also notes each comparison just after a load; only those pairs are checked after it (`ssa_count_uses`). A pass of its own over each instruction cost 0.13% of a release build of `src/driver`, and a test of the mode for each instruction of debug 0.2% of a debug build, so debug has a loop of its own.
  - A comparison of 32 bits takes a constant up to `0xFFFF_FFFF` as its immediate, the bits of the constant, instead of a register.
  - Measured on 2026-12-10 (`bench --cycles`, instructions): `sort` −6.8%, `graph_dijkstra` −3.3%, `knucleotide` −3.1%, `lz` −2.6%, `bfs` −2.3%, `trees` −2.1%, `words` −2.0%; the geometric mean of the 32 programs −0.8%. The release code of `src/driver` shrinks by 0.87% (7,008,320 to 6,947,200 bytes). The cost of a `--threads 1` build of `src/driver`, compilers built by the same compiler: debug +0.077%, release +0.066%, `check` +0.000%; the compiler that builds itself with it runs 2.62% fewer instructions in debug and 3.25% fewer in release.
- **In release, a branch reads the flags of the same comparison just before it** (`ssa_flags_kept`, `ssa_compare_form`, `src/backend/amd64/select.fm`): when the fused comparison of a block is the first instruction that it writes, and writes the instruction of the fused comparison at the end of its one predecessor, the block writes its conditional jump alone. `if x == y ... else if x < y` is `cmp r10d, r11d`, `jne`, then `jae` with no second `cmp`.
  - The instruction is the same when the operands are one value, two equal constants, or two folded loads of one address of the same size: no instruction runs between the two, so the memory is the same. The condition of the second comparison comes from its own operation, swapped as `ssa_emit_compare_flags` swaps it.
  - The block has one predecessor, so it has no phi and no move at its entry, and it is no loop header, so a copy of a header writes the same flags before it.
  - Debug writes the second `cmp`: the test at each fused branch cost 0.15% of a debug build of `src/driver`, and a walk of each block 0.25%.
  - Measured on 2026-12-11: `rel_tree_walk` runs 3.6% fewer instructions (672,445,565 to 648,444,375); the cycles were too noisy under a load of 60 to measure. One of the 66 builds of `benchmarks/` changes. The release code of `src/driver` is 7,929,512 bytes before and after (the ELF object of release: 9,148,576 to 9,146,504). The cost of a `--threads 1` build of `src/driver`, compilers built by the same compiler: debug −0.023%, release +0.046%, `check` −0.015%.
  - Left: in `knucleotide`, the block of the second test of `e.count == 0` has two predecessors, the test in the loop of `slot_of` and the end of the comparison of the strings. The edge from the first test knows the result of the second, which jump threading in the IR gives; a jump past the `cmp` of the block would add a `jmp` on the common path, as the block is the fall-through of the first test.
  - Refused on 2026-12-11: a threading in the IR that sends the edge to the target of the block when the block holds only the loads of its comparison, its comparison and its branch, and no other block reads them. It fired in 57 procedures of the library, on tests of `nil` that inlining repeats, and the compiler built with it ran 0.06% fewer instructions in debug and 0.18% in `check`; but a release build of `src/driver` cost 0.30% more, and 0.45% when only the cleanup of the graph followed it. It never fired on `knucleotide`: at the end of phase C, the value numbering has given the later load of `e.count` the load of the block, so a block after the target reads it, and the edge needs a repair of SSA, a phi of the two loads at the target and at the join after it. Its first form also broke `tests/stdlib_text_regex.fm`: a block held loads that a later block read, and the new edge left them undefined.
- **A loop exit can retest the header operands.** A scan that stops on a bound or a delimiter often tests the bound again after the loop.
  Sharing the boolean forces every iteration to materialize it. Duplicate only a 64-bit integer less-than test on a direct exit that branches on that value.
  Its SSA inputs dominate that branch. Keep loads in place and let allocation preserve their values.
- **In release, a select reads the flags of its comparison** (`opt_compares_sink`, `src/ir/opt_sink.fm`; `ssa_compare_folds`, `src/backend/amd64/select.fm`): `cmp` or `test`, then `cmovcc`, where the code wrote `setcc`, `movzx`, `mov`, then `test r8b, 255` and `cmovne`. The comparison writes the flags first, while its operands hold their values; the operands of the select follow with no write of the flags (a zero is `mov r32, 0`, not `xor`).
  - The pass of phase E moves each comparison of a select to just before it in its block, when no instruction between reads it, with the bitwise and that only the comparison reads. The allocator then sees the operands of the comparison live up to the select. A pass and not the selection: the selection cannot tell that a register still holds an operand at a later instruction.
  - The move crosses at most 8 instructions (`COMPARE_SINK_DISTANCE`), a bound from a measure of 2026-12-10: 3,975 of the 3,978 such selects of `src/driver` (99.92%) stand at most 8 instructions after their comparison, the other 3 at 17 to 20, and each of the 336 of the 32 benchmarks at most 4. A linear form with no bound, one walk over each block of a select with the place of each value and of its first two readers, moved those 3 too and changed no byte of the benchmarks, for 0.073% of a release build of `src/driver` where the bound costs 0.035%: the blocks of the selects are long after if-conversion, and the walk reads each of their operands.
  - The lowering already puts the comparison of a branch just before it: the same move for branches changed no byte of `src/driver` and cost 0.04% of its release build. The pass finds the selects with a search of bytes in the array of operations (`strings.index_byte`): a walk over each instruction of each block cost 0.07%.
  - A bitwise and that only a comparison with zero reads, just before it, is a `test` of its operands: `test r10b, 24` for a mask of one byte, `test r, imm32`, or a register for a mask past 32 bits (`ssa_and_folds`).
  - A shift to the right that only such an and with the mask 1 reads, just before it, is a `bt` of its operand: `bt r, 30` for a constant count, `bt r, r` for a count that the IR marks in the width of the type (`FLAG_SHIFT_IN_RANGE`, as the bit test of a chain does; `ssa_shift_folds`). The carry is the bit, so `!= 0` is `CC_B`. `opt_compares_sink` moves the shift with the and, when no instruction between reads it: the boolean fields of `bitfield_packet` are `bt r13, 30` and `cmovae`.
  - A comparison with zero is `test r, r`: the same flags, a byte shorter. A constant in first place goes to the immediate, with the comparison swapped. A comparison that gives a value writes `setcc` into the low byte of its register, then `movzx`, with no `mov` from `rax`; `emit_setcc_low_byte` now writes the REX prefix of `sil` and `r9b`, whose byte it wrote into `dh` and `cl` before (`tests/stdlib_arch_amd64_decode.fm`).
  - Measured on 2026-12-10 (`bench --cycles`, instructions): `rel_tree_walk` −15.9% (a relative pointer of zero is `test` and `cmove`), `bitfield_packet` −10.7% (127 instructions for each packet where it ran 143), `knucleotide` −8.0%, `fannkuch` −7.9%, `sroa_alias` −4.7%, `lz` −4.1%, `json_scan` −4.0%; the geometric mean of the 32 programs −2.2%. The release code of `src/driver` shrinks by 0.93% (7,021,016 to 6,955,792 bytes). The cost of a `--threads 1` build of `src/driver`, compilers built by the same compiler: debug +0.040%, release +0.035%, `check` +0.000%; the compiler that builds itself with it runs 2.38% fewer instructions in debug and 1.41% fewer in release.
- **A product by a constant gives its scale to the `lea` of its add** (`ssa_scaled_factors`, `ssa_scaled_add`, `src/backend/amd64/select.fm`): a product of 64 bits by `m * 2^s`, `m` 1, 3, 5 or 9 and `s` 0 to 3, or a left shift by 1 to 3, that only an add of 64 bits reads, with the other operand, the product and its operand in registers:
  - a scaled or folded operand needs the ordinary add selection to apply its scale. The fused `add; adc` reads complete operands only. Otherwise `1 + 10 * 41` gives 206 instead of 411 when the high word also uses the carry (seed 24000039019);
  - just before the add, it folds into it: `x * 10 + y` is `lea rax, [x + x * 4]` and `lea r, [y + rax * 2]`, 2 cycles where `imul` and `add` took 4, and `x * 4 + y` one `lea`;
  - elsewhere, the product with `m` not 1 holds `x * m`, one `lea`, and the add takes the scale: `value * 10 + i64(digit - '0')` of `json_scan`, where the conversion of the digit stands between them;
  - one operand of an add gives its scale, and the selection computes the other one: when both did, the add read a product that no instruction wrote (`with_first` of `tests/variadic.fm` gave 3042 for 3060, found by the suite before the landing; `mul10_add_both` of `tests/release_gauntlet_opts.fm`);
  - a constant, an address or a spilled value as the other operand keeps the `imul` and the `add`: the constant would take a register and an instruction more.
  - a product that holds `x * m` does not fuse with the `Mul_High` of its operands into one `mul`, which gives the whole product: the add took its scale once more, and in release `wide + 72 * wide` of a `u128` gave `3 + 72 * 24` (fuzz seeds 16409 and 6827, a fault of the landing of 2026-12-11; `tests/scaled_add_wide_product.fm`). The verifier of the allocation does not see this class, as each register holds the value that the allocation gave it; the differential fuzzer (`debug == release == #run`) found it.
  - A product by 3, 5 or 9 that no such add reads is one `lea`, 1 cycle where `imul` takes 3; another product stays one `imul`, as a `lea` and a shift are two instructions: they cost 0.13% more instructions to a debug build of `src/driver`, whose compiler multiplies indexes by 24.
  - The walk of the uses (`ssa_count_uses`) records each operand of an add that is a product or a shift, so the selection walks no instruction more: a walk of its own cost 0.22% of a release build of `src/driver`.
  - Measured on 2026-12-11 (the least of 15 runs on one core, three rounds, under a load of 44): `json_scan` 0.3% to 1.1% fewer cycles with the same instructions. The release code of `src/driver` is 7,827,728 → 7,819,536 bytes; 38 of the 66 builds of `benchmarks/` change. The cost of a `--threads 1` build of `src/driver`, compilers built by the same compiler: debug +0.058%, release +0.071%, `check` −0.042%.
- **A product of 32 bits takes any constant of 32 bits in the instruction** (`imul r32, r32, imm32`, `emit_imul32_immediate`): the low bits of the product do not depend on the sign of the immediate, and the 32-bit form clears the high half. A constant past 2^31 went through a register (`mov ecx, 0x9e3779b1`, then `imul`), and a smaller one took the 64-bit form and a `mov r32, r32`. Measured on 2026-12-10: `lz` runs 2.5% fewer instructions and 2.6% fewer cycles (the least of 30 runs on one core), `bitfield_packet` 114 instructions for each packet where it ran 115.
- **A shift by a count that can pass the width** gives 0, or the sign in each bit for `>>` on a signed value ([../features/language.md](../features/language.md)), where the machine takes the count modulo 64. The selection writes `cmp rcx, width`, `jae` to a stub after the procedure, then the shift; the stub sets 0, or shifts by 63, and jumps back (`ssa_flush_shift_stubs`). The usual path takes no jump.
  - A count whose possible bits stay under the width needs no test (`ir_possible_bits`): `x >> (n & 63)`.
  - Measured on 2026-12-10 (the least of 30 runs on one core, change from the stub in the line of the shift, which the usual path jumped over): `bitpack` −3.5% of its cycles, `threaded_vm` −0.7%, with the same instructions.
  - Refused: **the shift with no jump** (the shift, then `cmp`, `sbb rax, rax` and `and` to keep or clear it; `cmova` of the count for `sar`): one instruction more on the usual path, `bitpack` +3.5% of instructions, and no clear gain of cycles on a loaded machine (`bitpack` −1.8%, `threaded_vm` +4.8%).
- **Alignment**: each procedure starts on 16 bytes (`int3` between procedures), and each loop header on 16 bytes after multi-byte NOPs. So the padding depends only on the procedure, not on the code before it or on the worker that made it. A loop whose jump back runs its header keeps the alignment of the header, which each entry into the loop runs once.
- **A dense switch is a table of jumps** (`Ir_Op.Switch`, chosen by the lowering). A procedure keeps its tables in one read-only area. With 32-bit relative entries, one area address serves for the load and for the target: `cmp r, count`, `jae`, `lea rcx, [rip + area]`, `movsxd rax, [rcx + r * 4 + offset]`, `add rax, rcx`, `jmp rax`.
  - A fixed-address Linux executable in release uses 64-bit target addresses. The ELF writer rebases them before the program runs. After the range check, dispatch needs only `lea` and an indirect jump through memory. Objects, workspace images, and Modus modules keep relative entries.
  - A table can bypass an edge block with no emitted work. See [the dispatch allocation and measurements](optimizer_cost.md#work-between-indirect-jumps).
  - Release amd64 omits the range check when a bounded walk proves that the index is below the table length. Every input of a phi or select must satisfy the same bound. A loop can feed a phi back to itself: each entry must establish the bound, and each cycle must preserve it. Constants and masks establish bounds; integer conversions can preserve them. Unknown inputs and walks that exhaust the budget keep the range check. The walk uses fixed scratch space and leaves the CFG and register allocation unchanged.
  - Each part has its stage. The selection writes the dispatch, the area, and each entry as the offset of its target in the procedure plus its own offset in the area (`rodata_add_jump_tables`). The writers turn each entry into the distance when they place the sections (`Patch_Form.Entry_Relative_32`): an executable or a Modus module writes it, an object writes a PC-relative relocation, and a workspace image lists the entry in its code references (kind 3), from which `std:binary/elf` and `std:binary/pe` write that relocation.
  - Why the distance from the area and not from the code: a distance from the code needed a second `lea`, of the code, at each dispatch, and the index went through `rax`: 8 instructions where 6 remain.
  - The area is never shared with equal bytes, because two procedures with equal entries have different distances. Before, equal tables of two procedures shared their bytes (`rodata_add_string`): the tables of `src/driver` are 24,708 bytes (6,177 entries), and its read-only data grows by 12,144 bytes where its code shrinks by 5,376 (2026-12-10).
  - Refused: **the address of the area in a register for the procedure.** A value of the IR (`Jump_Tables`, the second operand of the `Switch`) that the motion of invariants took out of a loop and the allocator kept, with its `lea` again where it had no register (a load from the frame before the indirect jump cost `threaded_vm` 4.8% of its cycles). The dispatch was then 5 instructions, but the programs ran more cycles than with the `lea` at each dispatch, measured on 2026-12-10 (the least of 30 runs on one core, change from the code with a second `lea`): `expr_vm` +2.2% against −17.3%, `interp` −7.6% against −9.0%, `threaded_vm` −0.1% against −1.0%, `cfg_dfa` −2.1% against −1.8%, for 4 points fewer instructions on `interp` and `expr_vm`. The loads, the wrong predictions and the micro-operations do not explain it; the register moved other values to `r12` and `r15`.

- **The CPU levels**: baseline x86-64 uses SSE2. `--cpu=x86-64-v3` adds the VEX forms, AVX2, FMA3, BMI1, BMI2, POPCNT, LZCNT and TZCNT; `x86-64-v4` adds 512-bit vectors; `native` reads the host.
- **Refused: interval splitting in the form of Wimmer** (a location for each range of an interval, with moves at each split and on the edges). With it, each read of a location in the selection depends on the position. A new SSA value gives the effect of a split where it matters: the moves on a split edge and the phis at the exits of loops.

## Outputs and debug information

- **The entry initializes ordinary globals in declaration order.** In a native image with a checked IR entry, these slots start at zero.
  Even a constant initializer must wait for its turn. An earlier initializer can read the slot through a pointer or a call.
  The image supplies type descriptors and retained `#no_reset` values. Without an IR entry, the image keeps static initializers.
  The descriptor table needs initialized storage even without a source initializer or an entry procedure.
  After layout, the size of the initialized prefix determines which slots the serializer can write.
  A workspace with a checked entry must produce the same bytes as a direct build.
  A workspace without one keeps static initializers because a build program selects its entry after compilation.
- **Native formats share library writers.** The compiler supplies images for ELF64, PE32+, COFF and Modus.
  Linux executables can be standalone or use system libraries. A build program can use a workspace image for other formats.
  For example, `examples/efi_hello` writes an EFI application with `std:binary/pe`. See [outputs](outputs.md).
- **WebAssembly shares the lowering.** `src/backend/wasm` selects from SSA IR and encodes the module, including its startup. See [one IR](one_ir.md).
- **The code of a procedure reaches other symbols only through patches.** The merge copies its bytes and moves its patches, so its bytes do not depend on the worker or on the code before it.
- **Debug information never changes the code.** The compiler records statement positions during emission. Only the image builder knows the final procedure addresses.
  Build the file table, declaration locations and line rows there, after the workers join. Keep the original file IDs in the checker and profiler.
  A specialization can have its own syntax and share its source path with another specialization. Resolve its location before mapping the file ID.
  Give each debugger path one index, in first appearance order. Use this index for both declarations and statements in every native format.
  Leave an unnamed input unmapped. A generated procedure can lack a declaration and still contain instructions with real source positions.
  Keep the first such position even when it repeats the last location of the preceding procedure.
  A declaration starts a new procedure even when the previous procedure ends on the same line.
  Distinguish an image without debug information, one with declarations and one with statements. Profiling alone must not change this choice.
  If storage for requested debug information runs out, fail the build. A partial table can give a debugger a plausible but false location.
- **Debug information names a file by a relative path that a debugger can map** ("Determinism", rule 7). A file of the program has its output path, relative to `comp_dir` `.`, the folder of the build. A file of a collection has its output path with `/` for the `:`, `std/os/file.fm`, so one rule for each collection maps it to the folder of the library: `set substitute-path std <library>` in gdb, `settings set target.source-map std <library>` in lldb, a source path in Visual Studio and WinDbg. This is the form of `-fdebug-prefix-map=<folder>=.` of GCC and Clang and of `-trimpath` of Go: the binary names no folder of the machine that built it, and the user names the folder of the machine that debugs it. Refused: the absolute path, which ties the bytes to the place of the library and is wrong on any other machine; and `std:os/file.fm` in the debug information, as a debugger maps a prefix of whole folders and `std:os` would need one rule for each module.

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
3. **Each job writes its result in its own slot**, chosen by its stable index (`Proc_Emit_Task`, `Body_Check_Result`). A join on one thread reads the slots in symbol order.
4. **Every join is in symbol order**: procedure signatures, pending types and context calls from procedure bodies, and the code, the patches and the read-only data of the merge.
5. **No address and no time** in an output.
6. **No key of order from the schedule**: not a worker index, not a node index ("The lexer and the parser"), not a type number that the program cannot see ("Interning").

   **Speculative lowering keeps line tables read-only when it uses the program arena.** The inliner can rewind that arena after it prepares a callee. The rewind invalidates any line table created during that work. Use the existing table or scan the source if the file has no table. Both paths must report the same source location.

7. **No path of the host in an output** (decided by the owner on 2026-12-10). An output names a source file by its output path (`Source_File.output_path`), never by the folder that the compiler resolved. A file of a collection is `<collection>:<path in it>` (`std:os/file.fm`, `base:target/target.fm`, `modus:kernel/boot.fm` for `--collection modus=...`), so moving the library or the compiler changes no byte. A file of the program keeps the path as the command named it: a relative root stays relative, and an absolute root is an input that the user gave. The loader gives each module its output path once (`module_find_or_add`): a collection import gives `<collection>:<rest>`, a relative import joins the output path of the importing module, and the root keeps its path. Each output reads it: the source places of `#caller_location`, `#location` and `#file` (at run time and in `#run`), the messages of bounds checks, asserts and traps, the order of the WASM symbols, the debug information and `formula docs`. A diagnostic keeps the real path, so an editor opens the file. Before 2026-12-10 a library file was named by its absolute folder, so `formula.exe` built from Linux differed from `formula.exe` built by itself under Wine in 104 strings and in their offsets. `tests/output_names_no_host_path.fm` builds one program with the library in two folders of different lengths, for Linux and Windows in debug and release, as objects with debug information, for WASM and for modus, and compares the bytes; the compiler before the change fails each case. The cost is about 1.8 million instructions for a build of `src/driver` (+0.04 % in debug, +0.01 % in release): the output path of each file.
8. **A procedure that the checker makes is named by what it is, never by a count** (decided on 2026-12-10; thunks, `#bake_arguments` and types with no name on 2026-12-11). A count of the program renames a procedure when a declaration is added elsewhere, and a count of earlier lifts follows the order of the check. Each name below is a function of the source of the procedure and of the declarations that it names.
   - **A name must be complete before publication.** A failed write stops the current declaration or instance and reports one storage error. A probe cannot treat this error as a mismatch.
     The loader completes the relative module qualifier before publishing the module or its import. A failed write is a storage error. An incompatible pair of paths still uses the original output path.
   - **A parametric module has a separate qualifier namespace.** Its qualifier starts with `///instance/`. Normalized source paths start with at most two separators, and an absolute import does not name a collection. The rest of the qualifier holds a domain marker and a BLAKE3 fingerprint of the source qualifier and the arguments.
     On first observation during binding, use the completed prefix of the effective key. Equal prefixes can publish equal `#procedure` strings. Preserve these strings.
     For output, wait for every import. Use completed qualifiers for acyclic dependencies. For roots that reach cycles, walk the entire reachable graph.
     Queue vertices in first encounter order while mangling types. The root is `///self`. Other references use `///instance/r` and their local queue position.
     Write each vertex once: its source, bound parameter count and typed values in declaration order. Repeated edges reuse their local reference.
     Use the same walk for a binding observation, with the prefixes available then. No traversal number survives the walk.
     Rebuild output names of early specializations from their cached arguments after binding. An external template has no instance qualifier of its own to distinguish these calls.
     For a local type, retain its owner, source place and loop members during binding. Replay them in the current naming context.
     If the checker cannot save the loop members, report one E5004 at the local type token. Publish no name.
     A cached binding string can hide a module edge or give two external specializations the same output symbol.
     A procedure signature also uses the owner's specialization arguments for its output name. Keep the original declaration name for `#procedure`.
     Frame text by byte count. Compare exact values for lookup. Reject collisions between final qualifiers.
     FMDB freezes the unchecked source graph. It retains source qualifiers and reconstructs instance qualifiers during binding. It does not store the reserved instance namespace as source data. Clones keep the original file output path.
   - **A procedure literal** (`procedure_literal_name`; `procedure_literal_lift`, the closures of `check_expr`, and `ct_eval_expr` for a literal that `#run` meets first) is `<owner>$literal<place>`, then `$<member>` for each `#for` around it, outer first.
     - **`<owner>`** is the name of the declaration whose code holds the literal: the procedure of the body, the variable or the constant whose value holds it, the procedure of a default value, or the procedure whose `#modify` block holds it. An instance has its mangled name (`swap$int`), and a lifted literal has its own, so a literal in a literal is `main$literal120$literal180`. Where the checker has no declaration (a note, a default of `#add_context`, the expression of a module `#run`, a literal that `#run` lifts), the owner is the name of the module.
     - **`<place>`** is the byte offset of the `proc` token in the text of its file. Text that stands at another place writes that place first, then `.`: the text of an `#insert` stands at its directive (`Source_File.insert_file`), the body of an `#expand` procedure at its call, and the text of a declaration that a build program replaces at the declaration that it replaces (`Source_File.place_file`). `main$literal300.42` is the literal at byte 42 of the text that the `#insert` or the `#expand` at byte 300 put in `main`.
     - **`<member>`** is the member of `#for type_info(T).fields` or `#for type_info(E).variants` that the copy of the body serves: the name of the field or of the variant, the mangled name of the type of a variant of a union, and the index of a field with no name of its own (`_`).
   - **A thunk that makes a closure of a procedure** (`ensure_closure_thunk`) is `<module>.<target>$closure`. Append the closure type if its signature differs from the target's signature. A thunk for a dynamic procedure value is `closure$<closure-type>$<procedure-type>`. Append the operand's source place when defaults or notes can distinguish types with the same structural name.
   - **An instance of `#bake_arguments`** is `<procedure>$bake`, then `$<parameter>.<value>` for each baked parameter in the order of the parameters: an integer `v<value>`, a type its mangled name, a procedure `<module>.<name>` (below), a string `s<hash>`, and another value `h<hash>` of its type and its bytes.
   - **A type in a mangled name** (`append_type_mangle`, for the instances of procedures and of records): a type of the language by its name (`int`); a named type of a module by its module and its name, `<module>.<name>`; an instance of a polymorphic record by its template and its arguments (`<module>.Pair$int`); a type declared in a body by `<module>.<owner>.<name>.<place>` and its members, as a literal (`Type_Info.mangled_name_index`, an index in the padding of the record, which keeps its size, as the frames of the interpreter of `#run` copy it: `CT_FRAME_*`); a pointer, a slice, an array or a vector by its form (`ptr_`, `mptr_` for `[^]`, `v` before a `volatile` one, `slice_`, `arr4_`, `arr3_<enum>_` for `[Enum]T`, `simd4_`); any other type with no name by `h` and the 16 hexadecimal digits of the FNV-1a hash of its structure: its kind, its flags, the names of the fields of a record, the convention of a procedure and the mangled names of the types that it holds, never its sizes or its offsets, which its layout can compute after the name (`append_type_structure`). Before 2026-12-11 a type with no name wrote its number, a named type its name alone, so two types `Node` of two procedures gave two instances one name, and `[Color]int` and `[3]int`, or `^int` and `[^]int`, gave one name.
   - **`<module>`** (`append_module_qualifier`) names the module of a type, of a type declared in a body, of a procedure that `#bake_arguments` bakes, of the target of a thunk, and of each procedure in an output (below), so that no two modules give one name (decided by the owner on 2026-12-11): the root module by its `#module` name, as a program has one root; a module of a collection by its collection path (`std:media/image`, `std:binary/image`), which does not depend on the folder of the library (rule 7); a module of the program by its folder relative to the folder of the root, after `./` or `../` (`./image`, `../commands`), which does not depend on the working folder or on how the command names the root, as the output path of each module of the program joins its import to the output path of the root. A module name never starts with `.`, and a collection path holds a `:`, so the three forms never meet. A module that the program imports by an absolute path keeps that path, which its source writes. Refused: the `#module` name alone, which two modules can share (the library has two `image` and two `modus`): two instances then had one name, so in an object with no entry the writer kept one of the two global and made the other local, a library lost an instance of its interface, and a symbol table and a backtrace could not tell them apart. Refused: the output path of a module of the program, which holds the root as the command named it (`src/driver`, `.`, `/home/...`).

   **A procedure's own signature names its declaration.** The checker keeps separate signature types for declarations, including their call metadata. If such a type is a polymorphic argument, write `proc(<scope>.<symbol>)`. Include the file in the scope if the declaration is file-private. A literal or a specialization supplies its generated symbol name. A structural signature, such as a canonical callback type, still uses its structure. This distinguishes two sort instances with different comparators of the same shape. Do not merge their cache entries to make their names match. Store the declaration symbol and the default-expression flag in one `u32` to preserve the type layout and support the bootstrap seed.

   **One site makes one procedure.** An argument of a polymorphic call is checked twice (the inference of its types, then its check against the instance), and a body that waits in a workspace checks again from its start. Each site that makes code takes at its second check what its first check made, so no second procedure exists and no name needs a count:
   - **A literal** keeps its procedure when the node of its procedure is the same node ([one_ir.md](one_ir.md), "Step 2, third round"); a polymorphic literal too.
   - **A closure** keeps its procedure, its captures and its environment while each capture still names the same local. A body that checks again after a wait has new locals: the closure of the first check leaves the program (`procedure_retire`), and the closure is made again with the same name. Before 2026-12-11 each check of a closure made a procedure: the first one had no caller, and the second check gave the nodes that the two procedures share the locals of the second one, so an object with no entry, which holds each procedure of its root module, stopped with an internal error.
   - **An `#insert`** keeps the text that it parsed (`node_symbols` of the directive) when its text is the same; **an `#expand` call** keeps its copy of the body of the macro (`Expand_Instance.body_file`); **a `#for`** keeps its copies of the body.
   - **A `#modify` block** is copied and checked again at each call of its procedure, before the search for the instance, and its code runs only at compile time: the procedures of its literals leave the program after the run.
   - **A body that a build program replaces in its `Typechecked` window**: the procedures of the literals of its old text and of the code that it generated leave the program (`retire_lifted_procedures`), and the literals of the new text are checked with it. Before 2026-12-11 they were never checked, so they had no code, and the build of the workspace stopped with an internal error.
   - A procedure that leaves the program (`procedure_retire`) gets no check of its body and no code, and no lookup finds it.

   **Each output names a procedure by its module** (decided by the owner on 2026-12-11, as Go writes `fmt.Println` and Odin `package.proc`; `procedure_output_name`, `src/checker/output_names.fm`). The symbol tables of ELF, COFF and `.module`, the names of DWARF and CodeView, which debuggers and profilers show in a backtrace, and the procedures of an image that a build program writes (`compiler.procedure_output_name`, which `image.from_workspace` reads) write `<module>.<name>`, with `<module>` as above: `program.parse`, `../checker.check_program`, `std:strings.clone`, `./named.run$literal120`, `std:media/image.load$u8`. So no two modules give two procedures one name, nor their literals, thunks and instances. A name that the program gives keeps its exact form: a foreign procedure, an `@(export)`, the entry, an export of a module of modus, and each procedure that the image makes a global symbol (`procedure_is_global`): in a library object with no `@(export)`, the public procedures of the root module, its interface, which another program links by name (`library.both` is no name of C). A procedure with `@(link_name)` has its link name in each output, where before its symbol in an executable had the name of its declaration, so the image gives one name to each procedure in `image.Procedure.name`. Within a module the name of the declaration stays: `#procedure`, `#location`, the errors, `formula ir <file> <procedure>`, `formula code`, `compiler.procedure_name` and `procedure_place`, which finds a procedure of an image by the name of its declaration (`main`, the bindings of Windows). A build program compares the name of a declaration with `procedure_name` (`modustool` finds `entry` and its import stubs so), and writes a symbol table with `procedure_output_name`. Refused: `procedure_name` with the module, which broke each build program that finds a procedure by the name of its declaration. The loader computes the source qualifier once (`Module_Info.qualifier`, the ordinary root its `#module` name). A parametric instance starts with a reserved qualifier and can replace it before any reader uses it. Refused: `<module>` in `#procedure`, which Odin does not write either: the code knows its module, and `#location` gives its file. Before 2026-12-11 each output wrote the name of the declaration: two procedures of one name in two modules had one name, and so had their literals at one offset, their thunks and their instances with the same arguments, and a build program that wrote an object made two global symbols of one name. A name is never changed by a count to tell two apart: the count would follow the order of the check.

   The form is short and readable in a symbol table and a backtrace: the owner says where to look, `literal` says what it is, and the offset finds the literal in the file of the owner. `$` is no byte of a name that a program writes, so no source name and no suggestion of a name (`name_is_written`) reaches the procedure, and `$` already separates the arguments of an instance. Refused: the output path in the name (`std:os/file.fm`), which is long and which the owner already gives; a line and a column, which the debug information already gives for the procedure; and a count of the literals of the owner (`main.func1` of Go), which follows the order of the check.

   **A file-private declaration is named by its file** (decided by the owner on 2026-12-11; `append_declaration_scope`). A `@(private = "file")` declaration is seen in its file alone, so two files of one module can each declare one of the same name, which the module alone gave one name. Its scope in a name is `<module>/<file>`: the module, then `/` and the name of the file where its code stands (`code_file`, which follows the place of the text of an `#insert`, of the copy of an `#expand` body and of a replaced declaration, as a literal does): `./pair/a.fm.helper`, `../backend/parallel.fm.construct_name`, `std:sys/windows/windows.fm.ascii_equal_fold`, `program/main.fm.helper` for the root. The scope stands wherever the module stands: the output name of the procedure; of its literals, instances and baked instances, which take the privacy of their owner or template (`Symbol_Info.is_private_file`); of a thunk of it; a type declared in a body that it owns; and a file-private named type in a mangled name, so `#procedure` of `shown$./pair/a.fm.Node` and `shown$./pair/b.fm.Node` tells two types `Node` apart. `<module>/<file>` is the path of the file in the form of the path of its module (`./pair/a.fm`), which no module has, as a folder and a file of one folder cannot share a name; the root writes its `#module` name, which no path holds. The name of the file does not change when a declaration is added, and a backtrace names the file to open. A tool that strips the scope from a name of the compiler (`compiler_procedure_name` of `formulatool`) cuts at the first `.` after `../`, as no folder of `src/` holds one, and then after `fm.` when it follows, the end of the name of the file of a file-private procedure. Refused: the stem of the file after a `.` (`./pair.a.helper`), which the module of a folder `pair.a` can give; the file after `/` with no `.fm` (`./pair/a.helper`), which the module of a folder `pair/a` gives beside a file `a.fm`; and the index of the file in its module, which the order of the loader gives. Before 2026-12-11 two file-private `helper` of two files of a module were both `./pair.helper`, and so were their literals at one offset, their instances with the same arguments and their thunks; two file-private types `Node` gave two instances of one template one name.

   No code finds the procedure by its name: `node_symbols` holds its symbol. The name is an output: with its module in the outputs above; as it is in `#procedure` and `#location`, `formula ir <file> <procedure>`, the trace of an internal error and the declarations that a build program reads (`procedure_place` finds one by its name). WASM names only its imports and its exports, which the program names. `formula docs` and the completion of the language provider skip a name that a program cannot write. The pass of the warnings tells an instance by its file, a clone, not by a `$` in its name (`symbol_gets_warnings`).

   `tests/anonymous_procedure_names.fm` reads the names with `#procedure`: two instances, a constant, the text of an `#insert`, two `#expand` calls, the members of a `#for`, a literal in a literal, a closure passed to a polymorphic procedure, two local types of one name, types with no name, the forms of arrays and pointers, and a baked instance. It builds a program whose module `named` holds each kind of name, before and after declarations are added to the root, in debug and release with `--threads 1` and `16`: the names and the bytes are the same. In that module a closure, the text of an `#insert` and the copy of an `#expand` call in arguments of polymorphic calls are one procedure each, in debug and release, and the module builds as an object with no entry. A workspace checks a body with a closure that waits on a name (`tests/data/waiting_closure.fm`), and replaces a body with a literal (`tests/data/replaced_literal.fm`): each image holds one procedure of the closure or of the literal. The types `Image` of `std:media/image` and `std:binary/image`, two modules named `image`, give two instances two names. A library object instantiates its procedure for both: its symbol table exports both instances, with no two global symbols of one name, and where `ld` is on the path (`nix develop`) a shared library links from it and exports both. A program with a module in a folder of its own and a module beside its root gives the same names when `formula code` names the root from its parent, from itself and by its absolute path from another folder (`./sub.Item`, `../shared.Item`). The compiler before 2026-12-11 fails each of these checks.

   `tests/procedure_names_by_module.fm` builds a program whose root and its module `other`, both `#module program`, each declare `helper` with a literal at one offset, the template `pass`, and `double`, which a closure takes. The symbol table of its executable holds `program.helper` and `./other.helper`, their two literals, `program.pass$int` and `./other.pass$int`, `program.double$closure` and `./other.double$closure`, and `std:strings.has_prefix`; `main`, the `@(export)` `exported_name` and the `@(link_name)` `given_name` keep their names. The `.debug_info` of its object names both `helper`, the builds from the folder of the root and from its parent give the same names, and a library object exports `helper` and `both` and holds `library.inner`, local. In a workspace (`tests/anonymous_procedure_names.fm`), `procedure_output_name` gives `root.` and the name that `procedure_name` gives. The compiler of 7685428 fails each of these checks but the one of the working folders, which guards the new names.

   The third step renamed 4,145 of the 4,148 symbols of `src/driver` on 2026-12-11, all but `main`, `_start` and the empty one: `.strtab` grows from 81,735 to 132,174 bytes (+50,439, +61.7 %), `.symtab` keeps its 99,552 bytes, and the file grows by 50,432 bytes, in debug and release. The 73 names that 169 procedures shared (`init`, `update` and `final` four times each, the helpers of the hashes and of the codecs) are each one procedure. No byte of the code or of the data changes. A compiler that writes the names of 7685428 with every other change gives the bytes of 7685428, in debug and release with `--threads 1` and `16`. With `--threads 1`, and the three compilers built by one compiler, a build of `src/driver` takes 2.3 million instructions more in debug (+0.047 %) and in release (+0.010 %), and `formula check` 0.37 million less (-0.021 %), as each module computes its qualifier once where the second step computed a relative path for each type that an instance named. The names cost 2.52 million instructions of a build, about 610 for each name that changes.

   The fourth step, the files of file-private declarations, renamed 438 of the 4,263 symbols of `src/driver` (613ba380) on 2026-12-11: its file-private procedures with their literals and instances, and 45 instances whose arguments are file-private types (`std:collections.stack_make$../checker/availability.fm.Guard_Walk_Item`). `.strtab` grows from 135,856 to 140,818 bytes (+4,962), and no procedure moves or changes its size; `src/driver` held no two file-private procedures of one name in two files of a module. The longer names of those instances move the strings of `#caller_location`: 165 bytes of code in 68 procedures and 2,242 bytes of read-only data change in debug, 38,934 bytes in 1,726 procedures and 154,633 bytes in release. A compiler that writes the module alone gives the bytes of 613ba380, in debug and release with `--threads 1` and `16`. With `--threads 1`, and the three compilers built by one compiler, a build takes 0.58 million instructions more in debug (+0.013 %) and in release (+0.003 %), and `formula check` 0.07 million more (+0.005 %); the files in the names cost 0.50 million of a build.

   The second step changed 316 names of `src/driver` on 2026-12-11, each an instance whose arguments are types of the program, which now name their module (`parse$commands.Global_Options$commands.Commands`), or `[^]u8` (`make_slice$mptr_u8`, `ptr_u8` before). No procedure moves or changes its size. The longer names move the strings of `#caller_location` after them: 564 bytes of code in 63 procedures and 4,759 bytes of read-only data change in debug, 36,453 bytes in 1,750 procedures and 327,137 bytes in release. A compiler that writes the names of the day before with every other change gives the bytes of the day before, in debug and release with `--threads 1` and `16`. With `--threads 1` the build of `src/driver` takes 2.1 million instructions less in debug (-0.04 %), 2.0 million less in release (-0.01 %), and `formula check` 1.9 million less (-0.11 %). No site of `src/driver` is checked twice, and the compiler with the names of the day before takes 2.1 to 2.2 million less than the compiler of the day before: the saving is in the code of the compiler, and the new names cost 0.13 to 0.15 million (+0.003 % in debug). `ct_eval_expr` makes the procedure of a literal in `ct_literal_procedure`, so its frame lost 256 bytes, and `CT_FRAME_*` keep their values.
9. **The diagnostics are an output.** The lowering asks the constant evaluator about each expression that may be constant, with no body in force, so its guess at a name that only a body binds (`T` of `size_of(T)` in an instance) fails: such a failure is no error of the program. The code generation keeps no error of a guess on one thread or on many (`emit_all_procedures`). Before 2026-12-10 only the parallel path dropped them, so a failed build with `--threads 1`, as each build of `formula test`, listed "unknown type name" in `std:memory` before its real error, and on the Windows job of CI these were the only lines of a build that failed for another cause (`tests/windows_imports_by_dll.fm`).

   **Constant projection folding during code generation leaves declaration state unchanged.** Declaration resolution checks aggregate constants for cycles before lowering. When lowering folds a field or element, it reads the checked initializer without setting `const_busy`. This also applies when the release inliner lowers a callee. Otherwise, a worker can see another worker's `const_busy` and mistake a concurrent read for a cycle.

   This rule also applies when the interpreter lowers a procedure before all constants have settled.
   Folding arithmetic must not execute a pending `#run` in an operand.
   The executed IR instruction requests the value. Only that instruction knows whether the program reached the read.
   A nested evaluation during lowering can also replace the caller's lowering mode and turn an unresolved field into a load from address zero.

10. **The tests.** `formulatool test` compares the code of each `tests/*.fm` at `--threads 1` and `--threads 16`, in debug and in release. `--schedule-seed N` shuffles the order of work claims during signature resolution and body checking. The fixed points `debug-1 == debug-2` and `release-1 == release-2` compare two builds of the compiler by itself ([selfhost.md](selfhost.md)). [../features/metaprogramming.md](../features/metaprogramming.md), "Determinism and `--impure`", gives what compile-time code can read.

The worker retry test disables the build cache on both sides. A cache hit can skip the merge entirely.
Compare the native executable first. Also compare Linux and Windows objects with source lines in debug and release.
For objects, combine the small worker budget with list walks. Compare each result with the normal one-thread build.
The comparison covers section contents and relocation records, including the references from debug sections.

## The state machines

The unit, the workspace, the wave, the windows of modification, a run of the interpreter and the arenas each follow a table of transitions: [state_machines.md](state_machines.md). That file gives the design, not the code of today ("Typecheck").

## The job system

- **No pool and no stealing.** Each parallel phase starts its threads with `threads.thread_spawn` (`std:threads`) and joins them at its end. The main thread is worker 0. A phase has at most `MAX_COMPILER_THREADS` (16) workers.
  - **Refused: one team for the direct CLI build.** The team reused each numbered worker from load through generation and kept a separate slot for page preparation. Native profiling and nested workspaces kept their own threads. On Linux at `af7ea5c7`, a release build of `src/driver` on 16 threads with the cache disabled used 22 `clone` calls instead of 154 and about 1,000 fewer minor page faults. The median wall-time difference within pairs was −20 ms in seven runs and +10 ms in eleven later runs. System CPU time also had no consistent gain. Keep the existing thread lifetimes until a build shows a repeatable saving.
- **One counter for each phase.** A worker claims the next index, or a batch of them, with an atomic add on `next_index`. The order of the indexes is fixed before the phase: the largest first (LPT) for bodies and for procedures, so a long procedure does not end the phase alone.
  Reuse the checker's range of small procedure declarations for scheduling. Give those bodies equal weight instead of fetching cold syntax nodes.
  Their symbol order keeps adjacent bodies together. The entry still takes priority because it can initialize globals.
  Plain procedure declarations also prove that a public root procedure is not a literal. Library export selection needs no syntax lookup for them.
  For build scripts, skip files without registered run declarations. A positive flag still requires a direct top-level declaration.
- **The parallel phases**: the load of files and chunks, procedure signatures, procedure bodies, and code generation. A small phase stays on one thread: code generation with fewer than 8 procedures, and the small waves after body checking.
- **A job that cannot finish on its worker goes to the main thread.** A body that needs a write to shared state leaves its body checking wave. A procedure whose worker has less than 2 MiB of arena, or whose code overflows the buffer, gets `retry_on_main_thread`. The main thread generates it again at its place in symbol order, so the output does not change. This retry is no second path: the main thread runs the same IR path. `--worker-code-bytes N` sets the variable part of the shared worker reservation. `formulatool test` uses 1,000,000 bytes on 16 threads to force retries, then compares the result with a one-thread build in debug and release.
- **A failed emission cannot touch another allocation.** A worker can allocate a deferred string immediately after its code buffer. If growth fails, a branch can return a patch position without emitting the displacement. A patch must fit entirely inside the emitted bytes. Retrying the procedure cannot repair a string that belongs to an earlier procedure.
- **Default worker code uses a fixed slice when pages are backed on access.** Take 8 MiB of uninitialized storage from the existing worker arena. Give the rest to patches, read-only data, and reports. The reservation and memory counters still cover one arena. The fixed buffer needs no copies. Its unwritten pages do not consume physical memory on these hosts.
  At `c8aeda49e`, two workers building the release driver discarded 11,625 procedures when their code buffers could not grow from 4 MiB to 8 MiB. Four, eight and sixteen workers recorded no retries. A run with enough space used about 6.9 MiB of code and up to 7.3 MiB of other arena storage per worker at two threads. An 8 MiB code slice is the next doubling. It leaves about 10 MiB in that workload for the other allocations, including the 2 MiB low-water mark.
  If the arena commits on allocation, as on Windows, grow from 1 MiB to avoid committing up to 112 MiB more at worker startup with 16 threads. Keep the same growth path when the caller sets `--worker-code-bytes` or limits the scratch reservation. If the fixed slice fills or the arena cannot satisfy another allocation, keep the same retry in symbol order.
- **What the jobs of code generation share they only read**, except the record of their own symbol and the cache of inlining ("The optimisations"). A job records its read-only data as operations (`Rodata_Op`); the merge replays them through the tables of the main thread, so two procedures with one string share one copy, as on one thread.
- **A polymorphic instance is generated on any worker**, as any other procedure. It has its own symbol and its own tree ("Interning"), so its lowering writes nothing that another instance reads.
- **Parameter positions and instance keys have different lengths.** A pattern can introduce several names. Collect them in first-use order, including names inside a constraint. Size the instance key from those names. Each entry keeps the type, the value flag and the full constant. Probes compare the same entries without publishing them. An integer packed into a type number lost its high bits.
- **A parameter mark uses its original position.** The checker, replay and lowering skip the same positions. Empty marks mean all arguments run at run time. Variadic arguments can extend past the marks. Replay owns a copy because a worker or a previous check can release its arena. Compare marks by content. Size expansion bindings for both the declared parameters and the variadic elements.
- **The options**: `--threads N` (0, the default: one for each processor) and `--schedule-seed N` (a shuffled order of work claims during signature resolution and body checking).
- **Chains have an explicit stack; every other nest has a fixed limit with an error** (decided by the owner on 2026-12-10, after the review of round 4). Real and generated code makes long chains of operators (`x + 1 + 2 + ...`, `c == 'a' || c == 'b' || ...`), of parentheses, of unary operators, of compound literals and of `else if`, and long types in the parser: a walk over them keeps its pending work in a list that grows from the arena of its phase, so their depth is bounded by memory. Each list is one type, `collections.Stack`: its first entries in a buffer of the walk, then in memory of the allocator of its owner. A push that cannot grow returns false and leaves the stack as it was, and the walk stops with the error of its phase: the parser fails the parse, the checker reports its exhausted arena, the lowering refuses the procedure, and a walk on pages of the system stops the compiler. Refused: one growth and one failure for each walk (five forms in round 4). A chain of `else if` is a list of clauses in the AST (`If_Clause`, through `next`), not an `if` in the `else` of the one before it: each walk reads it in a loop, and the generic walks of the AST (`clone_ast_subtree`, `count_ast_subtree`, ...), which loop on `next`, need no change. Reason for the list, not a loop over the `else` in each walk: 12 walks name `Stmt_If`, and 5 generic walks recurse on each child that `node_child_mask` names; the list removes the recursion from all of them at once, and the parser makes its nodes in the order of the nest of before, so each node keeps its index. Every other nest stops with an error at a fixed depth that keeps the recursion of each walk under a quarter of the stack of a thread: blocks and statements at 256 levels (`STATEMENT_NEST_LIMIT`, counted by the parser; `check_stmt` takes 6.5 KiB for each), the other edges of an expression at 256 (`EXPRESSION_NEST_LIMIT`, measured by the parser: calls in arguments, ternaries, selectors, indexes, right operands, shifts and comparisons each stopped the compiler near 1,000 levels, about 8 KiB of `check_expr` for each, so they share one weight), and type constructors at 256 (`TYPE_NEST_LIMIT`, counted by `resolve_element_type`). The IR interpreter counts its own [call frames](one_ir.md#calls-as-data). The error names the form and the level: "this expression nests too deeply: call at 257". The parser measures the height of an expression from the bottom up only for a statement whose own nodes, without the ones of the statements in it, pass 256: a smaller tree cannot pass the limit, so the measure costs a subtraction for each statement (`expression_nest_check`); a nest that the parser recurses on stops at 512 open expressions (`EXPRESSION_PARSE_LIMIT`), a test that only the parse of an expression deeper than 64 levels makes. At these limits the compiler builds with a stack of 2 MiB. The deepest code of the repository nests blocks and statements about 100 levels; a block in a block counts twice, as a statement and as a block, as `check_stmt` recurses for each. Each thread of the compiler has the default stack (the main thread the one of the system, 8 MiB on Linux; a worker the default of std:threads, 8 MiB on Linux), and no stack is raised. Reason for a count, not the size of a stack: the stack of a thread is fixed when the thread starts, and the compiler gives a body to whichever thread is free, so a limit set by a stack makes the result of a compile depend on its schedule; a count is the same on each thread. Reason for limits, not lists, for the other nests: as in Go, Clang and Roslyn, a list in each walk costs code and instructions for a depth that no program reaches, and a limit costs a count and an error. A walk with work after its children (post-order) keeps it with a two-state entry (enter, leave), and keeps the order of its visits, so the output is the same bytes. Refused: a large stack for each thread (1 GiB in round 2 of 2026-12-09, removed), and a stack that grows in segments: each one only moves the limit, and a limit then depends on the thread that gets the work. Refused: the lists of round 4 for nests of blocks (six walks) and for the types of the checker, which no program needed. Refused: the measure of each statement of more than 256 nodes, which cost 0.44% of the check of `src/driver`, as most of them are large through the blocks in them. The nests that have neither a list nor a limit yet are in `ROADMAP.md`.
- **Declaration blocks share the statement nesting limit.** Each declaration `#if` opens one level, including `else #if`: both branches contain declaration lists that later passes visit recursively. A `#foreign` block also contains declarations. Siblings and ordinary `else if` clauses consume no additional levels. Older graphs bypass the parser. Check declaration lists at snapshot installation before any checker pass can recurse, without reading expressions or procedure bodies.
- **A walk recurses while it is shallow, then goes on with its list.** Past a fixed depth of 64 levels (`PARSE_RECURSION_DEPTH`, `CHECK_RECURSION_DEPTH`, `LOWER_RECURSION_DEPTH`, `DCE_RECURSION_DEPTH`), a walk hands the rest of the nest to its list form, so the native stack of a walk holds at most 64 of its levels and the common, shallow code costs what it cost before. The list form is the reference: both forms visit in the same order. The hidden flag `--list-walks` starts each count of depth at its limit, so each walk takes its list from the first level: the parser (`parser.list_walks_from_first_level`), the checker and the constants (`program_list_walks`), the lowering, the reads of variables and reachability. The step `list_walks` of `formulatool test` builds `src/driver` both ways, in debug and in release, compares the bytes, and runs `tests/` with the flag, so each expected error holds in the list form too. Reason for a start, not a threshold in a field: each count is compared with a constant at each level of the hottest walks, where a field would cost a load each time; the start costs nothing. The pre-scan of the lowering stays out: it only sets marks, and a floor at its first frame would put each of its items back on its list. Both forms share the code of a level: the recursive form calls the same enter and leave as the list form, around a recursive check of the operand (`check_unary_enter` and `check_unary_leave`, `check_binary_enter` and `check_binary_arithmetic`, `check_compound_enter` and `check_compound_resume`; `lower_unary_enter` and `lower_unary_leave` in the lowering). Refused: a copy of each level for the recursive form, which drifts from the list form with each change of the language. The pre-scan of the lowering only sets marks, so the point where it goes to its list changes nothing: it tests the stack address against `PRESCAN_STACK_BYTES`, because the code generator keeps a count of depth in memory across each call and that cost 10% of the walk. The read of a variable in SSA form (`lower_read_variable_recursive`, Braun et al. 2013) recurses on the predecessors of a block, as deep as a chain of join blocks is long (a chain of `else if`, a long run of `if`); past `LOWER_READ_STACK_BYTES` of the stack it goes on with `lower_read_from_predecessors`, which makes the same values in the same order, so the stack address decides the point for the same reason (a count cost 4 million instructions in a debug build of `src/driver`). Reason: a walk that always used its list cost 8% more instructions in a debug build of `src/driver`; the hybrid costs 0.3%. Refused: a depth that the stack address decides for a walk that reports errors or makes nodes, as its output would then depend on the build of the compiler.
- **A walk of a chain of n terms costs n.** `eval_const_int` reads the right operand of a level first, the short one in a chain that the parser builds to the left, and its type only when the operator needs it, so a chain that is no constant fails at each level at once. A walk that asks a question of each level of a chain takes the answer of a level from the level below it: `check_expr` learns on its way up whether each level is an untyped integer constant (`Untyped_Answer`, kept with its node and its file, as an `#insert` checks the nodes of another file with the same indexes, and cleared at each statement), `expr_is_untyped_const_int` keeps the spine that its last walk proved, and the lowering computes the constant of each level of a deep chain once, from the bottom up (`lower_chain_constant`, `checker.eval_const_int_level`). A chain of 1,000,000 terms whose right operands are constants (`x + 1 + 2 + ...`) checks in 0.24 seconds and builds in 0.8 seconds; before, 10,000 terms took 7.7 seconds to build in debug and 14 in release. A chain of floats (`x + 1.0 + 2.0 + ...`) also runs in O(n) time and constant stack space: `is_untyped_const_numeric_expr` and `eval_const_float` use explicit stacks past `CHECK_RECURSION_DEPTH`, and `lower_arithmetic_enter` propagates `float_non_const_node` down the left spine in O(1) per term.
- **Default saturation checks share completed operands within one validation range.** Checks run in their original order so the first failing operator reports both operands. In `1 + 1 +| 1 + 1 +| 1`, the second check must stop at the ordinary sum that the first check evaluated. A direct saturating child already has its own check. Keep complete `Constant_Int` results of successful compound operands in a temporary index by file and node. Only the integer chain walk for that range can read it, with no expected type and deferred saturation. Calls into probes, specializations, other computed elements and typed folds never inherit the index. A global node cache loses binding and width information. Folding the outermost expression first can skip a failing operand or reverse diagnostics.
- **The evaluation of a constant expression gives the type of each operand with its value** (`Constant_Int`, `eval_const_typed`), from the bottom up, in the pass that computes the value, so each operator checks the type of its operands at once, at every level of the recursive form, of the list form and of the levels that the lowering asks (src/md/features/language.md, "A condition takes a boolean"). A leaf searches for its type only when an operator asks for it. A constant of 100,000 signs over a string gives its one error at the bottom in 0.15 seconds, and 400,000 signs cost four times the instructions of 100,000. `infer_const_explicit_type` recurses while it is shallow and goes on with a list, and `check_const_module_selectors` walks a list. Decided on 2026-12-10: refused, a walk down the operators from each level to find the type of its operand, bounded at 32 levels so that a long chain stayed linear, because a wrong operand below the bound passed the check.
- **A value of `#run` has no nesting limit** (decided on 2026-12-11, sub-step 2 of [one_ir.md](one_ir.md)): results commit iteratively into flat `Program.constant_objects` (bytes, alignment, and relocations), and reachability, `.rodata`/`.data` emission, WASM emission, and IR lowering read them iteratively with zero recursion. Chains of 30,000 records (`tests/run_deep_values.fm`) and cyclic pointer graphs (`tests/run_pointers_and_cycles.fm`) compile cleanly, and `COMPTIME_VALUE_NEST_LIMIT` and the `interpreter_frames` check are removed.
- **A procedure reserves 4 GiB of address space for its work** (`SSA_ARENA_SIZE`, `os.arena_reserve`): a page gets memory when it is first touched, so the reservation is the worst case of one procedure and costs nothing. A debug build needs about 500 bytes for each term of an expression: 256 MiB refused a chain of 600,000 terms.

## Parallel reachability

Reachability takes a bounded prefix of the pending FIFO queue. The workers read the checked trees
and record ordered marks for each body. The main thread commits marks and import use in FIFO order. If a body needs
constant evaluation that can change the program, the main thread runs the original walk. Any serial walk that calls
such an evaluator invalidates the remaining results of its batch. An overflow takes the serial path too. The main
thread keeps later results if the serial walk did not call an evaluator that can change the program. It walks the
discarded suffix in series to bound the number of worker launches when many bodies need constant evaluation.
If two batches lose at least three quarters of their results, the rest of the traversal runs in series.
The main thread skips a batch whose estimated tree size does not pay for worker startup. Global and constant
initializers, literal divisor evaluation and constant relocations stay on the main thread.

An omitted argument adds a reachability edge from its call to the default expression in the checked call signature.
A typed callback can have different defaults from its target. The reachability walk uses the same argument mapping as
effect checking. Explicit arguments add no edge to their defaults. The walk visits each selected default once for each
bounds-check policy in a body, so nested defaults cannot cycle in reachability.

The expression walk skips literal, context and compile-time directive expressions before it descends. On the recursive
path it also skips identifiers whose annotations cannot name a runtime symbol. A direct call can also skip an
immediate callee visit that repeats its own mark. The list still reads annotations when it takes items, since a
serial walk can evaluate constants between visits.

## The parallel check of bodies

- **A wave** (`check_bodies_parallel`, `checker/body_checking.fm`) checks a list of bodies on the workers, the largest first. Each job owns a parsed body range and private storage for its locals, context calls and pending types.
  Keep the body marks in the attempt too. Other workers can read the same symbol byte, for example to resolve a call.
  After the body passes all publication checks, merge only its added and cleared bits into the symbol. Preserve marks that the coordinator set.
  A refused attempt leaves no marks for its retry. The serial check writes its marks directly.
- **A body leaves the wave** when it needs a write to shared state: a new polymorphic instance, an `#insert`, a `#run`, a nested scope or an `#asm` body.
  Undo edits and clear the whole parsed body range before retrying. A clone can have different node indices. Check it on the coordinator.
  The operand of `compiles` has no such range. Clear its annotations with the same explicit stack and child rules as the subtree copier.
  Include the conversion flags and `any` slots. A storage refusal must invalidate the check even when the probe suppresses ordinary errors.
- **First-wave expansion prototype.** A cold worker can clone a fixed-signature template from its original declaration at the first eligible call.
  The template body is outside all worker-owned body ranges. Clone the syntax before checking it, and keep the new file and instance tables private.
  Keep provisional expansion IDs for parsed calls in the result. A worker can read its own IDs, and only the coordinator writes permanent IDs into parsed annotations.
  Reject probes, dynamic signatures, and operations that need a shared mutation. Discard incomplete results and restore the caller before a serial retry.
  Log changes to parsed node flags as well as node kinds. A retry can stop before it reaches the same node again.
  Leave calls that already have a generated file or need pending types to the serial path.
  Publish through the same ordered join as a replay expansion. Leave semantic indexing and replay on their existing paths.
- **Count a procedure template once.** Both inference paths clone the same declaration after leaving the parallel wave. Only the clone receives instance-specific edits. Keep the node count on the template, never on a clone or on a temporary checker.
  - Follow the first child field and leaf siblings directly. Preserve the edge order and give each occurrence of a shared child its own index.
    A copy rewrites the root sibling link only if the caller excludes its siblings. The walk already replaces every other nonempty link.
  - The editor records the source file, declaration node and symbol of each template cloned during body checking.
    These are scheduling hints, never type or binding proofs. Ignore changed files, shifted symbols, nested scopes and replacements.
  - During replay the coordinator validates the current declaration and links private copy slots in request order.
    Workers build private source files with fresh annotations and independent syntax trees in their program-owned arenas.
    No worker reads a sibling's output or appends to the program's file table.
    After the join only the serial checker can take a file. It resolves the call, validates constraints and checks the instance cache.
    Only a real request assigns a file number, caller location and iteration plan. Unused copies cannot change publication order.
    Use the same file constructor on a worker and on the coordinator. A failed preparation leaves the request for the coordinator.
    An expansion switches between the caller's bindings for arguments and its own bindings for defaults and the body.
    Save and restore only the live entries of both tables. Keep the active body unchanged during this switch.
  - Keep one unmodified, renumbered syntax tree per source template in the editor index.
    A template's nested scopes, inserts and replacements can depend on the caller. Exclude these templates.
    Require the same symbol, source file, declaration node and unchanged file before borrowing a tree.
    Each new index owns its tree. Each instance copies the nodes before checking its body.
    Never copy inferred types, resolved symbols, evaluated defaults, constraints or loop expansions.
    Rechecking those dependencies permits reuse when an edit changes another file.
  - The serial body checker can also keep unannotated trees for the current text build.
    Match the symbol, file, declaration and source node storage. Reject synthetic files and files with syntax rewrites.
    Skip probes, build programs in modification mode, and templates with a modifier.
    Retain only successful copies whose edge stacks fit in the local buffer. An allocation failure in the ordinary walk must remain observable.
    Allocate the same private nodes and annotation tables on a hit. Only the optional cache uses a separate reservation.
    A refusal in that reservation leaves the ordinary copy path available. Release the reservation after body checking.
  - An unchanged template can also supply the field order and parameter flags of a previous specialization.
    During indexing, share this plan across specializations of the same declaration.
    Copy the plan from a validated parent once. A new index must survive release of the parent arena.
    Only the field plan is shared. Instance-specific body traces and iteration plans stay separate.
    Require the same compile-time parameter mask. Resolve every dependent type against the current bindings.
    Publish fresh fields and procedure types through the ordinary signature checker. Never carry user type numbers between checks.
  - Replay a complete local trace with identical primitive parameters and result, or a sequence of element transfers.
    Transfers require one ordinary slice, integer indexes and no result. Every value must come from the same slice.
    A final procedure parameter can compare two indexed elements. Validate its current parameter and result types.
    Apply the ordinary call effect checks to the current comparator. Never retain its type number or an earlier effect decision.
    Resolve each access and temporary against the current element type before writing any annotations.
    Exclude nested scopes, external reads, other calls, compile-time values and partial traces. The request position alone proves no dependency.
    An edited template or an incompatible binding selects ordinary checking.
  - A previous iteration count can schedule private copies for a leading compile-time loop in a specialization.
    Build the copies from current syntax. Validate the loop identity and actual count before consuming them.
    Recompute field bindings and notes. Only the coordinator assigns the generated file number.
    Reuse the checked operands of field comparisons inside each specialization. Validate the current
    annotations before comparing two names or type identities. The type checker has already resolved
    both operands and reported any errors. Keep the ordinary evaluator for other expressions.
    Storing a previous boolean would require validating two previous operands on every replay.
    Comparing the current operands directly costs less and avoids retaining names in the index.
    A changed count or missing copy uses the ordinary unrolling path.
    Nested loops use the enclosing iteration and the loop node in its private copy to identify the request.
    A mismatch discards that subtree. Never carry member descriptors or generated file numbers between checks.
  - Consecutive generic calls in one body can reuse a successful inference from that check.
    Require the same template and exact argument types in positional order. Exclude value parameters, defaults,
    array borrowing, variadics, probes, nested scopes and modify clauses. Recheck each argument against the
    concrete signature, including literal range checks. Keep diagnostics and call effects at the current call site.
    The memo belongs to the current checker. A previous edit cannot supply a symbol or type number.
  - A direct call used as a statement can join a trace if the target has no result.
    Record the callee identity and its zero-result signature. Reject required results, non-returning calls,
    capture and incompatible arguments. Restore the context edge and read effects at the current call site.
  - Keep a parameter pattern with the template request. All callers can share it after the usual template checks.
    The current call resolves its own target and supplies concrete argument types. Only independent type variables,
    either direct or inside ordinary slices, can bind in one pass. A changed template file, a repeated variable,
    an array borrow or a deferred argument requires ordinary inference. Never reuse a previous type or instance number.
    The current checker still checks constraints, conversions, effects and the specialized body.
  - For a fixed, non-generic expansion, use the current checked signature to bind a complete positional list.
    Require the same arity and exclude variadic parameters. Resolve scopes and check argument values in the caller.
    Named arguments and omissions still use the declaration. Only a missing default needs the cloned parameter list.
  - Separate a generic declaration's parameter order from each caller's argument order. The declaration owns
    the parameter nodes, variadic position, compile-time mask and ordered names. A call owns its argument
    nodes and omissions. Require the current resolved template to match the indexed file, declaration and symbol.
    An edit in the caller discards the argument order. An edit in the template discards both orders.
    Keep only original source nodes. Check every argument value, inferred binding, constraint and effect again.
    Store each name as a token index. The editor identifies its declaration by the current source address.
  - A specialization can keep the field position of an inferred default. Infer its type again in the current program.
    The plan never holds the previous context type, source location type or default value.
  - Validate a specialization once before restoring any annotations. A slice transfer checks its element,
    integer index parameters and optional comparator as one group. Reapply the comparator effects at each call.
    A projection from a record pointer checks each distinct field once. Bind fields by name in the current layout.
    Require the same field roles and an exact result. Store only parameter, result and field roles or primitive types.
    If any dependency fails, check the entire body normally. Allocation calls and partial traces stay on the ordinary path.
  - Index the call sites of an effect walk by source file and procedure body. Preserve visit order.
    A plan describes syntax only. Never keep a callee, signature or effect from the old program.
    Require an unchanged source file. Resolve each direct target again. Discard the whole tentative edge list
    if a call becomes indirect, expands, skips its arguments or evaluates a default expression.
    Conditional compilation, generated nodes, replacements and filesystem contracts use the original walk.
    The next index owns its own copy of the sites. Parallel readers only access the previous index.
    Sort the ranges by file and body when the index closes. The bootstrap seed can lay out this array directly.
    For frozen executable reports on Linux and Windows, use the same contract roots as the CLI.
    Recompute the reachable set each time. If a target is opaque, retain the full graph fallback.
    A typing-only request does not establish a closed executable.
  - Workers replay straight-line slice transfers on private template copies. They bind each read to a relative
    local slot and classify each expression as a slice, an index or an element. They assign no program identifiers.
    After the join, validate the current signature and allocate locals in statement order. Publish the annotations
    with the current types and local base. Keep comparisons, effects and control flow on the coordinator.
    An unused copy or a rejected signature must leave the active file free of speculative annotations.
  - Check a closed copy body with the ordinary statement checker on a worker. Use the current type declaration
    as a prediction only. Require two ordinary multi-pointers to the same element, an integer count, no result
    and a single type binding. Restrict names to parameters, the element type and unshadowed builtins.
    Keep speculative file and local references private. Never create a shared type, file, symbol or context edge.
    At publication, compare the actual binding and signature. Relocate local references in declaration order.
    If any check fails, discard the private annotations and check the body in the original call context.
    A worker can borrow its pending type bank before checking its first ordinary body. Convert temporary pointer
    and slice types to roles before reusing that bank. Intern the slice only when the coordinator accepts the result.
- **Join in symbol order** (`check_bodies_list`). Commit each body's pending types and conversions to `any` at its original position.
  - Record whether a source file needed array-to-slice argument flags in the last check.
    Before parallel checking, reserve a zeroed flag array for each matching file that needed one.
    This hint saves a serial retry on the first conversion. Never copy a conversion from the old check.
    Each worker owns its body range. Clear its flags on failure with the other node annotations.
  - Only a specialization miss can request a retry. Workers cannot publish an expansion. Leave those bodies for the serial join.
  - During indexing, remember which source bodies created instances or generated files.
    Match the symbol, declaration node and unchanged file before routing a body directly to the serial join.
    This is only a scheduling hint. Always check the current body, even if a different caller now creates the instance.
    Keep adjacent ready callers together. With an index, wait for a full wave and two unresolved misses
    per thread before closing a range. This amortizes thread startup while producers advance between ranges.
    If too few misses remain for another wave, include the tail in the current range.
    Commit earlier producers before testing the next range for ready instances.
  - Remember the first empty slot of the append-only instance table. If the slot remains empty, the key is still absent.
    An occupied slot only schedules work. A collision cannot supply a result because the worker repeats the full lookup.
  - Without an index, charge only unresolved instance misses to the retry budget. Expansions cannot become ready.
    Bound each scan by the remaining procedures. The eighth range consumes the remainder.
  - Join each range before reusing the second bank of pending types. Count all serial body checks, including the prefix.
    Merge only the current range's call edges, in source order. Each worker writes whole edges before advancing its count.
- **Pending types.** When the program can see type numbers ("Interning"), a worker makes each new structural type in its own range of `Program.types` and `Program.fields`. The join interns it in symbol order and rewrites the types of the nodes of that body only. The numbers are then the ones of a check on one thread.
- **The measures and the layers** are in [units.md](units.md).

## Procedure reuse between builds

A CLI build can miss the whole-output cache after a source edit and still reuse machine code for eligible integer procedures.
The build checks and lowers the current sources. The amd64 worker looks up an eligible procedure before legalization and optimization.
This keeps cache validity independent of declaration identities, source positions and a graph of edits.

The cache covers parallel Linux amd64 executable builds in release mode. It accepts a single block with 64-bit integer
parameters, constants, addition, subtraction, multiplication, negation, bitwise operations, eligible direct calls and one integer result.
It accepts the default Formula and contextless conventions with arguments passed in registers. The [call rules](../features/modules.md#the-procedure-snapshot) exclude calls that can depend on the target body.
The cache rejects data references, context operations, special conventions and per-procedure machine overrides. The key starts with the build
options and the running compiler's identity. It then identifies the scalar ABI and every value and instruction position
in the lowered block.

The existing build cache keeps one procedure file of at most 4 MiB per invocation. Each body has at most 512 bytes of code and 64 direct calls.
Workers append a hit to their code buffer and recreate its call patches with the current targets.
After the workers finish, one pass over their tasks rejects failed tasks, read-only data and unexpected patches.
The merge writes code in symbol order. If the [snapshot policy](../features/modules.md#the-procedure-snapshot) calls for a replacement,
the writer sorts and deduplicates keys with temporary task indices. It then copies each distinct body and its relative patch offsets from the worker.
The command publishes the resulting buffer atomically after a successful build without diagnostics.
A missing, invalid or full cache leaves the ordinary code path available. Cache verification always generates code from the current input.

## Refused forms

- **An IR for each level** (an AST IR, a high IR, a low IR). Each IR is a translation and a set of passes to keep. One SSA form, then machine instructions.
- **A tree of pointers for the syntax.** Each node then costs pointers and a call of an allocator; the flat array of nodes costs one record for each node, linked by indexes.
- **Graph colouring for the registers.** Better allocation on some procedures, at many times the cost. The bound of the code is 1.5 times LLVM, not equality.
- **One workspace for each module.** Each workspace parses and typechecks its imports again: `modus:system` 188 times. The workspaces of Jai are isolated in this way; a build of a whole system needs the sharing.
- **Invalidation by declaration graph.** A cache that follows changes and invalidates dependent declarations adds a second state to keep true. Procedure reuse uses exact keys after lowering.
- **One mode for both targets.** An optimising build at 1,000,000 lines per second is past what any optimising compiler measures; a build with no optimisation misses 1.5 times LLVM. Two modes of one pipeline keep both targets.
- **A second backend for debug** (as the backend of Jai beside LLVM). Two backends drift apart, and a fault of one is not a fault of the other. The debug mode is the release pipeline with no pass. The AST backend of x86-64 was such a second backend, kept as a fallback until step 4 of [one_ir.md](one_ir.md) removed it.
- **Text of an assembler as the output of the backend.** It costs a print and a parse of each instruction, and the in-memory runner of the tests needs the bytes, not a text ([outputs.md](outputs.md)).

## Observing a command-line build

The build command can keep its program in a caller-owned workspace. The workspace holds the diagnostics and the image from the same compile that writes the output file.
It measures the phases that run, including a phase that fails. The native profile records activity in those phases.

An artifact cache hit keeps the normal cache behavior. A hit before load has no program to inspect. A later hit keeps the source and check results available at that point. A hit supplies no generated image or generation time.

A native image comes from the same code generator call that feeds the output writer. The Windows executable writer also supplies its section and resource layout.
An output that has no native image, such as an IR file, supplies its path and the facts of the phases that run.
