# Inferred bracket literals

A bracket literal without a destination has one fixed array slot for each
element. The checker uses the element expressions to choose one type.
Concrete element types must agree. Untyped values take that type when they
fit it. With only untyped scalar values, use their normal default type.
An untyped integer and an untyped float share the float default.

An implicit selector, an untyped record literal, `nil` or `---` cannot
choose an element type alone. Check those values once the element type is
known. An empty literal also needs a destination.

A nested bracket literal infers its own fixed array type. For example,
`[[1, 2], [3, 4]]` is a `[2][2]int`. A nested literal without an element
type waits for a sibling that supplies one. For example, `[[.Red], [Color.Blue]]`
infers `[2][1]Color`. Sibling arrays that infer a type independently must
still agree. The destination checks the length of each deferred array.
Inference neither pads rows nor broadcasts scalars into them. An explicit
array or slice destination supplies the type for the whole literal and
each nested element.

Fixed polymorphic arguments, variadic elements and named variadic slices
use the same rule, including for `#expand`. If a bracket literal cannot
infer a type, a later argument can supply a missing binding through its
parameter pattern. If no argument supplies the type, the call fails.

A bracket literal after a bare `for` supplies a collection. In a three-part
`for`, check the condition after inference. This gives `for; [3];` the
same error as a condition that names a `[1]int` variable. Neither form
provides a storage type for the literal.

Use the compound literal checker's existing walk for inference. Distinguish
the absence of type evidence from a check failure. Propagate this result
through nested literals without scanning each subtree again. Revisit deferred
elements only after the checker has a destination type. Constants, `#run`,
and runtime lowering then use the same fixed array type.

An ordered operand inspection visits type-bearing elements in source order.
Keep the array's accumulated type evidence while a probe asks for a key or a
condition. Retry only the element that needs that input. Each probe restores
its annotations before the caller supplies the input in the same scope.
Values that need the inferred destination do not supply type evidence.

An array can resume at a single element only in its original scope. A key
inside a block needs the declarations that precede it. Replay the block
before resuming its array. A temporary type number cannot identify an
element type after the checker restores the type table.

The syntax index for a probe comes from the annotations it saves. Use the
same membership test for ordered inputs and for source references. An
internal type inquiry cannot publish a source reference.
