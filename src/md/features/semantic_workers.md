# Semantic replay in body workers

Pass 4 owns the annotations of one parsed body until it accepts the check or clears them for a retry.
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
