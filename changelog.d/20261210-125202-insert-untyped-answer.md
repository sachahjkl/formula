type: Fixed

**An `#insert` no longer gives a false error on a typed constant**: the checker kept whether the last operator was an untyped integer constant by the index of its node only, so a node of an inserted expression with the same index could take that answer; `y: u8 = #insert("+B + 100")` with `B :: u8(200)` then stopped with "this constant does not fit in the target integer type" when the index matched one of the enclosing procedure.
