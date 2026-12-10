# Diagnostics

A diagnostic helps the author fix the program: it says where, what, and when it can, what was meant.

## The form

```
src/net/resolve.fm:42:17: error: adresses is not declared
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
- **The head names its subject**: its name, its value or its type, between backticks: `` `total_cont` is not declared ``, `` `300` does not fit in `u8` ``, ``the switch on `Color` does not handle each value``. A token is a subject too, between backticks and not apostrophes: ``expected `)` after arguments``. The head then reads alone, in JSON, in the list of problems of an editor, in a log of one line and in the language provider, which shows the head only. The caret and the line of code add the place; they never replace the subject. Decided on 2026-12-10 by the owner, who read `this name is not declared` and asked which name. A message builds its text only when a reader sees the error (`program_error_shown`, `src/checker/error_subjects.fm`), so a check that fails in an attempt costs no text. A fault of `#run` keeps the parts of its message instead (`Ct_Eval.error_parts`, `ct_fail_message`): a name as a slice of the source, a type, a value, or the kind of a node, which costs a copy and no text when an attempt clears the fault; `ct_error_report` writes it with the same words as the checker: ``the index `5` is outside a length of `3` ``, ``a pointer of the type `^Node` is nil``, `` `#run` does not evaluate a type assertion``. `formulatool check` refuses a message of `src/` and `library/lang/` that starts with `this ` and holds no backtick (`message_subject_check`). A construct with no name keeps `this` only next to its line of code, as the report of an internal error does for `this literal`.
- **The lines of the source** follow, with their numbers and a gutter `│`: the line of the place and the lines around it that the span and the labels need, with a caret under the first byte and `~` under the rest of the token, and the label of the span after it. A tab of the source stays a tab under it, and the bytes that continue a UTF-8 character take no column, so the caret stands under its byte in any editor width of a tab.
- **Notes** come after, indented by four spaces: `help:` proposes a change, `note:` gives a fact (the fields of a record, the range of a type), `expected:` the type that the place wants. A proposed name says where it is declared: `(declared at line 41)`, or `(declared at src/net/address.fm:12)` in another file.
- **A message says what is wrong; what to do is a `help:` note.** Decided on 2026-12-10 by the owner for the two messages on the tags of a file name, which ended with a hint after `;` (`...; write an OR in a #+build line`); the four older messages of that form follow the rule. The hint is now a `help:` line, so a reader finds each proposed change at one place, and JSON gives it as a suggestion.
- **Notes are data** (decided on 2026-12-10): `trace.Diagnostic.notes` holds each `trace.Note`: its kind (`help`, `note`, `expected`), its message, the text that replaces the span when a `help:` proposes a name, and the place of the declaration that it names. Each sink writes them its own way. Refused: notes as lines of text after the message, as the compiler of C wrote them, because JSON and the language provider would have to parse them back.
- **The checker adds a note to the error that it just recorded** (`program_note`). It computes a costly note, as the closest name, only when `program_notes_wanted` says that this error is recorded: a speculative check, a parallel check that checks again in series, and the language provider record no note. So a program with no error pays nothing.
- **Plain text and JSON write a name between backticks**; a terminal shows it in bold with no backticks (scene 5 of [recordings.md](recordings.md)), and with no style it keeps the backticks, the only mark that plain text has. A test names a message as plain text writes it: ``did you mean `addresses`?``. This is the form of the compiler of C and of the report of an internal error. The command line writes its own errors from parts with no backticks in plain text ([command_line.md](command_line.md), "The output"): an error of an option never holds code.
- **JSON gives each kind of note as an array** (scene 9): ``"help":[{"message":"did you mean `addresses`?","replace":"addresses","declared":{"line":41}}]``, then `"note"` and `"expected"` with their messages. `replace` and `declared` come only when the note has them; `declared` names its `file` only in another file.
- **The language provider shows the head of an error, with no note**, until it reads the diagnostics from the trace instead of its hook ([../infrastructure/trace.md](../infrastructure/trace.md), step 3).
- **One fault gives one error.** A declaration whose value or type fails declares its names with the invalid type (`body_declare_failed_names`), and a use of a name of the invalid type gives no error of its own, so a use is never a second error, `undeclared identifier`. A declaration that failed with no error declares nothing, so no use passes the check in silence. Before 2026-12-09 each use of such a name gave a second error. A module constant whose type or value gave an error is evaluated once and keeps the invalid type, so a second pass of the check gives no copy of the error (before 2026-12-10, `N : int : 1 / 0` gave two); a constant whose evaluation met a cycle is evaluated again, so that each constant of the cycle gets its own error.
- **The span is the whole node**, on the line of its first token, and the column of the head is the start of the span. A selector keeps its name: its errors are about the field. The compiler of C kept the last token of each node (`node_ends`); the self-hosted parser keeps none, so an error underlines its token, except a constant that does not fit, which underlines its whole operation (`operation_span`: `-40000`, `200 + 100`), and a case that is never reached, which starts at the type of its pattern. Each other error waits for the end of a node in the parser (`ROADMAP.md`).

## Internal errors

Decided on 2026-12-10: `formula ir` printed "legalization refused" and "lowering refused at src/ir/lower_expr.fm:3528", which named no procedure, no operation, no machine, no place in the program and no next step.

Decided on 2026-12-10 by the owner: the next text, "the IR has no form for this construct (Expr_Call): a fault of formula", "note: in procedure fill" and "help: formula report fill.fm writes a reduced case to send", spoke the language of the compiler. An internal error follows the guidance of Microsoft for error messages: it says the problem, its cause and what the user can do, in the words of the user. The facts for the developers of formula go apart.

An internal error is a procedure that the IR path refuses: its lowering has no form for a construct, or the legalization of the machine has no form for an operation. It is a bug in formula, not in the program, so it says so, and it says how to report it.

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
- **The problem is in the words of the user** (`trace.internal_error_problem`): `formula can't compile the call of intrinsics.refuse_lowering`, `the division of #simd[4]i32 values for x86-64 processors (--cpu baseline)`, `this literal` (a construct with no name, next to its line of code), `the procedure fill`, `the local buffer of the type T`. A construct is a noun (`call`, `operation`, `literal`, `loop`, `trace.construct_words`), not the kind of its node. The type of an operation is the type of its vectors as a program writes it.
- **The machine is the one that the user chose**: the processors of its level (`x86-64`, `x86-64-v3`), or WebAssembly, and the options that chose it (`--cpu baseline`, `--cpu native`, `--target wasm64p32`, `backend.Machine.choice`). `--cpu native` names the level that it found: `x86-64-v3 processors (--cpu native)`. A machine with no legalization is a missing part, not a bug in what exists: `formula can't compile for arm64 processors yet. Your code is not the cause.`
- **The notes, in this order**: where the place is (`the call is in the procedure fill`; none when the place is the declaration of the procedure); how to report the bug, as help: the command of `formula report` with the flags of the compile ([command_line.md](command_line.md), step 5), what it saves, and the address where a user opens an issue (`trace.ISSUES_URL`); then the facts for the developers of formula: the part of the compiler that stopped, its line, and the kind of the node of a construct.
- **One record, three readers.** `trace.Internal_Error` holds the facts (the procedure, the place and its line of source, the construct, or the operation, the type of its vectors, the machine and its choice, the line of the compiler, the command); `trace.internal_error_text` writes this text, the terminal draws the box of scene 10 of [recordings.md](recordings.md), and JSON writes the fields. `formula build`, `formula ir` and the IR patterns of `formula test` make the record with `codegen.refusal_record`, so each gives the same text; `formula ir` exits with 1, as a build does. The header of the case of `formula report` says the same problem.
## Warnings

Status: **planned on 2026-12-09 (the owner asked for warnings); steps 1 and 2 built on 2026-12-10, steps 3 and 4 planned.** Scene 5 of [recordings.md](recordings.md) shows the warning of step 4. The steps are at the end of this section.

### Purpose

- **A warning names code that is legal and almost surely a fault**: a write that nothing reads, a variable that nothing reads, an import that nothing uses, code that never runs.
- **It does not block the work.** A program with a warning builds and runs, so a person can try a change before cleaning it.

### Decisions

- **A warning has the form of an error** with `warning:` in its head, its frame and its notes. It does not stop the build, and the line that ends the command counts both: `✗ 1 error, 1 warning in src/net  ·  check stopped after 63 ms`.
- **The checker gives them**, after it checks a body, so `formula check`, each build and the language provider show the same warnings. They come in the order of the source, for any count of threads, as the errors do.
- **Each warning has a local fix that states the intent.** Remove the write, remove the variable, name it `_`, remove the import, remove the code. There is no switch that hides one kind of warning in a build: a switch hides the next true fault too.
- **`--warnings error` makes each warning fail the command.** It is for CI. It changes the exit code only, never the code that the compiler writes.
- **The code of the user gets warnings; `base:`, `std:` and `formula:` do not.** Their code holds no warning: the step `warnings` of `formulatool test` fails on one (decided on 2026-12-10: `formulatool check` runs no compiler, and the landing runs it before the compiler is built). It checks each folder of `library/` as a root, which gets warnings as any root does, with `src/driver`, `tools/formulatool`, the examples and the benchmarks, in 27 s. So a user never sees a warning that they cannot fix.
- **Code that `#insert` writes, and each instance of a polymorphic procedure, get no warning in the first steps.** An `#if` on a type parameter can make a write dead in one instance and live in another, and the author of a generator cannot fix the code that it writes. A later step can report a warning that each instance has.
- **A test names each warning that it expects**: `// expected-warning: text` on the line, as `// expected-error:`. A warning that no annotation names fails the test file.
- **JSON and the language provider carry the severity**: `{"event":"diagnostic","severity":"warning",...}`, and the severity Warning of the protocol.

### How the compiler gives them

Decided on 2026-12-10, when steps 1 and 2 were built.

- **One pass after the check of the bodies** (`check_warnings`, `src/checker/warnings.fm`), at the end of `check_program`. It runs on one thread, over the bodies of the procedures in the order of their symbols, and reads the AST that the check annotated. So the order of the warnings is the same for any count of threads, and a body that a worker checked and the main thread checked again gives one warning. Refused: a warning from the check of a body. A worker checks a copy of the program, and a body that leaves its wave is checked again on the main thread. So each warning would need a list of each worker, which the join keeps or drops.
- **The check marks the bodies that a rule can warn about; the pass reads those only.** A rule whose fault the check meets marks the symbol of the body that it checks (`Symbol_Info.statement_after_end`, set by `body_mark_statement_after_end` at a `return`, `break`, `continue` or a call of `trap` or `panic` that a statement follows). A worker marks the symbol that it checks, which no other worker checks; a body that leaves its wave and keeps a mark only makes the pass read it. Decided on 2026-12-10, measured: the first form walked every statement of every body, 6.9 M instructions on `check src/driver` (+0.40 %); the marks cost 0.31 M in `check_stmt`, the pass 0.15 M over the symbols, and the larger record of a symbol (216 to 224 bytes) 0.19 M elsewhere.
- **A warning is a diagnostic with the severity Warning** (`program_warning`). It counts no error: `program_failed` and the end of a command count the errors only.
- **The code that gets no warning**: a module of the collections `base`, `std` and `formula`, a file that `#insert` or `#for` wrote, and an instance of a polymorphic procedure. A program that checks a folder of `library/` as its root gets the warnings of that folder, as any root does.
- **A command that succeeds names its warnings** on its last line: `✓ Built build/net  5.7 MiB  in 0.32 s  ·  1 warning`, or in plain text `Built build/net (5.7 MiB) in 0.32 s, 1 warning`. JSON counts them in its result, as it counts the errors.
- **With `--warnings error`, a warning fails `build` and `check`.** The build writes its output as before. The command ends with `✗ 1 warning in src/net  ·  failed by --warnings error`, or `1 warning in src/net: failed by --warnings error` in plain text, and its exit code is 1. Other commands take no such flag: `run` shows the warnings and runs the program, and a test names each warning that it expects.
- **A build with a warning writes no entry in the cache of outputs**, so each build of it shows its warnings again. Refused: the warnings kept in the cache next to the output, a second record of the diagnostics to keep true.
- **A test file with warnings and no error** compares its warnings with its `expected-warning` annotations, then runs its patterns and its tests: a program with a warning builds and runs. A file whose check fails compares its errors and its warnings with all its annotations and runs no test, as before.

### The warnings

| Message | When | Not when | Note |
|---|---|---|---|
| the code after `return` never runs | A statement that runs follows `return`, `break`, `continue`, `trap()`, `unreachable()`, `panic()` or `panic_contextless()` in the same block. The warning stands at the first such statement, once for each block, and names the statement before it as the source writes it. A declaration of a constant, a procedure or a type, `using` and `#insert` run nothing | The branch of an `#if` that is false: the checker does not check it | none |
| the import `os` is never used | No name of the file reads the import | The imported module has an `@(init)` procedure, which runs because of the import | none |
| the variable `count` is never read | A local is declared, and no expression reads it or takes its address | A parameter: a callback takes the parameters of its type. A name `_` | none |
| the value written to `flags` is never read | A write to a local that no path reads before the next write or the end of the procedure | A local whose address is taken, a `@(static)` local, a declaration with no value or with the zero value | `note: the next write is at line N` |

- **"the value written to `x` is never read" is a liveness of the locals over the statements.** The control flow of the language is structured (`if`, `for`, `switch`, labelled `break` and `continue`, `return`, `defer`), so a backward walk of each body, with a set of bits for each local, gives it; a loop takes its walk until its set stays the same. A `defer` reads at each exit that it covers.
- **The cost is measured before each rule lands**: at most 5% of the time of `check` on `src/driver`, and nothing kept for a body with no warning.
- Refused: **the warnings from the IR.** SSA gives dead writes almost for free, but `formula check` and the language provider do not lower, and a write that the optimizer removes is not a fault of the source.
- Refused: **unused locals as errors**, as Go and Zig make them. A person trying a change would have to clean the code before each build.
- Later, each with a measure of its false positives: a comparison that the type decides (`u < 0` on an unsigned), a local that shadows a local of an outer scope (not `x := x`).

### Steps

1. **Done**: the severity in the diagnostics (the record, the count line, JSON, the language provider), `--warnings error`, and `// expected-warning:` in the tests.
2. **Done**: "the code after `return` never runs" (and after `break`, `continue`, `trap()`, `unreachable()`, `panic()`, `panic_contextless()`). It found one in the repository, a second `return` in `ct_eval_stmt` (`src/checker/comptime.fm`), and none in the 186 modules of modus. With the marks of the check, it costs 0.65 M instructions on `check src/driver` (+0.04 %; its first form, a walk of each body, cost +0.40 %), and the bytes are the same.
3. "the import `os` is never used" and "the variable `count` is never read".
4. "the value written to `flags` is never read".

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
