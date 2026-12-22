# Declaration contracts

The Jai compatibility cases use trailing signature directives. A misspelling previously removed a
contract without a diagnostic. Both procedure declarations and literals use one directive parser.
`#no_context` selects the explicit contextless convention. A conflicting convention is an error.

`#must` applies to the whole result list. It shares the declaration flag of `@(require_results)`.
Only `#must` also forbids explicit discards. Existing callers of `@(require_results)`, including
the DNS client, deliberately use `_` to select results. Keep that distinction in a contract bit.
A procedure type alone cannot carry a declaration contract.

`#deprecated` keeps its optional reason with the declaration attributes, separate from user notes.
Read resolved calls after checking so overload probes do not produce warnings. The analysis policy
controls the warning at the call site.

A resolved operator is a call even when the caller uses infix syntax.
Use the operator token for diagnostics. A discarded result has the same
contract in both spellings. Inspecting a call with `#procedure_of_call`
or a type query preserves its binding without invoking the procedure.
Keep that distinction when checking scoped calls and deprecation warnings.

An indexed compound store can call three procedures. The checked index
names the getter. The assignment names the setter and can also bind an
update of a structure element. Check each contract. In `table[key] += 1`,
the getter owns `[`, the setter owns `=` and the update owns `+=`.
The result of `&table[key]` belongs to `*[]`. Discarding that address
also discards the operator result.

An enum with `#specified` promises stable integer values across edits. Check for an initializer on
each member before evaluating its value. This keeps the rule independent of sign and width.

The checker uses the resolved declaration after body checking. Matching names or import paths fails for aliases,
overloads and unrelated procedures with the same spelling. A diagnostic points at the use. Its note names the
declaration and carries its source location.

The standard library spells a contract as `@(contract = "blocking")`. The bootstrap compiler parses
keyed attributes before it can build the checker that understands them. A bare name such as
`@(blocking)` in application code makes earlier compilers reject the unknown note.

An `@(scoped)` procedure starts a lexical scope. Its call must be the whole condition of a positive
`if` with a block. Negation moves the children outside that block. Short-circuit operators introduce
another exit before the body. The attribute restricts callers; `#expand` and `defer` still implement cleanup.

Contracts belong to declarations, not structural procedure types. An indirect call loses the declaration at
the call site. Runtime checks need the selected procedure and its effects. A procedure that supplies active
state is a boundary for callers, not evidence that every procedure has that state.

Blocking describes whether a synchronous call can wait for external progress.
A wait can park the calling thread or spin until another actor changes state.
A procedure can declare this effect without an implicit context. Direct calls
propagate the effect across a `contextless` procedure without changing its ABI.
An indirect call to that procedure has no runtime entry check without a context.
The contracts that set or require runtime state still need a context.

Each resolved operator contributes the same effect edge as an explicit call.
Keep the expression as the call site in reusable plans. Resolve the target from the
current binding on replay. Visit operands in source order, but use parameter order
for contracts on arguments of a symmetric operator. A primitive operation adds no
edge. Queries such as `#procedure_of_call`, `typeid_of` and `compiles` do not run
their operands.

An indexed store calls the setter. A compound store also calls the getter and,
for a record element, the update procedure. The index owns the getter or address
binding. The assignment owns the setter and the optional update. Replay both
bindings from the checked assignment. Only primitive indexing can invoke the
bounds hook. A primitive division between the getter and setter can still trap.

For ownership, evaluate the receiver, key and right operand once. A getter
or binary operator takes the receiver by value. A setter, address or mutation
operator takes a pointer. In particular, `item += 1` can copy a unique
resource if only `operator +` exists. Check the selected signature before
treating the receiver as a borrow. In a compound store, the update receives
the right operand. The setter receives the result.

Declare blocking where an implementation introduces a wait, including
synchronous filesystem and process operations. Let direct callers inherit it.
Do not declare it on a stub or a probe that cannot wait for progress.

The compiler also calls the host directly. Mark the native file, directory,
publication and process boundaries in the checker and commands. An output
descriptor can point to a full pipe. Treat a diagnostic write as a possible wait.
Keep wrappers unmarked when their callees already carry the contract.

Workspaces driven by `workspace_begin` and `message_next` must check contracts on the final bodies.
A replacement can introduce or remove a blocking call.
Wait until the last wave has resolved waiting declarations. Check contracts before context closure so callback entry checks
see the same effects as in a direct build. Skip contract checks on an invalid program, as the direct checker does.
