type: Fixed

**Resolved all four known diagnostic faults.** Errors inside `#code` blocks now report their exact line and column in the enclosing source file; errors in `#insert` string text report at the `#insert` directive; polymorphic interface mismatches now name the missing field, mismatched field type, or failed `where` clause; and failed inner workspaces now forward their diagnostics to the outer build when `#run` stops.
