# Procedure effects

The checker uses the procedure selected by type checking. Names cannot distinguish a
filesystem operation from a path helper in another module. The context call graph
also omits calls inside `push_context`. Replacing the implicit context neither
permits blocking nor supplies active state.

Propagate each effect from its declaration back to callers. Keep the declaration
as evidence for the note. A recursive group needs no special case: a procedure
acquires each effect at most once. An `@(active)` procedure supplies state to its
callees but still exposes blocking work to its callers.

An unannotated helper can run under an active caller. Check the requirement where
execution starts. A `@(nonblocking)` callback is also an entry point. It needs
`@(active)` to supply state, and it must never reach blocking work. Report the
call that crosses the boundary, even when the declaration is several calls away.
The runtime needs the same inferred effects for indirect calls.

Blocking alone has no observer. Validate declarations but skip the graph in
that case, since importing `std:os` already brings in blocking procedures.
A procedure cannot both forbid and declare blocking. Supplying active state
and requiring the caller to supply it are mutually exclusive contracts.
