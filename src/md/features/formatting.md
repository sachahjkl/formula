# Visual groups in source

Align the equals sign of adjacent assignments at the same indentation.
Include declarations, compound assignments and record initializers. A blank
line, standalone comment or unrelated statement ends a group. Do not treat
comparisons, named arguments or operators inside literals as assignments.

Align field types in a struct. Split a group if alignment adds more than
eight spaces. Keep the author's line breaks and argument groups in calls.

Separate a type name from its opening brace in declarations and literals.
Keep punctuation forms such as `.{...}` intact.

Separate procedures and the statements around a loop with a blank line.
Keep comments and attributes with their subject. Do not pad block edges.
An array comprehension is an expression, not a loop statement.

Formatting must preserve tokens, comments and literal contents. A second
pass must produce identical bytes. Bulk formatting excludes generated and
vendored files and must not rewrite unrelated work.

Share the source tokens between spacing and statement grouping. Reuse
positions from rendering to align fields and assignments. Verify changed
output independently. Identical bytes need no second lexical check.

Parallelize across files. Each worker owns its scratch memory. Bound the
number of outstanding results and publish them in traversal order. Keep
one file on the calling thread. Never race writes to repeated paths.
