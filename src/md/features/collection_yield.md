# Collection yield

`int.[for row, index in rows yield row.x + index]` takes its result length from the fixed array type of `rows`. The element type remains explicit. The optional second binding is the zero-based index of an ordinary array.

Evaluate the collection once before the result loop, even when its length is zero. Use the storage of an lvalue and materialize an rvalue once, as in an ordinary collection loop. Bind each element by value when the loop reaches it. A write through an alias can change an element that the loop has not reached. The collection expression uses the outer scope.

For self-assignment, the ordinary assignment path holds the result in a temporary. It writes the destination after the loop so the result does not replace source elements during iteration.

The same rule applies when different pointers name the same array. The body can observe its own writes to that array, including through references stored in copied elements. It cannot observe a partial result. A write to the index binding changes neither the destination slot nor the next iteration.

Use the existing computed array loop and constant evaluator. The static result type needs the collection type, not its contents. A constant result still requires constant evaluation of the collection and the body.

Keep the constant-bound range form. Reject collections with runtime length, enumerated or structure-of-arrays storage, and reference bindings.
Check the result size as for any fixed array. The constant folder uses the checked length and the caller's storage.
The source and result have separate layouts. An element count alone cannot predict their storage cost.
