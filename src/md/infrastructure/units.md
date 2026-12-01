# Units of the typecheck

The typecheck by units of [compiler_architecture.md](compiler_architecture.md), "Typecheck", and of [state_machines.md](state_machines.md), "The unit", from the checker of today: the problem that decides the form, the form, and the layers that lead to it, each one a compiler that works.

## The state of today

- **Bodies check speculatively on the jobs** ([compiler_architecture.md](compiler_architecture.md), "The parallel check of bodies"): a body that writes shared state fails and checks again on one thread.
- **The declarations of the files resolve on one thread**, in the order of the entities, each one resolving the ones it reads first. On the corpus: 61 to 92 ms, and the scopes of the files 35 to 51 ms.
- **A missing name is an error.** The messages of a workspace wait on it by rounds: each round checks the whole module again from the sources ([../features/metaprogramming.md](../features/metaprogramming.md), "A missing name waits").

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

## The layers

1. **Done: pending types and fields for the bodies.** A speculative body that makes a type passes; the join interns its types and rewrites its facts. Test: bodies that each make types of their own (pointers, slices, arrays of their own shapes) pass the speculation, and the bytes are the same at 1 and 16 threads and under shuffled schedules.
2. **Refused for now: the declarations as units in waves**, with pending procedures. Measured (see "The measure of layer 2").
3. **A missing name as a wait**, and the rounds of the messages replaced by the units that wait. Test: `tests/messages_wait.fm` with no check of the whole module again; a count of the units that each round checks.
4. **The checker that yields in place**, if the measure of layer 2 asks for it.
