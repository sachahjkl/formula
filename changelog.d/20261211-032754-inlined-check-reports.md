type: Fixed

**A failed check gives the same report in debug and in release**: a bounds check, a division or an assertion on a union of a procedure with a context, which the release inliner moved into the `push_context` of a `"contextless"` procedure (the entry of a thread), stopped the program on an illegal instruction with no report, where debug called the handler of the context. A bounds check of a `"contextless"` procedure inlined into a procedure with a context reported in release only; it now traps with no report in both modes, as it has no context.
