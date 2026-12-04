type: Fixed

**Cyclic struct-array layout and enumerated array loop indices.** Fixed two compiler bugs uncovered while porting Modus modules: (1) records containing `[N]Inner` or `Inner` by value while `Inner` points back to `^Outer` now defer resolving pointed-to records until the enclosing record finishes layout, preventing 0-byte element sizes; (2) `for value, key in enum_array` now yields `min(E) + slot` converted to `E` instead of 0-based slot indices for non-zero-based enums.
