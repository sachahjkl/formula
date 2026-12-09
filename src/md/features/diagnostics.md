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

- **The head** is `path:line:column: error: message` (or `warning:`), on one line, so editors and `grep` read it. The tests match their `// error:` texts against the whole output, so the head and each note can be tested.
- **The lines of the source** follow, with their numbers and a gutter `│`: the line of the place and the lines around it that the span and the labels need, with a caret under the first byte and `~` under the rest of the token, and the label of the span after it. A tab of the source stays a tab under it, and the bytes that continue a UTF-8 character take no column, so the caret stands under its byte in any editor width of a tab.
- **Notes** come after, indented by four spaces: `help:` proposes a change, `note:` gives a fact (the fields of a record, the range of a type), `expected:` the type that the place wants. A proposed name says where it is declared: `(declared at line 41)`.
- **A name in a message is a marked part, not text between backticks** ([command_line.md](command_line.md), "The output"). A terminal shows it in its style; plain text writes the same characters with no escape sequence; JSON writes it between backticks. A test names a message in the form of JSON: ``did you mean `addresses`?``.
- **The span is the whole node**, on the line of its first token: the parser keeps the last token of each node (`node_ends`, set when the node comes, as its tokens are read), and an operator or a postfix form starts at its left operand, so `-40000` and `200 + 100` are underlined whole. The column of the head is the start of the span. A selector keeps its name: its errors are about the field.

## Warnings

- **A warning has the form of an error** with `warning:` in its head. It does not stop the build, and the line that ends the command counts both: `✗ 1 error, 1 warning in src/net  ·  check stopped after 63 ms`.
- **The checker gives them**, so `formula check` and each build show the same warnings, in the order of the source, for any count of threads.
- **The first warning**: "this result is never read", for a write to a local that the next write replaces with no read between, on each path. A note gives the line of the next write. Scene 5 of [recordings.md](recordings.md) shows it.
- Status: decided by the recording; the analysis (a pass over the body after its check) is not designed yet.
## Suggestions

- **A name that is not declared** proposes the closest name in scope, in the order of the lookup: the locals from the innermost, the imports of the file, the source module, the language, the prelude. A tie goes to the first, so a local wins and the output stays deterministic.
- **A field that a record does not have** proposes the closest field; with none close and 8 fields at most, the note lists them.
- **The distance** is the optimal alignment form of the Damerau distance: an insertion, a deletion, a change, or a swap of two neighbours is one edit, and a change of case is free. The most edits: none for a name of one byte (any other one-byte name is one edit away, which proposes noise), 1 up to 3 bytes, 2 up to 7, then 3.
- **A constant that does not fit** in an integer type gives the range of the type.

## Cost

A diagnostic counts its line from the start of its file and walks the tables of the scope for a suggestion. Both cost work in proportion to the file and the scope, which is fine for a rare event and is why nothing of it is kept for a program without errors.
