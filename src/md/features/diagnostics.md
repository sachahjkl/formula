# Diagnostics

A diagnostic helps the author fix the program: it says where, what, and when it can, what was meant.

## The form

```
tests/error_help.fm:17:9: this name is not declared
  17 | 	return cuont
     | 	       ^~~~~
    help: did you mean `count`?
```

- **The head** is `path:line:column: message`, on one line, so editors and `grep` read it. The tests match their `// error:` texts against the whole output, so the head and each note can be tested.
- **The line of the source** follows, with a caret under the first byte and `~` under the rest of the token. A tab of the source stays a tab under it, and the bytes that continue a UTF-8 character take no column, so the caret stands under its byte in any editor width of a tab.
- **Notes** come after, indented by four spaces: `help:` proposes a change, `note:` gives a fact (the fields of a record, the range of a type), `expected:` the type that the place wants.
- The span is one token. A span over a whole expression needs the last token of each node, which the parser does not keep; it waits for a need.

## Suggestions

- **A name that is not declared** proposes the closest name in scope, in the order of the lookup: the locals from the innermost, the imports of the file, the source module, the language, the prelude. A tie goes to the first, so a local wins and the output stays deterministic.
- **A field that a record does not have** proposes the closest field; with none close and 8 fields at most, the note lists them.
- **The distance** is the optimal alignment form of the Damerau distance: an insertion, a deletion, a change, or a swap of two neighbours is one edit, and a change of case is free. The most edits: none for a name of one byte (any other one-byte name is one edit away, which proposes noise), 1 up to 3 bytes, 2 up to 7, then 3.
- **A constant that does not fit** in an integer type gives the range of the type.

## Cost

A diagnostic counts its line from the start of its file and walks the tables of the scope for a suggestion. Both cost work in proportion to the file and the scope, which is fine for a rare event and is why nothing of it is kept for a program without errors.
