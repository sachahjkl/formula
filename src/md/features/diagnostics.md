# Diagnostics

A diagnostic helps the author fix the program: it says where, what, and when it can, what was meant.

## The form

```
src/net/resolve.fm:42:17: error: this name is not declared
   │
40 │ resolve :: proc(host: string) -> (Address, Error) {
41 │     addresses := lookup_hosts(host)
42 │     return first(adresses), .None
   │                  ^~~~~~~~ not declared in this scope
   │
    help: did you mean addresses?  (declared at line 41)
```

This is the form of scene 5 of [recordings.md](recordings.md), which is its acceptance spec. The frame and its colors are the widget of [terminal.md](terminal.md). Today the compiler writes the head, the line of the place with `|` as its gutter, and the notes; the rest comes with the terminal reporter ([command_line.md](command_line.md), step 4).

- **The head** is `path:line:column: error: message` (or `warning:`), on one line, so editors and `grep` read it. A test names each head and each note that it expects in annotations on the line of the error (`// expected-error:`, `// expected-note:`, [../infrastructure/tests_as_code.md](../infrastructure/tests_as_code.md)).
- **The lines of the source** follow, with their numbers and a gutter `│`: the line of the place and the lines around it that the span and the labels need, with a caret under the first byte and `~` under the rest of the token, and the label of the span after it. A tab of the source stays a tab under it, and the bytes that continue a UTF-8 character take no column, so the caret stands under its byte in any editor width of a tab.
- **Notes** come after, indented by four spaces: `help:` proposes a change, `note:` gives a fact (the fields of a record, the range of a type), `expected:` the type that the place wants. A proposed name says where it is declared: `(declared at line 41)`.
- **A name in a message is a marked part, not text between backticks** ([command_line.md](command_line.md), "The output"). A terminal shows it in its style; plain text writes the same characters with no escape sequence; JSON writes it between backticks. A test names a message in the form of JSON: ``did you mean `addresses`?``.
- **One fault gives one error.** A declaration whose value or type fails declares its names with the invalid type (`body_declare_failed_names`), and a use of a name of the invalid type gives no error of its own, so a use is never a second error, `undeclared identifier`. A declaration that failed with no error declares nothing, so no use passes the check in silence. Before 2026-12-09 each use of such a name gave a second error. A module constant whose type or value gave an error is evaluated once and keeps the invalid type, so a second pass of the check gives no copy of the error (before 2026-12-10, `N : int : 1 / 0` gave two); a constant whose evaluation met a cycle is evaluated again, so that each constant of the cycle gets its own error.
- **The span is the whole node**, on the line of its first token: the parser keeps the last token of each node (`node_ends`, set when the node comes, as its tokens are read), and an operator or a postfix form starts at its left operand, so `-40000` and `200 + 100` are underlined whole. The column of the head is the start of the span. A selector keeps its name: its errors are about the field.

## Internal errors

Decided on 2026-12-10: `formula ir` printed "legalization refused" and "lowering refused at src/ir/lower_expr.fm:3528", which named no procedure, no operation, no machine, no place in the program and no next step.

An internal error is a procedure that the IR path refuses: its lowering has no form for a construct, or the legalization of the machine has no form for an operation. It is a fault of formula, not of the program, so it says so, and it names the command that writes a reduced case to send.

```
long_fill.fm:4:15: internal error: the IR has no form for this construct (Expr_Int): a fault of formula
  4 | 	a: [100]u8 = 7
    | 	             ^
    note: in procedure main
    note: the compiler refused it at src/ir/lower_expr.fm:2634
    help: formula report long_fill.fm writes a reduced case to send

vectors.fm:7:9: internal error: the divide of #simd[4]i32 has no form on amd64 x86-64: a fault of formula
  7 | 	c := a / b
    | 	       ^
    note: in procedure scale
    note: the compiler refused it at src/backend/amd64/legalize.fm:41
    help: formula report vectors.fm writes a reduced case to send
```

- **It has the form of a diagnostic**: the head `path:line:column: internal error: what failed: a fault of formula`, the line of the source with a marker under the token of the place, then the notes. The place is the construct of a lowering, the operator of the operation of a legalization, or the declaration of the procedure when the refusal names neither (the startup of a program, a machine with no legalization: `the arm64 machine has no legalization yet`).
- **The procedure and the line of the compiler are notes**: they are facts for the one who reads the fault, not the fault of the program. A local whose type has no form in the IR is a note too.
- **The command that writes a reduced case is the help**: `formula report` with the flags of the compile ([command_line.md](command_line.md), step 5).
- **One record, three readers.** `trace.Internal_Error` holds the facts (the procedure, the place and its line of source, the construct, or the operation and the machine, the line of the compiler, the command); `trace.internal_error_text` writes this text, the terminal draws the box of scene 10 of [recordings.md](recordings.md) (a legalization adds the rows `operation` and `machine`), and JSON writes the fields. `formula build`, `formula ir` and the IR patterns of `formula test` make the record with `codegen.refusal_record`, so each gives the same text; `formula ir` exits with 1, as a build does.
- **What failed is said in words**, not in names of the compiler: `the IR has no form for this construct (Expr_Call)`, `the divide of #simd[4]i32 has no form on amd64 x86-64`. The type of an operation is the type of its vectors as a program writes it; the machine is its architecture and the level that `--cpu` names.
## Warnings

Status: **planned on 2026-12-09 (the owner asked for warnings), not implemented.** Scene 5 of [recordings.md](recordings.md) shows the first one. The steps are at the end of this section.

### Purpose

- **A warning names code that is legal and almost surely a fault**: a write that nothing reads, a variable that nothing reads, an import that nothing uses, code that never runs.
- **It does not block the work.** A program with a warning builds and runs, so a person can try a change before cleaning it.

### Decisions

- **A warning has the form of an error** with `warning:` in its head, its frame and its notes. It does not stop the build, and the line that ends the command counts both: `✗ 1 error, 1 warning in src/net  ·  check stopped after 63 ms`.
- **The checker gives them**, after it checks a body, so `formula check`, each build and the language provider show the same warnings. They come in the order of the source, for any count of threads, as the errors do.
- **Each warning has a local fix that states the intent.** Remove the write, remove the variable, name it `_`, remove the import, remove the code. There is no switch that hides one kind of warning in a build: a switch hides the next true fault too.
- **`--warnings error` makes each warning fail the command.** It is for CI. It changes the exit code only, never the code that the compiler writes.
- **The code of the user gets warnings; `base:`, `std:` and `formula:` do not.** Their code holds no warning: `formulatool check` fails on one. So a user never sees a warning that they cannot fix.
- **Code that `#insert` writes, and each instance of a polymorphic procedure, get no warning in the first steps.** An `#if` on a type parameter can make a write dead in one instance and live in another, and the author of a generator cannot fix the code that it writes. A later step can report a warning that each instance has.
- **A test names each warning that it expects**: `// expected-warning: text` on the line, as `// expected-error:`. A warning that no annotation names fails the test file.
- **JSON and the language provider carry the severity**: `{"event":"diagnostic","severity":"warning",...}`, and the severity Warning of the protocol.

### The warnings

| Message | When | Not when | Note |
|---|---|---|---|
| this code never runs | A statement follows `return`, `break`, `continue`, `trap()`, `unreachable()` or `panic` in the same block | The branch of an `#if` that is false: the checker does not check it | none |
| this import is never used | No name of the file reads the import | The imported module has an `@(init)` procedure, which runs because of the import | none |
| this variable is never read | A local is declared, and no expression reads it or takes its address | A parameter: a callback takes the parameters of its type. A name `_` | none |
| this result is never read | A write to a local that no path reads before the next write or the end of the procedure | A local whose address is taken, a `@(static)` local, a declaration with no value or with the zero value | `note: the next write is at line N` |

- **"this result is never read" is a liveness of the locals over the statements.** The control flow of the language is structured (`if`, `for`, `switch`, labelled `break` and `continue`, `return`, `defer`), so a backward walk of each body, with a set of bits for each local, gives it; a loop takes its walk until its set stays the same. A `defer` reads at each exit that it covers.
- **The cost is measured before each rule lands**: at most 5% of the time of `check` on `src/driver`, and nothing kept for a body with no warning.
- Refused: **the warnings from the IR.** SSA gives dead writes almost for free, but `formula check` and the language provider do not lower, and a write that the optimizer removes is not a fault of the source.
- Refused: **unused locals as errors**, as Go and Zig make them. A person trying a change would have to clean the code before each build.
- Later, each with a measure of its false positives: a comparison that the type decides (`u < 0` on an unsigned), a local that shadows a local of an outer scope (not `x := x`).

### Steps

1. The severity in the diagnostics (the record, the count line, JSON, the language provider), `--warnings error`, and `// expected-warning:` in the tests.
2. "this code never runs".
3. "this import is never used" and "this variable is never read".
4. "this result is never read".

Each step counts its warnings over `library/`, `src/`, `tools/`, `examples/`, `tests/`, `benchmarks/` and the sources of modus first. It fixes each one in this repository, or narrows the rule when one is a false positive, and lands with zero warnings. It reports the count in modus to the owner. Each step has a changelog fragment (Added).
## Suggestions

- **A name that is not declared** proposes the closest name in scope, in the order of the lookup: the locals from the innermost, the imports of the file, the source module, the language, the prelude. A tie goes to the first, so a local wins and the output stays deterministic.
- **A field that a record does not have** proposes the closest field; with none close and 8 fields at most, the note lists them.
- **The distance** is the optimal alignment form of the Damerau distance: an insertion, a deletion, a change, or a swap of two neighbours is one edit, and a change of case is free. The most edits: none for a name of one byte (any other one-byte name is one edit away, which proposes noise), 1 up to 3 bytes, 2 up to 7, then 3.
- **A constant that does not fit** in an integer type gives the range of the type.

## Cost

A diagnostic counts its line from the start of its file and walks the tables of the scope for a suggestion. Both cost work in proportion to the file and the scope, which is fine for a rare event and is why nothing of it is kept for a program without errors.
