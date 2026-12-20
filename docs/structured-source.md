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
Without `--store`, closing the editor discards unsaved branches.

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
`edit` checks the combined document before writing it. The editor can retain a draft with compiler errors.

## Work across modules

Create a directory named `project`. Save these two files in it.

`main.fm`:

```formula
#module app

#import "math.fm"

main :: proc() -> int { return math.square(6) + 6 }
```

`math.fm`:

```formula
#module math

square :: proc(x: int) -> int { return x * x }
```

```sh
formula source import project --project -o app.fms
formula source show app.fms
formula source trace app.fms --id 1 --depth 3 --format json
formula source trace app.fms --id 2 --reverse
formula build app.fms -o app
```

The snapshot contains both modules. The checker resolves each project import inside the snapshot, even if a different `math.fm` exists beside it.
`trace` follows calls from a declaration. `--reverse` follows callers. The JSON result gives a shortest path and the call occurrence at each step.
The default depth is 8. Use a depth from 0 to 64. If a reachable declaration lies beyond the limit, `truncated` is true.

Edit both modules in one transaction:

```sh
PROJECT_BASE=$(formula source show app.fms --format json | jq -r .snapshot)
formula source edit app.fms --base "$PROJECT_BASE" --change 2=squared --change 3=7 --change 5=9 -o next.fms
formula source export next.fms --project -o generated-project
formula source export next.fms --project -o generated-project --check
formula run next.fms
```

The result is 58. `main` now calls `math.squared(7)` and adds 9.
Each ID can occur once per transaction. All edits refer to the same initial snapshot.
The command checks names after all changes, so two procedures can exchange names without changing call targets.
If any change fails, the command creates no snapshot.

Use one directory for the project and a separate directory for its export.
The root is `main.fm`. Each imported module has a sibling file named after the module.
Use literal imports such as `#import "math.fm"`. Use qualified calls for imported procedures.
The converter rejects subdirectories, links, extra `.fm` files, aliases, build tags and platform-specific names.
It publishes a new export directory in one rename. For an existing directory, run one exporter at a time.
Use a different output directory for each concurrent writer.

## Keep alternative revisions

Use `record` to store a snapshot. Keep the printed revision address.
Pass a parent revision to record a child. Two children can share the same parent.

```sh
PARENT=$(formula source record initial.fms -o history)
CHILD=$(formula source record changed.fms -o history --revision "$PARENT")
formula source checkout history --revision "$PARENT" -o restored.fms
formula source checkout history --revision "$CHILD" -o experiment.fms
```

To keep drafts, start the editor with a store. To reopen a draft, pass the address displayed in the editor as `--revision`.

```sh
formula source open initial.fms --store history -o selection-from-store.fms
formula source open initial.fms --store history --revision "$CHILD" -o resumed.fms
```

On resume, the first path supplies the logical location. The store supplies the program, even if the original snapshot is gone.
The editor scans up to 4,096 directory entries within 8 MiB for branch navigation.
If the scan fails, open a revision by address. Undo still follows its parent.
The store publishes each complete object before its revision. Concurrent writers can record the same revision.
Keep an independent backup against disk failure or power loss.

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

## Preserve one module

Use `--module` for up to 64 sibling files with one module name and no imports.
Each file must contain at least one declaration. The importer sorts files by basename.
It preserves comments, whitespace and file-private scope. It also accepts integer literal constants and references to them.
If the materialized bytes differ from the input, the import fails. Use minimal parentheses and decimal literals.

```sh
formula source import tests/private_files --module -o build/private.fms
formula source show build/private.fms --format json
formula run build/private.fms first
formula source export build/private.fms --module -o build/private-out
formula source export build/private.fms --module -o build/private-out --check
```

In this example, `first` returns 11. Two private procedures and one shared procedure have the name `grow`.
Use the file and ID from `show` to select one. A rename keeps all IDs and changes only the bound occurrences.
An edit fails if a reference changes its target. In a body with several operators, an edit must preserve operator precedence.

## Compare a whole program

```sh
formula source verify src/driver -o build/verified
formula source verify src/driver --release -o build/verified-release
```

Use a new output path. `verify` loads the text once and copies the unchecked syntax graph in memory.
It checks the original and the copy separately, with one thread for reproducible local symbol numbers.
It compares source bytes, node bindings and executable bytes before publishing the second executable.
The JSON report gives the file count, bound node count and BLAKE3 digest of the executable.

This test accepts executable programs outside the FMS grammar. It does not save their graphs to disk.
Compile-time code runs twice. Keep external resources and workspaces stable during verification.

## Current limits

- A project holds up to 64 modules and accepts up to 16 MiB of text. Without `--project` or `--module`, directory conversion handles independent files.
- Each procedure accepts zero or one `int` parameter and returns one `int` expression.
- Expressions support nonnegative decimal integers through `9223372036854775807`, the parameter, calls within the document, parentheses and `+`, `-`, `*`.
- Outside `--module`, the importer rejects comments and attributes. It normalizes spacing and parentheses. All modes reject external imports.
- A document holds up to 1,024 declarations and 65,536 expression occurrences. Expression height is at most 64. Names occupy at most 96 bytes.
- Build with the default cache setting or `--cache never`. Explicit cache reuse, cache verification and input capture require a text export.
- FMS version 3 replaces the previous experimental formats. Export older snapshots with their original compiler before updating.
  Reimporting text creates a new history. Keep the old binary and store to revisit old revisions.

See [the design and remaining work](../src/md/features/structured_source.md).
