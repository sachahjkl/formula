type: Fixed

**Bit set membership member types**: `in` and `not_in` now reject a member whose type is not the element type of the set, as a set literal does, instead of accepting booleans, other integer widths or `nil`, or stopping with an internal error for strings, slices and records.
