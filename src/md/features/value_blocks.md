# Value blocks

A temporary needed to compute one value belongs inside its initializer. Do not model this scope as a closure:
an early return and an error propagation still leave the enclosing procedure. A defer belongs to the block.
Capture the last expression before unwinding the scope, including for an aggregate backed by a mutable local.
The result is a value, never a reference to the final expression's storage.

Use the yield block split between a statement prefix and a final expression. Keep a distinct node because
a yield block has a restricted statement grammar and belongs to an iteration. A bare brace in expression
position still denotes a compound literal unless it has an unambiguous statement marker. In particular,
keep empty, positional and named literals. Use a contextual literal with a dot to end a block with a record.

In expression position, prefix `if` requires braced arms and an `else`. Its arms are value blocks even for
a single expression. Reuse the conditional expression node, branch type rules and lazy evaluation.
Keep ordinary statement `if` and postfix conditionals. A block never changes the target of `return`.
For an error summary, collect explicit exits from the prefix and follow the final value on fallthrough.
Keep its source location, so the two arms of a conditional have distinct evidence.

Preserve the type and storage of a conditional result through aliases, nested branches and `#run`.
An arm can name a type or convert a value. Only a type value passes its type binding to the conditional.
An ordinary conditional uses the common branch type. A `#if` checks only its selected branch.
An untyped branch can supply a value but cannot set the destination type of a `#run` in the other branch.
Keep the run's source type until the checker joins the branches.
Reuse checked run results when the constant settles after an earlier check or wait.

Before a numeric run in an ordinary conditional, inspect the common type in the branches' lexical scopes.
A direct modifier can prove its output through unconditional type assignments. Leave its decision and
all run effects to the ordinary check. If inspection cannot establish a local's type, keep its name
in scope. A read of that local invalidates the probe. An independent result can still supply context.

A comparison can inspect the right operand's type before it evaluates a contextual run on the left.
Inspect the declarations of a value block in lexical order. Defer statements that cannot supply a binding.
An unresolved local still shadows outer names. If the result type does not read it, defer its initializer.
If the type needs a compile-time branch choice or specialization key, settle it in the scope that requested it.
Keep only the branch choice or a scalar key with a type that existed before inspection.
If inspection finds the type, check the left value before the value runs in the right block.
If the type needs a modifier or a result private to the block, the ordinary right check must still supply it.

A type inquiry also checks the types of statements in the value block, including those in nested statement scopes.
A statement can need a constant for its own type even when it supplies no binding to the block result.
Replay that dependency from its declaration in the original scope. Do not execute unrelated runs.
A completed `#if` statement choice survives a repeated inquiry in the same scope, like a `#if` expression choice.
A bare statement block does not supply the final expression. Parentheses place a nested value block in expression position.

An expression probe checks local constant initializers without executing their runs.
If an initializer needs an unavailable run result, keep its checked type and lexical binding without a value.
Check each name in a multiple declaration separately. Aliases and expressions can depend on an unavailable local.
A value read that needs the result makes `compiles` false. A type check can still diagnose an invalid use in `is_constant`.
The probe discards these bindings on exit.

An overloaded operator checks a block in operand order. Once the operator selects a parameter type,
convert the checked result in place. Keep the prefix's local bindings and compile-time effects.
For comparisons, resolve the right operand's available type prerequisites first. If inspection cannot
select a branch, use the same common parameter and argument order as arithmetic. This lets a numeric
run on the left use floating-point division before the block computes a length on the right.
Keep primitive comparisons on their usual type inference path.
When argument inspection defers runtime reads and writes, replay them in the final check of the operand.
The enclosing call or operator owns the checked calls in its file. A nested check in another file has a separate scope.
Leaving a scope must clear its pending reads and restore the previous owner, including after a refusal.

Offer a migration only when all paths initialize one fresh local exactly once and the new expression preserves
its type, evaluation order, scope and cleanup. Keep comments and skip uncertain edits. The CLI and editor
must use the same checked edits. Do not rewrite an existing concise conditional for style alone.
