# Simplifying checked source

Obsolete syntax needs a token pass because the parser no longer accepts it.
Current syntax needs the opposite: the spelling alone cannot distinguish
an array argument from a slice, a named argument from a field, or an exact
array overload from a slice overload. Keep this pass opt-in as
`formula migrate --rule simplify`. Its inputs are buildable module roots.
Check the selected target, collections and configuration, not inactive branches.

Use the checked program to identify candidates. Keep the original token gaps.
Skip rewrites that can change the selected procedure, an explicit width,
the length of a padded array, a field's meaning, or the order of effects.
For `typeid_of(type_of(value))`, require the outer builtin and a checked type query.
The inner query can have type syntax or call syntax. A user procedure with that name must remain a call.
Remove the inner wrapper without changing any comment. If both calls have a trailing comma, keep the outer comma.
Keep line breaks and the bytes outside the edit.
Skip an edit if a source location can change on an affected line, including after the edit.
Use checked call targets to account for caller-dependent defaults and expansions.
Inspect directive tokens in omitted defaults. A string or comment that names a directive does not observe the caller.
Skip an edit that can change the source text captured by an enclosing expansion or code quotation.
An ordinary loop can become a computed array only when it initializes a
fresh result exactly once per index without reading that result.

Restrict edits to original files selected by the source walk under each root.
Use source overrides to check the proposed changes together before writing.
Only write a stable result. A second invocation must find no edits.
Do not run the formatter: unrelated whitespace belongs to the author.
