# Visual groups in source

An identifier can contain a backslash and one or more ASCII spaces between
identifier bytes. Each break must stay on one line. Reject split keywords.
The name excludes every break. Keep one token over the entire spelling:
diagnostics, selection, highlighting and replacement use that range.
FMDB stores the original spelling and derives the same name on replay.

Align common underscore suffixes in consecutive declarations. When a
one-column gap cannot hold a break, move the suffix column two places
to the right. Keep explicit breaks and leave other words alone. Compare
identifier names when verifying the output.

Align the equals sign of adjacent assignments at the same indentation.
Include declarations, compound assignments and record initializers. A blank
line, standalone comment or unrelated statement ends a group. Do not treat
comparisons, named arguments or operators inside literals as assignments.

Align field types in a struct. Split a group if alignment adds more than
eight spaces. Check this limit again after aligning suffixes. An explicit
break can widen one name without forcing its neighbors to use the same gap.
Keep the author's line breaks and argument groups in calls.

Use the parsed operator forms to decide spacing. Keep one space after
`operator`, join the tokens in `[]`, `[]=` and `*[]`, and join an explicit
operator to its opening parenthesis. Keep any comment or line break
between those tokens. Use the same rule for a reference in `#poke_name`.
Keep the comma in a one-argument explicit call: it distinguishes the call
from an infix expression on a value named `operator`. Use ordinary spacing
for that value and exclude operator names from assignment alignment.

Separate a type name from its opening brace in declarations and literals.
Separate a procedure body from the no-return marker `!` as well.
Keep punctuation forms such as `.{...}` intact.

Separate procedures and the statements around a loop with a blank line.
Keep comments and attributes with their subject. Do not pad block edges.
The test runner attaches caret lines and expected notes to the preceding diagnostic.
Use the same comment rules when grouping statements. Insert the blank line after the last continuation.
An ordinary comment after the diagnostic still belongs to the next statement.
A caret or explicit column tests byte positions. Copy the source line and
its caret lines verbatim, including tabs and line endings. For a relative
line number, keep the interval through the target intact so the distance
cannot change. Use the runner's annotation parser on existing comment gaps.
Use the original bytes for lexing, comment grouping and annotation positions.
Only LF ends a source line or a line comment. A bare CR counts as one byte
in a column. Outside protected lines, treat CR as horizontal whitespace
around tokens and comments. Keep a bare CR inside a comment body.
If trailing whitespace is kept, do not absorb a bare CR into the line ending.
Protect each affected line through its LF or the end of the file.
Keep spacing at group boundaries and alignment outside protected lines.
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

A standalone line comment `// fmt:skip` protects the next physical line.
`// fmt:off` and `// fmt:on` delimit a protected region. Preserve the
protected bytes including whitespace and original line endings, even
inside a call. Continue tracking the surrounding syntax across the region.
Ignore lookalikes in raw strings, quoted strings, and block comments.
Reject unmatched markers without writing the file. Keep the common
case without directives on the normal formatting path.

## EditorConfig

Keep the parser and section matcher in `std:devenv/editorconfig`. Both work on
memory so editors can inspect unsaved files. Only the resolver reads the disk.
Use `std:text/glob` for path patterns and the standard path operations.
Keep Formula defaults and diagnostic IDs out of the library.

Resolve EditorConfig properties for each source path before dispatch.
Read each directory once per run. Pass values to workers, not mutable configuration.
All modes use the same settings. A nearer file or later matching section overrides
individual properties. Stop at `root = true`. An unset property uses the formatter default.

Distinguish an empty result from a failed lookup. A missing file allows the search to continue.
An unreadable file, a failed allocation or an exhausted pattern budget leaves the result unknown.
Report the failure before formatting that file. A partial set can change its indentation or line endings.
Cache only complete directory entries. A retry must be able to read an entry that failed.
Keep the limits on pattern size and brace expansion explicit. The matcher cannot prove a negative
result by examining a prefix of the alternatives.

Set `formula_align_identifier_suffixes = false` to prevent automatic
identifier breaks. Keep explicit breaks and measure their written widths
when aligning assignments and field types. Keep all other formatting rules.
Enable suffix alignment by default, including after `true` or `unset`.

Keep tabs, LF, trimmed line ends and a final newline by default. Use spaces
for alignment after indentation. A tab advances to the next tab stop.
Keep manual call breaks. Do not wrap lines to a configured width.
Protected lines and literal contents take precedence over whitespace settings.
Use the native bootstrap toolchain without a system EditorConfig library.

Consumers pin the formatter independently from their compiler. The
composite action builds its own revision from the bootstrap sources.
This keeps style checks consistent across projects with different language
versions. Formula checks its own build and includes the first-party
`library/vendor` module explicitly.
