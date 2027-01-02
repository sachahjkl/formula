# Units of the typecheck

The typecheck by units of [compiler_architecture.md](compiler_architecture.md), "Typecheck", and of [state_machines.md](state_machines.md), "The unit", from the checker of today: the problem that decides the form, the form, and the layers that lead to it, each one a compiler that works.

## The state of today

- **Parallel checks are provisional.** A body that needs shared writes returns to the coordinator. Keep completed effects when retrying a waiting body.
- **Declaration order sets publication order.** The checker resolves dependencies on demand. Independent signatures can run on workers. See the measurements for layer 2 below.
- **A missing name can wait in a message workspace.** A direct check reports the missing name at its use. See [message rounds](#message-rounds).

## The problem that decides the form

- **Numbers that the output shows.** A `typeid` is the index of its type + 1; the order of the procedures sets the layout of the code. A unit that makes a type, an entity, a constant or a procedure on a thread must not take its number from the schedule.
- **What a declaration writes.** To resolve `f :: proc(a: int) -> int {...}` builds the fields of its signature, interns its procedure type and registers its procedure. On a thread with the shared state frozen, each one fails a speculation: so the declarations need pending tables, not only the frozen state of the bodies.

## The form

- **The stable key of a unit** is the place of its declaration: the file, then the order of the declarations in the file (the order of `file_level`). Every join takes the units in the order of their keys.
- **Pending tables for each unit.** A unit makes its new types and fields in ranges of the arrays of the types that its thread owns, with an intern table of its own; it registers its procedures as pending. Its indices are real ones, so every reader works; they are marked as pending by their range.
- **The join of a wave**, in the order of the keys: each pending type is interned into the shared table (an equal shape takes the existing index), each pending procedure gets the next index, and the indices of the unit are rewritten in its facts: the types and conversions of its nodes, the types of its entities, its constants of types (`typeid`), the fields and elements of its pending types. The numbers then depend on the keys and on the waves, never on the threads.
- **A wave** runs every ready unit on the jobs, then joins. A unit that reads a declaration not resolved yet waits: it leaves nothing, and runs again in the next wave. Waves go on while one makes progress; what remains (a cycle, an error) checks on one thread, which writes its diagnostics in the order of the keys.
- **A unit that waits restarts from its start** when it runs again. Refused for now: a checker that yields in place, with its stack of work in the record of the unit. It is the form of the end, and it waits for a measure that shows the restarts above a tenth of the check.
- **A missing name is a wait**, not an error: the unit waits on the name. At `Typechecked_All` the build program can add the declaration; the units that wait on a name that now exists run again, and no other unit checks again. With no addition, the waits are the errors.

## The state of layer 1

- **Only structural types pend** (pointers, slices, arrays, `#simd`, `#soa`, bit sets, procedure and tuple types): their fields are never named by a node, so the join rewrites no field. A named type (a record, a union, an enumeration, a distinct type) still fails the speculation.
- **The ranges of the threads** are the upper half of the free types and of the free fields; a body that fails gives its room back, and its intern table is cleared for the next body. The joins leave the ranges dead before the check on one thread makes types.
- **The first field of a list** comes from `type_fields_next`: code that took `types->field_count` as the place of the next field (`results_type`, the procedure types) read the shared end while the fields went to the pending range, and the results of a compare and exchange lost their types.
- **The numbers are the ones of a check on one thread**: a body that passes made no type that an earlier body made, and the joins intern in the order of the procedures, so a corpus of bodies with types of their own gives the same bytes as before the layer.
- **Measure** (2026-12-05, 60,000 procedures that each make an array type of their own, load 57): the check on 16 threads 534 to 544 ms before, 265 to 390 ms after; the same output bytes at 1 and 16 threads, under a shuffled schedule, and as the compiler before.

## The measure of layer 2

- **Built and measured, then taken out** (2026-12-05). Each declaration of one name resolved on a thread, owning its entity, with pending types and pending procedures; a unit of the wave read by another unit failed it (its state changes under the reader). On the corpus one wave resolved the 230,769 declarations, with the same output bytes as one thread.
- **It was slower**: the jobs took 49 ms on 16 threads (215 ms on one), but the join, on one thread, took about 150 ms: for each unit it interns its signature again (the pending procedure type that each unit made of its own), gives its procedure its index and rewrites its facts. The check went from 143 to 231 ms to 301 to 500 ms on 16 threads. The resolution of one declaration on one thread is about 300 ns, the cost of the join of one unit.
- **What would change it**: a join that costs less than a resolution, so signatures that pend once for a shape and not once for each unit; and claims of many jobs at a time (the counter of 230,769 small jobs was 5.6% of the profile). Until a program measures the resolution above a tenth of its build, the declarations stay on one thread, and the units of layer 3 wait on names there.

## Message rounds

`workspace_begin_impl` keeps the child program and its arena alive across rounds.
`workspace_check_decls_and_bodies` checks new declarations and retries outstanding work in declaration order.
A wait can belong to a signature, a value, a body or a file directive. A reader inherits the wait of its dependency.

- **Make progress observable.** Retry while a declaration or a completed check can unblock another unit.
  Creating another copy of a procedure literal does not complete its owner. A fixed retry count can reject a finite program.
- **Commit completed work once.** Keep resolved types, checked dependencies, completed `#run` results and their diagnostics.
  Restore an incomplete attempt to its diagnostic boundary. Preserve terminal errors from completed nested checks in emission order.
- **Deliver a declaration once.** Its signature alone does not make an incomplete body ready.
  An embedded procedure literal belongs to its enclosing expression. It has no separate message or edit window.
- **Count checks separately from messages.** At `Typechecked_All`, `message.checked` counts new declarations, completed retries and published bodies for the whole round.
  An interrupted body contributes nothing until publication. Internal waves share this count. Consuming a new batch of text resets it.
- **Finish with waiting disabled.** If the build program adds no text, the checker diagnoses unresolved uses as in a direct check.
  The shared final passes then validate the program before emission.

`tests/messages_wait.fm` checks the counts. `tests/workspace_directive_waits.fm` covers additions that start with no new symbol.

## Declarations in message workspaces

The identity of a named record survives a wait. Its layout stays incomplete until the layout walk can resolve every field.
A missing name in a signature also stops the publication of the signature, including nested procedure types.
Keep this wait separate from a body wait. A caller needs the signature before it can check its arguments.
Resolve forward signature and global type dependencies with a stack of declarations.
An unresolved read records the next dependency and stops the current attempt.
Resume the declaration after its dependency completes. Keep the order of reads and the serial publication order.
Keep a global active until the walk can record its completed type. An allocation failure clears every active mark and restores the global types that this walk published.
On a wait, keep the types and pending literal checks of completed dependencies. Discard the pending literal checks of incomplete declarations.
On a terminal error, mark the active declarations as failed. Keep the types of completed dependencies.
An expression probe owns its saved declaration state. Its exit restores that state, including completed global types that the probe inferred.
The module name index and its links contain source declarations registered by declaration waves.
A lifted procedure or closure has a module for identity and emission, but has no name in that index.
The checked syntax holds its symbol ID. A local procedure name belongs to its lexical scope.
Probes and constraint decisions can then discard a symbol suffix without editing the module index.
An accepted decision retains the prefix that its checked bodies use, including any lifted procedures.
This keeps allocation constant per lift apart from table growth. Rollback visits only the discarded symbol suffix.
A group needs the signatures of its concrete candidates before it can select an overload.
The query only checks types. It leaves default values, procedure bodies and their compile-time effects to their own checks.
If a `where` predicate fails to fold, probe that clause for dependencies without executing its calls.
A missing name suspends direct calls, expansions, candidate checks and expression probes. A later addition can change their result.
A known false predicate rejects the candidate immediately. A skipped clause creates no dependency.
The right operand of a short-circuited logical expression still needs a type.
On the final pass, use the ordinary constraint diagnostics.
The ordinary global declaration pass checks the literals that type inference read.
When a value check needs an omitted argument, that check resolves the default with its own stack.
An active default can depend on itself through other calls. Report the first back edge once.
Mark the pending expressions that depend on the cycle. Clear the active marks when the walk ends, including on an error.
A speculative check cannot mark an expression as failed.
A `compiles` probe checks omitted arguments on a separate dependency stack.
It restores the field flags, return status types and expression annotations of defaults outside its operand when it ends.
An omitted argument inside another default passes its return status types to the outer default.
The enclosing call checks these types against its own return target only if it omits that argument.
It can read a completed default or a saved `#run` result. It cannot publish a new default or execute its `#run`.
A layout that needs the value of an unevaluated run still rejects the probe.
Check the default in its declaration scope, including any arguments to a generic type.
Only completed declarations publish types. A back edge reports the declaration it reaches and stops its pending users.
An unused generic declaration keeps its normal lazy check.
A concrete instance enters the cache before its body check so recursive calls can see its signature.
If the body or a parameter default waits, retain the concrete bindings. Resume each check in the scope of the instance.
Mark completed defaults on the signature. A later pass can visit an instance after its type parameters have left scope.
An omitted argument inherits the wait of its default. An explicit argument still permits the call to typecheck.
An incomplete instance cannot supply code to a compile-time call.

The unit owns the initializer, including its type check and aggregate value.
A failed fold alone cannot identify a missing name. The ordinary initializer and expression checks distinguish a wait from an invalid value.
A read of a waiting constant propagates the wait to its users. A known array type does not imply that its elements are ready.
A back edge in a module constant is a terminal declaration dependency, even if a private check has not published its diagnostic.
Only the declaration checker owns the cycle diagnostic. A cyclic constraint stops overload selection without rejecting the candidate.
An unresolved condition cannot choose an arm. When the declaration checker resumes, keep each independent diagnostic once.
Before a retry, mark the waiting constants ready together. A forward reference can then resolve its dependency on demand.
The delivery record keeps the pending initializer check until its turn, even if an earlier read supplies its value.
This avoids a second list of symbols and a separate allocation during recovery.

Type operands follow the same rule. A failed fold of an enum member, record value argument, bit field width or set bound
needs an operand check to distinguish a missing dependency from a nonconstant expression.
Stop at the first blocked operand. Keep completed effects and dependencies, including those inside compound expressions.
Use one rule for folded array lengths, SIMD lane counts, set bounds, field widths, enum member values and alignments.
A `typeid`, including a distinct type over it, carries a compiler-assigned ID. Reject it in these numeric positions so unrelated declarations cannot change layout or member values.
Check the constant type after array enum-index resolution and before checking the numeric range.
Keep boolean and enum constant folds and genuine type arguments. A folded type ID does not request another pass.
An enum exposes its backing type and earlier members only during evaluation. Restore its previous layout if evaluation stops.
An unrelated pending directive cannot turn an invalid value into a wait.

After registration, retry waiting types before constants, other initializers and bodies.
A constant can unlock a signature, a branch or an insert in the same round.
Retry while a declaration arrives, a directive expands, or a waiting unit completes.
Each selected top-level `#if` consumes one pending condition. A chain in reverse declaration order can require one pass per condition.
The number of passes says nothing about recursion. Stop when no directive expands.
Bound a generated declaration by the enclosing `#insert` directives in its file ancestry.
A workspace retry cannot reset that depth. An unrelated condition or sibling insertion cannot consume it.
Count completed work separately. A waiting body can recreate a closure each time its captures get new local indices.
Checking that closure cannot supply the missing declaration. Using the work count to decide when to retry prevents the next public phase.
An unresolved name must not force another addition just to publish a declaration that is already ready.
At `Typechecked_All`, report the work since the previous public boundary. Count new declarations, completed retries and checked bodies.
The program owns this count. A `#run` can finish a body before the ordinary body pass reaches it.
Count the completion on the coordinator, including publication from a worker. A worker can discard a speculative check.
A `#run` can leave a body waiting before the first worker pass. Resume that body on the coordinator.
Discarding a worker attempt clears the body's annotations. This erases the earlier literal bindings and completed `#run` values.
Internal waves in modification mode add to the same round. A wave with no progress cannot erase earlier work.
A declaration has one delivery record. A procedure can finish its body while a default still waits.
Keep the type, constant, default or global initializer, and body waits independent.
Use the same flag set as the checker uses for fields. The seed can compile this representation.
Only the close of its delivery wave permits a modifiable procedure to run at compile time.
A procedure literal belongs to its enclosing expression. It has no declaration window of its own.
The image lists the surviving procedure. The message stream must not expose temporary copies or wait for their delivery.
Record the owner when a workspace lifts a literal. Before delivery, propagate waits from live literals to their owners in reverse symbol order.
The owner exists before the literal. This walk also covers nested literals without rechecking the enclosing body or using the thread stack.
An ordinary call needs the callee's signature. Only execution needs its body.
A provisional error can follow an unresolved operand. Restore the error count, diagnostic count and note state together when a check waits.
Keep earlier diagnostics and terminal storage errors. Nested constant reads propagate their wait to the enclosing check.
If a body first encounters a missing name and then runs out of storage, keep the storage error.
Leave its delivery state unchanged. A terminal failure cannot request another attempt or complete an earlier wait.
A parameter default can prove a cycle before another operand causes the enclosing check to wait.
Keep the errors of completed checks across diagnostic checkpoints. Publish a failure only after retaining its errors.
A body reached by a run decides whether to publish its failure before it marks the body checked.
Only publication clears the body wait, signals progress and counts the completed body.
Apply the same rule to a body that rejects its declaration before checking statements.
An enclosing attempt can include several checks that already own their errors. Replace their retained suffix in source emission order.
Keep provisional diagnostics reversible, including diagnostics from probes and from checks that had already started waiting.
Remember ordinary defaults that depend on a reported cycle as the dependency walk unwinds. This avoids walking the same failed suffix for every declaration.
Only a completed check can publish a value. Reuse completed values, including successful runs in a body that still waits.
The early declaration probe must leave calls in a `#if` to the ordinary wave. A suppressed body error can otherwise outlive the probe.
The condition owns its terminal failure. A later wave must skip it even when an unrelated insertion adds declarations.
Keep a diagnostic from a rejected operand. Only an unresolved condition with no other diagnostic needs its own error.
When a condition reads an aggregate before its initializer check, attribute missing element names to the aggregate. The condition inherits its wait.
An unresolved condition inside a procedure holds the body. Check its operands before the interpreter reads them.
In modification mode, a replacement can refer to an addition from the next round.
Check the replacement and its procedure literals with the same diagnostic checkpoint as an original body.
Keep the first delivery and the modification record. Only the body needs to resume.
On the last pass, disable waiting. A missing name then gets its ordinary diagnostic at the original location.

## The state of layer 2 in pure Formula

- **Implemented and measured in `src/checker/`** (2026-12-07). Phase 2 resolves declarations in three ordered stages across both 1 and N threads: `.Type` declarations and `finalize_deferred_type_layouts` first, then `.Proc` signatures, then `.Global` types.
- **Publish complete signatures in symbol order.** Each worker keeps its fields and pending pointer and slice types in private storage.
  At the join, intern the pending types and append each complete signature once. Resolve deferred declarations at their position in this order.
  A retry must leave no gap in the field table. Reserving permanent fields on a worker made their indices depend on the schedule.
  A result keeps its source file and token even when it has no name. These identify the field for diagnostics and distinguish it from a synthetic result.
  Both paths must preserve the same notes, defaults and declaration scope. See [signature resolution](compiler_architecture.md#the-job-system).
- **Lock-free pending structural types in body checking (`src/checker/body_checking.fm`, `src/checker/types.fm`)**: when `allow_parallel_type_lock` is false (`typeid_of`, `type_info`, or `#run` present), body workers allocate pending structural types (`^T`, `[]T`, `[N]T`, `#simd`, `tuple2`, `#rel` pointer/slice) in disjoint upper-half slices of `Program.types` and `Program.fields`, plus worker-local `any` coercion records. The canonical serial join interns pending types, rewrites local and AST `node_types` only for bodies that created pending types, and interleaves deferred bodies in ascending `Symbol_Id` order.
- **O(1) `Scope` check fast path (`Program.has_scope_type_ref`)**: `type_contains_scope` and `validate_proc_scope_rules` return in one branch when the program does not reference `Scope` or `#scope_caller`, eliminating O(N^2) DFS traversals during declaration resolution on large GUI codebases.
- **Measures** (2026-12-07, `stage3_release`, 16 threads, best of 3):
  - 1,000,054-line corpus (`build/corpus.fm`, 230,773 procs): signature resolution 110.9 ms -> 37.7 ms (2.94x), `check` 205.0 ms -> 116.8 ms (1.76x, 8.56M l/s), total 263.3 ms -> 174.4 ms (5.73M l/s).
  - `src/driver` (150k lines): signature resolution 7.64 ms -> 4.55 ms (1.68x), `check` 33.3 ms -> 31.0 ms, total 93.4 ms -> 91.5 ms.
  - Modus kernel (`build/modus/modulus`, 42.9k lines): signature resolution 3.71 ms -> 1.88 ms (1.97x), `check` 20.6 ms -> 12.2 ms (1.70x), total 30.4 ms -> 18.4 ms (2.33M l/s).
  - `gui_toolkit/examples/showcase` (269.5k lines, 30.6k types, `typeid_of`/`std:reflect`): signature resolution 132.5 ms -> 22.8 ms (5.82x), `check` 324.1 ms -> 208.4 ms (1.56x), total 516.9 ms -> 399.4 ms.
  - 10,000-proc unique-array + `typeid_of` corpus: signature resolution 3.29 ms -> 1.47 ms (2.23x), body checking 17.60 ms -> 8.62 ms (2.04x), `check` 22.24 ms -> 11.22 ms (1.98x).
  - Bit-identical output verified at 1, 4, and 16 threads and under `--schedule-seed` shuffles across all targets.

## Body checking retries

- **Measured on `src/driver`** (2026-12-08, `--cache never --release`, `stage3_release` compiling itself):
  - **Procedure bodies checked**: 2,359 in the main parallel wave, plus 29 in five small demand-driven tail waves (11, 5, 5, 4, 4, each below `BODY_MIN_PARALLEL_PROCEDURES` = 32), for 2,388 total procedures.
  - **`--threads 1`**: 2,359 checked sequentially (0 restarts, 0.00%).
  - **`--threads 4` and `--threads 16`** (identical counts across both thread counts):
    - Wave 0 succeeded: 2,280 (96.65% of the main wave).
    - Wave 0 deferred (unique procedures restarted): 79 (3.35% of 2,359; 3.31% of 2,388).
    - Canonical prefix warmed sequentially before wave 1: 16.
    - Wave 1 attempted: 63 -> succeeded: 18, deferred to sequential fallback: 45.
    - Total restart attempts (79 wave-0 deferrals + 45 wave-1 deferrals = 124): 5.26% of 2,359 (5.19% of 2,388).
  - **Determinism**: `--threads 1`, `--threads 4`, and `--threads 16` produced identical binaries (SHA-256 `3e9f639949713fc81a044f1e4ab227c96128546c29a068eff6fb27459cf3854d`).
- **Decision**: both unique restarts (3.35%) and total restart attempts (5.26%) stay well below the 10% threshold. The speculative restart design remains in place; a checker that yields in place is not required.

## The layers

1. **Done: pending types and fields for the bodies.** A speculative body that makes a structural type or `any` coercion passes even with `typeid_of`/`type_info`; the canonical join interns its types and rewrites its facts.
2. **Done: parallel procedure signatures.** Compare all published fields and their metadata with the serial result, including after a retry.
3. **Done: message rounds.** Keep the program between rounds. Retry pending work and count completed units. See [message rounds](#message-rounds).
4. **Deferred by measurement: the checker that yields in place.** Measured body checking retries on `src/driver` are 3.35% unique / 5.26% total at 4 and 16 threads (below 10%).
