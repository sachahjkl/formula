# Semantic replay in body workers

The body checker owns the annotations of one parsed body until it accepts the check or clears them for a retry.
Only that worker can replay the body. It borrows the prepared file table and the previous answers as immutable data.
It never records an answer or advances a rejection cursor.

An unchanged file or a direct integer edit preserves node numbers. Workers consult the same immutable invalidation table.
Literal returns need only the current result type. A primitive signature proves that the trace has no external dependencies.
For other complete traces with direct calls or integer constants, resolve all operations before changing any annotation.
Check the current declaration, argument and result types, call effects, and the declared type and value of each constant.
Reject calls that need layout work. Leave the shared use index to the serial checker.

Reserve enough room for every declaration and context edge in the worker's own tables before replay.
The ordinary effect check records each accepted call in that worker's edge list.
Prefixes, renamed files, directives and failed checks use the ordinary checker.

Local zero is a valid slot. Each allocation reports success separately from the slot number.
If a worker exhausts its range, it requests a retry. The caller must stop before binding or using the refused slot.
Check every implicit slot before using a group of consecutive locals. Unwind scopes and temporary checker state on refusal.

Each worker owns its counters. A retry discards the attempt's counts with its annotations.
After the join, the coordinator adds the counters in worker order. No worker updates a shared total.

## Closed copy bodies

A worker can check a prepared copy body with the ordinary statement checker.
The syntax filter permits the element name as the bare operand of the unshadowed `size_of` builtin.
The parser keeps that operand as an identifier. The checker resolves it in the worker's private scope.
A spelling alone does not establish a type or a branch choice.
Only a call target can name a builtin. Other value reads must name a parameter.
Use the ordinary path when a declaration shadows a builtin or the program defines operators.

The worker owns its binding storage, local slots and temporary annotations.
The coordinator validates the actual specialization before publishing any annotations.
Relocate parameter references and use the current slice type. Keep the checked layout operand and branch choice.
If preparation or publication cannot allocate storage, the body uses the ordinary check or reports its storage failure.
Count a parallel copy body only after publication.
Count a refused private checker allocation where it occurs. Merge that count after the join.
The bounded scratch test checks the reserved size and requires a refusal before it accepts an ordinary check.
The usable slice can still be empty after a successful reservation on a host that commits pages as needed.
