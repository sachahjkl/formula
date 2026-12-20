# Structured source

`formula source` works on experimental binary snapshots (`.fms`).
`formula check`, `formula build` and `formula run` accept a snapshot directly.
Only import reads Formula text. The structured reader validates its input and builds the syntax tree without parsing a text export.

## Try a complete edit

Save this program as `input.fm`:

```formula
#module app

square :: proc(x: int) -> int { return x * x }

main :: proc() -> int { return square(6) + 6 }
```

Create a snapshot and inspect it:

```sh
formula source import input.fm -o initial.fms
formula source show initial.fms
formula source show initial.fms --format json
formula check initial.fms
formula build initial.fms -o initial
formula run initial.fms square 9
```

The program exits with status 42. Calling `square` directly prints 81.

The first two declarations have IDs 1 and 2. Expressions follow in postfix order: operands precede their operation.
The first `6` has ID 6. The second has ID 8. The call at ID 7 points to declaration 1.
The JSON report uses decimal strings for IDs and integer values to preserve all digits.

```sh
formula source callers initial.fms --id 1
formula source dependencies initial.fms --id 2
```

These queries return direct neighbors in declaration order. The results include each neighbor once.

For a graphical edit, open the snapshot with a new output name:

```sh
formula source open initial.fms -o selection.fms
```

Select the first integer in `main`. Enter `7`. Apply the change.
Use **Undo** and edit again to create a sibling revision. At their parent, use **Next branch** to select a child, then **Redo**.
Select a procedure heading to rename it. Select an operator to replace it.
The editor checks each new revision and shows diagnostics above the declarations.
Use **Save copy** to keep the selected snapshot. The session then becomes read-only.
The application keeps unsaved branches in memory only.

For the same edit from a shell, copy the `Snapshot` digest from `show` into `BASE`.
With `jq` installed, these commands also read the digest automatically:

```sh
BASE=$(formula source show initial.fms --format json | jq -r .snapshot)
formula source edit initial.fms --base "$BASE" --id 6 --set 7 -o changed.fms
formula run changed.fms
```

The result is 55. The second `6` stays unchanged.
For a declaration ID, `--set` renames the procedure. For a binary operator ID, use `+`, `-` or `'*'`.
Quote `*` to prevent shell expansion. A stale base, an incompatible node kind or an existing output prevents the edit.
Check an edited program before publishing it. A structurally valid document can still contain language errors.

## Keep alternative revisions

Use `record` to store a snapshot. Keep the printed revision address.
Pass a parent revision to record a child. Two children can share the same parent.

```sh
PARENT=$(formula source record initial.fms -o history)
CHILD=$(formula source record changed.fms -o history --revision "$PARENT")
formula source checkout history --revision "$PARENT" -o restored.fms
formula source checkout history --revision "$CHILD" -o experiment.fms
```

The store deduplicates whole snapshots. A revision address covers the parent and the snapshot.
A snapshot address covers the encoded document, including its IDs. Use this address for `edit --base`.
The content digest ignores editor IDs. A resolved digest compares a procedure body and its selected callees, including recursive groups.
The resolved digest excludes procedure names. Do not use it to identify an exported symbol or authorize build reuse.

## Merge two edits

Start another edit from the same initial snapshot. Change the second `6` to `9`.

```sh
formula source edit initial.fms --base "$BASE" --id 8 --set 9 -o right.fms
RIGHT=$(formula source record right.fms -o history --revision "$PARENT")
formula source merge history --revision "$CHILD" --other "$RIGHT" -o merged.fms
formula run merged.fms
```

The result is 58: `square(7) + 9`. Reversing the inputs produces identical bytes.
Both revisions must have the same direct parent and preserve the original IDs, order, signatures and call targets.
If both edits change one ID differently, the command reports the ID and writes nothing.
The compiler checks the combined document before saving a new snapshot. The command leaves the revision store unchanged.

## Export a tree for other tools

A file target produces one file. A directory target preserves relative paths and converts each supported input independently.

```sh
formula source export changed.fms -o generated/main.fm
formula source export changed.fms -o generated/main.fm --check
```

For a project with snapshots in `snapshots/` and a separate output directory, run:

```sh
formula source export snapshots -o src
formula source export snapshots -o src --check
```

`--check` writes nothing. It returns a nonzero status on missing, stale or edited outputs.
Keep the adjacent `.formula-source` receipts with generated files. They identify the last generated bytes.
The converter refuses to overwrite an unowned file, follow a symbolic link in the tree or delete an orphaned output.
It validates the conversion plan before writing. Publication is atomic per file, not across the whole tree.
If a write is interrupted, compare the affected file and receipt with a fresh export to an empty directory.

A pre-commit hook can run the export command before staging generated files. CI can run the check command.
For a partial commit, use an isolated copy of the staged snapshot tree. The command reads the working tree and never changes the Git index.
Choose a single authoritative input for each conversion. Reimporting exported text assigns IDs again.

## Current limits

- Each `.fms` file contains one module. Pass an individual snapshot to the compiler. Directory conversion does not link snapshots together.
- Each procedure accepts zero or one `int` parameter and returns one `int` expression.
- Expressions support nonnegative decimal integers through `9223372036854775807`, the parameter, calls within the document, parentheses and `+`, `-`, `*`.
- The importer rejects unsupported constructs, including comments, imports and attributes. It normalizes spacing and parentheses.
- A document holds up to 1,024 procedures and 65,536 expression occurrences. Expression height is at most 64. Names occupy at most 96 bytes.
- Build with the default cache setting or `--cache never`. Explicit cache reuse, cache verification and input capture require a text export.
- The binary format can change. Keep an independent backup and a text export before updating the compiler.

See [the design and remaining work](../src/md/features/structured_source.md).
