# Structured source

`formula source` works on binary snapshots (`.fms`). Choose a profile for your task:

- To edit declarations by ID, use `source import`. `check`, `build` and `run` accept editable FMS v4 snapshots.
- To rebuild a complete executable such as Formula itself, use [source freeze](#freeze-and-rebuild-the-compiler).
  The portable pack stores the syntax for one build configuration. You can [rename declarations, edit integers and merge revisions](#edit-a-compiler-graph).

Both readers pass syntax directly to the checker without parsing a text export.

## Keep a project and its history in one file

Before upgrading, export any changes from older compiler graphs with the compiler that wrote them.
The compact syntax reader rejects fixed-width syntax objects from earlier builds.
The reader requires FMDB version 2 with catalog positions in its file groups.
This excludes version 1 and earlier version 2 source databases with key-only file groups.
Use the previous compiler to export each revision you need. Freeze the exported sources with the new compiler.
This creates separate databases and new digests. Keep the originals to preserve their history and identities.

For a trusted project, run these commands from its root. Keep the printed digest separately.
Replace `src/driver` with the executable folder of your project.

```sh
pin=$(formula source freeze src/driver --portable --database --release -o project.fms)
formula source inspect project.fms --syntax-digest "$pin"
formula source show project.fms --syntax-digest "$pin" --format json
formula build project.fms --syntax-digest "$pin" --release -o program
```

`inspect` counts records, files, tokens, nodes, declarations, binary expressions and returns without checking the program.
Add `--format json` for machine-readable counts. The byte count includes history. Object counts describe the current generation.

### Inspect one file without loading the project

When creating a database, add `--format json` to get both digests before the first read:

```sh
formula source freeze src/driver --portable --database --release --format json -o indexed.fms
```

Keep both values outside the database. Use `blake3` with `--syntax-digest` for the whole database.
Use `index_digest` with `--index-digest` for one file. Set `index` to this second value and run:

```sh
formula source inspect indexed.fms --index-digest "$index" --file-number 1 --format json
```

File numbers start at 1 and include implicit files. The number refers to the current physical file.
An ID can retain its original file number after a move. Check the returned path.
The result includes the file number, path and syntax counts. The command authenticates the index and four objects:
the program root, the file group, the file metadata and its syntax. It cannot detect damage to unrelated payloads.
To check all bytes, use `source inspect` with the trusted whole-file digest. This also reports the current index digest.
After a successful edit, use the new digests from `--format json`. An earlier index digest cannot authenticate the appended generation.

### Edit a database

Use the snapshot and occurrence ID from `show` for an [edit](#edit-a-compiler-graph).
For example, set `snapshot` and `id` to the snapshot and an integer occurrence. Then run:

```sh
child=$(formula source edit project.fms --syntax-digest "$pin" --base "$snapshot" --id "$id" --set 128 -o edited.fms)
formula source previous edited.fms --syntax-digest "$child" -o parent.fms
cmp project.fms parent.fms
```

With `-o`, the edit writes a new file containing both generations.
On Linux and Windows, use `--in-place` without `-o` to append the same edit to the original database:

```sh
child=$(formula source edit project.fms --in-place --syntax-digest "$pin" --base "$snapshot" --id "$id" --set 128)
```

The command locks the file before reading. It reads the whole file once to verify the digest.
It loads the active record payloads. Other writers cannot append during validation.
Keep the previous digest until the command succeeds. Then save the new digest from standard output.
If another writer holds the lock or the parent has changed, the command refuses the edit.
Get the current trusted digest and run `source show` again before retrying.
Do not replace, rename or modify the database with another tool during publication.

To name a change, start from the original database. Supply a nonempty UTF-8 description:

```sh
child=$(formula source edit project.fms --in-place --syntax-digest "$pin" --base "$snapshot" \
  --change "$id=128" --description "Increase the initial capacity")
formula source inspect project.fms --syntax-digest "$child" --format json
formula source show project.fms --syntax-digest "$child"
```

Set `snapshot` to the new snapshot from `show`. To revise the description alone, run:

```sh
updated=$(formula source edit project.fms --in-place --syntax-digest "$child" --base "$snapshot" \
  --amend --description "Reserve 128 initial slots")
formula source previous project.fms --syntax-digest "$updated" -o before-amend.fms
```

The amendment keeps `change_id` and `parent`. It changes `revision` and `workspace`.
The `program` key stays the same when only the description changes.
To amend code, combine `--amend` with an edit. Omit `--description` to keep the current description.
To create a child, use an edit with `--description` alone. Each creation gets a new ID.
After the first named change, every edit requires one of these choices. Neither accepts `--step`.
The `previous` command follows physical generations, including amendments. Use the returned digest to inspect the restored file.

### Find and recover a generation

Use the latest trusted digest to list generations from oldest to newest:

```sh
formula source history project.fms --syntax-digest "$updated"
formula source history project.fms --syntax-digest "$updated" --format json
```

In the JSON output, select a row from `generations`. Copy its `blake3` value to `pin`.
The `description` field contains the published description on `commit` and `amend` rows. Other rows leave it empty.
Use the digest of the file prefix, not the revision key. Several draft saves can share one revision.

```sh
formula source recover project.fms --syntax-digest "$pin" -o selected.fms
formula source inspect selected.fms --syntax-digest "$pin"
```

The copy contains all generations through the selected row. The original file stays unchanged.
If the selected row contains a draft, use `--resume-draft` to edit it. Builds still use the published program.

In the in-place editor, press Ctrl+H or click **History** in the Symbols sidebar.
The newest generation appears first. Select a row and click **Copy digest** or press Ctrl+C.
Press Escape to return to the code. Your pending input, selection and undo history stay in place.

### Publish from the editor

On Linux or Windows, open a database with its current trusted digest:

```sh
formula source open project.fms --in-place --syntax-digest "$pin"
```

Apply one or more edits. Enter a description and select **Commit**.
To revise the current change, apply more edits and select **Amend**.
Leave the description empty to keep the current one.
Each successful publication appends one generation. Keep the new digest from the terminal or **Details**.
With `--format json`, each publication prints a JSON object with the `blake3` field on a separate line.
Use it to reopen the database. **Undo** and **Redo** stop at the edge of the working copy.
If another writer publishes first, the editor keeps your draft in memory. Closing the window discards unsaved edits.

Use this mode for a database with named changes. To work on a copy, copy the file first.
Open the copy with the same digest. Omit `-o` and `--store`.

### Save and resume a draft

Select **Save draft** or press **Ctrl S**. Save the new digest from **Details** or the terminal.
The database now contains the checked edits, the Undo and Redo positions, the description and any unfinished field with its selection.
Saving changes the file digest. Compilation and export still use the published program.
For example, saving an integer field containing `12x` leaves the previous integer in the executable.

Set `pin` to the digest from the last successful save. To check for a draft, look for `draft_id` and `draft_sequence`:

```sh
formula source inspect project.fms --syntax-digest "$pin"
formula source open project.fms --in-place --resume-draft --syntax-digest "$pin"
```

Resume rechecks each gesture, including those available through Redo. Resume only a trusted draft.
Correct the unfinished field and select **Apply**, or press **Escape** in the field to cancel it.
**Commit** and **Amend** clear the saved draft when publication succeeds.
While a saved draft exists, `source edit` refuses to change the database.

To abandon the saved draft and keep the published program, close the editor and run:

```sh
pin=$(formula source discard-draft project.fms --in-place --syntax-digest "$pin")
```

Discard appends a generation. Earlier generations still contain the saved text.
After a discard on an unnamed program, supply a description for the next change.

### Record consecutive edits

To keep a generation for each change, start from the original database and repeat `--step` in order:

```sh
final=$(formula source edit project.fms --in-place --syntax-digest "$pin" --base "$snapshot" \
  --step "$id=128" --step "$id=64")
formula source previous project.fms --syntax-digest "$final" -o intermediate.fms
```

The intermediate file contains the value 128. The final file contains 64 and both changes in its history.
Each step sets one integer or renames one declaration. Every intermediate program must pass validation.
If any step fails validation, the command writes nothing. It prints only the final digest on success.
The command retains staged records and indexes until publication. Use short sequences to limit memory use and lock duration.
For simultaneous changes in one generation, repeat `--change`. Use `--step` separately from `--change`, `--splice`, `--id` and `--set`.

The output includes earlier source and resource bytes, even after deletion. Treat the whole file as sensitive.
If an append stops before you receive the new digest, recover the last trusted generation to a new file:

```sh
formula source recover project.fms --syntax-digest "$pin" -o recovered.fms
```

The compiler limits the entire file to 256 MiB. This prototype supports linear history.
Use the separate directory store and portable packs for branch merges.

## Work with individual resources

Use `std:lang/source/codec` to encode one resource independently of the compiler.
This API handles schema 1 resource objects. The CLI still reads the two snapshot profiles above.
An individual object cannot replace the program passed to `formula build`.

1. Construct a `source.Resource` with a relative UTF-8 path such as `assets/a.bin`.
   Set `present = true` for an empty file. Set `present = false` for an observed absence. Only present files can carry bytes.
2. Call `codec.encode_resource(resource, allocator)`. Check the error before using the encoded bytes and the BLAKE3 address.
   The size limit is 256 MiB including the header, path and length fields.
3. Keep the address with the trusted parent record. Use `objects.put` from `std:storage/objects` to publish the encoded bytes.
   The caller chooses the file name. The store treats the contents as opaque bytes.
4. Read the object with `objects.read_bounded(path, codec.MAX_RESOURCE_SIZE, allocator)`.
   Call `codec.decode_resource(bytes, expected_digest)` with the address from the trusted parent.
   Keep the input buffer alive and unchanged while using the decoded path or data.

See the [resource fixtures](../tests/source_codec.fm) and [round trip with captured inputs](../tests/structured_snapshot.fm).
For the exact byte layout, see the [schema 1 vectors](../src/md/data/source_store.md#schema-1-fixtures).

## Use the structured source archive

Verify the archive against the SHA-256 digest from a trusted release channel before extraction.
Use the compiler included with the graph. The graph format is specific to the compiler revision.
From the extracted directory, run:

```sh
pin=$(cat compiler.fms.blake3)
address=$(cat compiler.revision)
./formula build compiler.fms --release --syntax-digest "$pin" -o rebuilt
cmp formula rebuilt
./rebuilt --version
./formula source open compiler.fms --syntax-digest "$pin" --store history --revision "$address" -o edited.fms
```

The archive includes the initial revision in `history/`. Keep this directory writable during editing.
If you lose the initial snapshot, recover it from the store:

```sh
./formula source checkout history --revision "$address" --syntax-digest "$pin" -o recovered.fms
```

After Commit or Amend, record the new address and digest. Use them together to resume that revision.
If a destination exists, choose another name. A failed save leaves the existing file intact.
To build the archive from a checkout, run `./build/formulatool package --structured`.
The command writes the archive and its checksum to `build/dist-structured/`.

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
The editor checks each new revision and shows diagnostics in the status bar.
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
For a declaration ID, `--set` renames the declaration. For an arithmetic operator ID, use `+`, `-` or `'*'`.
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
`trace` follows calls and type references. `--reverse` finds the declarations that use a given declaration.
The JSON result gives a shortest path and the reference at each step.
The default depth is 8. Use a nonnegative depth. If a reachable declaration lies beyond the limit, `truncated` is true.

Edit both modules in one transaction:

```sh
PROJECT_BASE=$(formula source show app.fms --format json | jq -r .snapshot)
formula source edit app.fms --base "$PROJECT_BASE" --change 2=squared --change 4=7 --change 6=9 -o next.fms
formula source export next.fms --project -o generated-project
formula source export next.fms --project -o generated-project --check
formula run next.fms
```

The result is 58. `main` now calls `math.squared(7)` and adds 9.
Each ID can occur once per transaction. All edits refer to the same initial snapshot.
The command checks names after all changes, so two procedures can exchange names without changing call targets.
If any change fails, the command creates no snapshot.

Use one directory for the project and a separate directory for its export.
The root is `main.fm`. Each imported module has a sibling file or a directory named after the module.
Use literal imports such as `#import "math.fm"`. Use qualified calls for imported procedures.
The converter rejects links, extra `.fm` files, aliases, build tags and platform-specific names.
It publishes a new export directory in one rename. For an existing directory, run one exporter at a time.
Use a different output directory for each concurrent writer.

## Compile a project with a record

The repository includes `tests/compiler/multi`. Its root imports `helper`, which declares `Pair`, `pair_make` and `pair_sum`.
The following example deletes only a temporary copy. Use the repository root as the working directory.

```sh
work=$(mktemp -d)
cp -r tests/compiler/multi "$work/input"
formula build "$work/input/main.fm" --cache never -o "$work/text"
formula source import "$work/input" --project -o "$work/app.fms"
rm -r -- "$work/input"
formula build "$work/app.fms" --cache never -o "$work/direct"
cmp "$work/text" "$work/direct"
formula source export "$work/app.fms" --project -o "$work/out"
cmp tests/compiler/multi/main.fm "$work/out/main.fm"
cmp tests/compiler/multi/helper/helper.fm "$work/out/helper/helper.fm"
```

Inspect the users of `Pair` (ID 2). Rename the record and its constructor in one edit.

```sh
formula source trace "$work/app.fms" --id 2 --reverse
base=$(formula source show "$work/app.fms" --format json | jq -r .snapshot)
formula source edit "$work/app.fms" --base "$base" --change 2=Numbers --change 3=make_numbers -o "$work/edited.fms"
formula run "$work/edited.fms"
```

The program exits with status 0. The return type, record literal and pointer parameter still reference ID 2.
The call in `main` still references ID 3. Whitespace and comments remain attached to the same tokens.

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
The editor scans revision metadata for branch navigation. It loads a snapshot when you select its revision.
If the scan fails, open a revision by address. Undo still follows its parent.
The store publishes each complete object before its revision. Concurrent writers can record the same revision.
If an object already exists, the store compares its bytes with the candidate.
If the bytes differ, the write fails and leaves the existing object intact.
Keep an independent backup against disk failure or power loss.

For compact documents, the store deduplicates whole snapshots. A revision address covers the ordered parents and the snapshot.
The new history format rejects old 64-byte revision records. Keep exported snapshots before replacing an older compiler.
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
Both revisions must preserve the original IDs, order, signatures and call targets.
The command follows both parents and selects the common ancestor that has no other common descendant.
If the heads coincide, have unrelated roots or have several best common ancestors, the command stops.
The walk checks each reachable revision once. A missing ancestor stops the merge.
You can still check out an intact descendant without that ancestor.
If both edits change one ID differently, the command reports the ID and writes nothing.
The compiler checks the combined document and stores a revision before writing the output file.
If the output file already exists, retry with a new filename. The same inputs produce the same revision.
For compact documents, the command prints the revision address. Undo follows the first parent (`--revision`).
Reversing the parents changes the address even when the merged bytes match.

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

Use `--module` for up to 255 sibling files with one module name and no imports.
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

This test accepts executable programs outside the editable grammar. It does not save their graphs to disk.
Compile-time code runs twice. Keep external resources and workspaces stable during verification.

## Freeze and rebuild the compiler

Run `source freeze` with a trusted executable project. The command parses the selected sources once.
It captures the unchecked syntax, checks the program and adds the actual resources read by `#load`.
The resulting file contains source bytes, tokens, syntax nodes, imports, collections and build settings.
Each build checks the syntax again and generates new machine code.

**Trust requirement:** keep the BLAKE3 digest printed by your trusted compiler.
Use that value for `--syntax-digest`. Do not take a digest from an untrusted file or its sender.
The digest checks equality with the trusted artifact. The reader does not establish that arbitrary syntax graphs are safe.
Treat these snapshots as sensitive: they contain source, original paths and resource contents.

From the repository root, copy the compiler, sources and library to a temporary directory.
The example removes only these copies. It checks the exported tree after the two builds.

```sh
set -eu
work=$(mktemp -d)
cp build/formula "$work/compiler"
cp -r src library "$work/"
cd "$work"
export FORMULA_ROOT=.
./compiler build src/driver --cache never -o text
pin=$(./compiler source freeze src/driver --portable -o driver.fms)
rm -r -- src library
./compiler build driver.fms --syntax-digest "$pin" -o first
./first build driver.fms --syntax-digest "$pin" -o second
cmp text first
cmp first second
./second source export driver.fms --syntax-digest "$pin" -o restored
./second source export driver.fms --syntax-digest "$pin" -o restored --check
```

`--portable` replaces the capture directory in loader paths with `/formula`.
It maps the installed standard library to `library/` and compiler modules to `src/` on export.
Keep the project and its other inputs under the working directory. The compiler checks the relocated graph before publishing it.
This option preserves literal strings, source text and resource bytes. Inspect those contents before distribution.

If a project uses `#config`, pass each setting to `source freeze` with `--define NAME=value`.
The graph stores these settings. Omit them when building the graph. Repeat them when compiling exported text.
For a package built with `--commit`, use `--define FORMULA_COMMIT=<commit>` when compiling the exported driver.

Use an empty destination path for each new export. For a graph, `--check` requires an exact directory tree.
It rejects extra files, extra directories, missing inputs, links and edited bytes. It never removes stale files.
For a pre-commit check, run the command on a temporary checkout of the staged snapshot and its generated directory.
Keep the snapshot, its trusted digest and build products outside the generated directory.

For an optimized build, repeat the example in a fresh directory. Add `--release` to `source freeze` and each `build`.
Use the compiler revision that wrote the graph. The graph schema depends on compiler syntax kinds.
The size limit is 256 MiB. The profile targets native executables with default collections and no nested workspaces.
It preserves the selected build inputs only. It excludes unused files, other targets and project history.
Use a new directory for export. The exporter maps an external built-in standard library to `library/`.
Other exported inputs must lie inside the working directory used for capture.

## Edit a compiler graph

Both profiles share edit transactions, the revision store and three-way conflict rules.
In a complete graph, `show` lists integer literals under `expressions` and indexed procedures, constants and types under `declarations`.
Each entry gives its current file path and byte offset. The ID combines the original file number and a persistent local number.
Renaming a declaration, changing a number or moving a statement preserves the IDs of surviving elements.
Use `std:lang/source` to interpret a full graph ID. Look up the current location in the snapshot.
The original file number can differ from the current file after a move.
Keep IDs as strings. A new capture starts a new history.

Run this example with `jq` after the compiler example, in the same temporary directory.
Keep the revision addresses from your own `record` commands. They authenticate the two children during merge.
Use the trusted digest of the best common ancestor for `merge`. For `checkout`, use the digest of the selected snapshot.
Use a new output path. A collision stops the merge before the store records a revision.
The output file and the directory store have separate publication steps. If the store fails, the command reports the error and keeps the exported file.

```sh
./compiler source show driver.fms --syntax-digest "$pin" --format json > graph.json
base=$(jq -r .snapshot graph.json)
publish=$(jq -er '.declarations[] | select(.path == "src/commands/source_graph.fm" and .name == "publish_graph").id' graph.json)
units=$(jq -er '.declarations[] | select(.path == "src/structured/document.fm" and .name == "MAX_UNITS").id' graph.json)
./compiler source callers driver.fms --syntax-digest "$pin" --id "$publish" --format json
./compiler source dependencies driver.fms --syntax-digest "$pin" --id "$publish" --format json
./compiler source trace driver.fms --syntax-digest "$pin" --id "$publish" --depth 3 --format json
./compiler source trace driver.fms --syntax-digest "$pin" --id "$units" --reverse --depth 4
parent=$(./compiler source record driver.fms --syntax-digest "$pin" -o history)
```

`callers` lists incoming references. `dependencies` lists outgoing references.
Each reference has an occurrence ID, an owner ID and a target ID. Owner `0` means the enclosing declaration is outside the index.
An occurrence ID identifies a token. Use the target declaration ID for a rename.

`trace` follows references between indexed declarations. Use `--reverse` to find their callers and other users.
The root appears once, even in a cycle. Each result gives a shortest `path` of declaration IDs.
`occurrences` lists the reference ID for each step. Equal-length paths follow source order.
The default depth is 8. Use a nonnegative depth. `truncated` is true only if the limit hides a reachable declaration.
Direct queries can report owner `0`. A trace stops at this boundary because there is no indexed owner to visit.

To find a type, select entries with `kind == "type"` under `declarations`. For example:

```sh
frozen=$(jq -er '.declarations[] | select(.kind == "type" and .name == "Frozen_Syntax").id' graph.json)
./compiler source callers driver.fms --syntax-digest "$pin" --id "$frozen" --format json
./compiler source edit driver.fms --syntax-digest "$pin" --base "$base" --id "$frozen" --set Captured_Syntax -o renamed.fms
```

The `name` field identifies the other end of the reference when known.
The following commands rename a procedure and a constant in separate revisions of the compiler.

```sh
left=$(./compiler source edit driver.fms --syntax-digest "$pin" --base "$base" --id "$publish" --set publish_syntax_graph -o left.fms)
right=$(./compiler source edit driver.fms --syntax-digest "$pin" --base "$base" --id "$units" --set MAX_PROJECT_UNITS -o right.fms)
a=$(./compiler source record left.fms --syntax-digest "$left" --revision "$parent" -o history)
b=$(./compiler source record right.fms --syntax-digest "$right" --revision "$parent" -o history)
merged=$(./compiler source merge history --syntax-digest "$pin" --revision "$a" --other "$b" -o merged.fms)
./compiler source callers merged.fms --syntax-digest "$merged" --id "$units" --format json
./compiler build merged.fms --syntax-digest "$merged" -o edited
./edited build merged.fms --syntax-digest "$merged" -o repeated
cmp edited repeated
```

`edit` also accepts repeated `--change ID=value` flags. The checker verifies the complete program before publication.
The merge replays each head on the selected ancestor and compares all encoded bytes. Two different replacements at one ID conflict.
If several edits cannot replay as one transaction, the merge stops. This includes some sequences of statement moves.
For graphs, the command prints the graph digest. Use JSON to capture both the graph digest and the stored revision:

```sh
./compiler source merge history --syntax-digest "$pin" --revision "$a" --other "$b" -o replay.fms --format json > merge.json
revision=$(jq -er .revision merge.json)
digest=$(jq -er .blake3 merge.json)
./compiler source checkout history --revision "$revision" --syntax-digest "$digest" -o restored.fms
cmp merged.fms restored.fms
```

The JSON fields `parent` and `second_parent` identify the heads in command order.
The `snapshot` field uses a separate digest domain. Use `blake3` for `--syntax-digest`.

During a rename, the compiler rebuilds the file that declares the name and each file where a bound use changes.
It reuses verified records for unchanged files during the same command. An integer edit affects its own file.
A splice rebuilds the destination file. A move between files also rebuilds the donor file.
If an import changes the position or number of imports for another file, the compiler rebuilds that file too.
The compiler still rebuilds the program tables and checks the edited graph before publishing it.
The compiler checks each selected procedure's signature. It can skip a block after validating its dependencies.
For a single-return body, the compiler can reuse a closed primitive expression or a direct context field.
For `return value`, it checks a primitive parameter again. It can reuse a slice or pointer parameter with a primitive element type
if the parameter type matches the result type.
In larger bodies, the compiler checks each return again unless it can reuse the enclosing block.
The compiler resolves the parameter or context field in the current program. It records context use again for callers.
It can also reuse a comparison such as `return left.id < right.id` for two parameters of the same struct type.
Both operands must select the same direct integer field. The compiler looks up the field again after each edit.
If the field moves, both operands use its new position. If the field disappears, the ordinary checker reports the error.

For example, the compiler can reuse this sequence if both calls still resolve to the same declarations with compatible signatures:

```fm
part := first(values)
result := second(part)
return result
```

The compiler recreates both local variables and records both calls for context analysis.
With warnings enabled, the compiler tracks reads and writes in each branch. It can reuse both arms and the statements that follow:

```fm
result := seed
if use_left {
    result = left(seed)
} else {
    result = right(seed)
}
return result
```

The compiler validates both calls and both writes before restoring either arm. The running program still selects the result.
In this example, both arms overwrite the initial value of `result`. The compiler can still warn about that unused value.
If an arm returns early, its writes cannot reach a later read outside the condition.
If an arm contains an unsupported statement, the compiler checks the entire condition again.
It can reuse the preceding statements if at least four consecutive statements at the start of the body qualify.
This minimum applies only to partial bodies. Each condition counts as one statement, including both arms.
The compiler can reuse simple comparisons, early returns and single assignments to primitive local variables.
For example, `if count < LIMIT do return count` can compare an integer parameter with an integer constant in the same module.
The compiler looks up `LIMIT` from the caller file again. A different declaration invalidates the block even if the value is unchanged.
A change to the constant's type or value also invalidates the block. The ordinary checker then checks both arms.
After an early return, the compiler can also reuse the type checks for integer calculations such as `mask := alignment - 1`
and `return (value + mask) &~ mask`. The program still computes the result from its arguments.
For shifts, casts or more than eight nested binary operators, the ordinary checker checks the expression.
For a complete body with one `int` parameter and one `int` result, the compiler can reuse a conditional loop:

```formula
digits :: proc(value: int) -> int {
    remaining := value
    count := 1
    for remaining >= 10 {
        remaining /= 10
        count += 1
    }
    return count
}
```

The loop must be at the top level, after a supported declaration or conditional. Its condition must be a binary expression.
The compiler restores block scopes, unlabelled `break` and `continue`, early returns and pending writes.
It can restore `+=` and `/=` on an integer local with an integer literal inside the loop.
It checks the body again for nested loops, iterators, post statements, external calls, module constants or writes through pointers.
If another file changes the parameter type, the compiler checks the signature again before restoring any binding.
For a body containing only `return target(value)`, the compiler checks the call again.
Inside a larger block, reuse requires direct calls with positional arguments that name parameters or earlier local variables.
Closures, implicit conversions, omitted arguments and indirect calls still require a statement walk.
If a previously missing name appears, the compiler reevaluates the affected `#defined` condition.
It checks current `#config` values and `#load` bytes before reuse. The history contains no cached analysis.
Graph revisions share unchanged declarations, source units, syntax records and metadata.
The store keeps build configuration, modules, imports, captured resources and edit operations in five separate records.
It groups file keys in source order, with up to 64 keys per group.
If you change one integer, the store writes one key group and a new program root. It reuses all five metadata records.
Each file has one syntax record. It contains the file's tokens, declaration roots and descendants, including their local IDs.
An edit replaces that record and the affected declarations. Other files keep their syntax records.
The compiler and editor read the same FMPK records directly. Checkout restores the exact portable pack for standalone use.
Each revision references a recipe in `objects/`.
Keep `packs/`, `objects/` and `revisions/` together. A pack can supply several revisions.
If you remove a pack, all revisions that reference it become unreadable.
When a parent uses 32 packs or more than 1 GiB of packs, the next record writes the selected graph into a new pack.
Earlier revisions keep their packs. Allow space for both copies.
For older graphs, keep the original compiler. This includes packs through commit `9a853669`, even with recipe version 4.
Use it to check out each graph and export the files. Freeze the exported files with the new compiler in a new history.
This procedure preserves the files. It assigns new revision addresses and can change syntax IDs.
Checkout verifies the reconstructed graph against the revision and the supplied syntax digest. It needs no original sources.

Integer edits accept canonical decimal literals from `0` through `9223372036854775807`.

The checker rebuilds the reference index for the captured configuration. Inspect only trusted programs: checking can execute compile-time code.
Renaming updates the declaration and its resolved uses. The command rejects a change to an indexed binding or the entry point.
It preserves comments, strings and unrelated uses of the same spelling.
The index covers module constants, type aliases, named types and procedures, including generic declarations.
For `A :: B` and `B :: C`, the dependency of `A` is `B`. Renaming `B` preserves the name of `C`.
Calls with different type arguments refer to the same generic declaration. A token shared by several specializations
has one occurrence ID. If the recorded targets disagree, the index omits that occurrence.
Foreign, exported and generated procedures stay outside the index. Overload probes and uninstantiated bodies can lack recorded references.
Unchecked branches and uses without a recorded binding stay outside the index. Check other configurations separately.
Names that change lexer hints, including `typeid` and `context_default`, are reserved for these edits.

## Edit statement and expression subtrees

Capture a new graph with this compiler. The experimental graph format now records transfers between files.
Run `formula source show root.fms --syntax-digest "$pin" --format json`.
Read `snapshot` for the base digest, `statements` for statement IDs and `values` for expression IDs.
Each candidate has an ID, a path, a byte offset and its text. Pass IDs as decimal strings.

```sh
formula source edit root.fms --syntax-digest "$pin" --base "$base" \
  --splice "$anchor=after:$donor" -o inserted.fms
formula source edit root.fms --syntax-digest "$pin" --base "$base" \
  --splice "$anchor=replace:$donor" -o replaced.fms
formula source edit root.fms --syntax-digest "$pin" --base "$base" \
  --splice "$anchor=delete" -o deleted.fms
formula source edit root.fms --syntax-digest "$pin" --base "$base" \
  --splice "$anchor=move:$donor" -o moved.fms
formula source edit root.fms --syntax-digest "$pin" --base "$base" \
  --splice "$target=expression:$value" --change "$integer=13" -o mixed.fms
```

`after` inserts a copy after the anchor. `replace` substitutes a copy for the anchor. Both keep the donor.
`delete` removes the entire anchor line. `move` transfers the donor after the anchor and keeps its IDs.
`expression` replaces the target with a copy of the value. The editor adds parentheses to preserve grouping.
Copies get new IDs. Surviving statements, literals and reference tokens keep theirs. Each transaction checks the result before publication.

Choose assignments, calls, local declarations or returns that occupy complete lines in braced blocks.
Copy or move them between procedures and files in the graph. The original indentation travels with the statement.
After a move, use the original IDs for further edits. Read the current path and offset from the new snapshot.
Copy a value from an initializer, assignment or return, or an operand of a unary, binary or ternary expression.
Both operations accept multiple lines and complete internal comments.
Between files of the same module, the editor transfers required explicit imports and reuses matching aliases.
If an alias names a different module, the transaction fails. Across modules the destination must already resolve the names.
The checker rejects a change to an indexed binding, including capture by a local name. Review uninstantiated code separately.

Repeat `--splice` for each operation in the transaction. Each ID must exist in the base snapshot. Use each anchor once.
The compiler sizes the transaction from its inputs. Two copies can read the same donor.
If another operation reads a range that a move or deletion removes, the compiler rejects the entire transaction.
Combine `--change` with `--splice` or merge sibling transactions with `source merge`.
The compiler applies renames and integer changes first. A copy includes changes to its donor.
The merge rejects overlapping cuts, a deleted donor, conflicting changes to one anchor and removal of an edited integer.

## Open a compiler graph

Use the installed Formula compiler and its editor modules. The captured project's original files can be absent.
Only open trusted programs. The editor runs compile-time code when it checks the graph.

```sh
formula source open driver.fms --syntax-digest "$pin" --store history -o edited.fms
```

The editor lists indexed declarations from different files in one view. The header shows the selected file.
Press **Ctrl K** and type the start of a symbol name. Press **Enter** to jump to the selected match.
Press **Ctrl B** to toggle the sidebar. Use the sliders icon to adjust line height, guides, line numbers and colors.
Click a gutter arrow to fold a multiline block. With the code selected, **Ctrl Shift F** toggles the fold on that row.
Closing and reopening an outer block preserves inner folds. A new projection resets block folds.
Use **Fold** to collapse an entire declaration. Neither action creates a revision.
Use the left and right arrow keys to scroll long lines. Line numbers refer to the displayed projection.
On a name or integer row, press **F2** to edit the value. Press **Enter** to apply it or **Escape** to cancel.
Select **Details** for the output path, snapshot digest and stored revision address.

Select **Map** or use **Ctrl + mouse wheel** to zoom out from code to symbols, modules and the project overview.
Reverse the wheel to change direction during a transition. Zoom in over a node to follow it.
The map uses resolved references between indexed declarations in the current view. An unused import adds no link.
**Used by** lists incoming references. **Uses** lists outgoing references. Scroll either column to see more links.
Click a neighbor to center it. Select a module member to inspect its dependencies. Click the symbol preview to open its code.
In **Overview**, marker size shows the number of indexed symbols: 1–19, 20–99 or 100 and above.
Hover over a module to highlight its links and show its path and exact symbol count. Click it to explore the module.
Right-click a code row or node to navigate or copy its name. Press **Backspace** to retrace visits and **Escape** to open code.
Opening the map from code starts a new visit history. A new projection clears the history.
Apply or cancel an unfinished edit before zooming out. Navigation does not create revisions.

Select **Focus** to show the selected declaration and its indexed dependencies. Select another declaration to change the root.
Select **Whole graph** to restore the full view. These controls leave the revision unchanged.
Select **Expressions** or **Statements**. Select a donor row and click **Use as donor**.
Select the destination. For an expression, click **Copy here**. For a statement, click **Insert after**, **Replace** or **Move after**.
To remove the selected statement, click **Delete**. Use **Undo** to restore it.
Select a heading to rename or fold a declaration. Select a decimal integer by occurrence to change its value.
Select a **Called by** or **Used by** row to jump to the owner of the reference.
**Apply** checks a gesture and updates the working copy in memory. A failed check keeps the last valid working copy.
Use **Undo** and **Redo** for local edits. Applying another edit after Undo clears local Redo.
In a copy session, **Details** identifies the selected revision. In place, it shows the latest file digest, including saved drafts.
Before closing, [save the draft](#save-and-resume-a-draft) or record your changes.

1. Apply as many edits as needed, including edits in different files.
2. Select **Commit** or press **Ctrl Enter** to record them together as one child revision.
3. To correct that change, apply more edits. Select **Amend** or press **Ctrl Shift Enter**.

Amend replaces the selected change in this session. It preserves the parent and change number.
For a change with several gestures and at least one subtree edit, the editor verifies replay before publication.
Each gesture can use IDs created by earlier gestures. A batch resolves all its IDs against the same starting graph.
You can merge a sequence of batches with an independent scalar edit. Two different subtree histories conflict if either contains several batches.
If replay cannot reproduce the same bytes from the parent, the editor keeps the draft open. Undo the conflicting gesture before recording.
In place, you can copy a statement and change an integer in the copy in one named commit.
In a directory store, record the copy first. Then change the new integer in a separate commit.
Amend is unavailable for the initial revision, merges and revisions with visible children.
With a store, retain the previous address and digest to reopen the superseded revision.
When using `-o`, **Undo** after recording returns to the parent. Commit a different edit there to create a sibling.
Use **Branch** at the parent to select a child, then **Redo** to open it.

Use `--store` for portable packs. For a single-file database, omit `--store`.
With `-o` and no store, Commit and Amend keep the history in memory. They leave the input file intact.
To publish directly, see [Publish from the editor](#publish-from-the-editor).
Commit or undo pending changes before exporting. Closing without saving loses the in-memory history.
Use **Save copy** to write the selected snapshot once. The session then becomes read-only.
Keep the displayed **BLAKE3** digest for that snapshot. With a store, also keep its **Address**.

To resume, pass the trusted address and digest of the selected revision. The original input path can be absent.

```sh
formula source open driver.fms --store history --revision "$address" --syntax-digest "$selected_pin" -o next.fms
```

Undo follows the first authenticated parent. Redo only visits children opened or created in this session.
To visit another stored branch, reopen it with its own address and digest.
Use the digest of the saved copy with `formula build edited.fms --syntax-digest "$selected_pin"`.
If the graph was captured with `--release`, add `--release` to the build command.

## Compact snapshot limits

- A compact project holds up to 255 units and accepts up to 16 MiB of text. Without `--project` or `--module`, directory conversion handles independent files.
- For independent files and `--module`, procedures take at most one `int` and return one `int` expression.
- All modes accept nonnegative decimal integers through `9223372036854775807`, calls and arithmetic with `+`, `-`, `*`.
- `--project` also accepts records with `int` fields, local record types, pointer parameters, field selection, address expressions and named record literals in field order.
  Procedures can bind locals with `:=`, use `!=` and `if ... do return`, and must end with a return.
- A module directory contains one source file and has no imports. Only root-level files can import other modules. All modes reject external imports.
- `--project` and `--module` reject any input they cannot reproduce byte for byte. Independent files normalize spacing and parentheses and reject comments.
- A compact document stores the declaration count in two bytes and accepts up to 65,535 declarations. Expression height is at most 64.
  The compact format stores each name and path length in one byte. It rejects strings longer than 255 bytes.
  Compiler graphs use separate length fields and accept longer names.
- Build with the default cache setting or `--cache never`. Explicit cache reuse, cache verification and input capture require a text export.
- FMS version 4 replaces the previous experimental formats. Export older snapshots with their original compiler before updating.
  Reimporting text creates a new history. Keep the old binary and store to revisit old revisions.

See [the design and remaining work](../src/md/features/structured_source.md).
