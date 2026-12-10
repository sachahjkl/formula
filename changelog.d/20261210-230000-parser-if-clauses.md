type: Changed

**`std:lang/parser` gives a chain of `else if` as a list**: a `Stmt_If` holds its first condition, branch and initializer, then in `c` its `else if` clauses (`If_Clause` nodes, a list through `next`) with the statement of the last `else` at the end of that list, where each `else if` was a `Stmt_If` in the `c` of the one before it. A tool that walks the AST reads a chain of any length in a loop. `node_child_mask` and the `AST_CHILD_*` masks, which name the fields of a node that hold child nodes, move to `std:lang/parser`.
