# Composition without hidden allocation

## Values and iteration

- Contextual arrays: the destination supplies the element type and any required length.
  Without a destination, [infer the element type](inferred_literals.md) or specify it with `Point.[...]`.
- Scalar fill evaluates the source once before writing any element, even for an empty array.
  Nested arrays reuse that value at every leaf. Reading the scalar from the destination uses its original value.
  A result projected from a tuple is still one scalar. Load it in its own type before filling the target.
  Copying the target width from that result also copies the next field, or reads past the tuple.
  Tuple expansion into arguments and assignment use the same conversion rules as separate values.
  In `a, b: T = pair()`, the annotation applies to each binding. Check each result against `T` before lowering.
  Preserve the tuple's own layout until the last projection, including the fields that a discard skips.
  A projected field has no expression node of its own. Its address in the captured tuple can back an `any` value.
  Use the concrete type of that field for its type ID. Never reuse one coercion record for two fields of different types.
  Pack a union with its own tag. Adapt a returned procedure as a dynamic callback because its identity is a runtime value.
  An `Atomic(T)` in a private result buffer holds a snapshot. A new binding can take that value directly.
  Assignment to an existing `Atomic(T)` requires a sequentially consistent store, even in a list of targets.
  Stage each source before the first store. This also preserves both old values when two atomics exchange places.
- Element-wise arithmetic captures the left array before evaluating the right operand.
  Compound assignment selects the destination first and reads its elements after the right operand finishes.
  Rewriting one form as the other can change the result when a call writes through an alias.
- Computed arrays take their length from constant bounds or a [fixed array](collection_yield.md).
  Evaluate the body once per element, in order. Runtime values do not change the result type.
- Decomposition: `x, y, ..rest := point` evaluates its source once.
  Bind fixed array elements in storage order, including gaps between enumeration keys.
  The tail is a separate zero-based fixed array. Copies of pointers and slices still share their referents.
  An ignored binding consumes its slot. Discarding a value or the tail still evaluates the entire source. Reject excess bindings.
  Decomposition declares new bindings. Ordinary assignment still needs one result per destination.
  Preserve the existing rules for multiple procedure results.
- Simultaneous iteration reuses the named zip loop, including its shortest
  length rule. For implicit zip loops, `it.0` and `it.1` identify the
  elements. Share one index. Keep explicit names for mutable references.
  Keep the full list of bindings and inputs. A trailing index has no input.
  Parse the numeric selector as a decimal position and check it against the number of inputs before adding it to the first local.
  Neither the number of names nor the selector width can truncate the loop. Check the counts before allocating the locals.
  Zip loops run forward. Reject `#reverse` during checking, before lowering.
  For reverse traversal, use a reverse range over the shorter length and
  index both inputs. This makes the paired range explicit.
- Column views: `players[:].health` retains the source lifetime and stride.
  Indexing aliases the field. Never pass a strided view as a contiguous slice.
  A zip loop keeps the stride and starting row of each column separately.
  The shared index belongs to the paired range, even when the row types differ.
- Bulk assignment: `dst[:] = a[:] * scale + b[:]` evaluates operands once.
  Require equal lengths before writing. Read-only inputs can overlap each other.
  Each input that overlaps the destination must cover exactly the same range.
  Read every occurrence of the old element before storing its replacement.
  Reject partial overlap with the destination before writing to avoid a hidden temporary.
  Keep the resulting loop visible to the vectorizer.

## Compile-time code

- Use exhaustive switch expressions and existing payload patterns for
  tagged unions. Missing variants must fail when the union grows.
- Filter and reorder descriptors in an ordinary procedure. Specialize
  `#for field in #run saved_fields(Player)` by owner and index.
- A known collection length stays wide until the checker verifies the iteration count.
  Each iteration needs a distinct copy of the body. Reserve node zero and the enclosing block.
  The high bit of a node index marks diagnostic locations. Check both the product and the extra nodes
  against that representation before allocating. Publish a copy only when its syntax and side tables are ready.
  Replay uses the same bounds. An unknown length, an oversized expansion and exhausted storage are separate errors.
  Templates and unrolled loops inherit the same source location and receive fresh semantic tables.
  The enclosing block links the copies in iteration order. Read its links directly and stop after a storage failure.
  Count and copy with the same preorder walk. Visit shared syntax once per incoming edge so each binding has independent annotations.
  Follow child lists in field order, then visit the attribute record alone, then the next sibling.
  Keep pending edges in caller storage and reclaim them after each walk. Operator depth must not consume machine stack.
  Include the reserved node in template bounds. Publish the end index only after the entire copy fits.
- `#assert(!compiles(expr))` checks a construct without executing it.
  Neither suppressed diagnostics nor tentative bindings can escape.
  Do not convert an internal compiler failure into a negative answer.
- Derive code with typed `#code` and `#insert`. Preserve the source of
  inserted expressions and the lexical scope of the insertion site.
  A generator returns the identity of a quoted node. The interpreter checks
  the file and node before recovering its source range. No address of the
  host program enters the IR. Use descriptors instead of formatting text.

## Effects and quantities

- `#no_alloc` forbids allocation through the transitive call graph,
  including recursion. Unknown indirect calls need a proven contract.
  Reuse effect propagation. A procedure name cannot prove an effect.
- In `12 * metre / second`, multiply and divide by adding and subtracting
  dimension exponents. Require equal dimensions for addition. Prefer
  generic library types with scalar storage and no runtime unit tags.
- Keep the seven SI bases in the order length, mass, time, electric current,
  temperature, amount of substance and luminous intensity. Each base has
  magnitude one. A numeric check alone cannot detect swapped bases.
  Check the intermediate types before cancellation and use exact binary
  fractions to distinguish arithmetic errors from rounding.
