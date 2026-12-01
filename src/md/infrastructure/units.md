# Units of the typecheck

The typecheck by units of [compiler_architecture.md](compiler_architecture.md), "Typecheck", and of [state_machines.md](state_machines.md), "The unit", from the checker of today: the problem that decides the form, the form, and the layers that lead to it, each one a compiler that works.

## The state of today

- **Bodies check speculatively on the jobs** ([compiler_architecture.md](compiler_architecture.md), "The parallel check of bodies"): a body that writes shared state fails and checks again on one thread.
- **The declarations of the files resolve on one thread**, in the order of the entities, each one resolving the ones it reads first. On the corpus: 61 to 92 ms, and the scopes of the files 35 to 51 ms.
- **A missing name is a wait in a workspace that gives messages**, and an error in a plain compile. A round checks only its new units and the units that it wakes ([../features/metaprogramming.md](../features/metaprogramming.md), "A missing name waits"; "The state of layer 3").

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

## The state of layer 3

- **The check stays between the rounds.** `check` is `check_begin` then `check_end` (`src/check_declaration.c`); a workspace that gives messages keeps its `Checker` in its arena, calls `check_continue` for the texts of each round, and `check_end` and the code once, after the last round. A plain compile has no waits, and its output bytes are the ones of the compiler before the layer.
- **The units** (`src/check_unit.c`): the resolution of a declaration of a file, the body of a procedure that no other body holds, and a directive statement of a file. A nested literal, a local declaration and an instance are parts of the unit around them. A unit that waits leaves its declaration `ENTITY_WAITING` or its body `procedure_waiting`; a unit that reads it waits on it, and the unit around a nested unit that waits waits on it.
- **A wait** holds its unit, its target (a name and the file whose scope lacks it, an entity or a body) and a place in the text of its unit. The place decides which declaration has no Typechecked message yet.
- **The wake of a round**: a unit is ready when each of its waits is a name that the scope of its file has now, or a unit that is ready, until no unit becomes ready. A ready declaration returns to unresolved, a ready body to not done; then the round resolves the declarations that are unresolved, checks the statements that woke and the new ones, and checks the bodies that are not done, in the order of the first check, on one thread.
- **What a unit that checks again keeps**: a record keeps its type, because a unit read it while it waited; a procedure literal takes back the procedure that its first check registered (`procedure_register` while `rechecking`), so no copy of a procedure stays. Its entities, constants and the types of its first check stay unused.
- **The speculation**: a missing name or a read of a waiting declaration fails the speculation of a body, as a diagnostic does; the body then checks on one thread, where it waits. A body whose declaration waits does not speculate.
- **The test**: `tests/messages_wait.fm` reads `message_checked`: the first round checks 15 units (the module and its prelude), the second 2 (the added `MISSING` and the body that waited on it).
- **With no addition**, the waiting units check again with no waits, so the diagnostics are the ones of a plain compile of the same sources.

## The layers

1. **Done: pending types and fields for the bodies.** A speculative body that makes a type passes; the join interns its types and rewrites its facts. Test: bodies that each make types of their own (pointers, slices, arrays of their own shapes) pass the speculation, and the bytes are the same at 1 and 16 threads and under shuffled schedules.
2. **Refused for now: the declarations as units in waves**, with pending procedures. Measured (see "The measure of layer 2").
3. **Done: a missing name as a wait**, and the rounds of the messages replaced by the units that wait (see "The state of layer 3"). Test: `tests/messages_wait.fm` with no check of the whole module again; a count of the units that each round checks.
4. **The checker that yields in place**, if the measure of layer 2 asks for it.
