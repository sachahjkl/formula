# Semantic replay in body workers

Pass 4 owns the annotations of one parsed body until it accepts the check or clears them for a retry.
Only that worker can replay the body. It borrows the prepared file table and the previous answers as immutable data.
It never records an answer or advances a rejection cursor.

An unchanged file or a direct integer edit preserves node numbers. Workers consult the same immutable invalidation table.
A complete trace with a primitive signature has no call or external constant.
The ordinary replay code still checks the current parameters and result before it applies the trace.
Literal returns need only the current result type. Directives, prefixes, renamed files and other observations use the ordinary checker.
This keeps resource registration, diagnostics and call effects on their existing paths.

Each worker owns its counters. A retry discards the attempt's counts with its annotations.
After the join, the coordinator adds the counters in worker order. No worker updates a shared total.
