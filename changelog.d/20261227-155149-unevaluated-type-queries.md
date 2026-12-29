type: Fixed

**Unevaluated type queries**: `typeid_of`, `size_of`, `align_of` and `offset_of` check their value operands without executing them, including in module constants.
