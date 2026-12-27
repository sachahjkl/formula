# Source architecture

## Objective and status

Formula accepts text files and structured source. Both inputs use the same checker and code generation path.
The `.fms` extension alone does not identify a format. Read the signature before selecting a reader.

- `source import` creates a compact FMS v4 document for a subset of the language.
- `source freeze` captures the program graph in an immutable FMPK pack.
- `source freeze --database` stores the same graph in FMDB. This is the persistent format for revisions, branches and drafts.

An independent Formula program can read and edit source objects with `std:` imports alone.
Compiler adapters add resolved names and types. The compiler and editor must validate a transaction against the same revision.
A compiler layout change must leave the saved program readable and byte-identical on re-encoding within the same schema.
Building a portable capture must reproduce the executable without the original source tree.

Read [the experiments and counterexamples](structured_source.md) and [the store design](../data/source_store.md) together with this file.
[The command guide](../../../docs/structured-source.md) covers the editor, direct compilation and branch operations.

`src/structured` owns the compact document. `src/checker/frozen*.fm` maps compiler data to and from the program graph.
The [source database](../data/source_database.md) owns persistent history. The compiler reads its active catalog directly.
Keep compact FMS wire tags private to the compact document module. Graph edits use the canonical node and token categories.
An editable index borrows names and IDs from the graph. It carries no alternative expression grammar.
Allocate transaction storage from the actual batch and branch lengths. Check encoded counts against available bytes before allocating.
The same batch is one undo position, regardless of the number of selected nodes.
Representation widths and resource budgets belong at the boundary that enforces them. Never use a scratch buffer size as a language rule.
The standard library owns file metadata and the module, import and captured resource tables.
The checker maps compiler records and encodes configuration and edit operations.
The file codec verifies local fields before resolving other objects.
The codec owns the active object roles and their explicit wire numbers. Its generic header reader rejects unknown roles.
Metadata readers and writers also reject roles outside the metadata subset.
Full inspection and the Data view count verified roles in an array indexed by the codec enumeration.
The declared members size the array. Only a verified role can select a counter. Display labels belong to the query layer.
The seed requires a zero-based array index enumeration and qualified member names for constant indices.
Only the adapter knows compiler limits, node and token counts, and the length of the reconstructed spelling.
Validate file ranges against the decoded module and import tables. Use the directory and record lengths
to bound allocation before replay. The graph holds contiguous file values. Replay builds a separate index
of stable file addresses for the checker. Keep the 31-bit local identity and 32-bit count and object length checks.

The encoder and decoder grow temporary storage on demand. A resource table can exceed 1 GiB even
when the syntax fits in one page. Keep the directory alive across files. Reset temporary allocations
after each file and declaration. Write resource paths and bytes directly into the final object.
Only the descriptors need separate storage. Decode them as views of the verified object.
Subtract the object header before sizing any payload. A failed size check must precede allocation.
Keep file scratch separate from the directory. When a file needs several chunks, use their combined
size as the next initial allocation. This avoids mapping the same overflow chunks for each file.
An empty unit address selects inline spelling. A nonempty source input stores its spelling in a separate unit.
File metadata excludes text loader work. The checker uses prepared procedure records for one registration pass.
Their hashes, slots and worker groups do not enter a capture, an edit or a file object.
Line offsets are an index of the current text. Build the index on demand and scan the text directly when a worker cannot cache it.
Do not copy the index into the snapshot or reuse it after changing the spelling.

### Limits during stabilization

Keep three kinds of limits separate:

- Source objects encode 32-bit lengths. Local identities use 31 bits. Reject overflow before converting an input or allocating storage.
  The storage layer checks record and generation sizes independently. A valid object can still be too large for a particular generation.
- The compact header stores the unit count in one byte and the declaration count in two bytes.
  A short string has a one-byte length. Check positions, tokens and nodes against their 32-bit limits for each file.
  Include the end token and the reserved node at index zero. Files do not share a byte limit.
  Keep compact checks out of the compiler graph, including queries on its declarations.
  The editor checks a compact revision with the same compiler arena as a command.
  A smaller private arena can reject a valid spelling before the checker sees its first declaration.
- The checker reserves address ranges for types, fields, symbols and locals. Workers borrow stable addresses in those ranges.
  Growing one table by copying it invalidates pointers in other workers. Any replacement must preserve addresses and deterministic IDs.
  Worker budgets can only defer work to the coordinator. Compare diagnostics and executable bytes after a retry.

Keep the serial statement checker as the reference for generic slice loops.
A second recognizer duplicated rules for names, calls and effects without a repeatable reduction in check time.
Retain tests for those cases when changing scheduling. For incremental validation, compare the affected declarations
against a fresh check after dependency changes, including changes in other files.

### Declarations in a graph

FMDB and FMPK use role 20 for a declaration's exact spelling and ordered root IDs. The unit keeps the gaps, as before.
Root IDs distinguish identical spellings and let unchanged declarations share their objects across edits.
Role 16 alone stores token IDs and byte spans. The relocation table maps physical IDs to public IDs after a transfer.
Do not encode token counts or occurrences in role 20. The graph reader does not accept role 4 in a unit.
The standalone declaration codec keeps role 4 and its occurrence table because an isolated declaration has no syntax object.

On a full read, reconstruct the file from its declarations and gaps. Match each group of syntax roots to its spelling and public root IDs.
Check that the syntax tokens stay ordered, fit inside their declaration and align with UTF-8 boundaries.
The file unit fixes the order and count of declaration records. Consume that contiguous range in source order.
Check each root against the current syntax chain and retain only spelling views in file scratch.
A view borrows the raw object or its verified decompression buffer. The buffer must outlive the view.
Allocate the final text only after the sum of verified gaps and spellings matches the syntax length.
Copy each spelling once into that text. Check the token range while advancing the same token cursor.
The reader needs neither an owned spelling per declaration nor a second table of expected groups.
Check that the first and last token match the spelling edges. Reject a live token ID that aliases a relocated occurrence.
When a caller needs standalone occurrences, derive their relative offsets and public IDs from the checked syntax. Do not lex the reconstructed text.
Selective file inspection still reads file metadata and role 16 alone. It does not read the unit or declarations.

Keep a valid relative unit path. For other paths, compare the file, project, collection and module paths lexically.
Resolve relative paths against the working directory recorded at capture, including when reading the unit in another directory.
Use a path within that directory or the project, a collection prefix, or a direct module name.
If several collections contain the file, use the longest normalized root. If the lengths match, keep the first collection in graph order.
A unit path never contains an absolute path or a parent component.
Keep the loader paths and module identities. Export still uses the captured loader paths and refuses inputs outside its allowed roots.

Portable capture uses one virtual project folder for loader metadata, resources and replay.
Start at `/formula`. If a relative `#load` leaves the project and returns, retain the shortest project suffix that resolves all captured requests.
If the suffix reaches the volume root, omit the synthetic prefix so that extra parents still stop at the root.
If a requested absolute resource name already exposes the project beneath `/formula`, use that project folder to avoid relocation collisions.
For a capture from `/`, keep `/` if a requested absolute name under `/formula` matches the relocated path of another resource.
Index only the requested absolute names under `/formula`. Scan the resource paths once to find a match.
This avoids comparing every pair of resources. Release the index after choosing the folder. If allocation fails, refuse capture.
A drive-qualified volume root does not overlap the unqualified virtual folder. Keep the default folder if the absolute names do not collide.
Only mutable text reads contribute to this choice, including cache hits. Relative requests do not create new resource aliases.
Keep absolute aliases and relocated resource paths in the same checked namespace. Reject duplicate names before publishing the graph.

Module and import objects use roles 11 and 12. Each starts with a little-endian u32 count.
The module record stores path, resolved folder, output path, collection, name and qualifier in that order.
Three separate bytes mark intrinsics, library and implicit modules. Each byte must be zero or one.
The first file and file count follow as u32 values. Module ranges partition the file list in order.
An import stores the file index, token slot, alias and target module. All indices use u32.
Keep the source order, including empty aliases. Reordering imports changes the ranges held by file objects.
The codec checks count bounds before allocation and rejects trailing bytes. Strings borrow the authenticated object.
Only the compiler knows the loaded file count, token bounds, prelude rules and module symbol tables.
Keep those checks and the conversion to compiler IDs in the adapter.

The adapter uses scratch memory for the two record arrays. The strings point into the pack.
Discard each temporary array after converting its fields. Never persist symbol tables, warning policy or the atomic import usage flag.
The independent test in `tests/source_tables.fm` uses the first module and import from the portable `tools/module_run/main.fm` pack at 5f78ce4a.
Only the two counts change to one. The test seals each truncated payload again before decoding it.

Compare 5f78ce4a and the extracted codecs on the same 573 files of `src/driver`.
Use release builds on Linux amd64, one thread on core 6, six alternating pairs and no build cache.
Each `source freeze --portable --release` produced the same 140,307,085 bytes.
Each pack build reproduced the text executable. Two successive generations also built it without source files.
The previous 571-file pack still reproduced its own executable.

| Median time (ms) | 5f78ce4a | Extracted | Median paired change |
|---|---:|---:|---:|
| Freeze | 2179 | 2176.5 | -9 |
| Load | 569.5 | 569 | 0 |
| Build including load | 1973 | 1976 | +3 |

Freeze and build use elapsed process time. Load uses the compiler timer. The measurements show no overall speedup.

The strings returned by `codec.decode_file` borrow the authenticated object. Keep it alive while using the file.
The decoder allocates nothing. Role 21 identifies this layout and the decoder rejects the previous role.
The independent test in `tests/source_file_codec.fm` fixes the new bytes for the `src/ir/ir.fm` metadata.
It also checks inline spelling and every truncated payload with a new digest.

Before the role 21 change, the codec extraction benchmark compared f5fe45e3 with the extracted codec on the same 571 files.
It pinned one thread to core 6, alternated order for six pairs and compared every portable pack and executable byte for byte.
Median freeze time went from 2.028 to 2.038 s. Median load time went from 569 to 568.5 ms.
Median build time with the cache disabled went from 1.9715 to 1.9695 s. These results establish no speedup.
Two generations built from the pack alone matched the text build. At the time, the 569-file pack reproduced its original executable.
A change to `checker.Source_File` or parser node layout must not dictate a persistent schema change.
Keep both prototype paths working until the replacement passes the consumers below. Then delete both readers and writers together.
Do not ship a permanent second profile, compatibility alias, fallback parser or migration layer. Regenerate test captures from their sources before the cut.
A text import without a saved identity map starts a new lineage. It cannot recover old IDs or divergent history.

### Program directory and selective reads

The program directory has the same layout in both containers. Its keys name five ordered tables and groups of up to 64 files.
Each group stores file keys. FMDB also stores each file record's catalog slot, immediately after its key.
Keep directory encoding, role order and key checks in `std:lang/source/codec`.
The writer collects the ordered metadata and file groups before encoding their keys in the directory.
The full graph adapter, the selective reader and the journal reader use one directory decoder.
The directory view borrows the authenticated program object. It does not allocate or access a database.
The full graph adapter checks all five table keys. It reads configuration and operations separately.
The typed decoders verify the modules, imports and resources after the adapter reads the configuration.

`std:lang/source/workspace` checks the slot order and file record roles in an authenticated FMDB catalog.
Full program inspection belongs here. The command authenticates the file and history and reports statistics across the entire catalog.
After authenticating the file, the command checks and counts object roles before opening the workspace catalog and verifying history and program records.
This order preserves the specific diagnostic for unknown or retired roles.
Use the directory slots to bound each file. The lightweight check reads record headers. Full inspection uses typed decoders instead.
The module codec guarantees contiguous ranges from zero. Check their final extent and each file's membership.
Nonempty import ranges must partition the imports in file order. Synthetic files can retain an empty range starting at zero.
Check the importing file, target module and string token against the decoded tables. Leave name resolution to the checker.
Keep only module and import descriptors across files. Release each declaration view and each file's data with the caller's allocator.
Return counts only after all checks succeed. Preserve allocation errors.
Its selective reader follows the pinned root to one key group, file record and syntax object.
It validates each payload it uses. It does not validate unrelated files or verify workspace history.
The reader releases its temporary records and file tables, even if an allocation fails.
The caller owns the returned path and syntax. Neither borrows the index or the file.

The pack and database aliases name one `std:storage.Entry` type. Their ordered entry slices pass directly to either API.
An entry carries a key and payload view. The container API determines who owns the payload.

## Measuring a local edit

Separate the editor index from the build of the checked graph. The editor visits every eligible body and records bindings on one thread.
Time setup through the first check boundary, each existing check pass, then index construction and scratch release.
Repeat on the same parent and child. Drop the previous temporary index before the next sample.
When profiling that build, count body attempts and deferrals per wave on the coordinator after workers join.
Wave time is elapsed time, not summed worker CPU time. The rest of the body pass includes serial checks and demand traversal.

A checked identifier or selector already proves the spelling of its symbol. Check the spelling again only if the use table supplies another symbol.
Reserve space from the previous reference counts, but rebuild scope references from the current checker.

## Dependency direction

```mermaid
flowchart TB
    UI["src/source_view"] --> W["src/commands"]
    UI --> C["src/checker"]
    UI --> R
    UI --> I["src/inspect"]
    I --> B["std:devenv/build/report"]
    W --> C
    C --> D["src/structured"]
    C --> F["std:lang/source/codec"]
    C --> R["std:lang/source/workspace"]
    C --> P["std:storage/pack"]
    W --> E["std:lang/source/edit"]
    W --> Q["std:lang/source/query"]
    C --> Q
    D --> Q
    W --> M["std:lang/source/merge"]
    M --> E
    W --> R
    R --> F
    R --> O["std:storage/database"]
    R --> H["std:devenv/history"]
    P --> K["std:storage"]
    O --> K
    F --> K
    F --> E
    E --> S["std:lang/source"]
    D --> S
    Q --> F
    Q --> S
    F --> S
    S --> L["std:lang/lexer"]
    A["std:lang/parser"] --> L
```

Arrows show selected direct imports. The graph reader in `src/checker` opens packs and databases.
Keep that dependency in the adapters. Semantic passes consume the loaded program.
Storage accepts keys and bytes. It never interprets a Formula declaration.
The codec consumes the model. The model imports neither the codec nor storage.
`std:lang/source/scalar.fm` uses `lexer.valid_identifier` for edited names.
This predicate does not tokenize a captured file. `categories.fm` defines the persisted syntax vocabulary.
The compiler maps those categories to native token and node kinds.

The UI and command line call the workspace. The generated GUI driver serves both `source open` and `build --gui`.
When neither command uses an analyzer pack, both use the same driver source and cache key.
The command line checks source options and verifies the pin before launching the driver with the original arguments.
The linked driver parses those arguments and calls the application controller for the requested view.
The command-line driver does not import the views. The source worker checks the input again when it loads the editor session.
The source worker reports each successful publication through the command trace. The command owns the text and JSON formats.
This keeps a failed publication silent on the artifact stream and keeps process output off the interface thread.

The graph records the target system, architecture, minimum system version and optimization mode.
Source queries, editor checks and in-memory builds must use that target even on another host.
The loader already chose platform files and evaluated target conditions before capture.
Changing the target during an edit can invalidate those choices. Reject unknown combinations.
An explicit command-line build still checks its requested target against the captured one.
Choose the in-memory image format from the compiled program, including on a cross build.

## Module ownership

The three editor indexes operate on local slots and row numbers. They need no compiler or window state.
The editor supplies names and origins. Keep row construction in the editor.
Build and update indexes on the worker. Use caller storage. Preserve the active index until a replacement succeeds.
An incremental rename must give the same order and visibility as a full rebuild with the same closed folds.
Run each index test in a tree with only the standard library and the test source.
Focus follows outgoing links from one declaration. Build temporary adjacency lists before filtering hidden declarations.
Leave the input edges in place. The editor needs their target order for caller rows.
Keep one highlight buffer per Source projection. Growing the origin table can fill the temporary arena's current chunk.
Resetting to that point for each declaration then allocates and frees a new chunk for each highlight pass.

Use one parent for repeated domain names. Import the leaf and name the module after that leaf.
For example, `#import "std:binary/git/tree"` exposes `tree.commit_tree`. If a local `pack` shadows the import, use `git_pack :: #import "std:binary/git/pack"`.
A prefix check can report candidates. A maintainer decides whether a shared concept exists.
`command_line` and `slh_dsa` name single concepts. `git_pack` and `git_tree` name two readers of one format.
Keep `*_linux.fm`, `*_windows.fm`, `*_modus.fm` and other platform suffixes. A shared file prefix inside one private module is a different question.

| Owner | Responsibility |
|---|---|
| `std:lang/lexer`, `std:lang/parser` | Read text and build the native syntax tree. |
| `std:lang/source` | Define permanent identities, syntax categories, declarations, spelling and file metadata. Keep resolved bindings and temporary handles out of saved objects. |
| `std:lang/source/codec` | Encode and validate source objects and the program directory. Borrow verified payloads when the API permits it. |
| `std:lang/source/edit` | Describe replacements and splices. Check ordering, identity and conflicts before applying changes. |
| `std:lang/source/merge` | Merge scalar changes and reconcile ordered splice journals. Report a conflicting identity to the caller. |
| `std:lang/source/query` | Inspect object sizes and index syntax by identity. Trace paths through the resolved occurrences that the caller supplies. |
| `std:lang/source/workspace` | Check file catalogs and branch transitions. Read selected syntax, project the revision DAG and compact draft history. |
| `std:storage/pack`, `std:storage/database` | Authenticate immutable records and manage the physical database log. Revisions and their parent order belong to the source workspace. |
| `src/structured` | Validate compact documents, translate compact operators and materialize their syntax. Keep compact limits local to this adapter. |
| `src/checker` | Capture loaded inputs, reconstruct `Program`, resolve bindings, check scopes and validate edits. Discard checker state after its revision changes. |
| `src/commands` | Check CLI options and pins. Coordinate replay, validation, publication and export. |
| `std:devenv/{dependencies,symbols,folding}` | Rank links, search symbol prefixes and map visible rows. Keep Formula-specific adapters in `src/source_view`. |
| `std:devenv/history` | Manage local undo and redo. Find common ancestors for revision queries. |
| `src/source_view` | Share the selection across views. Prepare immutable projections on the worker. Handle input, layout, menus and camera changes on the interface thread. |
| `std:devenv/build/{profile,report,view}` | Share measurements, report readers and interface controls. Keep collection of compiler data in `src/inspect`. |

These are responsibility boundaries. Start with files in the parent when there is no independent API.
Do not move an internal type into the standard library merely to invert an import.
Use `Allocator` arguments, explicit lifetimes, deterministic iteration and independent tests. Keep shared algorithms in one implementation.

Keep immutable report data and producer callbacks separate from compiler adapters. Exercise the report reader without the `formula:` collection.
`tools/formulatool/src/commands/stdlib_boundary.fm` uses the token stream from `check.fm` for direct, aliased and relative imports.
It ignores comments and string examples. Check the normalized paths of direct imports.
Storage and its children must stay independent of language modules, developer tools and the interface.
The source model must stay independent of storage, the parser, its own adapters, developer tools and the interface.
The codec and workspace join these layers. Applying the model rule to them prevents that composition.
Exercise an embedded driver separately.
The original 34 exceptions are gone. Test the boundary in `tests/formulatool_stdlib_boundary.fm`.
`src/inspect` collects compiler data. `src/driver/inspect` starts the standalone inspector.
`std:devenv/build/profile/snapshot` owns the shared value types. The checker API exposes aliases to those declarations.
`std:devenv/build/report` owns reports and queries. The view requests optional inspections through `report.Inspections`.
A host can display a report without compiler callbacks. Test this case in `tests/build_report_host.fm`.

Other extraction candidates require evidence:

- Reuse `std:collections` for queues, maps, interning and differences. Extract `graph` traversal or `persistent` collections only after a second concrete use.
- Evaluate `src/buildcache` as another object-store consumer. Keep cache invalidation policy in the compiler.
- Use `std:os.rename_new` to publish a staged path without replacement. Check directory synchronization separately before promising durability.
- Compare `src/trace` with `std:trace`. Assess generic diagnostic records from `src/diagnostics` for `std:devenv`. Keep compiler messages and event consumers in `src/`.
- Keep `src/ir`, `src/backend` and `src/codegen` together for now. A public IR library needs an independent consumer and an explicit contract.

## Code projection

Source and Build ask `std:lang/highlight` for lexical byte spans, typed roles and delimiter depths.
The classifier takes the compiler's primitive-name predicate and does not check the program.
Source supplies the graph tokens. Build lexes a procedure on the inspection worker.
After tab expansion, Source wraps on grapheme boundaries and counts one cell per grapheme, as Build and the monospace painter do.
Prefer the last standalone space outside the indentation. If none fits, end the row at the cell limit.
The continuation indent and the visible cells together fit in CODE_ROW_WIDTH (94 cells).
The name's start column and each row's share of the name therefore fit in u8. Check this bound at compile time.
Keep byte lengths, line positions and pixel arithmetic in int. Wrapping bounds only the cell counts.
Keep CRLF as one line break. Bound the number of graphemes scanned per row and keep every grapheme intact, regardless of byte length.
Both views use the role and depth at the first byte of each grapheme after tab expansion.
Source records byte boundaries during wrapping and keeps them only when a cell uses more than one byte.
Keep one index per row, shared by its color runs. Build reuses the index from the inspection worker.
Measure widths in cells and pass borrowed text and boundaries to the painter.
Drawing a code cell must not scan the bytes after the glyph lookup.
The generated IR and assembly keep their printer-specific rules. The CLI maps the shared roles to its existing JSON strings.
The compiler does not classify text when it builds directly from FMDB. The interface paints the prepared rows.

## Three graphs and one compilation path

1. Syntax answers what exists. Preserve ordered source units, private scopes, spellings, comments, directives, inactive syntax in captured files and explicit inputs.
2. Semantics answers what a use denotes. `checker.Program`, `Type_Info`, `Symbol_Info`, `Syntax_Index`, `Syntax_Bindings` and diagnostics belong to analysis.
3. History answers what changed and from which parents. A revision references a snapshot. A view references a selection. A selection does not own the program.

Text enters through lexer and parser. Structured input enters through checked decoding and a direct syntax adapter.
For text replacements, the workspace must distinguish storage failure from invalid input without inspecting token flags.
Files, fragments and token ranges report E3001 for a refused lexer name buffer and E3180 for refused syntax nodes.
An invalid identifier break keeps E3370. A name buffer with the wrong byte range gets E3002.
Before parsing starts, failure returns no tree. Release private storage and leave caller storage with the caller.

Whole files and fragments take the same token list. Only the grammar at the root differs.
Report the first fault in token order, including a bad literal in a fragment that no later pass reads.
Parallel readers already retry the whole file if a chunk contains a bad literal.
Reject a token or node range outside the caller's storage before taking the slice.

File registration publishes the bindings and the output path together. If either allocation fails,
leave the file table unchanged. A worker can defer a parse. The coordinator must report its failure.
Build a synthetic module header and its source in one allocation. A missing suffix can remove declarations.

Before joining a directory entry to a source root, check that it stays one path component.
The loader, LPF, source conversion, embedded builds and migration interpret drive prefixes
and backslashes on all hosts. A name from a listing cannot change the directory that supplied it.
Keep explicit import paths separate. Their drive and separator syntax is intentional.

The implicit-ID form of role 16 is a stream of slots. Decode it directly into the consumer's token and node arrays.
The consumer supplies category tables. Only the adapter chooses native kinds. Never persist these kinds, padding or pointers.
Keep the arrays private until the decoder has checked every field, ordinal, root, attribute target and graph component.
Full catalog inspection checks unit declaration groups against the syntax links from `File.a`.
Each linked root must be a declaration. Its public identity and byte range must match the group in encounter order.
The operation table has one reader for the checker and the catalog. Resolve public root IDs to their physical locations.
Full catalog inspection visits each relocation in file order using the table's two sorted views.
Both endpoints must name input files. The public ID must no longer name a physical node or token in its origin file.
A retired destination remains valid. Release the syntax indexes after inspecting each file.
Use direct slots for dense IDs and a sorted index for explicit IDs. Do not reconstruct text or check bindings.
Lightweight directory, object and selective reads do not compare unit declarations with syntax links.
Use the caller's scratch allocator for decompression and visits. Explicit IDs need the identity index, even for an edited file inside a dense project.
Decode that file into persistent records and resolve its references once. Both paths use the same authenticated payload and field reader.
Both feed the same checker, compile-time evaluator, lowering, SSA optimization, register allocation, backends, output writers and linker.
Never perform AST → text → lexer → parser → AST on the structured path. Keep a spelling mirror for diagnostics and lossless export.
A trusted capture includes observed resources and definitions. Reject a missing resource or mismatched configuration. Do not resolve it on the host.

### Diagnostic settings in a captured project

The same portable database built in one directory and failed with A0001 in another.
The checker resolved the saved relative name against the current directory and read a different `.editorconfig`.
This also changed the work in the warnings pass during comparisons with text.

Keep the effective diagnostic settings from the text check in the graph configuration, by source file.
Use rule names and explicit severities. Include group settings and names that a linked pack can supply later.
Do not capture callbacks, pack order, command-line options, unrelated properties or the paths of parent configuration files.
The text check and capture must use the same observation. A second disk read can capture a different policy.

Use the same policy builder for both inputs. Replay never searches the host for diagnostic settings.
An empty set selects the rule defaults. Explicit command-line options still take precedence.
The directory holding a pinned graph does not own it. Its `lexicon.lex` must not select code to run.
Use built-in rules and [explicit packs](analyzers.md#discover-native-packs-without-a-build-program).
Only the text build cache needs the project's `pins.lex` path.
Keep the settings with their file through edits. When a declaration moves, the destination file supplies its settings.
The compiler owns this table. It belongs outside the syntax objects, storage layer and editor.
Check counts, file references, rule names, severities and uniqueness before using the table.
Reject missing configuration data. An old capture cannot prove which settings applied when it was checked.

Test both containers from two directories with conflicting settings. Remove the text project before replay.
Cover default rules, local overrides, inherited settings, explicit command-line options and a saved edit.
Compare diagnostics and executable bytes at one and sixteen threads. Include warnings in the timing comparison.

### Resource identity

The loader can borrow source text. A `#load` result has a different lifetime and identity.
Give each normalized path one writable address per image, including empty files. Repeated reads reuse it.
Give each `#run` its own copy of this storage. Writes in a run do not change the recorded input or seed later runs.
For text on disk, compare relative and absolute names from the loader's working directory.
Keep the original path for input reports and use the comparison path for resource identity.
Do not resolve links for this comparison. Check declared inputs before looking for a hit.
Virtual files and closed source tables keep their own paths.
Build paths in the caller's scratch storage. Retain the completed path and digest with the bytes before publishing the entry.
Failure to store a path must never substitute another resource, even in a closed source table.
Two names can refer to the same input buffer. The emitted image and the interpreter use the checked file identity
instead of the contents to keep their entries distinct. Apply this rule to closed text inputs and captured resources alike.

Portable capture relocates the resource path, which also determines the export destination.
Capture a disk resource under its comparison path so either request order produces one row.
If relocation rejects a resource, report its first normalized path. An allocation failure names no rejected path.
If a relative name from a captured source has no exact match, compare it from the capture's folder.
Use the virtual root as that folder for portable captures. Replay never uses the host working directory.
If an absolute load requested the original normalized path and relocation changes it, record that exact name separately.
Record the name even if a relative load read the same path first. Relative loads alone add no host paths.
The resource table stores these names as an optional sparse column in row order.
The source model owns one name index for captured resources. The loader stores normalized paths.
A stored path can be relative, including leading parent segments. Reject empty, non-normalized and NUL-containing paths.
An extra read name must be absolute, already normalized and free of NUL.
Require a root after a Windows drive prefix. A name such as `C:input` depends on the drive's current directory.
Reject any repeated key, including a collision between a normalized path and a read name.
Use the loader's lexical normalization, including Windows drive prefixes and UNC roots.
The codec checks the index before encoding and after decoding. Full inspection releases it before reporting the index digest.
Direct compilation keeps the decoded index for lookup. Export checks the same table when it reads the capture.
The index checks names as stored. It does not resolve a path against a capture root or check that the program requests it.
The checker resolves each request. Export checks the destination separately.
Both names select one resource and one writable address. Only an absolute request can use the additional name.
No name permits filesystem access during replay.
Only mutable text reads record absolute requests, including during lowering for an early `#run`.
Sealed inputs and native lowering use the existing entries without updating them.
Paths calculated from relocated loader metadata can use the relocated resource path directly.
Export uses the resource path alone. The extra name does not authorize an export destination or change the source text.
Source locations in generated code use the loader path. An absolute entry can therefore change a runtime diagnostic after relocation.
Compare executable bytes with the same logical entry paths and resource identities. Check the original spelling separately in the export.

Keep `source export` available to a pre-commit hook. `source export --check` must detect drift without writing.
Check for extra inputs before publication. An extra `.fm` file can alter the text build even if the expected files match.
Preserve the exact text of an untouched tree. Rebuild edited exports and compare their semantics with direct compilation.

## Worked operation: rename across modules

In `main`, let `helper.pair_make(19, 23)` have owner ID 10, occurrence ID 41 and target declaration ID 73.
These are illustrative IDs. A real request takes its ID from `source show`. A second use has its own occurrence.
Another module can declare `pair_make` with a different target ID.

For a reproducible case, run these commands from the repository root. The example uses `jq` to read command output.
The host compiler at `39d1cf67` emitted the values below for a portable debug capture of [main](../../../tests/compiler/multi/main.fm)
and [helper](../../../tests/compiler/multi/helper/helper.fm) on Linux amd64. Read the new IDs from each capture.
Keep JSON IDs as decimal strings. Do not truncate a 64-bit ID to a floating-point number.

```sh
out=$(mktemp -d)
pin=$(./build/formula source freeze tests/compiler/multi --portable -o "$out/base.fms")
./build/formula source show "$out/base.fms" --syntax-digest "$pin" --format json > "$out/base.json"
base=$(jq -er .snapshot "$out/base.json")
target=$(jq -er '.declarations[] | select(.path == "tests/compiler/multi/helper/helper.fm" and .name == "pair_make").id' "$out/base.json")
./build/formula source callers "$out/base.fms" --syntax-digest "$pin" --id "$target" --format json
next=$(./build/formula source edit "$out/base.fms" --syntax-digest "$pin" --base "$base" --id "$target" --set make_pair -o "$out/renamed.fms")
./build/formula source callers "$out/renamed.fms" --syntax-digest "$next" --id "$target" --format json
```

The example takes `snapshot` for `base` and the declaration ID of `helper.pair_make` for `target`.
The digest printed by `freeze` authenticates the input bytes. The base guards the edit. Interchanging them must fail.

| Meaning | Example in the sketch | Observed in the fixture |
|---|---:|---:|
| Owner: declaration of `main` | 10 | 4294967322 |
| Occurrence: token in the call | 41 | 6442450960 |
| Target: declaration of `pair_make` | 73 | 8589934614 |
| First argument: integer literal `19` | — | 4294967306 |

After renaming, compare all three reference IDs and the spelling of the target. An address or offset alone cannot establish identity.
Changing only `19` to `20` still type-checks, but the fixture checks for a sum of 42 and returns 1.
The merge example in [source storage](../data/source_store.md) deliberately separates successful validation from intended behavior.

1. Select declaration 73 and request `make_pair` against the expected base. Reject a stale base. Never rename by spelling alone.
2. The CLI and editor currently converge on `commands.check_graph_edit` in `src/commands/source_graph.fm`.
   Keep semantic validation in the compiler. Both clients use the same transaction implementation.
3. `checker.apply_syntax_items` changes the declaration and bound uses. Preserve 10, 41 and 73. Leave the unrelated declaration untouched.
4. Rebuild the candidate index. `syntax_bindings_preserved` must still map occurrence 41 to 73.
   Reject capture by a local homonym even when both declarations have the same type.
5. For a combined request, validate the intermediate rename before applying splices. A copied donor includes prior integer and rename changes.
6. Validate the whole candidate, scope, exportable inputs and prepared projection. On failure retain the previous head, selection and published view.
   Keep invalid drafts separate from publishable revisions. The compact prototype's invalid drafts are a usability case to retain.
7. Publish the immutable revision, then the projection. The new line reads `helper.make_pair(19, 23)`. Undo selects the old revision.

Use `edit.Splice` from `std:lang/source/edit` for `after`, `replace`, `delete`, `move` and expression replacement.
Call `edit.order_splices` before resolving anchors and donors against the original graph.
Pass half-open ranges to `edit.independent`. Adjacent ranges can coexist. Two copies can read the same donor.
A move writes its donor range. Reject it if another operation reads that range, even through a nested expression.
An `after` or `replace` copies the donor. A move retains descendant and token IDs. Retire all deleted occurrences.
Preserve expression precedence, indentation and token positions. Resolve line and column from the updated spelling.
Reject ambiguous spans and overlapping cuts.
For transfers between files of one module, reuse existing imports by resolved module identity. Reject conflicting aliases or missing external dependencies.
Do not silently expand automatic import transfer to another module. Test references to mutable globals and local shadowing.

## Editor and queries

Keep the current split: `Editor` sends `Request` to `Worker`. `process` and `update_graph` load and check off the UI thread.
`project_graph`, `prepare_view` and `publish_view` publish display data independent of the worker's scratch arena.
`Session` selects a `Checkpoint`. `Projection` owns rows, headings, symbols, folds and dependency indexes.
A physical row or a slot is local to one projection. Resolve persistent IDs again after edits and history navigation.

The 16 ms timer checks for work. An unchanged editor needs no layout or paint.
Only advance a visible map transition. Resume it when Source is visible again.
After releasing a reply or returning a draft buffer, the worker signals the editor.
Coalesce notifications, but keep the existing ownership checks for each mailbox.
Take the notification before reading a reply so a concurrent publication remains visible to the next tick.
The worker owns the draft deadlines. Closing, reserving a larger mailbox and draining queued saves must work without further input.
When Build is visible, check its progress and completions even if no editor request is pending.

The Data filter borrows space for one hexadecimal digest. Count the bytes left after replacing the selection.
Each digit needs a separate undo record. Let `ui.Text_Field` grow its history with the UI allocator and release it on close.
If history allocation fails, keep the edit and the field's normal undo boundary.
Each undo or redo that changes the prefix invalidates earlier worker replies.

- Build incoming `users` and outgoing `uses` from resolved occurrences. Collapse duplicate diagram links, retain occurrences for reference queries.
  Ignore self-links in the diagram. Keep isolated and folded declarations. Distinguish same-name modules by identity.
- Keep checked occurrences in `std:lang/source/query`. The checker collects them after checking. The persistent model does not store them.
  Supply declarations in ID order for lookup and occurrences in source order for traversal.
  The compact adapter reads declarations and bodies in their original order. Map result slots back to that order after the query.
  Keep direct links separate from paths. Compact direct links include each matching declaration once in declaration order, even for a self-link.
  Free owned query results with their returned slice length. An empty direct result owns no allocation.
- Trace shortest paths in source order. Keep the connecting occurrence at every step. Reverse traversal follows the same occurrences.
  Keep the root at entry zero. The CLI reports it separately. A cycle cannot add it to the list of reachable declarations.
  The default CLI depth is 8. Report truncation only when the requested depth hides a declaration.
  Size path storage from the deepest reached declaration. A large requested depth on a small graph must not cause a large allocation.
- Focus follows the transitive closure of a root ID. Recompute it after changes. Exclude hidden callers.
  An unused import adds no link. Unchecked generic bodies, inactive branches and unbound uses do not establish checked dependencies.
- Keep zoom 0 code, 1 symbols, 2 modules, 3 overview. Keep the current position and velocity on reversal.
  Keep all visits until the next map session or projection change. If the history cannot grow, keep the current symbol.
  Resolve hover against the destination. Paint blue incoming and violet outgoing borders separately from the fill while the grid unfolds.
  Preserve the 1–19, 20–99 and 100+ symbol legend, the exact count on hover and the visible module path.
  Keep space for moving links. Expand detail rows between source lines. Test midpoint colors and links in both directions.
- Keep the Formula logo, syntax colors, symbol icons, scope guides, nested folds, settings, search and context menus.
  Limit frame work to visible items. Do not read files, sort the graph or rebuild indexes on the UI thread.
  Navigation, zoom, folds and Focus create no revision. Preserve saved-copy read-only behavior.

### Small windows

Source, Data, Build and Map share a window. Use the destination Code layout to count complete rows when navigating to Code.
An explicit navigation to a declaration reveals its identifier. Keep the heading selected for commands and edits.
Show the heading with the identifier if both fit. If the target is a detail or an occurrence, reveal that row instead.
If the declaration stays the same, keep the current occurrence.
If only the identifier is visible, move from that row on the next arrow key.
When Code loses rows, keep the selected heading's identifier visible if it was visible before the resize.
Use folded positions even if the heading was already off screen. Keep the scroll position if the identifier was hidden.
If another pane covers all Code rows, close that pane when returning to the target.
Free scrolling can leave the selection outside the viewport. An idle frame must not bring it back into view.
In Overview, changing the column count changes the row of every module.
Keep the first visible module in the new first row when possible.
If the selected module was visible before the resize, scroll only as far as needed to keep it visible.
A resize must not reset a deliberate scroll away from that module. Apply the same rule when only the row count changes.

The Symbols cursor is a search candidate while the user edits the prefix or browses the results.
When navigation changes the declaration in Code, synchronize the filtered list by declaration identity.
Two modules can declare the same name. The source position disambiguates those entries in the sorted index.
Keep the prefix. If it excludes the new declaration, clear the highlight. Do not select an unrelated search result.
Reuse the index lookup for rename. Search only when the target or the index changes, without scanning or allocating in a frame.

Reserve space for one complete row and its controls. In a narrow window, shorten labels and then use the existing icons.
Give controls disjoint hit areas. Keep the system caption and its drag area clear.
In Data, shorten the count label to keep the numbers visible beside the system caption.
If an object has no link to Code, use the full detail line for its path or size.
Keep the full size labels when they fit. Omit the saved size if it is zero.
If the sidebar leaves too little room for an editor, show one pane at a time. Return to code after selection.
Keep the draft, focus, selection and navigation history across a resize. Cancel a press if the target moves before release.
Place the command bar below the view switch if the description field cannot show a word beside it.
During a map transition, show a resize notice if either level lacks space for a complete row. Keep the return to Code available.

Size the Code gutter from the unfolded row count. Each numbered line occupies one row.
Detail rows can overestimate the width, but this bound stays stable during scrolling and local folding.
Keep the original width when the digits fit. Use the same offset for painting, editing and fold clicks.
As the gutter shrinks towards Map, omit a number if it no longer fits beside the fold control.
The link count already identifies an empty column. Leave that column clear instead of adding a clipped message.
Keep the full value for copying when a label shows only its prefix.
Use one short resize instruction that fits on one line at 360 logical pixels, including when the close actions are hidden.
Name the failed operation in the error. Saving a draft and publishing a revision share the database writer, but they are separate actions.
Keep the specific diagnostics for conflicts, recovery and failures before the database write.

Exercise Code, Symbols, Modules, Overview, Data and both history tabs at 360 by 240 and 480 by 380 logical pixels.
Check the full resize instruction at 360 by 190 during a failed close.
Check the transition at 599 and 600 pixels, a wide window and the native Windows caption.
Check that Code reveals the target after a resize in another view and that each view retains its own Windows drag area.
If there is too little space to act safely, show the resize notice and keep the pending input.

## Qualification gates

### Allocation failures

The caller can keep using a revision after a failed edit, merge, query or history operation.
Publish a replacement only after its storage is complete. A failed operation must release temporary storage and return no partial result.
Test a sparse file replacement with the old handle still live. Check both inputs of a merge and both parents of a merged revision.

For each fixed fixture, count allocations and resizes on a successful run. Repeat with each smaller allocation budget.
Require an actual allocator refusal at each smaller budget. A failure before that request tests a different path.
Check the result, the original inputs and the live allocations after each run. Include the first successful budget.
An arbitrary loop limit can miss a new allocation. Keep exact counts only where the number itself is a contract.

### First extraction: measured baseline

The public syntax ID contract lives in `library/lang/source/identity.fm`. Its independent fixture is `tests/source_identity.fm`.
The checker still owns physical slot lookup, relocation, scope checks and the capture adapter.
The first measurement compared the packaged compiler at `39d1cf67` with `f18fac65`, after the Git, ELF and identity changes.
Seven alternating pairs gave medians of 11,540,992,506 and 11,563,333,386 user instructions (+0.19% total).
This comparison includes all three changes. It does not isolate a single helper.

A sample profile at `f18fac65` attributed 5.36% to `frozen_read_u32` and 5.33% to `std:bytes.read_bytes`.
The table reader at `1bc2c7b2` checks the entire token or node table before reading fixed little-endian fields.
The comparison below isolates that change. Each row gives the counts for a pair in execution order.

| First compiler | First instructions | Second instructions |
|---|---:|---:|
| scalar | 11563333257 | 10128650232 |
| table | 10128650183 | 11563333536 |
| scalar | 11563333736 | 10128650415 |
| table | 10128647835 | 11563333141 |
| scalar | 11563333179 | 10128650207 |
| table | 10128650530 | 11563333848 |
| scalar | 11563333651 | 10128650122 |

Median: 11,563,333,536 versus 10,128,650,207 user instructions (−12.41%, seven wins).
This measures the entire command, including output formatting. Other jobs shared the host. Do not infer a wall-time improvement.

- Host: workhorse, Linux amd64. Build each compiler in the Nix shell with `--release --cache never` and its own commit definition.
- Corpus: the 90,456,483-byte portable compiler graph from `39d1cf67`. BLAKE3: `c052f739c9eef8e8978c0080465b155b24b19dc8e452806de6b6dd99ca936f21`.
- First compare each full JSON output to the packaged reader. Then alternate order, with a warm filesystem and no compilation cache lookup.
  Run `taskset -c 3 perf stat -e instructions:u "$compiler" --threads 1 source show "$graph" --syntax-digest "$pin" --format json >/dev/null`.
- JSON: 32,878,599 bytes, 12,783 declarations, SHA-256 `29c1940b020ca768f4d1cdda3cd1fdf25b01a2c2a8c72f788fa37ec1d0407efd`.
- Rebuilding the pinned graph in release mode at 1 and 16 threads reproduced the packaged executable.
  All three SHA-256 values were `21c827887b8f96679ca719b00129ee6e8c52f1a81fe9ab87a6665b6daf7c783f`.
- The two-module example produced byte-identical initial and renamed snapshots. A stale base left no output.
  `tests/structured_snapshot.fm` also truncates a token and a node record and recomputes each external pin to exercise the reader.

### Empty relocation table

The compiler graph at `39d1cf67` has no moved occurrences. Resolve its IDs directly when the table is empty.
The profile of `e3644daa` still contained binary searches in that case.
With the same corpus and protocol, seven alternating pairs gave medians of 10,230,704,415 and 10,169,349,924 instructions.
The direct return saved 0.60% of the entire command. Both JSON outputs matched the baseline byte for byte.
Keep the nonempty case separate: the inverse index must still reject private destinations.

### Release criteria

1. Run the model, codec and query tests with only `std:` available. Check exact bytes, identity and failure cleanup.
2. Rebuild Formula from a portable capture without its source tree. Compare diagnostics, exported files and executable bytes with the text input.
   Change compiler-only state such as loader grouping. Check that the same schema still produces the same capture.
3. Keep compact file, module and project tests while `source import` writes FMS v4.
   Any replacement must preserve comments, identities, edits and the documented CLI workflows. Update the guide, package and hook together.
4. Verify sharing across revisions, divergent branches, both ordered parents and recovery after an interrupted publication.
   Run the [storage failure matrix](../data/source_store.md) with concurrent writers and with allocation failures.
5. Check that the editor uses the published revision for inspection, export and compilation. Resume a draft only on explicit request.
6. Measure changed objects, bytes written, peak memory and latency on the compiler, large procedures and repeated copies. Keep timing opt-in.

The 50 ms target for semantic validation requires incremental checking.
Track dependencies on generated types, bindings, diagnostics and effects before reusing a checked body.
Compare [incremental results](../data/source_store.md#semantic-queries-during-a-transaction) with a clean check.

Run targeted tests first: `tests/structured_*.fm`, new standalone library tests, `formulatool check` and `docs-verify` for public examples.
Before publishing the replacement, run the full suite, fixed points in debug and release, and determinism checks with one and sixteen threads.
Use `formulatool package --structured --commit <revision>`. Extract into an empty directory.
Check `compiler.fms` against its external pin. Rebuild, compare bytes, save a draft, resume and repeat on an independent host.
See [delivery and recovery](structured_source.md#delivery-and-recovery) for virtual paths and package invariants.
