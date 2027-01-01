# Diagnostics

A diagnostic helps the author fix the program: it says where, what, and when it can, what was meant.

An assertion that reads a failed declaration has no value to test. Keep the dependency failure from the operand check,
even when the name occurs inside a comparison, index or call. A pending check must wait for its input.
An independent false condition, including a short-circuit result, still gets E6058. So does a runtime condition
that cannot supply a compile-time value.

An expression can retain a recovery type after a range error. A failed value argument cannot supply a specialization key.
After free operator selection, primitive arithmetic needs a type from each operand.
If an operand has no type or its deferred conversion fails, the operation has no result type.
Keep checking independent operands, even if they report the same error. A waiting initializer retains its operand order.

## Stable error IDs

A mandatory diagnostic identifies a failed language constraint, independent of its text,
the offending name and its location. Assign the ID at the reporting site. Related forms
of one error share an ID. Never derive it from a message, line number or table index.
Keep IDs after a wording change. Never reuse a retired ID.
E6180 identifies a calling convention for another architecture. E6196 identifies a layout the Darwin arm64 selector cannot emit.
Report either error at the call or procedure body. Inspecting a foreign signature requires no register assignment.
E7103 identifies a native stack switch in the interpreter. It cannot resume another stack.
E7104 identifies a static alignment that the Darwin arm64 image slide cannot preserve.
E7105 identifies an explicit object export whose link name an emitted import takes. It points to the export declaration.
E7106 identifies an absolute pointer in a Darwin arm64 object that violates the chain alignment or crosses a known page boundary.
Report the section offset and the alignment or page size from the Mach-O writer. There is no source span for that offset.
If the writer also reports an explicit export collision, keep E7105.
E7077 describes a host read. Its guidance about host access cannot fix a stack switch.
Type queries use E4135 for the same argument count error in a type, a directive or an expression.
This retires E6011 and E6014. E6012 and E6013 still distinguish an invalid index type from an invalid position.
Atomic intrinsics and methods use the assignment constraint for each value operand.
Retire E4168 with the separate method check. E8001 points to the incompatible operand and gives the expected type.
If several `#as` paths match, E6270 still identifies the ambiguous conversion.

Use an ASCII letter prefix and at least four decimal digits. The suffix is text,
not an integer. It can grow past 9999. Only the exact prefixes E (mandatory errors)
and A (built-in analysis) belong to Formula. A project picks its own prefix.
Reject duplicate IDs in the active registry without regard to ASCII case.
Severity changes the label before the brackets, never the ID inside them.

Use the existing diagnostic code field throughout the compiler, including workspace
forwarding, JSON and LPF. Only analyzer rules enter severity selection. An error ID
does not make a help note an edit. The CLI and site read the same catalogue.
Each entry names the constraint and gives a corrective action.
Infer each group size from its entries. A separate count can leave empty records after a diagnostic is retired.
Check the compiled groups against the reporting sites so an empty record cannot reach the CLI or the site.

Use the spelling from the source language. A declaration condition is a `#if`.
When no more declarations can arrive, report each missing name at its use in the condition.
Keep independent operand errors. Use E6065 only if no operand explains why the condition is unavailable.
For `#foreign`, name the missing library alias at its block and the invalid path constant at its list entry.
An unresolved binding gives no information about the Windows version that exports a procedure.
Explain how to resolve the binding separately from the runtime check for a weak import.

In a type switch, keep the binding token for name lookup. A missing case belongs to the whole switch.
Point E5208 at `switch`, even when `&` precedes the binding. Point E5060 at the subject after `in`.
Use the keyword as the start of the expression span. Token positions are the same in text and captured syntax.
If a switch lacks a required case or default, still report E5051 for a reachable return of a local capture.
The coverage error gives no additional case a path to its body.

If a procedure body fails its check, keep the error at the declaration.
Its `#run` callers depend on that check. A second error at each call hides the cause.
Retire `E7066` with the redundant call-site diagnostic.
Retire `E5061` and `E5203` with the fixed tables for threaded switches and pattern bindings.
Retire `E3322`, `E5055` and `E5072` with the fixed tables for zip loops and reflection bindings.

## Type names

The checker owns the spelling of a resolved type. Diagnostics, `compiler.type_name`, descriptors and tools use the same writer.
Separate writers let a relative pointer or slice appear as `any` while the documentation showed its offset width.
Keep the declared name when present. Walk unnamed constructors iteratively so a long chain consumes no additional native frames.
Preserve the relative offset width, element type and pointer qualifiers. A closure keeps its `[..]` marker.

Diagnostics usually need a compact procedure name. Tools expand two levels of signatures for navigation.
Each nested signature can repeat its parent types. Abbreviate deeper signatures without shortening the surrounding type.

## The form

```
src/net/resolve.fm:42:17: error[E6008]: adresses is not declared
   │
40 │ resolve :: proc(host: string) -> (Address, Error) {
41 │     addresses := lookup_hosts(host)
42 │     return first(adresses), .None
   │                  ^~~~~~~~ not declared in this scope
   │
    help: did you mean addresses?  (declared at line 41)
```

This is the form of scene 5 of [recordings.md](recordings.md), which is its acceptance spec. The frame and its colors are the widget of [terminal.md](terminal.md). Today the compiler writes the head, the line of the place with `|` as its gutter, and the notes; the rest comes with the terminal reporter ([command_line.md](command_line.md), step 4).

- **The head** is `path:line:column: error[E6008]: message` (or `warning[A0001]:`), on one line, so editors and `grep` read it. A test names each head and each note that it expects in annotations on the line of the error (`// expected-error:`, `// expected-note:`, [../infrastructure/tests_as_code.md](../infrastructure/tests_as_code.md)).
- **The head names its subject**: its name, its value or its type, between backticks: `` `total_cont` is not declared ``, `` `300` does not fit in `u8` ``, ``the switch on `Color` does not handle each value``. A token is a subject too, between backticks and not apostrophes: ``expected `)` after arguments``. The head then reads alone, in JSON, in the list of problems of an editor, in a log of one line and in the language provider, which shows the head only. The caret and the line of code add the place; they never replace the subject. Decided on 2026-12-10 by the owner, who read `this name is not declared` and asked which name. A message builds its text only when a reader sees the error (`program_error_shown`, `src/checker/error_subjects.fm`), so a check that fails in an attempt costs no text. A fault of `#run` keeps the parts of its message instead (`Ct_Eval.error_parts`, `ct_fail_message`): a name as a slice of the source, a type, a value, or the kind of a node, which costs a copy and no text when an attempt clears the fault; `ct_error_report` writes it with the same words as the checker: ``the index `5` is outside a length of `3` ``, ``a pointer of the type `^Node` is nil``, `` `#run` does not evaluate a type assertion``. `formulatool check` refuses a message of `src/` and `library/lang/` that starts with `this ` and holds no backtick (`message_subject_check`). A construct with no name keeps `this` only next to its line of code, as the report of an internal error does for `this literal`.
- **The lines of the source** follow, with their numbers and a gutter `│`: the line of the place and the lines around it that the span and the labels need, with a caret under the first byte and `~` under the rest of the token, and the label of the span after it. A tab of the source stays a tab under it, and the bytes that continue a UTF-8 character take no column, so the caret stands under its byte in any editor width of a tab.
- **Notes** come after, indented by four spaces: `help:` proposes a change, `note:` gives a fact (the fields of a record, the range of a type), `expected:` the type that the place wants. A proposed name says where it is declared: `(declared at line 41)`, or `(declared at src/net/address.fm:12)` in another file.
- **A message says what is wrong; what to do is a `help:` note.** Decided on 2026-12-10 by the owner for the two messages on the tags of a file name, which ended with a hint after `;` (`...; write an OR in a #+build line`); the four older messages of that form follow the rule. The hint is now a `help:` line, so a reader finds each proposed change at one place, and JSON gives it as a suggestion.
- **Notes are data** (decided on 2026-12-10): `trace.Diagnostic.notes` holds each `trace.Note`: its kind (`help`, `note`, `expected`), its message, the text that replaces the span when a `help:` proposes a name, and the place of the declaration that it names. Each sink writes them its own way. Refused: notes as lines of text after the message, as the compiler of C wrote them, because JSON and the language provider would have to parse them back.
- **The checker adds a note to the error that it just recorded** (`program_note`). It computes a costly note, as the closest name, only when `program_notes_wanted` says that this error is recorded: a speculative check, a parallel check that checks again in series, and the language provider record no note. So a program with no error pays nothing.
- **Plain text and JSON write a name between backticks**; a terminal shows it in bold with no backticks (scene 5 of [recordings.md](recordings.md)), and with no style it keeps the backticks, the only mark that plain text has. A test names a message as plain text writes it: ``did you mean `addresses`?``. This is the form of the compiler of C and of the report of an internal error. The command line writes its own errors from parts with no backticks in plain text ([command_line.md](command_line.md), "The output"): an error of an option never holds code.
- **JSON gives each kind of note as an array** (scene 9): ``"help":[{"message":"did you mean `addresses`?","replace":"addresses","declared":{"line":41}}]``, then `"note"` and `"expected"` with their messages. `replace` and `declared` come only when the note has them; `declared` names its `file` only in another file.
- **The language provider shows each note in the detail of its diagnostic**, one on each line as plain text writes it, with no indent: it reads the diagnostics from the trace ([../infrastructure/trace.md](../infrastructure/trace.md), "Step 3 as built").
- **One fault gives one error.** A declaration whose value or type fails declares its names with the invalid type (`body_declare_failed_names`), and a use of a name of the invalid type gives no error of its own, so a use is never a second error, `undeclared identifier`. If neither the declaration nor a dependency reports an error, the failed declaration binds no name. Before 2026-12-09 each use of such a name gave a second error. A module constant whose evaluation gave an error is evaluated once and keeps the invalid type, so a second pass of the check gives no copy of the error (before 2026-12-10, `N : int : 1 / 0` gave two; before 2026-12-11 only an error of its type did so, and `MISSING :: #load("no_such_file")` gave its error at each read, four times under an `#assert`); a constant whose evaluation met a cycle is evaluated again, so that each constant of the cycle gets its own error. A division of constants by zero is one error with one text, `a division of constants by zero`, at the whole division, in a body, a module constant and a local constant: the check of a body gives the division the invalid type, so the check of the value for its type does not evaluate it again (before 2026-12-11 `return 1 / 0` gave a second error, `division of constants by zero`, and a local constant gave `division by zero in #run`; `tests/error_division_zero.fm`, `tests/error_division_zero_constants.fm`).
- **A type dimension can be unavailable.** A pending dependency or a wait defers its validation. If evaluation finds a cycle, leave the diagnostic to its declarations, including on later reads.
  Apply this rule to array lengths, SIMD lane counts, bit set bounds, bit field widths, alignment and procedure parameter indices.
  Read bounds in source order. If a bit field width is unavailable, do not publish its layout with a recovery width.
  An invalid dimension still gives its own error when no dependency blocks the check.
  Fold each dimension once and validate its full value before taking the low word. Use the same parameter index validation in type resolution and constant folding.

- **A local binding can depend on an error already reported.** Keep the name in its lexical scope with the invalid type.
  Checking the next use propagates the failure without a new diagnostic. Probes cannot use the binding as a valid value.
  Continue checking independent declarations. A name outside the binding's scope still follows ordinary lookup.
  Keep the failed state through a constant projection and each declaration that reads it.
  The rule against a procedure call in a constant initializer still applies when an omitted argument has a failed default.
- **Check a bit set's backing type before interning the set.** Resolve the domain first, then resolve the integer layout of the backing type. If either is unavailable, retry the construction.
  The full domain must fit. Use the resolved integer layout for the check and keep the original backing type in the set.
- **The span is the whole node**, on the line of its first token, and the column of the head is the start of the span: `small + large`, `plain(values, 1)`, `values[twice(1)] + flag`, not the operator or the `(`. A selector keeps its name: its errors are about the field. A name, a statement and a type keep their token, which is their first one.
- **A value of a compound literal that its place does not take names the field or the element, and both types**: `` the value of the field `y` has the type `u8`, not `f32` `` (by name or by position), `` the element `2` has the type `u8`, not `u32` `` (an array, a slice, a vector; the index of a keyed element is its key), at the value. Before 2026-12-11 the three errors named no subject: `incompatible type in struct field initializer`, `incompatible type in struct initializer`, `incompatible type in array, simd, or slice element` (`tests/error_literal_value_types.fm`).
- **The span of a node is computed when an error asks it** (`node_span`, built on 2026-12-10 in night mode): the first and the last token of the nodes under it, then the closing brackets that its tokens leave open (the `)` of a call, the `]` of an index, the `}` of a literal). A node on more than one line ends at its last token on its first line. An error names a node as its place with `error_place_node(node)`, which each procedure of an error takes where it takes a token; only `program_error` reads it, and only for an error that a reader gets. The errors of operators, comparisons, calls and intrinsics, indexes, slices, literals, conversions, `or_*`, type assertions, directives and `#insert`, and the values of arguments, assignments and returns, name their node.
- Refused: **a span in each node, from the parser.** The parser can record one (`formula report` asks it), and recording it always cost 27.5 M instructions on `check src/driver` (+1.56 %) for a span that only an error reads. The compiler of C kept the last token of each node (`node_ends`).

An operator has a private symbol name that distinguishes overloads. A
diagnostic needs the spelling in the program, including all brackets of
`[]`, `[]=` and `*[]`. Use the selected declaration for a contract note
and its location. A numeric suffix in a generated name cannot tell the
reader which call to change. In `#poke_name`, name the rejected operator
or the unexpected token after it.

Success, failure and a pending dependency belong to a parameter's signature field.
Two signatures can interpret the same default expression with different bindings.
Both declaration checking and omitted arguments in calls reuse the failure.
A speculative check does not publish a failure. A new signature checks its own fields.
When `#run` reaches a body whose error is already recorded, keep the body error
and omit the fallback diagnostic for an unavailable result.
An independent check can finish before its caller waits. Keep its errors with
its result. Rolling back the caller must not erase the only report of that failure.
When a declaration reads an invalid binding, propagate the failure to its own
names. A later use can then find each intermediate name. A missing binding still
reports its own error. A pending declaration has no published failure.
This includes local type aliases. A rejected procedure signature or array bound leaves
the alias in scope as a failed binding. Neither a type position nor a value use of
that alias can fall through to an outer declaration or report a missing name.

## Internal errors

The first failed stage owns the diagnostic. An IR storage failure during legalization cannot imply that the target lacks a legalization.
Report the stage even when it produced no operation. Keep its elapsed time in the profile.
Only a completed optimization can explain its result or check a vectorization assertion.
If any procedure fails, the command must keep the previous IR file intact. A successful write proves nothing about the completeness of the dump.
Use E7057 for exhausted IR storage. The test runner must distinguish it from a compiler bug, as the build and IR commands do.
Use E7097 when a native stack frame exceeds the signed range of its offsets. Static slots use the image limit E7094.
Use E7098 when CodeView cannot encode a source line or record. Name the value that does not fit.
Use E3008 when the source end cannot fit a token offset. Use E3224 for a token outside the signed coordinates of `Source_Place`.
Report the path without quoting the source line. That line can contain more than two billion bytes.
An assembly error belongs to the constraint or instruction that cannot be encoded. Distinguish an exhausted register set
from an invalid register name and from an allocation failure. A larger arena helps only with the allocation failure.
Use E7099 for an export that cannot use the Modus word calling convention. Name the export and the reason.
Use E7100 if a procedure group constraint tries to change an existing workspace. The constraint cannot undo such a change.
Suppress only the failures of a speculative match. Keep every diagnostic emitted by a constraint that the caller actually evaluates.
Restore the speculative error count at each boundary. Count the errors with records in the enclosing check, including a nested decision.
If checking an argument has already failed, stop selection. A number inferred from that argument does not prove that its value is available.
This refusal belongs to the source program. Reserve E7044 for a writer failure after the compiler accepted the exports.
Only a complete type name, instruction or phase can contribute to a published dump. A failed line observer invalidates the associated text.
An inspection can keep a missing snapshot with a diagnostic. Do not compare it with a neighboring snapshot.
`test --write-ir` edits a source file. Reject an incomplete replacement before opening the destination.
Only Linux and Windows can publish an IR file. On a host without file operations, reject the path before creating a temporary file.
Keep file identity separate from publication. A compiler built for a host without files still checks cache policy and disables disk reuse.
Check the original path before normalization can hide a link followed by a parent component.
The loader recognizes both separators. A native output name follows the host rules.
Before dispatching any test in a folder, require each discovered name to be a single component in the loader's syntax.
A drive prefix can discard the folder during the join. A lock on that path then protects the wrong file.
Remove trailing separators from each parent before testing for a link. On Linux, `lstat("link/")` follows the link.
On Windows, check the directories below the volume. `GetFileAttributesW` cannot query the UNC share itself.
For a name relative to a drive, stage and reserve the replacement in that drive's current directory.
Count a rewrite failure in the test result even when every assertion passed.
For a source rewrite or `build --emit ir`, stage the complete file next to the destination.
If a write, sync or close fails, keep the old file. A rename replaces a directory entry, so another hard link keeps its contents.
Reserve an existing regular file without truncation. Hold the reservation through the rename and check the file identity again before replacing it.
On Windows, an open handle can prevent the rename even when it shares delete access.
Reserve the file index in the same folder before closing that handle. The system releases the reservation when the process exits.
Create the staged file with the original security descriptor. Verify its owner, group, DACL protection and ordered access entries before writing.
Two descriptors can store the same fields at different offsets. Their layout and unused capacity do not determine access.
An absent DACL, a null DACL and an empty DACL are distinct. Refuse any change of the access entries or their order.
Test both inherited and protected permissions on Windows. The parent can supply access entries when Windows creates the replacement.
If a source has changed since the test read it, refuse the rewrite. If the destination was absent, publish only under a free name.
An editor outside this protocol can still rename a file between the last check and replacement. Writers must have exclusive access.
Replacing an existing file must not grant access to new users. Preserve the owner, group and access control list.
On Linux, mode bits alone can turn a named user's access into access for the entire group.
Remove an inherited access list if the original had none. Refuse special mode bits on a replacement.
Check the staged file after removing an inherited list. A missing attribute and an unsupported operation must agree on both files.
The same mode bits can describe different access when the stage still has a named user.
An inode replacement also discards user metadata. Copy every `user.*` attribute as bytes, including empty values.
If enumeration or copying fails, preserve the original file. Never transfer executable capabilities or integrity signatures to different content.

Decided on 2026-12-10: `formula ir` printed "legalization refused" and "lowering refused at src/ir/lower_expr.fm:3528", which named no procedure, no operation, no machine, no place in the program and no next step.

Decided on 2026-12-10 by the owner: the next text, "the IR has no form for this construct (Expr_Call): a fault of formula", "note: in procedure fill" and "help: formula report fill.fm writes a reduced case to send", spoke the language of the compiler. An internal error follows the guidance of Microsoft for error messages: it says the problem, its cause and what the user can do, in the words of the user. The facts for the developers of formula go apart.

An internal error is a procedure that the IR path refuses: its lowering has no form for a construct, the legalization of the machine has no form for an operation, or the verifier of the allocation finds a fault (on arm64, [../infrastructure/backends.md](../infrastructure/backends.md), "Landing 3 as planned: the reach"). It is a bug in formula, not in the program, so it says so, and it says how to report it.

```
long_fill.fm:7:43: error: formula can't compile the call of `intrinsics.refuse_lowering` because of a bug in formula. Your code is not the cause.
  7 | 	return total + intrinsics.refuse_lowering()
    | 	                                         ^
    note: the call is in the procedure `fill`.
    help: to report the bug, run `formula report long_fill.fm`. It saves a small program that shows the bug. Attach that program to a new issue at https://github.com/sachahjkl/formula/issues.
    note: for formula developers: the lowering stopped at src/ir/lower_expr.fm:3522 (`Expr_Call`).

vectors.fm:7:47: error: formula can't compile the division of `#simd[4]i32` values for x86-64 processors (`--cpu baseline`) because of a bug in formula. Your code is not the cause.
  7 | 	return total + intrinsics.refuse_legalization()
    | 	                                             ^
    note: the division is in the procedure `scale`.
    help: to report the bug, run `formula report vectors.fm`. It saves a small program that shows the bug. Attach that program to a new issue at https://github.com/sachahjkl/formula/issues.
    note: for formula developers: the legalization stopped at src/backend/amd64/legalize.fm:41.
```

- **It has the form of a diagnostic**: the head `path:line:column: error: problem because of a bug in formula. Your code is not the cause.`, then the line of the source with a marker under the token of the place, then the notes. The place is the construct of a lowering, the operator of the operation of a legalization, or the declaration of the procedure when the refusal names neither.
- **The construct of a lowering is the one whose lowering refuses**, not the last one lowered: each refusal of a lowering that lowers a node passes it (`ir.lower_fail(lower, node)`). A helper that lowers no node of its own (a conversion of values, a load, a list that grows) passes none, and the refusal names the innermost construct that a lowering entered (`Lowerer.current_node`), which is the construct itself unless the helper runs after an operand. Decided on 2026-12-10: every refusal named `current_node`, so a lowering that lowered an operand, then refused, named the operand: the error of `store$T` named "the call of `size_of`" (`tests/internal_error_reports.fm`). Refused: saving `current_node` at the entry of each lowering and giving it back at each exit, which made the rule exact for helpers too but cost 9 instructions per lowered node, 0.12% of a build of `src/driver`; a refusal is rare, so its place costs nothing until it happens.
- **The problem is in the words of the user** (`trace.internal_error_problem`): `formula can't compile the call of intrinsics.refuse_lowering`, `the division of #simd[4]i32 values for x86-64 processors (--cpu baseline)`, `this literal` (a construct with no name, next to its line of code), `the procedure fill`, `the local buffer of the type T`. A construct is a noun (`call`, `operation`, `literal`, `loop`, `trace.construct_words`), not the kind of its node. A call that converts to the type that it names is a conversion, as `cast(T)x` is: `the conversion to Action` (`Internal_Error.conversion`, also a field of JSON); the note for the developers keeps the kind of its node, `Expr_Call`. The type of an operation is the type of its vectors as a program writes it.
- **The machine is the one that the user chose**: the processors of its level (`x86-64`, `x86-64-v3`), or WebAssembly, and the options that chose it (`--cpu baseline`, `--cpu native`, `--target freestanding-wasm64p32`, `backend.Machine.choice`). `--cpu native` names the level that it found: `x86-64-v3 processors (--cpu native)`. A machine with no legalization is a missing part, not a bug in what exists: `formula can't compile for arm64 processors yet. Your code is not the cause.`
- **The notes, in this order**: where the place is (`the call is in the procedure fill`; none when the place is the declaration of the procedure); how to report the bug, as help: the command of `formula report` with the flags of the compile ([command_line.md](command_line.md), step 5), what it saves, and the address where a user opens an issue (`trace.ISSUES_URL`); then the facts for the developers of formula: the part of the compiler that stopped, its line, and the kind of the node of a construct, or the fault of the verifier of the allocation with the values as `formula ir` names them (`the verifier of the allocation stopped at src/backend/allocation_verify.fm:254: v12 and v9 hold the general register 9 at one point`).
- **One record, three readers.** `trace.Internal_Error` holds the facts (the procedure, the place and its line of source, the construct, or the operation, the type of its vectors, the machine and its choice, the fault of the verifier, the line of the compiler, the command); `trace.internal_error_text` writes this text, the terminal draws the box of scene 10 of [recordings.md](recordings.md), and JSON writes the fields. `formula build`, `formula ir` and the IR patterns of `formula test` make the record with `codegen.refusal_record`, so each gives the same text; `formula ir` exits with 1, as a build does. The header of the case of `formula report` says the same problem.
- **A trap of the compiler is an internal error too.** A failed check of the compiler (an `assert`, a bound, a division, `unreachable()`) calls the handler of its context, `driver_assertion_failed`. The driver gives it to each context of the process with `#context_default assertion_failed` ([context.md](context.md)): the main thread, and each worker, whose trampoline pushes a fresh context (`push_context()`) before installing its allocators. A check where no context is in force, as in the procedures with no context of the library that the compiler calls (the slices of `std:strings.has_prefix` and `trim_prefix`), calls the same handler, the one of the default context ([context.md](context.md), "A check with no context"). The handler writes its report once for the process, then ends the process with the exit code 1, as an internal error of a build, so the check never traps:

```
error: formula can't finish the command because of a bug in formula. Your code is not the cause.
    help: to report the bug, open a new issue at https://github.com/sachahjkl/formula/issues. Give the command and the files that it reads.
    note: for formula developers: the compiler stopped at src/backend/state.fm:43 in checked_proc_code_offset: unemitted procedure target in codegen patch.
```

  `formulatool fuzz` classes it as an internal error and names the line of the compiler after `stopped at` ([../infrastructure/fuzzing.md](../infrastructure/fuzzing.md)). A second thread whose check fails while the first writes waits for the end of the process, for at most one second, then ends it with the same code. Decided on 2026-12-11 by the owner ("a compiler must never stop with an illegal instruction"): the driver gave the handler to the context of the main thread alone, with `push_context` in `driver_run`, and the handler returned, so the check trapped. A check that failed on the main thread printed `formula internal error (file:line in procedure): message`, then the process stopped on `SIGILL`. A check that failed on a worker printed nothing, as a fresh context had no handler: each file of `formula test` compiles on a worker, so the compiler of b2ed5c5 stopped on `tests/anonymous_procedure_names.fm` with "Illegal instruction" alone.
- Refused for a trap: the box of the terminal and the event of JSON. The check of the compiler failed, so the state of the sinks is unknown; the handler writes plain text on the standard error and allocates nothing. Refused: `formula report` in the help, which reduces a refusal of the code generator, not a trap. Refused: a handler of `SIGILL`, which loses which check failed ([context.md](context.md), "A check with no context"). Before 2026-12-11 a check with no context called no handler, so a fault of the compiler in such a helper stopped it on `SIGILL` with no report: in debug, and in release once the selector read the procedure of the source of a check; this paragraph then said, wrongly, that the entries of the threads were the only procedures of the compiler with no context.
- **`intrinsics.trap_lowering()` is the trap on purpose**: a call that the checker types as an `int` and whose lowering fails a check of the compiler, so a test reaches the report of a trap through the path of a real one: on the main thread (`formula build --threads 1`) and on a worker (each mode of `formula test --threads 2`), `tests/internal_error_reports.fm`. With an integer constant, `intrinsics.trap_lowering(index)` reads the element `index` of an empty array in a procedure of the compiler with no context (`trap_lowering_with_no_context`), as a fault in a helper of the library would, so the test reaches the report of a check with no context too. No program has a reason to write it. As for `intrinsics.refuse_lowering()` ([command_line.md](command_line.md)), refused: a hidden flag, and a trap that only a test build of the compiler makes.

## A failed check of a program

On Linux and Windows, a program with no handler of its own writes a failed check to the standard error, then traps ([context.md](context.md), "The handler of the system"):

```
failures.fm:34:16: error: index 5 is out of the bounds 0..<1
    note: the program stopped in the procedure `check`.
```

- **The head has the form of the head of a diagnostic**: `path:line:column: error: message`, so an editor and `grep` read it. The path is the name that the compiler gives the file: `failures.fm` as the command named it, `std:io/io.fm` for a file of the library.
- **The message is the message of the check**, as each handler gets it: `index 5 is out of the bounds 0..<1`, `slice bound 9 is out of the bounds 0..=1`, `division by zero`, `the quotient of INT_MIN / -1 does not fit`, `the union does not hold string` for `u.(T)`, `the union holds no value` for `m.?`, `unreachable code was reached`, the text of an `assert` or of a `panic`, and the messages of the checks that only debug keeps ([../infrastructure/one_ir.md](../infrastructure/one_ir.md), "The trap messages come from the IR"). An `assert` with no text gives ``the assertion `count == 0` failed``, with the text of its condition. An empty message is written `the message is empty`.
- **The note names the procedure of the source of the check**, also where the inliner moved the check into another procedure. A place with no procedure has no note.
- **No line of the source and no caret.** The handler reads no file: the program can run far from its sources, and a failed check is no time to open one.
- **No `help:`.** The reader is often a user of the program, who cannot change it; the author of the program needs the place and the message.
- **Plain text, with the backticks of plain text and no color.** The handler does not know whether the standard error is a terminal.

## Assigning a procedure value

An assignment can change a variable that holds a procedure. A procedure declaration has no writable storage.
Reject that target during checking, including in a list of targets. Use the resolved symbol, not the procedure type.
Fuzz seed 128876 removed `replace` and exposed a write that previously reached address lowering.

## Warnings

Each analysis rule has a stable ID independent of its text and source location.
The checker owns the rule catalog and the ordered diagnostic stream.
`formula check --list-rules` reads this catalog. Text shows the ID after the severity.
JSON and LPF carry the ID separately so tools never need to parse the message.
Syntax, type and safety errors are mandatory. `formula check --list-errors` lists them separately.

### Purpose

- **A warning names code that is legal and almost surely a fault**: a write that nothing reads, a variable that nothing reads, an import that nothing uses, code that never runs.
- **It does not block the work.** A program with a warning builds and runs, so a person can try a change before cleaning it.

### Decisions

- **A warning has the form of an error** with `warning[A0001]:` in its head, its frame and its notes. It does not stop the build, and the line that ends the command counts both: `✗ 1 error, 1 warning in src/net  ·  check stopped after 63 ms`.
- **The checker gives them**, after it checks a body, so `formula check`, each build and the language provider show the same warnings. They come in the order of the source, for any count of threads, as the errors do.
- **Each warning has a local fix that states the intent.** Remove the write, remove the variable, name it `_`, remove the import, remove the code.
- **Resolve policy at the source file.** The same EditorConfig reader serves the formatter and checker. `formula_diagnostic.A0001.severity` accepts `none`, `silent`, `suggestion`, `warning` and `error`. `unset` restores the rule default. The four correctness warnings default to warning. Syntax suggestions are opt-in. The policy cannot suppress compiler errors.
- **Keep project settings with the file.** [Frozen inputs](source_architecture.md#diagnostic-settings-in-a-captured-project) supply the settings observed by the text check. Apply the current rule defaults and command-line options in the same order as for text.
- **Require a complete policy.** An allocation refusal once reduced A0001 from error to warning and disabled an external rule. Stop the check or capture when resolution fails. Use the same ID grammar for severity keys in memory and on disk. A malformed key cannot select a rule.
- **Match once.** The commands layer registers typed AST analysis from the migration module. The checker supplies the checked file and enabled rules. Reuse migration decisions for field shorthand, value type IDs and inferred arrays. A suggestion carries the source span and replacement. Checking never edits files. Explicit migration must still work when a suggestion has error severity.
- **Preserve a discarded result only on request.** For a checked call statement in project source, E5087 can offer one blank target per result. Prefix the call without moving any source text. The CLI and language provider consume the same exact diagnostic edit. The CLI checks the edited program before it writes any files.
- **Do not derive an E5087 edit from a polymorphic instance.** Its call target and result count are facts about that instance. Agreement among checked instances gives no proof about other arguments. Keep the error and omit the edit.
- **`--warnings error` makes each warning fail the command.** It is for CI. It changes the exit code only, never the code that the compiler writes.
- **Code that the project owns gets warnings; code that it does not own gets none**, as Cargo caps the lints of a crate of a registry. The project owns the root and each collection that `--collection` or `#collection` names. It does not own `base:`, `std:` and `formula:`, nor a collection that a pin of `--pins` verifies ([modules.md](modules.md), `pins.lex`): the hash of the pin fixes that source, and its user does not change it. Checking the folder of such a collection as the root shows its warnings, as any root does. Decided on 2026-12-10 by the owner; modus builds each of its modules as a root with its collections and no pin, so it sees the warnings of its library. The code of `base:`, `std:` and `formula:` holds no warning: the step `warnings` of `formulatool test` fails on one (decided on 2026-12-10: `formulatool check` runs no compiler, and the landing runs it before the compiler is built). It checks each folder of `library/` as a root, which gets warnings as any root does, with `src/driver`, `tools/formulatool`, the examples and the benchmarks, in 27 s. So a user never sees a warning that they cannot fix.
- **Code that `#insert` writes, and each instance of a polymorphic procedure, get no warning in the first steps.** An `#if` on a type parameter can make a write dead in one instance and live in another, and the author of a generator cannot fix the code that it writes. A later step can report a warning that each instance has.
- **A test names each warning that it expects**: `// expected-warning: text` on the line, as `// expected-error:`. A warning that no annotation names fails the test file.
- **JSON and the language provider carry the severity**: `{"event":"diagnostic","severity":"warning",...}`, and the severity Warning of the protocol.

### How the compiler gives them

Decided on 2026-12-10, when steps 1 and 2 were built.

- **One pass after the check of the bodies** (`check_warnings`, `src/checker/warnings.fm`), at the end of `check_program`. It runs on one thread, over the bodies of the procedures in the order of their symbols, and reads the AST that the check annotated. So the order of the warnings is the same for any count of threads, and a body that a worker checked and the main thread checked again gives one warning. Refused: a warning from the check of a body. A worker checks a copy of the program, and a body that leaves its wave is checked again on the main thread. So each warning would need a list of each worker, which the join keeps or drops.
- **The check marks the bodies that a rule can warn about; the pass reads those only.** A rule whose fault the check meets marks the symbol of the body that it checks: `SYMBOL_MARK_STATEMENT_AFTER_END`, set by `body_mark_statement_after_end` at a `return`, `break`, `continue` or a call of `trap` or `panic` that a statement follows. The marks are bits of `Symbol_Info.marks`, one byte with `SYMBOL_MARK_WEAK_IMPORT`, so they add no space to the record. Separate fields once added eight bytes to each copy of a symbol (0.19 M instructions). A worker marks the symbol that it checks, which no other worker checks; a body that leaves its wave and keeps a mark only makes the pass read it. A mark also sets `Source_File.marked_bodies`, so with no mark in any file the pass reads no symbol. Refused: a walk of every statement of every body, the first form, which cost 6.9 M instructions on `check src/driver` (+0.40 %).
- **A variable that nothing reads: its binding carries the mark.** `body_add_variable` binds a variable with `Scope_Binding.unread`; a parameter, a binding of a pattern and a local of the compiler come from `body_add_local`, with none. The lookup of a name has the binding in hand, so a read costs a test of one byte (`body_lookup_local`, and the check of a name in an expression). The first read clears it, but not the lookup of the target of an assignment (`Body_Checker.assignment_target`, for a name on the left of `=` or `+=`); a write through a reference (`for &v in values { v = 0 }`) reads the reference. The pop of a scope records each variable that kept the mark (`.Unread` in `Local_Info.flags`, `Body_Checker.unread_variables`). At the end of a body that the check found with no error, `SYMBOL_MARK_UNREAD_VARIABLE` makes the pass read its locals. A lookup that only asks whether a name is a local counts as a read: it can hide a warning and never gives a wrong one. Refused: a mark in `Local_Info` at each lookup, which loaded the local each time (2.6 M instructions on `check src/driver`, where the byte of the binding costs 1.1 M); a walk of each body after the check, which reads each name again; and a mark only in the check of a name in an expression, which misses a name in a type, a capture or a constant.
- **An unused import: `lookup_import` marks each import that it resolves** (`Import_Binding.used`, an atomic store: workers resolve names at the same time). The pass reads the imports of the files of the user. For an import with no mark, it reads the tokens of the file, then the symbols of the imported module for an `@(init)` procedure.
- **The check does not read a branch that an `#if` skips**, so that branch reads no variable and no import. The check marks a body with such a branch (`SYMBOL_MARK_SKIPPED_BRANCH`), and the warning of a variable there needs a body whose tokens hold its name once. An import with no mark is used when a token of its file names it before a `.`. These rules read the text, not the names: a token that names another thing with the same name hides the warning.
- **The cost of the three rules**, measured on 2026-12-10 on `check src/driver` with `--threads 1`, against the same compiler with no rule and with the rules one at a time removed: +2.72 M instructions (+0.16 %). The code after `return` takes 0.21 M (the tests at each `return`, `break`, `continue` and call of `trap` or `panic`), an unused import 0.27 M (0.08 M in `lookup_import`, and the tokens of the four files whose import only a skipped `#if` reads), a variable that nothing reads 1.99 M (1.1 M in the 412,840 lookups of a local, about 3 instructions each, the rest at the push and the pop of each binding and at the target of each assignment); 0.25 M is shared. That is less than half of one walk of the statement lists, the first form of the code after `return` (6.9 M). Before this measure the rules cost 4.67 M: a mark in each local, three fields that grew the record of a symbol, and a pass that read every symbol.
- **A warning is a diagnostic with the severity Warning** (`program_warning_span`). It counts no error: `program_failed` and the end of a command count the errors only.
- **The code that gets no warning**: a module of the collections `base`, `std` and `formula`, a module of a collection that a pin verified (`Collection_Entry.pin_verified`), a file that `#insert` or `#for` wrote, and an instance of a polymorphic procedure. A program that checks a folder of `library/` or of a pinned collection as its root gets the warnings of that folder, as any root does.
- **A command that succeeds names its warnings** on its last line: `✓ Built build/net  5.7 MiB  in 0.32 s  ·  1 warning`, or in plain text `Built build/net (5.7 MiB) in 0.32 s, 1 warning`. JSON counts them in its result, as it counts the errors.
- **With `--warnings error`, a warning fails `build` and `check`.** The build writes its output as before. The command ends with `✗ 1 warning in src/net  ·  failed by --warnings error`, or `1 warning in src/net: failed by --warnings error` in plain text, and its exit code is 1. Other commands take no such flag: `run` shows the warnings and runs the program, and a test names each warning that it expects.
- **A build with diagnostics writes no entry in the cache of outputs**, so each build of it shows its diagnostics again. Refused: the warnings kept in the cache next to the output, a second record of the diagnostics to keep true.
- **A test file with warnings and no error** compares its warnings with its `expected-warning` annotations, then runs its patterns and its tests: a program with a warning builds and runs. A file whose check fails compares its errors and its warnings with all its annotations and runs no test, as before.

### The warnings

| Message | When | Not when | Note |
|---|---|---|---|
| the code after `return` never runs | A statement that runs follows `return`, `break`, `continue`, `trap()`, `unreachable()`, `panic()` or `panic_contextless()` in the same block. The warning stands at the first such statement, once for each block, and names the statement before it as the source writes it. A declaration of a constant, a procedure or a type, `using` and `#insert` run nothing | The branch of an `#if` that is false: the checker does not check it | none |
| the import `os` is never used | No name of the file reads the import. The warning stands at the path of the `#import` | The imported module has an `@(init)` procedure, which runs because of the import. An import named `_`. A token of the file names the import before a `.`, as in a branch of `#if` that the check skipped | none |
| the variable `count` is never read | A variable is declared (`count := 3`, `count: int`, the names of a `for`), and no expression reads it. A write is no read: `count = 2` and `count += 1` only write. A name in a type (`type_of(count)`), an address (`&count`), a capture and a `using` read | A parameter or a named result: a callback takes the parameters of its type. A name `_`. A `@(static)` local, which a nested procedure reads. A binding of a pattern or of a type switch. A body whose check gives an error, which can stop before the read. In a body with an `#if` that skips a branch, a name that the tokens of the body hold more than once | none |
| the value written to `flags` is never read | A write of a variable (`x = e`, `x += e`, a declaration with a value) that no path reads before the next write or the end of the procedure. The warning stands at the name that the write writes, the first such write of each variable | A variable that nothing reads at all (the warning above names it). A variable whose address the body takes (`&x`, a slice of `x`, `using x`, a `for` or a `switch` by reference over it), a reference, a `@(static)` local, a variable that a `defer` reads, a parameter, a named result. A declaration with no value or with a value that is zero (`0`, `false`, `nil`, `""`, `{}`, `---`, a constant that is zero). A write under `#secure`. A body with an `#if` that skips a branch, a reachable `fallthrough`, `continue switch`, a switch with structural or reference patterns, `#for` or an `#expand` | `note: the next write is at line N`, when a tracked assignment replaces this value |

- **A0002 follows resolved local bindings during type checking.** A pending write has no known read on its path.
  A read consumes all pending writes of its binding. A new write replaces them on that path.
  A join keeps the pending writes from every branch that can reach it.
  A pending value is a write, a fresh declaration, or a node in a directed acyclic graph.
  A join stores its two parents once. Parents can share ancestors without copying or enumerating writes.
  A deferred address gives each touched outer binding one symbolic input.
  Bind each input once to the pending value after the assignment sources and earlier targets, before applying this target.
  The jump snapshots and the normal continuation share that binding. Capture the jumps before applying the continuation.
  An inner address can bind to an outer input that has no parent yet. Node IDs do not define propagation order.
  A read or replacement marks only the current value. At body end, propagate reads and the earliest replacement in source order toward the writes.
  A node waits for all its users before propagating. An explicit ready stack visits each node and edge once without allocating.
  A join validates both the slot and the local ID of each snapshot entry. A slot can hold a different local after a scope ends.
  A join collects live entries once and accumulates their values by slot.
  The write analysis reuses scratch space across joins in one body. It initializes slot storage only as the highest slot used by a join grows.
  If optional storage cannot grow, stop the write analysis of the body without reporting A0002 or changing the closure analysis.
  At the end of the body, a write that no path read is dead.
  If a transfer cannot be represented, stop the warning pass for this body.
- **Use the checked condition.** An inactive arm still needs a type. It cannot change the pending writes.
  An `else if` condition runs only when the previous tests failed. An unknown condition keeps both paths.
  A logical assignment stores only if its right operand runs and finishes. A skipped operand cannot supply a replacement.
  Reuse the checked truth on a replay. Never run a predicate or generator for a warning.
- **Record loop reads on their bindings.** Give each loop a number in check order. Record the highest number at each reachable read.
  A read in the loop or a nested loop can consume a pending write on a back edge.
  Include the repeated condition, the reachable post statement and the load of a compound assignment.
  Keep the repeated condition in the read walk before activating the loop's jump target. During header evaluation, a jump can only reach an enclosing target.
  A one-time initializer or iterable cannot read the next iteration's input.
  A read in generated code counts for the same binding. A probe or a shadowing declaration cannot supply that read.
  Keep the loop number separate from the scope of an expansion parameter. The seed must resolve both fields directly.
  A body with no iterations can neither read a pending write nor expose its address.
- **Choose the first dead write in the source.** The checker can visit switch tests before case bodies. At the end of a body, keep the eligible write with the lowest byte offset for each local. This takes one pass over the recorded writes.
  Record the first assignment in source order that replaces each pending write on a tracked path.
  A later assignment in another case or to a shadowing local gives no evidence for a note.
  Keep A0002 without a note when no reachable assignment replaces the unread value.
  The write analysis does not replay deferred stores at scope exits. If it cannot rule out a deferred store to a
  resolved local, it suppresses that local's replacement notes. It keeps the dead-write finding and notes for other locals.
  This limit applies even when the deferred store and a tracked replacement cannot run on the same path.
  The checker needs the type of each target before checking its source. Execution reads all sources first.
  In a multiple assignment, save the effects of each target on its incoming bindings during that type check.
  Use the same branch joins as the rest of the body. Apply each target's effects and write in order after the sources.
  This makes the index in `x, items[x] = 2, 5` read `2`. A target must never run a generator twice.
  Use the same target recording inside a deferred statement so a target jump cannot hide an earlier source read.
  A jump inside a nested deferred body uses its own targets, even when an enclosing assignment records address effects.
  Publish address uses and deferred-store note exclusions only when execution reaches that target.
  A deferred read stops recording new warning candidates for its binding. An already prepared target write can still supply a pending value.
  A reachable store replaces that pending value even when the binding no longer records new warning candidates.
  Record the replacement at the store itself, then clear the pending value. A later store cannot replace it again.
  Record the same effect on an address input when a target is checked ahead of its sources.
  Keep the conservative exclusion for new writes that a deferred read in an enclosing scope can still observe.
  A jump out of an address saves the changes up to the jump. Substitute the actual incoming writes before recording the jump.
  This includes changes from the sources and earlier targets, even when the address does not touch those bindings.
  Resolve each enclosing address in turn. Discard its saved jumps when a source or earlier target ends the path.
  If optional storage fails, stop A0002 for the body and continue checking types and closures.
  Discard warning-only target records before refusing space for a required closure record.
  On every address exit, restore each installed input, its tracking marks, and its previous loop read.
  A jump owns its changes only after both records fit. Undo the temporary jump writes even if replay stops.
  For a tuple, the source is already checked. Apply each write before checking the next target.
  An interrupted source cannot replace a value. A secure erase replaces a value but cannot itself cause A0002.
  A scalar compound operation reads after the source. A logical assignment tests its target before the optional source.
  Attribute the write to the target in the enclosing assignment. A bulk write through a slice reads the descriptor.
  Use the binding resolved at the target, including a caller-scope selector or an inserted expression.
  A promoted field reads its receiver. A zip element can read a shared binding without writing that binding.
  A scope parameter has no runtime local identity and cannot enter a read, write or closure transfer.
  Use the checked statement's normal completion to stop tracking the rest of that path.
  A branch join is also a successor. Check the last statement even when no statement follows it in the same list.
  A single statement after `do` has the same exit as a block. A deferred call stops the path only at scope exit.
  Use the same completion proof for a final call, assignment or declaration as for one with a successor.
  An argument or initializer can stop before the enclosing operation finishes.
  When an unconditional cleanup cannot return, remember which jump targets already exist at registration.
  Only jumps to those targets leave the cleanup scope. Inner jumps and reads before exit remain reachable.
  When a body gets its own jump targets, give it its own cleanup state and pending label.
  Restore all three together. Keep sharing the tracked writes so a read in a deferred body can consume a caller's write.
  A conditional jump keeps its normal path. An error-only cleanup does not block a normal jump.
  Keep the writes made before a non-returning exit for diagnostics. Do not pass them to a common read or replacement.
  Use the checked call signature to follow omitted arguments. An interrupted default stops the caller before its next operand.
  Read the selected signature from the checked callee, including a group winner or a polymorphic instance.
  Apply default completion after the supplied operands, including when a call resumes after argument inspection.
  The completion pass reads checked nodes. It does not check the supplied operands again.
  An assertion keeps the state after its condition on the success path. Its message runs only on the failure path.
  Keep the reads and writes that can occur on failure. Never pass the message's writes to the success path.
  The warning pass can inspect cleanup exits without replaying closure calls or changing the proof of required returns.
  A value block reads its result before it runs its cleanups. Only then can it publish the value to the enclosing expression.
  A selected `#if` block owns its cleanups. Statements from `#insert` share the caller's cleanup scope.
  In both cases stop on the first statement with no normal exit, even if the remaining statements still need a type check.
- **Join reachable loop exits.** A loop can reach the next statement through a matching break or a failed test.
  Use the checked range bounds, fixed array lengths and condition proof to decide if the first iteration can be skipped.
  A local initialized in a loop header is not a constant. If the checked condition remains unknown, keep the skip path.
  Do not infer the induction variable's value or evaluate the condition again.
  A skipped entry carries the writes of the first test or iterable, including a test that is always false.
  Normal completion of an iteration and a surviving continue reach the post statement, if present.
  Consume those continues at the post join. Only a path that completes the post statement reaches the next test.
  A matching break reaches the loop exit without the post statement. A transfer stopped by cleanup reaches neither destination.
  Keep the pending writes on a back edge if a later test or break can leave the loop.
  These writes are conservative candidates for a later exit. The warning pass does not replay the loop.
  Keep reads from the first test or iteration when a later join restores the pending writes.
- **Keep switch paths separate.** Only a successful test reaches its guard. The body receives the writes after the guard.
  A missed test bypasses the guard. Join that path with a false guard before the next test or the default.
  Unreachable reads cannot consume a pending write. A break joins the switch exits, even when it carries no changed bindings.
  Only a reachable `fallthrough` requires the write analysis to stop for the whole body.
- **Argument inspection does not finish unread-variable analysis.** A block can close before a nested call checks its inputs or enters an expansion.
  Record unread locals when the final check closes the block. The check of a complete compile-time operand can also finish its own bindings.
  Keep the lexical reads that identify uses of a name. Only a read at its final position consumes a pending write.
- **A borrowed scope does not own the caller's writes.** Stop flow in the borrowed checker before it checks any operand.
  Stopping flow prevents reads as well as writes. The copied bindings still refer to the caller's write records.
  An explicit `compiles` or `is_constant` query checks names without reading a pending value.
  A value read or a direct type query such as `typeid_of` at its final position keeps the existing read rules.
- **Keep changes in a journal.** `Scope_Binding.value` carries the pending writes. `Scope_Binding.marks` also tracks unused variables.
  A branch saves the previous value on each change. At the join, read the changed bindings and undo the journal.
  Once any path reads a write, the write stays read. A read needs no journal entry.
  Keep a declaration as `FLOW_FRESH` until a write replaces it or a join needs it.
  A0001 counts lexical reads. A0002 counts only reads that can reach the value.
  A name used only in an inactive arm escapes A0001, but its initializer can still be dead.
  After propagation, inspect unread declarations that have no graph node. Apply the same exclusions and source order as for graph writes.
  A materialized declaration belongs to the graph alone. Its reads can come from a join.
  Only consider declarations that execute. An unevaluated operand can declare and read a local while the checker determines its type.
  Neither operation contributes to the write analysis. An incomplete binding cannot prove a dead write.
  `Flow_Storage` belongs to the body check. A borrowed checker needs no inline buffers.
  A second backward walk repeats the work of resolving reads. Copying all pending writes at each branch also proved costly.
  The original copy added 33.7 million instructions to `check src/driver` (1.98%).
- **A reachable address use excludes the bound local from A0002.** Follow the checked operand, including inserted expressions, fields and fixed-array elements. Stop at a pointer or slice that supplies access to other storage. Record the exclusion on the local so it survives the end of its lexical scope. A different local with the same spelling gets no exclusion. A borrowed or unevaluated check does not publish an address use.
- **The cost is measured before each rule lands**: at most 5% of the time of `check` on `src/driver`, and nothing kept for a body with no warning. Step 4, measured on 2026-12-10 against the compiler of the commit before it, on the same source: `check src/driver` +12.06 M instructions (+0.71 %), the build of the compiler +0.24 % in debug and +0.05 % in release, the bytes the same. The owner asked for about +0.5 %. The work is about 100 instructions for each write or join of branches with this generator of code, which keeps each argument in the frame. It lies in the declarations (1.7 M for 20,600), the branches that write (3.5 M: their reads of the journal, joins and unions), the tests of the statements in `check_stmt` (2.8 M), the reads that meet a pending write (0.8 M), the assignments (1.5 M) and the loops (0.9 M).
- Refused: **the warnings from the IR.** SSA gives dead writes almost for free, but `formula check` and the language provider do not lower, and a write that the optimizer removes is not a fault of the source.
- Refused: **unused locals as errors**, as Go and Zig make them. A person trying a change would have to clean the code before each build.
- Later, each with a measure of its false positives: a comparison that the type decides (`u < 0` on an unsigned), a local that shadows a local of an outer scope (not `x := x`).

### Steps

1. **Done**: the severity in the diagnostics (the record, the count line, JSON, the language provider), `--warnings error`, and `// expected-warning:` in the tests.
2. **Done**: "the code after `return` never runs" (and after `break`, `continue`, `trap()`, `unreachable()`, `panic()`, `panic_contextless()`). It found one in the repository, a second `return` in `ct_eval_stmt` (`src/checker/comptime.fm`), and none in the 186 modules of modus. With the marks of the check, it costs 0.21 M instructions on `check src/driver` (+0.01 %, measured with the three rules; its first form, a walk of each body, cost +0.40 %), and the bytes are the same.
3. **Done**: "the import `os` is never used" and "the variable `count` is never read". They found 52 imports and 63 variables in the repository: 53 names of a loop that its body does not read, now `_`, and 10 locals that nothing read, now removed. None was a fault. A false positive, `type_of(r.status)` of a local `r`, showed a fault of the compiler: it gave `int` for the type of the field. In the modus of the pin, they find 5 imports and 4 variables. With the code after `return`, they cost +0.16 % on `check src/driver` ("How the compiler gives them").
4. **Done**: "the value written to `flags` is never read". It found 102 dead writes in the repository: 52 values `NO_VALUE` that each path of the lowering writes over, 24 other first values that each path writes over (`-1`, `encoder.RCX`, `Token_Kind.Invalid`), 9 last writes that nothing reads (the last step of a cursor, `rela_text_cursor += 24`; a write before `break`), and 17 in tests. None was a fault. Five tests write 9 values on purpose that no read wants, to soil memory or to show a capture; they name the warning with `// expected-warning:`. Its first form gave 72 more that were wrong, each a rule that it lacked: a named result, which a bare `return` reads; `#secure`, which wipes a secret; the values of a `case`, which the check reads before the walk started the case; and a constant that is zero, as `TYPE_INVALID`. In the modus of the pin, it finds 33. It costs +0.71 % on `check src/driver` ("The warnings").

Each step counts its warnings over `library/`, `src/`, `tools/`, `examples/`, `tests/`, `benchmarks/` and the sources of modus first. It fixes each one in this repository, or narrows the rule when one is a false positive, and lands with zero warnings. It reports the count in modus to the owner. Each step has a changelog fragment (Added).
## Suggestions and notes

Decided on 2026-12-10 (step 6 of [command_line.md](command_line.md), part 3): the notes that the compiler of C gave come back as data (`program_note`), and the messages that said what to do after `:` give it as a `help:` line. Each note is computed only when its error is recorded (`program_notes_wanted`).

- **A name that is not declared**: `` `total_cont` is not declared `` (the compiler of C said `this name is not declared`, the self-hosted compiler `undeclared identifier`). A call of that name gives no second error (it gave `callee is not a procedure`). The help proposes the closest name in scope, in the order of the lookup: the locals from the innermost scope, the local constants, the imports of the file, the declarations of the source module, then the names of the language (the builtins, the basic types, the types of the prelude). A tie goes to the first, so a local wins and the output stays deterministic: ``help: did you mean `total_count`?  (declared at line 3)``.
- **The place of a declaration** is its line in the file of the error, else the file as an output names it, and the line: `(declared at std:strings/builder.fm:162)`. A local gives its place from its name, which is a slice of the text of its file, so a binding keeps no field for it. A name that a generator wrote (`#insert`, an instance), and a name of the language, give no place.
- **A name that an imported module does not declare**: ``the module `strings` has no declaration `lenght` ``, with the closest public name of that module. A name of a procedure group that is not declared: `` `add_flaot` is not declared ``, with the closest name of the module.
- **A field that a record does not have**: `` `Point` has no field `wieght` ``, with the closest field, with its line; with none close and 8 fields at most, ``note: the fields are `x`, `y` and `weight` ``.
- **The distance** is the optimal alignment form of the Damerau distance (`strings.name_distance`): an insertion, a deletion, a change, or a swap of two neighbours is one edit, and a change of case is free. The most edits (`strings.name_distance_limit`): none for a name of one byte (any other one-byte name is one edit away, which proposes noise), 1 up to 3 bytes, 2 up to 7, then 3.
- **A constant that does not fit** in an integer type names its value and the type, `` `300` does not fit in `u8` ``, and gives the range of the type: ``note: `u8` holds 0 to 255``. The span is the whole constant: `-40000`, not its sign.
- **A value of the wrong type** names its type, and the note `expected:` the type that the place wants: ``the argument has the type `string` `` with ``expected: `u8` ``; the same for a value that an assignment writes and a value that a `return` gives.
- **A switch that misses values**: ``the switch on `Color` does not handle each value``, with one example (``note: no case handles `.Blue` ``, `` `Circle` ``, `` `Request{body = Binary}` ``) and ``help: add a case, a `case:` for the other values, or `#partial` ``.
- **A case that the cases above cover**: ``the case `Point{x = 0}` is never reached``, with ``note: the case at line 9 matches each of its values``. A `case _` after cases that cover each value is one too, with ``note: the cases above match each value``.
- **A binding of a pattern that the case does not use**: ``the case does not use the binding `MAX_DEPHT` ``, with the closest constant in scope, as a misspelled constant binds a name: ``help: did you mean `MAX_DEPTH`?``.
- **`#run` that would read the host**: `` `#run` cannot call `GetCurrentProcessId`, a foreign procedure`` and `` `#run` cannot execute `syscall`, which reads the host``, with ``help: build with `--impure` to run it on the host`` ([metaprogramming.md](metaprogramming.md), "Determinism and `--impure`").
- **An import of a collection that nothing names**: ``no collection is named `elsewhere` ``, with ``help: name its folder with `#collection elsewhere "folder"` in the root module, or `--collection elsewhere=folder` ``.
- **The tags of a file name in the wrong order**: `the system tag comes before the architecture tag`, with ``help: name the file `order_linux_amd64.fm` ``.
## Cost

A diagnostic counts its line from the start of its file and walks the tables of the scope for a suggestion. Both cost work in proportion to the file and the scope, which is fine for a rare event and is why nothing of it is kept for a program without errors.
