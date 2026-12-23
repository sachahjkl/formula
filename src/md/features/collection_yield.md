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

If a dependency suspends a computed array, keep the completed elements and the completed runs of the current element. Restore the syntax annotations when the folder leaves the element. On retry, restore its saved run values for that element only. A run in a named constant still belongs to that declaration.

The reader evaluates a projection index in its own scope. If it selects an element of a named module constant, evaluate the selected initializer without the reader's computed, generic, or local bindings.
If the named constant is itself a projection, its own indices belong to its declaration scope.
A resumed reader can use that completed answer under any binding: the cache identifies the selected initializer, not the index expression. A probe does not publish an answer.

An element of type `any` follows the same rule. It boxes the concrete result of the run after evaluation.
The type check cannot repeat the run to recover the payload type.

A `compiles` probe can check the type of a projection without settling the array. Probes cannot start a run to obtain a value.
Naming the projection in a second constant preserves this rule. Check its declared type and index in its own scope.
A typed name can become an aggregate alias when the checker first reads it. Read its type and value state from the target after evaluation, including during a probe.
The target remains the single owner of the storage. The probe restores the alias with the other declarations that it borrowed.
For a module constant, follow statically known `#if` arms to its computed array literal. Resolve the length and element type as for a direct literal.
The type does not require the yield expression or its conditions. If a branch choice or the type itself needs an unfinished run, the probe cannot resolve it.
Restore the annotations of the borrowed initializer with the declaration when the probe ends.
