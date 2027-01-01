# Structured source

Use `formula source freeze --portable --database` to capture an executable project in one `.fms` file.
This **FMDB database** contains the compiler graph, resources, branches and edit history.
Keep the trusted BLAKE3 digest of the file (the **pin**) separately.

For small programs, [import a compact snapshot](#try-a-complete-edit) to edit declarations and expressions by ID.
Both profiles pass syntax directly to the checker. Branches, merges and persistent drafts require an FMDB database.

## Keep a project and its history in one file

Run the command-line example through recovery in order from the Formula repository root.
Use a matching `formula` on your path, `jq` and new output paths. For another project, replace `src/driver` with its executable folder.
The declaration names in the branch example belong to the Formula compiler.

```sh
formula source freeze src/driver --portable --database --release --format json -o project.fms > capture.json
pin=$(jq -er .blake3 capture.json)
index=$(jq -er .index_digest capture.json)
formula source inspect project.fms --syntax-digest "$pin"
formula build project.fms --syntax-digest "$pin" --release -o program
```

The database records the target and build mode used during capture.
Source queries and the Build view in the editor use those settings on another host.
For a command-line build, specify the captured target and mode.
For example, on Windows use `--target linux-amd64 --release` for a Linux amd64 release database.
For FMDB and FMPK, the minimum system version must also match `target.OS_MINIMUM` in the capture.
You can omit `--os-minimum` or specify the default explicitly: `4.18` for Linux, `10.0.17763` for Windows and `13.0` for macOS.
Changing the minimum can change which declarations the compiler selects.

`source freeze` saves the effective `formula_diagnostic.*.severity` settings for each project file in FMDB and FMPK.
If Formula cannot read these settings or finish matching a pattern, capture fails with `E3223`.
Fix the `.editorconfig` files that apply to the reported source file. Then repeat the capture.
When you build the graph, Formula ignores `.editorconfig` in the build directory.
The usual command-line options still apply. For example, `-Werror=A0001` enables the rule and treats it as an error.
If you move code to another file, the destination file controls its diagnostics.
The directory that holds the graph does not select analysis packs through `lexicon.lex`.
To include a pack, pass `--analyzer <path>` to `formula build`. Repeat this option for each pack in order.

`source export` writes the source files and resources. It does not generate an `.editorconfig` from the saved settings.
For a text build, keep the corresponding `.editorconfig` files in your project.
If you change these settings, make a new capture to use them in a graph build.

Use `formula --threads 16 build` to decode independent files in parallel in a direct FMDB build.
With `--threads 1`, the compiler reads the same files in sequence.
Parallel builds also verify large files in batches. Both paths check the same whole-file pin before decoding.
For files with implicit identities, the decoder fills the compiler's token and node arrays directly.
For files with explicit identities, it resolves references through the file's identity index.
Both paths verify object digests and check the syntax graph before use.
FMDB and FMPK rebuild registration from the saved declarations and derive source positions from the saved text.
They store neither the text loader's registration groups nor its line index. Direct builds do not tokenize or parse the text again.
This version requires the diagnostic settings section, even when it is empty.
To keep earlier captures, retain the compiler that created them. Use it to export the source before you create a new capture.
The new capture starts a new history.

**Use trusted inputs.** Obtain the pin from your own capture or a trusted release.
A matching digest verifies the bytes. Checking a program can execute compile-time code, including during `show` and editing.
Earlier generations retain deleted source, resources and draft text.
Protect the file and keep an independent backup.

### Distinguish operations from revisions

The database appends **generations** in time order. Each generation ends at a byte offset in the file.
Its pin covers every byte from the start through that offset. A switch changes the pin even when both branches select the same program.

**Revisions** form a directed acyclic graph (DAG). A branch names a tip in this graph. The initial branch is `main`.
A commit makes a child of the active tip. A merge has two ordered parents.
An amendment keeps the original parent. Creating or switching branches, saving a draft and discarding a draft add no revision.

| Value | Where to find it | Use |
| --- | --- | --- |
| `blake3` | Capture, publication or `history` | Pass the current pin to `--syntax-digest`. For `recover`, pass the pin of the desired generation. |
| `index_digest` | Capture, CLI update or full `inspect` | Authenticate a selective file inspection. |
| `snapshot` | `show` | Pass this digest to `edit --base`. Refresh it after every append, including a switch. |
| `revision` | `history` | Identify a node or choose the starting point of a new branch. |
| `program` | `history` | Identify the published program. Different revisions can share it. |

On Linux and Windows, `--in-place` appends to the input file. Omit `-o`.
Keep the current pin until the command succeeds. Then save the new pin outside the database.
The examples use `next` to keep the previous pin available. **Stop on any command failure.**
With `--format json`, a successful command-line update returns `blake3` and `index_digest`.

An in-place edit locks the file before reading it. Branch operations check the verified input again under the writer lock before appending.
If the lock is busy or the input has changed, obtain the current trusted pin before retrying.
Do not modify, rename or replace the file with another tool during publication.

### Inspect one file without loading the project

```sh
formula source inspect project.fms --index-digest "$index" --file-number 1 --format json
```

File numbers start at 1 and include implicit files. Check the returned path.
The current physical file number can differ from the original file number in a moved node's ID.
The command verifies the index, program root, file group, file metadata and syntax for the selected file.
It cannot detect damage to unrelated payloads. After an append, obtain the new index digest.

Full `inspect --syntax-digest HEX` verifies the whole file against the pin and checks the active catalog before reporting `index_digest`.
It rejects empty resource paths, NUL in paths or read names, and duplicate keys.
Resource paths and read names must be normalized. An extra read name must also be absolute.
For example, `C:/data.bin` is absolute. `C:data.bin` is relative to the current directory on drive C.
Inspection does not check whether every `#load` request resolves. A build checks this when it reads the resource.
It verifies each file's syntax and optional unit, including their physical file numbers.
It checks which files belong to each module and verifies the file, target module and string token of each import.
It checks each unit's declaration count, order and addresses, including compressed records.
It does not reconstruct source text or run the checker.
It reports the active branch and both parent addresses for a merge.
`compressed_objects` counts compressed objects. `active_bytes_saved` measures the space saved in the current catalog's payloads.
These figures exclude old generations. Formula uses LZ4 only when the stored object shrinks.
It counts objects, files, tokens, nodes, declarations, binary expressions and returns in the current generation.
The byte count includes history.

### Branch and merge in one database

Start with no saved draft. Create `topic` at the current revision. The new branch becomes active immediately.

```sh
next=$(formula source branch project.fms --branch topic --in-place --syntax-digest "$pin") && pin=$next
formula source show project.fms --syntax-digest "$pin" --format json > topic.json
base=$(jq -er .snapshot topic.json)
publish=$(jq -er '.declarations[] | select((.path | endswith("src/commands/source_graph.fm")) and .name == "publish_graph").id' topic.json)
next=$(formula source edit project.fms --in-place --syntax-digest "$pin" --base "$base" \
  --id "$publish" --set publish_syntax_graph --description "Rename the graph writer") && pin=$next
```

Each new named change needs a nonempty UTF-8 description and gets a new `change_id`.
To correct only the description, refresh the base and amend the active tip:

```sh
base=$(formula source show project.fms --syntax-digest "$pin" --format json | jq -er .snapshot)
next=$(formula source edit project.fms --in-place --syntax-digest "$pin" --base "$base" \
  --amend --description "Name the syntax graph writer explicitly") && pin=$next
```

The amendment keeps `change_id`, `parent` and, in this case, `program`. It changes `revision` and `workspace`.
To amend code, combine `--amend` with an edit. Omit `--description` to keep the existing description.
Only a named tip with one parent accepts an amendment. The superseded revision remains in the file.
Other branches retain their original parents, even when they descend from the superseded revision.

Switch back to `main`. Rename a constant independently, then merge `topic` into `main`:

```sh
next=$(formula source switch project.fms --branch main --in-place --syntax-digest "$pin") && pin=$next
formula source show project.fms --syntax-digest "$pin" --format json > main.json
base=$(jq -er .snapshot main.json)
units=$(jq -er '.declarations[] | select((.path | endswith("src/structured/document.fm")) and .name == "MAX_UNITS").id' main.json)
next=$(formula source edit project.fms --in-place --syntax-digest "$pin" --base "$base" \
  --change "$units=MAX_PROJECT_UNITS" --description "Clarify the project unit limit") && pin=$next
next=$(formula source merge project.fms --branch topic --in-place --syntax-digest "$pin" \
  --description "Merge topic") && pin=$next
formula source history project.fms --syntax-digest "$pin" --format json > history.json
jq '.generations[] | {generation, kind, branch, revision, parent, second_parent}' history.json
formula build project.fms --syntax-digest "$pin" --release --cache never -o edited
./edited build project.fms --syntax-digest "$pin" --release --cache never -o repeated
cmp edited repeated
```

The seven generations produce five revision nodes. The letters below stand for revision addresses.

| Generation | Operation | Active branch | Revision | `parent` | `second_parent` |
| --- | --- | --- | --- | --- | --- |
| 1 | `initial` | `main` | A | — | — |
| 2 | `branch` | `topic` | A | — | — |
| 3 | `commit` | `topic` | B | A | — |
| 4 | `amend` | `topic` | B′ | A | — |
| 5 | `switch` | `main` | A | — | — |
| 6 | `commit` | `main` | C | A | — |
| 7 | `merge` | `main` | M | C | B′ |

Only `main` advances at the merge. `topic` still points to B′. B remains available through generation 3.
The two builds use the merged compiler graph. `cmp` checks that the compiler reproduces its own executable.

The procedure and constant keep their IDs through the merge. Inspect their [references](#edit-a-compiler-graph) with the latest pin:

```sh
formula source callers project.fms --syntax-digest "$pin" --id "$publish" --format json
formula source dependencies project.fms --syntax-digest "$pin" --id "$publish" --format json
formula source trace project.fms --syntax-digest "$pin" --id "$publish" --depth 3 --format json
formula source trace project.fms --syntax-digest "$pin" --id "$units" --reverse --depth 4
```

### Branch and merge limits

- Use a unique, nonempty UTF-8 branch name without control characters. Names compare byte for byte.
  `switch` requires an existing branch other than the active one.
- Only `source branch` accepts `--revision`. Use a nonzero, 64-digit hexadecimal `revision` from this database's history.
- If the named branch descends from the active tip, `merge` advances the active branch without creating a revision.
  This fast-forward needs no description. If the branches diverge, supply `--description` for the two-parent revision.
  Formula rejects an already integrated tip, unrelated roots or multiple best common ancestors.
- A different replacement of the same ID on each side causes a conflict. The command reports the ID.
  The compiler must reproduce both input programs and check the merged program. [Splice replay has additional limits](#edit-statement-and-expression-subtrees).
  A conflict leaves both tips and the file unchanged.

To rename a branch, supply its current name and the new name. To delete it, first switch to a branch that contains its tip.
For example, after the merge above, these optional commands rename and remove `topic`. They retain its revisions.

```sh
next=$(formula source branch-rename project.fms topic feature --in-place --syntax-digest "$pin") && pin=$next
next=$(formula source branch-delete project.fms feature --in-place --syntax-digest "$pin") && pin=$next
```

### Find and recover a generation

`source history` verifies the file and lists generations from oldest to newest. The last row gives the active branch.
Replay branch events in order to track the current names and tips. `branch` names the active branch after each operation.
For a rename, deletion or fast-forward, `source_branch` identifies the affected branch. A rename also supplies `new_branch`.
`workspace` and `previous` identify the operation and its predecessor.
`parent` and `second_parent` describe the selected revision. An all-zero address means that the link is absent.
Only `commit`, `amend` and `merge` rows include a published description. Draft rows identify the draft and sequence without exposing pending input.

Recover the amended `topic` generation from the example. Extract the generation before the merge using the merge pin from `history.json`.

```sh
selected=$(jq -er '[.generations[] | select(.branch == "topic" and .kind == "amend")][-1].blake3' history.json)
formula source recover project.fms --syntax-digest "$selected" -o selected.fms
formula source inspect selected.fms --syntax-digest "$selected"
merge_pin=$(jq -er '.generations[-1].blake3' history.json)
formula source recover project.fms --syntax-digest "$merge_pin" -o merged.fms
prior=$(formula source previous merged.fms --syntax-digest "$merge_pin" -o before-merge.fms)
formula source inspect before-merge.fms --syntax-digest "$prior"
```

Each command creates a new file and leaves the input unchanged. The copy includes all generations through the selected row.
`previous` follows physical order. For example, immediately after an amendment it returns the superseded generation.
If publication stops before you receive a new pin, use `recover` with the last trusted pin and a new output path.
Only the verified prefix is trusted.

To continue from B while keeping later generations, create a branch at its revision address.
This optional example uses the **current** pin of `project.fms` and activates `review`:

```sh
revision=$(jq -er '.generations[] | select(.generation == 3).revision' history.json)
next=$(formula source branch project.fms --branch review --revision "$revision" \
  --in-place --syntax-digest "$pin") && pin=$next
```

### Publish from the editor

Use an installation with the editor modules. To work on a copy, duplicate the database first and use the same pin.

```sh
formula source open project.fms --in-place --syntax-digest "$pin"
```

[Edit the graph](#open-a-compiler-graph), enter a description and select **Commit** (**Ctrl+Enter**).
To correct a named single-parent change, apply more edits and select **Amend** (**Ctrl+Shift+Enter**).
Leave the description empty to keep the current one. **Undo** and **Redo** operate within the working copy.
If another writer publishes first, the editor keeps your edits in memory. Copy your input before choosing **Exit without saving**.

Each successful publication appends a generation. Save the latest pin from **Details** or the terminal.
With `--format json`, the editor prints one JSON object with `blake3` per publication.
Set `pin` to the last successful value before you run another command.

Press **Ctrl+H** or select **History** in the Symbols sidebar:

- **Revisions** shows each revision once. **HEAD** names the active branch beside its filled node.
  Follow the paths to the parents. A double ring marks a merge. A hollow node can still have a branch name.
  Use **Parent 1** (**Enter**) or **Parent 2** (**Shift+Enter**) to follow an edge.
  Use the track arrows to see more of a wide graph. **Branches** lists all tips at the selected node.
  Navigation leaves the active branch unchanged. The displayed BLAKE3 digest belongs to the revision's first publication.
- **Operations** shows each generation, newest first. Select a specific save or switch here, even if several rows share a revision.
- In either tab, **Copy digest** (**Ctrl+C**) copies the displayed BLAKE3 pin for `source recover`.
  The separate **Revision** value identifies the node. Press **Escape** to return to the code with your input, selection and undo history intact.

In **Revisions**, select a revision and press **Ctrl+N** to create a branch there.
Use **Ctrl+B** to switch branches or **Ctrl+M** to merge a named branch into the active one.
Open **Manage** to rename (**Ctrl+R**) or delete (**Ctrl+Delete**) a branch.
If a branch operation fails, correct the fields or press **Escape** to cancel.

### Save and resume a draft

In an in-place session, the editor saves your draft after 500 ms without input.
During continuous typing, it requests a save every five seconds. A busy worker finishes its current operation first.
For an immediate save, select **Save draft** (**Ctrl+S**). You can continue typing during the write.
During Apply, **Ctrl+S** captures the new text, its selection and the description.
The editor saves that snapshot after validation. If validation fails, it saves against the previous version.
Later typing stays separate. Without new input, the shortcut does not save the edit under validation.
Keep the last pin printed by the editor. Each successful save changes the pin and leaves the published revision unchanged.
When you close the window, the editor requests a final save. If it fails, return to the editor or explicitly exit without saving.
For a temporary write error, select **Retry**. If another writer changed the file, automatic saves stop.
Select **Back to editor** to copy unfinished input.
If the editor opened and verified the database, **Exit without saving** returns exit status 0, even after a rejected edit.
A draft includes the checked gestures, the Undo and Redo positions, the description and any unfinished field with its selection.
Compilation and export still use the published program. For example, an unfinished integer field containing `12x` leaves the executable unchanged.

While a saved draft exists, the CLI refuses `edit` and all branch operations.
Check `draft_id` and `draft_sequence` with `inspect`. To resume a trusted draft, run:

```sh
formula source inspect project.fms --syntax-digest "$pin"
formula source open project.fms --in-place --resume-draft --syntax-digest "$pin"
```

Resume rechecks each gesture, including those available through Redo.
Correct the unfinished field and press **Enter**, or press **Escape** in the field to cancel it.
A successful **Commit** or **Amend** clears the saved draft.

To abandon a saved draft instead, close the editor and use the pin of the last save:

```sh
next=$(formula source discard-draft project.fms --in-place --syntax-digest "$pin") && pin=$next
```

Discard appends a generation. Earlier generations still contain the saved text.
If the published program has no named change, supply a description for the next edit.

### Compact a database

Write a new file to remove obsolete draft saves. Keep the original file for recovery with older pins.

```sh
compact_pin=$(formula source compact project.fms --syntax-digest "$pin" -o compact.fms)
formula source inspect compact.fms --syntax-digest "$compact_pin"
```

Compaction preserves revisions, branches, change IDs and the active draft, including Redo and unfinished text.
The retained draft starts at sequence 1 when the history is rewritten. Physical generation numbers and pins can change.
Use the returned pin for the new file. Obtain its index digest again before selective inspection.

## Use the structured source archive

If the release includes a structured archive for your platform, select it from the release assets:

- Linux AMD64: `formula-structured-linux-amd64.tar.gz`
- Windows AMD64: `formula-structured-windows-amd64.zip`
- Darwin ARM64: `formula-structured-darwin-arm64.tar.gz`

The ordinary `formula` archives omit the compiler database.
Verify the archive against the SHA-256 digest from a trusted release channel before extraction.
The source package pairs the FMDB database `compiler.fms` with `compiler.fms.blake3`.
From the extracted directory, use the included compiler:

```sh
pin=$(cat compiler.fms.blake3)
./formula source history compiler.fms --syntax-digest "$pin" --format json
./formula build compiler.fms --release --syntax-digest "$pin" --cache never -o rebuilt
cmp formula rebuilt
./rebuilt --version
```

The packaged history contains one `initial` generation. Its `blake3` matches the supplied pin.
Keep the packaged file and pin together. For edits, [open a writable copy](#publish-from-the-editor) with a matching installation.

Use `formula upgrade --check` to check for a newer release.
If either structured source file is present, `formula upgrade` refuses an in-place update, even with `--force`.
To update, extract the new structured archive into a separate directory.

To build the archive from the repository root, run `./build/formulatool package --structured`.
The command writes the archive and its checksum to `build/dist-structured/`.

## Work with individual resources

Use `std:lang/source/codec` to encode one resource independently. A resource alone is insufficient for `formula build`.

1. Construct a `source.Resource` with a relative UTF-8 path such as `assets/a.bin`.
   Set `present = true` for an empty file. Set `present = false` for an observed absence. Only present files can carry bytes.
2. Call `codec.encode_resource(resource, allocator)`. Check the error before using the encoded bytes and BLAKE3 address.
   The encoded object must fit in an unsigned 32-bit length, including the header, path and length fields.
3. Call `codec.decode_resource(bytes, expected_digest)` with the trusted address.
   Keep the input buffer alive and unchanged while using the decoded path or data.

See the [resource fixtures](https://github.com/sachahjkl/formula/blob/master/tests/source_codec.fm)
and [round trip with captured inputs](https://github.com/sachahjkl/formula/blob/master/tests/structured_snapshot.fm).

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
Use **Undo** and edit again to create a sibling. At the parent, select **Branch** to choose a child, then **Redo**.
Select a procedure heading to rename it. Select an operator to replace it.
The editor checks each new revision and shows diagnostics in the status bar.
Use **Save copy** to keep the selected snapshot. The session then becomes read-only.
Closing the window discards the other alternatives.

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

A snapshot address covers the encoded document, including its IDs. Use this address for `edit --base`.
The content digest ignores editor IDs. A resolved digest compares a procedure body and its selected callees, including recursive groups.
The resolved digest excludes procedure names. Do not use it to identify an exported symbol or authorize build reuse.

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

## Compile a project with a struct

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

Inspect the users of `Pair` (ID 2). Rename the struct and its constructor in one edit.

```sh
formula source trace "$work/app.fms" --id 2 --reverse
base=$(formula source show "$work/app.fms" --format json | jq -r .snapshot)
formula source edit "$work/app.fms" --base "$base" --change 2=Numbers --change 3=make_numbers -o "$work/edited.fms"
formula run "$work/edited.fms"
```

The program exits with status 0. The return type, struct literal and pointer parameter still reference ID 2.
The call in `main` still references ID 3. Whitespace and comments remain attached to the same tokens.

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

Compact FMS v4 snapshots support long expression chains in file, module and project mode.
Each file must fit the parser's nesting limits and the [compact snapshot limits](#compact-snapshot-limits).
The file profile writes normalized text. The module and project profiles preserve the input bytes for supported syntax.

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

Run `source freeze` with a trusted executable project. The root module must declare `main`.
If a test module has no `main`, run `formula test` on it. Use a standalone program to compare the two builds.

The command parses the selected sources once.
It captures the unchecked syntax, checks the program and adds the actual resources read by `#load`.
The resulting file contains source bytes, tokens, syntax nodes, imports, collections and build settings.
Each build checks the syntax again and generates new machine code.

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
pin=$(./compiler source freeze src/driver --portable --database -o driver.fms)
rm -r -- src library
./compiler build driver.fms --syntax-digest "$pin" -o first
./first build driver.fms --syntax-digest "$pin" -o second
cmp text first
cmp first second
./second source export driver.fms --syntax-digest "$pin" -o restored
./second source export driver.fms --syntax-digest "$pin" -o restored --check
```

`--portable` normally replaces the capture directory in loader paths with `/formula`.
It maps the installed standard library to `library/` and compiler modules to `src/` on export.
Keep the project and its other inputs under the working directory.
If a path is outside that directory, `source freeze` reports the first path it rejects.
A `lexicon.lex` in a parent directory can set the project root even when the entry file is local.
If the command reports the project root, change to that directory. Run the command again with paths relative to that directory.
The compiler checks the relocated graph before publishing it.
This option preserves literal strings, source text and resource bytes.

For a byte-for-byte comparison, use the same relative entry path for the text build and the capture.
An absolute entry can put its host path in a runtime error message. The portable build uses its virtual folder there.

If a relative `#load` leaves the capture directory and returns, the virtual folder retains the directory names needed to resolve it.
If the request reaches the volume root, extra parent components still stop there.
If the capture directory is under `/formula` and an absolute `#load` names a project file, the capture keeps that directory.
For a capture from `/`, the virtual folder stays at `/` if relocation gives two loaded resources the same read name.
If relocation changes a path requested by an absolute `#load`, the capture keeps the original read name for replay.
Export writes the resource at its relocated destination. Absolute literals stay absolute in the exported text.
To build the exported text, make those resources available at the paths the text requests.
If the text loads one file by both relative and absolute paths, keep both names pointed at the same normalized path.
Two different paths give two writable copies, even when the file contents match.
Inspect the capture for host paths before distribution.

If a project uses `#config`, pass each setting to `source freeze` with `--define NAME=value`.
The graph stores these settings. Omit them when building the graph. Repeat them when compiling exported text.
For a package built with `--commit`, use `--define FORMULA_COMMIT=<commit>` when compiling the exported driver.

Use a new directory name for each initial export. For a graph, `--check` requires an exact directory tree.
It rejects extra files, extra directories, missing inputs, links and edited bytes. It never removes stale files.
A new export checks the prepared tree before publishing it. It refuses paths that the destination filesystem cannot represent exactly.
For a pre-commit check, use a temporary copy of the staged snapshot and its generated directory.
Keep the snapshot, its trusted digest and build products outside the generated directory.

For an optimized build, repeat the example in a fresh directory. Add `--release` to `source freeze` and each `build`.
Use the same compiler for capture and replay. This profile targets native executables with default collections and no nested workspaces.
Capture includes only the selected build inputs. It excludes unused files, other targets and version control history.

### Regenerate files before a commit

Keep the generated tree in a dedicated directory. Record the pin used for the last export.
After publishing edits to the same database, pass both pins to the hook:

```sh
formula source export project.fms --syntax-digest "$pin" --update-from "$old_pin" -o generated
formula source export project.fms --syntax-digest "$pin" -o generated --check
```

For `prek`, add these local hooks to `.pre-commit-config.yaml` in the project that owns the database.
Replace `PREVIOUS_PIN` with the pin of the last export. Replace both `CURRENT_PIN` values with the current trusted file pin.
The hook reads the published program. An unfinished draft changes the file pin but does not change the exported program.

```yaml
repos:
  - repo: local
    hooks:
      - id: formula-regenerate
        name: Regenerate published Formula source
        language: system
        entry: formula source export project.fms --syntax-digest CURRENT_PIN --update-from PREVIOUS_PIN -o generated
        pass_filenames: false
        always_run: true
      - id: formula-verify
        name: Check published Formula source
        language: system
        entry: formula source export project.fms --syntax-digest CURRENT_PIN -o generated --check
        pass_filenames: false
        always_run: true
```

Run `prek run --all-files`. If the hook changes files, review and stage them. Run the hook again.
After the check passes, use the current pin as the previous pin for the next update.
In CI, run `prek run formula-verify --all-files` on the committed tree.
For a partial commit, use an isolated copy of the staged database, pins and generated tree.

The old pin must identify a complete prefix of this database. Both generations must have the same paths.
Formula refuses extra entries, missing files, symbolic links and bytes that match neither generation.
It checks the tree before writing and skips files already at the new version.
Each file replacement is atomic. Keep other writers out of the directory during the update.
If interrupted, rerun with the same pins. If compaction removed the old prefix, export to a new directory and compare the trees.

## Edit a compiler graph

In a complete graph, `show` lists integer literals under `expressions` and indexed procedures, constants and types under `declarations`.
Each entry gives its current file path and byte offset. The ID combines the original file number and a persistent local number.
Renaming a declaration, changing a number or moving a statement preserves the IDs of surviving elements.
Use `std:lang/source` to interpret a full graph ID. Look up the current location in the snapshot.
The original file number can differ from the current file after a move.
Keep IDs as strings. A new capture starts a new history.

`callers` lists incoming references. `dependencies` lists outgoing references.
Each reference has an occurrence ID, an owner ID and a target ID. Owner `0` means the enclosing declaration is outside the index.
An occurrence ID identifies a token. Use the target declaration ID for a rename.

`trace` follows references between indexed declarations. Use `--reverse` to find their callers and other users.
The root appears once, even in a cycle. Each result gives a shortest `path` of declaration IDs.
`occurrences` lists the reference ID for each step. Equal-length paths follow source order.
The default depth is 8. Use a nonnegative depth. `truncated` is true only if the limit hides a reachable declaration.
Direct queries can report owner `0`. A trace stops at this boundary because there is no indexed owner to visit.

The `name` field identifies the other end of the reference when known.

### Edit a copy

Continue in the temporary directory from [Freeze and rebuild the compiler](#freeze-and-rebuild-the-compiler).
Before the first workspace operation, `edit -o` writes the entire input plus the new generation to a new file.
Select the type `Frozen_Syntax`, rename it and compare the previous generation with the original:

```sh
./compiler source show driver.fms --syntax-digest "$pin" --format json > graph.json
base=$(jq -er .snapshot graph.json)
frozen=$(jq -er '.declarations[] | select((.path | endswith("src/checker/frozen.fm")) and .kind == "type" and .name == "Frozen_Syntax").id' graph.json)
./compiler source callers driver.fms --syntax-digest "$pin" --id "$frozen" --format json
child=$(./compiler source edit driver.fms --syntax-digest "$pin" --base "$base" \
  --id "$frozen" --set Captured_Syntax -o renamed.fms)
./compiler source previous renamed.fms --syntax-digest "$child" -o parent.fms
cmp driver.fms parent.fms
```

For simultaneous edits, repeat `--change ID=value`. All IDs refer to the same starting snapshot.
For consecutive edits, [stage a generation per step](#stage-consecutive-edits).

**Unnamed edits have no revision parents.** Physical order alone gives them no common ancestor for merging.
For a [branching history](#branch-and-merge-in-one-database), use named changes from the start.
Once a workspace operation exists, use `--in-place` and either `--description` or `--amend` for edits.
This includes a branch creation or a draft save followed by a discard.

### Rename and integer limits

Integer edits accept canonical decimal literals from `0` through `9223372036854775807`.
The checker rebuilds the reference index for the captured configuration.
Renaming updates the declaration and its resolved uses. The command rejects a change to an indexed binding or the entry point.
It preserves comments, strings and unrelated uses of the same spelling.
The index covers module constants, type aliases, named types and procedures, including generic declarations.
For type aliases `A :: B` and `B :: C`, renaming `B` updates `A` and preserves the name of `C`.
The index has no separate rename target for an alias of a procedure or value.
If `C` is a procedure or value, renaming `C` updates `B :: C` and leaves `A :: B` unchanged.
This also applies when two modules use the same name: renaming `helper.Value` changes the initializer in
`Value :: helper.Value` and leaves local uses of `Value` unchanged.
Calls with different type arguments refer to the same generic declaration. A token shared by several specializations
has one occurrence ID. If the targets disagree, the index omits that occurrence.
The index includes names resolved inside `compiles` and `is_constant`, even when `compiles` returns false.
If a rename binds a previously unresolved name in a probe, the editor rejects the rename.
The index records resolved constant names in scalar expressions and projections.
It retains a resolved use if evaluation waits for the value and a later attempt skips the use.
Foreign, exported and generated procedures stay outside the index. Checks of overload candidates and uninstantiated bodies can lack references.
Unchecked branches and uses without a resolved binding stay outside the index. Check other configurations separately.
Names that change lexer hints, including `typeid` and `context_default`, are reserved for these edits.

### What the compiler checks again

During a rename, the compiler rebuilds the file that declares the name and each file where a bound use changes.
It reuses verified objects for unchanged files during the same command. An integer edit affects its own file.
A splice rebuilds the destination file. A move between files also rebuilds the donor file.
If an import changes the position or number of imports for another file, the compiler rebuilds that file too.
The compiler still rebuilds the program tables and checks the edited graph before publishing it.
The compiler checks each selected procedure's signature. It can skip a block after validating its dependencies.
For a single-return body, the compiler can reuse a closed primitive expression or a direct context field.
For `return value`, it can reuse a primitive parameter, or a slice or pointer whose elements have a primitive type.
The parameter type must match the result type. A change to the signature can invalidate the saved result.
For a return such as `return seed + 1`, it checks the parameter type before reusing the arithmetic operations.
The compiler records parameter reads again so that enabling the unused-parameter warning cannot hide a diagnostic.
In larger bodies, the compiler checks each return again unless it can reuse the enclosing block.
The compiler resolves the parameter or context field in the current program. It updates context use for callers.
It can also reuse a comparison such as `return left.id < right.id` for two parameters of the same struct type.
Both operands must select the same direct integer field. The compiler looks up the field again after each edit.
If the field moves, both operands use its new position. If the field disappears, the ordinary checker reports the error.

For example, the compiler can reuse this sequence if both calls still resolve to the same declarations with compatible signatures:

```fm
part := first(values)
result := second(part)
return result
```

The compiler recreates both local variables and includes both calls in context analysis.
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

The database shares unchanged declarations, source units, syntax and metadata across generations.
Each file has a syntax object with its tokens, declaration roots, descendants and local IDs.
An edit replaces the affected objects. The compiler groups file keys in source order, with up to 64 keys per group.

## Edit statement and expression subtrees

Start a separate example in a fresh directory with `formula` on your path. Save this program as `main.fm`:

```formula
#module app

main :: proc() -> int {
    value := 2
    value -= 1
    value += 3
    value *= 5
    return value
}
```

Use `statements` for statement IDs, `values` for expression IDs and `expressions` for editable integers.
Each subtree has an ID, a path, a byte offset and its text. Pass IDs as decimal strings.

```sh
pin=$(formula source freeze main.fm --portable --database -o root.fms)
formula source show root.fms --syntax-digest "$pin" --format json > root.json
base=$(jq -er .snapshot root.json)
anchor=$(jq -er '.statements[] | select((.path | endswith("main.fm")) and .text == "value *= 5").id' root.json)
donor=$(jq -er '.statements[] | select((.path | endswith("main.fm")) and .text == "value += 3").id' root.json)
target=$(jq -er '.values[] | select((.path | endswith("main.fm")) and .text == "2").id' root.json)
value=$(jq -er '.values[] | select((.path | endswith("main.fm")) and .text == "3").id' root.json)
integer=$(jq -er '.expressions[] | select((.path | endswith("main.fm")) and .value == "5").id' root.json)
```

Each command below starts from the same unmodified `root.fms` and writes a separate copy:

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

To move a whole procedure, take both IDs from `.declarations[]` in the JSON report.
Use `--splice "$anchor=move:$donor"` with two top-level procedures in different files.
Both procedures need braced bodies and complete lines ending in a newline. The files must have matching visibility.
The editor moves the signature, attributes and body after the destination procedure. Leading comments stay in the original file.
The donor cannot be private to its file. A move fails if a reference resolves to a different declaration.
To change modules, select a public procedure other than the entry point. Both modules must exist in the graph.
The editor updates callers and references in the signature and body. It reuses imports by target and adjusts relative paths.
For example, moving `add` from `calc` to `output` changes `calc.add(2)` to `result.add(2)` if `result` imports `output`.
Calls inside `output` can now use `add(2)`. The declaration and the name at each call retain their IDs.
If a required alias conflicts or a local name captures the call, the editor refuses the move.

Choose assignments, calls, local declarations or returns that occupy complete lines in braced blocks.
End the line with a newline. A trailing comment prevents selection. The compiler cannot splice a whole loop or conditional.
Even a listed statement can fail if it contains an unsupported subtree, such as a procedure literal or block expression.
Copy or move supported statements between procedures and files in the graph. The original indentation travels with the statement.
After a move, use the original IDs for further edits. Read the current path and offset from the new snapshot.
Copy a value from an initializer, assignment or return, or an operand of a unary, binary or ternary expression.
Both operations accept multiple lines and complete internal comments.
Between files of the same module, the editor transfers required explicit imports and reuses matching aliases.
If an alias names a different module, the transaction fails. For statement transfers across modules, the destination must already resolve the names.
The checker rejects a change to an indexed binding, including capture by a local name. Review uninstantiated code separately.

Repeat `--splice` for each operation in the transaction. Each ID must exist in the base snapshot. Use each anchor once.
The compiler sizes the transaction from its inputs. Two copies can read the same donor.
If another operation reads a range that a move or deletion removes, the compiler rejects the entire transaction.
Combine `--change` with `--splice` in one transaction. The compiler applies renames and integer changes first.
A copy includes changes to its donor. To use an ID created by a copy, start another edit or apply another gesture in the editor.

### Merge limits for splices

For a merge, publish the edits on named branches in the same database. Separate output files cannot serve as branch tips.

- The compiler first tries to reproduce each tip from the common ancestor using only renames and integer changes.
- If a tip needs splices, the compiler follows a path from the common ancestor. It prefers the first parent.
  For a first-parent step, it uses the published journal. For a second-parent step, it reconstructs the other contribution.
  The compiler checks that reconstruction against the published journal before replay.
- The compiler pairs shared operations by kind, anchor and donor, even when they occur in different batches.
  If one branch copies twice and the other copies once, the merged result keeps two copies.
  The compiler preserves the remaining batch boundaries and checks both replay orders.
  The resulting syntax, IDs and file locations must agree after layout normalization. Independent text changes alone do not guarantee this.
- A missing donor, incompatible moves or removal of an integer edited on the other branch can prevent replay.
  The compiler refuses a merge that loses an edit or fails the checker.

### Stage consecutive edits

Use the unchanged `root.fms` and the integer ID from the splice example. Each `--step` creates an unnamed generation.

```sh
final=$(formula source edit root.fms --in-place --syntax-digest "$pin" --base "$base" \
  --step "$integer=128" --step "$integer=64")
formula source previous root.fms --syntax-digest "$final" -o intermediate.fms
```

The multiplier is 128 in `intermediate.fms` and 64 in `root.fms`.
Each step sets one integer or renames one declaration. Every intermediate program must pass validation.
A validation failure writes nothing. Success returns only the final pin in text mode.
The command retains staged objects and indexes until publication. Use short sequences to limit memory use and lock duration.
Use `--step` separately from `--change`, `--splice`, `--id`, `--set`, `--description` and `--amend`.

## Open a compiler graph

[Open the database in place](#publish-from-the-editor) with a matching Formula installation. The original source files can be absent.

Formula opens **Source** in the same window that shows **Build**.
Use the switch beside the white Formula logo to change views. In narrow windows, look for the code and wrench icons.
At 360 × 240 logical pixels, the editor shows one pane at a time. Press **Escape** to return from the sidebar to code.
If the resize notice appears, enlarge the window or reduce the window zoom. The editor keeps your unfinished input.

The editor lists indexed declarations from different files in one view. The header shows the selected file.
Press **Ctrl K** and type the start of a symbol name. Press **Enter** to jump to the selected match.
Press **Ctrl B** to toggle the sidebar. Use the sliders icon to adjust line height, guides, line numbers and colors.
Click a gutter arrow to fold a multiline block. With the code selected, **Ctrl Shift F** toggles the fold on that row.
Closing and reopening an outer block preserves inner folds. A new projection resets block folds.
Use **Fold** to collapse an entire declaration. Neither action creates a revision.
Use the left and right arrow keys to scroll long lines. Line numbers refer to the displayed projection.
Double-click a declaration name or press **F2** on a name or integer row.
Select the green check or press **Enter** to apply. Select the red cross or press **Escape** to cancel.
The check dims when the field is unchanged, invalid or under review.
In an in-place session, Formula checks spelling as you type. A name starts with an ASCII letter or underscore.
Subsequent characters can also be digits. Keywords, `_` and `int` are unavailable.
Enter a decimal integer from 0 through 9223372036854775807. The compiler checks the destination type when you apply the edit.
If it rejects an edit, use **Copy error** to copy the diagnostic. Correcting the field clears the previous message.
If only the error code fits, the copy icon still copies the full diagnostic.
In an in-place session, **Details** shows the input path and latest file pin, including saved drafts.

Select **Map** or use **Ctrl + mouse wheel** to zoom out from code to symbols, modules and the project overview.
In a narrow window, the magnifying glass in the footer opens the map.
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
To move a call into another file, select a statement in the destination procedure and click **Move after**.
The selection follows the call. Check the **Called by** row under the callee to see the new caller.
If you rename the callee again, the editor updates the call in its new file.
To move a whole procedure, open **Statements**. Select its heading and click **Use as donor**.
Select a procedure heading in another file. Click **Move after**.
Check the file path above the code and the **Called by** rows under the moved heading.
To remove the selected statement, click **Delete**. Use **Undo** to restore it.
Select a heading to rename or fold a declaration. Select a decimal integer by occurrence to change its value.
Select a **Called by** or **Used by** row to jump to the owner of the reference.
The compiler checks each gesture before updating the working copy in memory. A failed check keeps the last valid working copy.
Use **Undo** and **Redo** for local edits. Applying another edit after Undo clears local Redo.
In a named change, you can copy a statement and then edit an integer in the copy.
For a sequence that includes splices, the editor checks that replay from the logical parent reproduces the published bytes.
If replay fails, the editor keeps the working copy open. Undo the conflicting gesture before publishing.
Before closing, [save the draft](#save-and-resume-a-draft) or [publish the change](#publish-from-the-editor).

For a database without workspace operations, `source open` also accepts `-o` with a new `.fms` path instead of `--in-place`.
In this mode, **Commit** and **Amend** keep revisions in memory. **Undo** can return to a parent after a commit.
Edit there to create a sibling. Use **Branch** at the parent to select a child, then **Redo**.
Commit or undo pending changes before selecting **Save copy**. This writes the selected snapshot once and makes the session read-only.
Keep its BLAKE3 pin. Closing the window discards the rest of the session history.

### Inspect stored data and compiler performance

In an in-place session, press **Ctrl+D** for **Data**. The table shows the published catalog.
Filter by role or file. Press **Ctrl+F** to enter a BLAKE3 prefix.
The filter accepts up to 64 hexadecimal digits. Press **Ctrl+Z** to undo one edit or **Ctrl+Y** to redo it.
If you type the digits separately, you can undo each digit. Pasting a prefix counts as one edit.
To compare stored and logical sizes, widen the window to at least 600 logical pixels.
Select **Copy digest** to copy the full digest or **Open code** to reveal a linked declaration.
In narrow windows, these commands read **Copy** and **Code**.
Apply or cancel unfinished input before following a link.

Select **Build** or press **Ctrl+P**. If an edit is incomplete, Formula keeps it in the active field.
Apply or cancel the edit before switching views.
Formula confirms pending draft writes and compiles the checked working graph. You can inspect an applied rename before Commit.
If the editor still holds a verified index, the compiler checks its dependencies and reuses eligible semantic results.
For Linux amd64 release graphs, the compiler retains machine code for eligible integer and pointer procedures.
This includes branches, loops and memory operations in procedures that make no calls.
A change to a constant in another file can invalidate the generated code even when the procedure text stays the same.
For eligible integer and boolean procedures, the compiler checks syntax, local bindings, types and constant values before building IR.
For direct integer and boolean fields accessed through a structure pointer, it checks the field type and offset.
It can also skip IR construction for multiple direct calls to eligible `@(force_no_inline)` procedures.
It checks each signature and binds the calls to their current targets in evaluation order.
The target bodies can change independently.
For other procedures, the compiler checks the lowered instructions and resolves calls against the current program.
The cache lasts until the editor exits. Debug builds generate fresh code for source locations.
Each build generates a new image. For a graph already in memory, the timings exclude opening the database.

In **Build**, press **Ctrl+P** to find a procedure or page. Explore source, IR, assembly and compiler passes.
Select **Source** or press **Escape** to return to the editor. Formula keeps your draft.
If you selected a different procedure, Formula reveals its declaration. Otherwise it keeps the original code row.

If you start with `formula build --gui`, **Source** shows the procedure from the report in read-only mode.
This command never creates a database. Press **Ctrl+P** to search procedures. Select **Build** to return to the same page.

## Direct build limits

FMDB uses 32-bit object lengths and 31-bit local identities. The compiler supports up to 16 threads.
Text and FMDB builds use the same checker tables. The checker commits memory as the program grows.
Each type and symbol index uses 28 bits. Field indices use 29 bits. Local variable indices use 31 bits.
Generated declarations share these ranges. Only the local variables of completed procedures occupy permanent slots.
If the checker reports `E8002`, read the table name and the reason. An exhausted index range differs from a memory allocation failure.
Neither failure changes the stored revision.
Keep the database and its pin. Report the table name and the diagnostic with the compiler version.

## Compact snapshot limits

- A compact snapshot holds up to 65,535 declarations. A project or module can contain up to 255 files.
- Compact names and paths hold up to 255 bytes each. Compiler graphs accept longer names.
- FMS stores each body expression count, gap count, and gap byte length as a 32-bit unsigned integer.
- Each file has its own 32-bit unsigned source positions, token count and syntax node count.
  The token and gap counts include EOF. The node count includes the reserved node at index zero.
- Compact expressions use the same nesting rules as text. Nested calls consume levels of the compiler's 256-level limit.
  A chain such as `a + b + c + d` does not add a level for each `+`.
- Without `--project` or `--module`, directory conversion handles independent files.
- For independent files and `--module`, procedures take at most one `int` and return one `int` expression.
- All modes accept nonnegative decimal integers through `9223372036854775807`, calls and arithmetic with `+`, `-`, `*`.
- `--project` also accepts structs with `int` fields, local struct types, pointer parameters, field selection, address expressions and named struct literals in field order.
  Procedures can bind locals with `:=`, use `!=` and `if ... do return`, and must end with a return.
- With `--project`, each subdirectory module contains one source file and has no imports.
  Only root-level files can import other modules. All modes reject external imports.
- `--project` and `--module` reject any input they cannot reproduce byte for byte. Independent files normalize spacing and parentheses and reject comments.
- Build with the default cache setting or `--cache never`. Explicit cache reuse, cache verification and input capture require a text export.

See [the design and remaining work](../src/md/features/structured_source.md).
