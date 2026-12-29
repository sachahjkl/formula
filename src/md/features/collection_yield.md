# Collection yield

`int.[for row, index in rows yield row.x + index]` takes its result length from the fixed array type of `rows`. The element type remains explicit. The optional second binding is the zero-based index of an ordinary array.

Evaluate the collection once before the result loop, even when its length is zero. Use the storage of an lvalue and materialize an rvalue once, as in an ordinary collection loop. Bind each element by value when the loop reaches it. A write through an alias can change an element that the loop has not reached. The collection expression uses the outer scope.

For self-assignment, the ordinary assignment path holds the result in a temporary. It writes the destination after the loop so the result does not replace source elements during iteration.

The same rule applies when different pointers name the same array. The body can observe its own writes to that array, including through references stored in copied elements. It cannot observe a partial result. A write to the index binding changes neither the destination slot nor the next iteration.

Use the existing computed array loop and constant evaluator. The static result type needs the collection type, not its contents. A constant result still requires constant evaluation of the collection and the body.

Keep the constant-bound range form. Reject collections with runtime length, enumerated or structure-of-arrays storage, and reference bindings.
Check the result size as for any fixed array. The constant folder uses the checked length and the caller's storage.
The source and result have separate layouts. An element count alone cannot predict their storage cost.

A constant initializer checks its types and selects its `#if` branches before it folds a computed array. Each concrete condition selects its branch once, even when the result array is empty. The type check defers a `#run` that supplies an element value. The folder executes it only for elements that reach it, in operand order. Both integer and floating-point arithmetic read the left operand before the right operand inside the element.
When a constant supplies a union variant, fold a numeric conversion in its own target type before writing the variant tag.
Use the same rule for a named constant and a reached conditional arm.
The union destination cannot replace the conversion type or cause a second value read.
An ordinary call that the element value reaches ends the fold at that call. The other scalar representations cannot supply its value.
Keep completed effects. Do not start a later value operand after the failed call.
An element owns its failed value read. A diagnostic from a nested projection stops the element even after the projection restores its own failure state.
The next independent constant starts with a new failure state.
Select text equality from the checked operand types before folding either value. An integer trial must not read the right operand before a text slice on the left.
A run required to determine a type or select a compile-time branch remains a prerequisite.

Check the operands of layout and fixed-length queries within the yield scope.
After that scope closes, use the checked operand type to fold the query.
Resolving the operand again can lose an iteration binding or select a shadowed declaration.

Check the yield body even at length zero and in a branch that no element takes.
An ordinary call can supply its signature for this check, even when its predicate needs a run.
This inspection cannot select a pending member or evaluate the call.
If the fold reaches an ordinary procedure call, the constant still requires an explicit `#run`.
Reject a mismatch when every possible signature rules out the argument or result type.
A deferred `#modify` can change bindings. A later member can supply another result type.
Keep the first pending member ahead of later members. A probe and an empty array commit no effects.
Compare each possible result with the destination while the probe still owns its types.
Different results can all fail that comparison. Include multiple results, missing values and reachable array borrow fallbacks.
Pass the assignability constraint through expressions that supply the result. A type inferred from the other arm is only a hint.
Use the destination to inspect pending signatures and give context to untyped values. For an ordinary conditional, check assignability after joining the arms.
Keep the source type of a typed `#run` in an arm until that join. A block result and a `#run` operand can carry the same context.
If both arm types can represent the other, prefer the type that fits the explicit destination.
Without that destination, keep the ordinary join and its preference for the first arm.
The common-type rule does not construct an intermediate type for incompatible arms.
Each parameter supplies its own destination. If the ordinary argument type cannot bind, inspect the whole argument in that destination when it has a conditional result.
This inspection does not run either arm or select a pending procedure.
An argument that only proves assignability supplies neither an exact match nor a binding for type inference.
One known, assignable result proves compatibility at a destination. It does not choose a member or establish the actual result type.
For a run arm, a known peer type can prove compatibility through the join. Inspect that peer in the conditional's scope without taking a pending decision.
If selection supplies a different type, check the selected arm's join before executing its run. Use the checked type of the other arm without selecting its procedure.
If an assignment has that proof, check the rest of the expression without choosing a pending member.
An expansion needs a caller body even when the array only inspects its signature. An explicit `#run` does not supply that body.
A selected expansion outside that scope reports the scope error even in an empty array.
If selection is pending, keep the same candidate order. A candidate outside its expansion scope supplies neither a type nor proof of assignability.
If no possible candidate has an admissible scope, report the scope error. Otherwise apply the normal type and destination checks to the admissible signatures.
When evaluation reaches a deferred call, apply ordinary selection and check the selected member in its actual scope.
An operator, projection or type query needs one concrete result type across the admissible signatures.
The type of the array element cannot supply the type of an operator operand or a projection receiver.
If the check lacks the proof it needs, report it without executing a predicate or modifier.
An unknown result cannot prove either fact. Keep no provisional type identifier after restoring the probe.
If a modifier leaves a `#run` result unknown at an explicit destination, keep the check for the reached element.
An interned type can survive the probe if its component types survive. Keep a generic record's declarations only when the probe built them without a trial procedure or value.
Only a variable can supply an array borrow. A direct expansion has no fallback to hide a static rejection.
If selection needs a run, check the operand again for each reached element, even when an outer call supplies its result type.

The backing object, site and element identify a run or modifier. An expansion predicate uses the site and rewritten bindings within that object.
Only the selected expansion body belongs to the element. Two elements with the same specialization can share the accepted predicate.

On a wait, keep the completed elements and the completed runs of the current element.
An enclosing run is not ready to lower while a nested run remains deferred.
An ordinary call checked inside that operand supplies a type, not a checked call with materialized arguments.
When the element reaches the enclosing run, check its operand again in that element's scope.
For a known conditional choice, check the inactive arm's type without resolving its procedure or running its operand.
Check the selected signature against the inactive arm's checked type before the selected run executes.
Lower the enclosing run only after the reached nested runs supply their values.
Leave later operands unchecked until the preceding operand succeeds.
Save each annotation once, before the element can change it. Include the interpretation of a shorthand field or scope reference.
Exchange these annotations with the shared syntax on exit and on retry. Only that element can see its previous choices.
The syntax walk uses separate storage. Resetting its scratch space must preserve the annotations across a wait.
A pending dependency remains a wait in the `Add` and `Modify` workspaces. A run in a named constant belongs to that declaration.

The reader evaluates a projection index in its own scope. If it selects an element of a named module constant, evaluate the selected initializer without the reader's computed, generic, or local bindings.
If the named constant is itself a projection, its own indices belong to its declaration scope.
A resumed reader can use that completed answer under any binding: the cache identifies the selected initializer, not the index expression. A probe does not publish an answer.

An inline computed array supplies its folded object to the projection reader. Fold the source and all reached elements in order before reading the first projection index.
The first subscript in a constant initializer, a directive condition or an array dimension must settle its computed receiver before an index can execute a run.
This keeps the source, the elements, successive indices and the surrounding expression in operand order.
The checker and the reader use the same fold. Later subscripts do not walk the receiver chain again.
Directive conditions can still interpret ordinary calls. A folded receiver supplies its object if the condition needs the interpreter.
Classify each directive receiver before evaluating its elements. Use checked types and signature probes to identify ordinary operations, including calls with a pending key or modifier.
If the receiver needs the interpreter, use ordinary loop lowering for its source and yield body.
An inner projection in the body can read an outer iteration binding without folding.
A written `#run` in an interpreted loop belongs to operand checking, not to each iteration.
Keep the directive's static choices during that check. The operand of a written `#run` has its own context.
The constant reader must leave this receiver to the interpreter.
On a wait, keep the receiver's choice. A type from a partial check does not let the constant reader start a fold.
While preparing a receiver for the constant reader, apply the same check to a computed collection source without a subscript.
Fold that source before checking the outer yield. Its reached elements each own their runs.
If the source needs the interpreter, check the outer yield in the interpreted context.
If only a later choice in the yield needs the interpreter, keep the source object that already folded.
If the receiver can fold, finish the fold in operand order and publish only the complete object. The constant reader and the interpreter use that object.
Only the selected path can execute element runs. A type or signature inspection cannot commit their effects.
If the checker knows the left value of `&&` or `||` and it skips the right operand, check the right operand's type without starting its runs.
If an ordinary call decides a logical or ternary expression, the interpreter owns the projections in each possible continuation.
Check their written runs once, as in an explicit `#run`. Execute ordinary operations only on the chosen path.
Keep checking nested choices in the directive. A known inner choice still excludes its unused operand and all its effects.
An ordinary procedure body and the operand of an explicit `#run` still use the loop lowering for runtime array values.
Keep the enclosing element's bindings during the fold. Use its object and element to identify the nested fold on a retry.
A probe, a discarded branch or a fixed-length query cannot start a run to read the object.
Preserve the type of a local array when an inspection cannot read a deferred run in one of its elements.
The failed fold can depend on that run directly or through a local alias. Neither case proves that the element is nonconstant.
Compare the deferred reads of this checker around the element. A nested probe has its own checker.
An earlier deferred read cannot excuse a later element. Keep ordinary faults and missing names at their original positions.
An index still needs a valid type. A value read checks its bounds.
Do not fold a receiver after its check reports an error, even if the check produces a type.
A failed fold keeps its original diagnostic or wait.

An element of type `any` follows the same rule. It boxes the concrete result of the run after evaluation.
The type check cannot repeat the run to recover the payload type.

A `compiles` probe can check the type of a projection without settling the array. Probes cannot start a run to obtain a value.
The probe borrows lexical names. It checks its operand as an ordinary expression, even inside a constant initializer or a directive.
An outer array fold cannot supply the iteration values of a new array inside the probe.
Only a constant declaration inside the operand can request its own fold. A separate `is_constant` query checks constant evaluation.
Naming the projection in a second constant preserves this rule. Check its declared type and index in its own scope.
A typed name can become an aggregate alias when the checker first reads it. Read its type and value state from the target after evaluation, including during a probe.
The target remains the single owner of the storage. The probe restores the alias with the other declarations that it borrowed.
For a module constant, follow statically known `#if` arms to its computed array literal. Resolve the length and element type as for a direct literal.
The type does not require the yield expression or its conditions. If a branch choice or the type itself needs an unfinished run, the probe cannot resolve it.
Restore the annotations of the borrowed initializer with the declaration when the probe ends.
