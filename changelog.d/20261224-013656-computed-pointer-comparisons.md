type: Fixed

**Pointer comparisons in arrays.** Array literals and computed arrays now compare procedure targets and storage addresses consistently. Each computed element uses its own bindings and evaluates the left operand before the right operand.
