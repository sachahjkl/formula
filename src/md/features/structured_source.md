# Structured source and content-addressed programs

For the next implementation, follow [source architecture](source_architecture.md) and [persistent storage](../data/source_store.md).
Those decisions supersede the open choice of profiles and the initial storage granularity below.
Keep the experiments and their counterexamples as requirements for the replacement.

**Design under implementation.** Keep one Formula language with two source representations: `.fm` text and a persistent syntax graph.
Give a person and an agent the same operations on the same checked revision.
Let either one open a program at a declaration, change it in isolation and bring the result back to the project.

This is an experiment under the [language freeze](../../../ROADMAP.md). It adds no language syntax and makes no format compatibility promise.
The [first executable slice](#first-executable-slice) and [closed project prototype](#closed-project-prototype) describe the implementation. Other examples describe the longer-term design.
See the [command guide](../../../docs/structured-source.md) for a runnable example.

## The case that decides the design

A developer opens `layout_compute` and expands the procedures it calls, across three modules.
An agent tries a different allocator in that slice. Another agent renames a helper and moves it to a new module.
The developer keeps reading the first revision. All three can build their own revision.

When the results arrive, the developer wants answers to four questions:

1. Which declaration moved? Which calls now reach a different implementation?
2. Can I keep the move and only one of the allocator changes?
3. What else must change to build that combination on Linux and Windows?
4. Can I run the old program again after both branches have advanced?

Today a file path and a byte range lose their meaning after the move. A qualified name can fail even before the move.
A content hash can recover the old bytes, but cannot tell us which of two identical helpers moved.
We need separate answers for identity, content, binding and history.

A small counterexample already lives in [the file privacy test](../../../tests/private_file.fm).
In one module, [first.fm](../../../tests/private_files/first.fm) has a private `grow` that adds one.
[second.fm](../../../tests/private_files/second.fm) defines the module's `grow` that doubles its argument.
[third.fm](../../../tests/private_files/third.fm) has a private `grow` that subtracts one.
The three calls to `grow(10)` return 11, 20 and 9. `formula impact tests/private_file.fm private_files.grow` reports an ambiguous declaration.

A continuous view must show all three definitions. Selecting any call must identify exactly one of them.
Moving `first` into the scope of `second` can silently change the result from 11 to 20. Both versions type-check.
**A successful type check alone cannot certify a move.** Compare bindings before and after the edit.

## Evidence from Modus

The following observations refer to Modus revision `75bb7574e`. Its [original intent](https://github.com/sachahjkl/modus/blob/75bb7574e7a5c22d072b4c7adbafe9ed5a13e127/src/md/features/codebase_ast.md) describes the earlier editor.
Two different formats survive in the source.

- [`modus:ast_codebase`](https://github.com/sachahjkl/modus/tree/75bb7574e7a5c22d072b4c7adbafe9ed5a13e127/src/library/modus/ast_codebase) stores `MODASTCB`.
  A `Node_Id` indexes a local pool. A definition has a BLAKE3 digest. A separate table associates names with definitions.
  The hash walk assigns lexical slots to local bindings. `Def_Ref` carries the digest of the referenced definition.
  Editing a body propagates new hashes to callers. The editor supports typed holes and projects the tree into editable tokens.
  The language has 13 node kinds. Its emitters target C and Lex. The pool index does not survive arbitrary edits as a durable identity.
- [The Formula application `code`](https://github.com/sachahjkl/modus/tree/75bb7574e7a5c22d072b4c7adbafe9ed5a13e127/src/modules/applications/code) stores `MODFMAST`.
  `formula_ast.fm` models procedures, structures, enumerations and constants. Expressions, type annotations and some bodies still contain text.
  `decl_recompute_hash` reads those strings. Changing a parameter spelling in an expression can change its hash.
  `main.fm` writes a whole module object and emits source for language analysis. Calls do not select immutable definitions by digest.
  `formula_editor.fm` projects a whole module, folds declarations, navigates to definitions and keeps up to 32 undo snapshots.
  An edit after undo truncates the redo sequence. Storage generations can preserve older module bytes independently.
- [Modus workspace storage](https://github.com/sachahjkl/modus/blob/75bb7574e7a5c22d072b4c7adbafe9ed5a13e127/src/md/features/workspace_storage.md) separates mutable workspaces from immutable `MODTREEC` snapshots.
  It provides a useful host for objects. It has no knowledge of Formula binding, scope or merge conflicts.

Keep the first model's separation of content and names, the second editor's direct manipulation and the store's distinction between drafts and snapshots.
Neither binary format can express a complete Formula project. Neither editor records a persistent graph of alternative declaration revisions.

[Unison](https://www.unison-lang.org/docs/the-big-idea/) shows what immutable references buy: old callers survive a replacement and upgrades can proceed in stages.
Its [treatment of recursive groups](https://www.unison-lang.org/docs/language-reference/hashes) avoids circular hash definitions.
Formula also has named types, mutable global storage, foreign linkage and compile-time observation of source.
Those facts limit which names and identities we can erase.

## What an address means

A declaration is the usual unit of selection, exchange and history. A module remains the unit of shared scope.
A source unit carries the rules that currently belong to one file. A view chooses what to display.

| Question | Representation | Lifetime |
| --- | --- | --- |
| Which declaration did I edit? | Persistent declaration ID within a project lineage | Across moves, renames and revisions |
| Which occurrence did I select? | Declaration ID, occurrence ID and base snapshot | Across edits that preserve that occurrence |
| What exact source did I receive? | Digest of a lossless source object | Immutable |
| What does this name denote here? | Checked binding in a specific snapshot and configuration | Until an input changes |
| Which implementation and dependencies did I select? | Digest of a resolved definition or recursive group, plus member slot | Immutable within the encoding version |
| Which project did I build? | Project snapshot digest and build inputs | Independent of branch names |
| How did the project get here? | Revision with a snapshot and zero or more parent revisions | Immutable |

A branch is a mutable reference to a revision. Two commits with different parents can select the same snapshot.
Keep author, time, branch names and editor layout out of source content. Opening, sorting or folding a view creates no program revision.

### Identity under editing

Allocate IDs outside the compiler's temporary arenas. Never derive them from paths, names, source offsets or a traversal number.
Keep occurrence IDs in a separate map so identical syntax can share storage.
Two uses of `x` in `x + x` need two selectable occurrences even if they share one immutable leaf.

- Move or rename: retain the declaration ID. Preserve the IDs of subtrees moved with it.
- Copy: allocate fresh identities. A subsequent edit of the copy cannot edit the original.
- Replace: retain the enclosing declaration when the operation identifies it. Retire deleted occurrences. Refuse edits to retired IDs.
- Split or combine: record the old and new IDs in the operation. Ask which declaration continues the old identity if that choice affects clients.
- Import plain text: use an existing identity map when available. Otherwise establish a new lineage. A similar body is evidence for a suggested match only.

An immutable snapshot maps identities to exact objects. A request for an old revision follows that map, never the current branch.
Keep random IDs out of code generation order, mangling, runtime type numbers and debug paths.
Independently importing the same `.fm` tree can produce different editor IDs. Its source digests and compiler output must still agree.

### Content addressing at two levels

**Source objects** retain the syntax that people can edit. Preserve literal spelling, comments, documentation, attributes, directives, inactive arms and their order.
Preserve enough trivia to reproduce untouched files byte for byte. Attach comments to explicit token boundaries.
A change to a comment changes the source digest. It does not automatically invalidate all machine code.

**Resolved objects** describe a checked selection. For eligible definitions, encode local references by lexical binding and external references by the selected target.
Keep an ordered mapping from each use to its target, including the selected overload. A set of dependencies loses information: `f(g(x))` differs from `g(f(x))`.

Consider these definitions:

```formula
square :: proc(x: int) -> int { return x * x }
fourth_power :: proc(x: int) -> int { return square(square(x)) }
```

In a configuration where the names have no other observable role, the resolved objects can look like this.
The labels stand for digests. The notation is explanatory.

```text
A = procedure(int -> int, multiply(parameter 0, parameter 0))
B = procedure(int -> int, call(A, call(A, parameter 0)))

snapshot S0: square ID -> A, fourth_power ID -> B
snapshot S1: square ID -> C, fourth_power ID -> D = ... call(C, call(C, ...))
```

An edit to `square` can leave the source object for `fourth_power` intact. Its resolved object changes because its calls select `C`.
A pinned reader of `S0` still reaches `A`. This avoids rewriting every caller's source on each edit.
Within a normal Formula build, re-resolve by the existing language rules. Never silently keep an old callee when the text binds a new one.
Selecting two versions of one dependency inside a program requires an explicit, representable module arrangement.

Start with an exact conservative encoding. Elide a name only after proving which observers cannot see it.
Parameter names can participate in named arguments. Field names, reflection, linkage, `#location`, procedure names and generated source can expose spelling.
Alpha normalization is useful for comparisons even when it cannot justify reuse.
Equality of encoded trees makes no claim about the equivalence of arbitrary programs.

**Sharing bytes never merges language identities.** Named `Position` and `Velocity` records remain distinct even with identical fields.
Two equal global initializers can allocate different storage. Two procedures can have observable addresses.
Record nominal references, storage ownership and exported identities in the checked context.
If a dependency cannot be described completely, retain its source and require a fresh check.

### Recursion and incomplete knowledge

Compute strongly connected components of the resolved dependency graph. Hash components in dependency order.
Encode internal edges by member slot and external edges by component digest and slot.
Start with deterministic member order from canonical source units and declaration order.
Reordering members can then change a group digest. Accept that missed sharing before attempting a canonical graph labeling algorithm.
A change to one member invalidates the group. Reject illegal cycles with the ordinary checker.

Keep source references, checked uses, compile-time inputs and possible runtime calls distinguishable.
An indirect call can have unknown targets. An inactive branch has syntax without a checked target in this configuration.
A draft can have unresolved names. Expose incomplete coverage to queries. Never turn a missing edge into proof of independence.

## What survives when physical files disappear

Preserve the [language rules](language.md) and [module model](modules.md) in both inputs.

For direct FMDB builds, authenticate the catalog and program tables before scheduling file decoders.
Each file reference ends a disjoint range. Reject gaps at the end, reversed boundaries and mismatched keys.
A decoder must consume its entire range. It owns its scratch storage and writes only its original file slot.
Use the compiler worker arenas so the files survive the join. Retry unfinished ranges in the main arena.
Validate the combined graph after the join. A pack without ordinals still needs a reverse walk.
A direct build owns the decoded graph and keeps the input bytes alive in the program arena.
Transfer its mutable tables to the checker once. An editor or a repeated replay still needs an independent copy.
A user can hide source units in a continuous view. The build still needs their meaning.

| Existing observation | Representation in the structured input |
| --- | --- |
| `@(private = "file")` and local import aliases | Retain a logical source unit with its own bindings and visibility. Preserve shadowing. |
| Module membership and relative imports | Keep the collection, module path, unit path and import spelling. Resolve against the selected project tree. |
| Target suffixes, build tags and `#if` | Keep all alternatives. Apply the same selection rules as the text loader for each target. |
| Declaration order, startup, teardown and compile-time insertion | Record canonical unit and declaration order. A move that changes this order is a program edit. |
| `#file`, `#line`, `#location`, `#caller_location` | Use the canonical source projection and logical paths. A view maps those places back to its visible occurrences. |
| `#load`, build inputs and resources | Record the declared path, bytes and provenance. Retain non-Formula objects with the project. |
| `#code`, `#insert`, `#run`, `#config` | Preserve original syntax. Track expansion sites, generators, configuration and observed inputs separately. |
| Foreign names, exports, reflection and debugging | Preserve observable names, calling conventions, layouts and source maps. Check the public surface after a rewrite. |

A virtual view can show one declaration twice and a declaration can appear in no view.
Neither choice changes `#line`. A real insertion above a declaration in its canonical unit can change `#line` and therefore program output.
Formatting is an edit when a program observes its locations.

For generated code, retain both the expansion location and the producing expression. Direct an edit to the generator or its input.
A generated occurrence without a writable origin is read-only. Running a generator requires the same authority as running it from text.
See [metaprogramming](metaprogramming.md). A query that promises no execution must report absent generated facts.

The first implementation keeps logical file scopes. Removing them, introducing pinned calls in the language, or changing name lookup requires a separate language decision.
The three `grow` declarations show why flattening a module into a single string fails.

## Two readers, one compiler

```text
.fm bytes -> lexer -> parser ----------------------+
                                                   v
source objects -> validate -> materialize -> canonical source unit
                                                   |
                                 ordinary checks and instantiation
                                                   |
                                 IR, code generation and linking
```

Keep the common boundary before semantic checking. A structured input must never supply trusted type IDs, symbol indexes, layout decisions or prechecked IR.

[The loader](../../checker/loader.fm) already has `load_synthetic_file` for in-memory text and `commit_source_file` for a parsed file.
Use a canonical text projection only as a differential oracle and for source consumers. Exercise normal module discovery, tag selection and input accounting.
A synthetic file alone does not model all of these. Keep the text reader as a permanent independent reference.

For direct ingestion, construct the same logical unit after validating the structured syntax. Materialize token spellings, spans and node ranges where a consumer needs them.
[The parser](../../../library/lang/parser/parser.fm) stores source, tokens and nodes together. `Ast_Node` has a 48-byte layout with kind-specific field meanings.
Existing checks and [rename](../../checker/rename.fm) read token positions and source slices. Inventory those reads before changing the boundary.
A binary dump of these structs freezes arena indexes, compiler layout and incidental parsing decisions.

Derive all parser summaries again, including imports and possible compile-time work. Validate child roles, source spans, list order and declaration attributes.
A payload that presents one source spelling and a different tree must fail. Derive both from one authoritative lossless representation.
Compare direct ingestion against reparsing its projection before trusting the reader on a new syntax kind.
Keep large identity maps, history and indexes out of the hot compiler records. Ordinary text builds must require no database or editor process.

The normal text parse records call and argument ranges for `#caller_code`.
A call in a length or specialization argument can use the same inspection.
FMDB keeps these ranges with the syntax. For compact documents, derive
them from emitted token positions. Include the callee and the closing
parenthesis in a call range. Include explicit grouping in an argument
range. Exclude the name of a named argument and the comma that follows it.
If the argument is itself a call, its argument range takes precedence.
Do not add ranges to unrelated nodes in place of the parser's optional
inspection spans.

### Reference streams after a rename

A direct rename preserves node and token identities. It can still change an active branch in another file.
Validate both ordered reference streams against current bindings, including shorthand and scope-only uses.
Only a complete match permits copying the checked parent streams directly into the child arena.
If either stream differs, rebuild both from current declarations and spans. Never keep a slice into the parent index.
Splices and relocations use the ordinary reconstruction path.

### Declaration plans after a direct rename

The serial semantic index reverses direct calls already recorded for context propagation.
Record expansion calls, local context calls and concrete service targets separately when context propagation omits them.
Map specialized procedures to their templates on both sides of an edge. Take the union of their dependencies.
Keep intermediate symbols for local procedures so invalidation can reach their source callers.
Keep declaration positions and edges in the index arena. The checked program does not survive in the index.
Use a symbol slot to locate a candidate in constant time. Check its current file and declaration node before consuming it.
Rebuild a template's nodes from the child when a preceding edit moves their source spans.

Use the child token offsets to invalidate every touched declaration, including a change to its name.
Follow reverse edges with a work list. Mark each declaration once, including declarations in files with no edited tokens.
Count direct edits and additional invalidated callers separately. Count retained parent declarations only in files with edits.
Keep the previous checks for other edits. If the rename proof or declaration identity is missing, decline reuse.
This proof permits reuse of syntax plans only. It does not cover all inputs to the checker or establish semantic equivalence.

### Direct caller invalidation (167664a5)

A regression renames a procedure to both shorter and longer names. Only one of two concrete inner instances calls the changed procedure through a bridge.
The union invalidates both outer uses, including the recursive callers. The independent template shares the edited file.
Three procedures contain edits, seven callers lose their plans and two procedures in the edited file retain theirs.
The test also checks reversed edits, an older parent, shifted diagnostics, local context and expansion calls at one and sixteen threads.

Reject the extra syntax traversal. It followed non-call references and raised the median edit without projection from 332.29 to 358.10 ms.
The replacement uses recorded call edges. Separate instrumented runs on a shared host measured 23.02 and 1.04 ms to construct the two indexes.
The second index has 20,763 symbol slots and 72,501 edges. Its three arrays occupy 539,164 bytes, excluding arena alignment.
Median propagation took 0.117 ms for an indexed edit and 0.050 ms for build replay.
The twelve driver renames each touch two procedures, invalidate four further callers and retain three procedures in edited files.

On a reserved host, compare 87a51238 and 167664a5 in A–B–B–A order on the same frozen driver.
All 48 comparisons match the full diagnostics, inputs, imports, modifications, procedures, both call graph directions and executable bytes.
The two candidate runs also match the reference output digests and database bytes.
Medians in milliseconds across 24 trials per version:

| Operation | 87a51238 | 167664a5 |
| --- | ---: | ---: |
| Incremental edit without projection | 332.65 | 333.73 |
| Incremental procedure bodies | 107.03 | 107.91 |
| Incremental check | 150.92 | 151.49 |
| Full check | 181.94 | 182.83 |
| Incremental build | 349.59 | 351.18 |
| Full build | 377.63 | 381.64 |

The worker used 0.104% more instructions. The paired median check increased by 1.18 ms.
Only six of 24 paired checks improved. Both versions reused 788 answers and 490 specialized bodies per rename.
Selective invalidation improves plan selection in the regression. It gives no measured speedup on this corpus.
The 50 ms target still requires reducing work inside procedure bodies.

### Rejected local binding positions

An unchanged procedure can resolve a name differently after a conditional declaration changes.
The regression in `tests/semantic_local_bindings.fm` changes the active definitions without editing the graph.
It covers a shadowing declaration in a small scope and a collision between `azaaa` and `abaaa` in a larger scope.
Always compare the current name. A matching older slot alone cannot exclude shadowing.

Two experiments shared the selector position table with identifiers. Both kept current local numbers, types and warning marks.
The first checked every newer small-scope binding and the current hash bucket head.
On the twelve driver renames, the helper and ordinary lookup took 2,058 of 33,513 instruction samples.
Ordinary lookup alone took 1,545 of 32,877 on e1c9e574.
The second experiment accepted only the newest small-scope slot or the current bucket head and expanded validation at both reference sites.
It reused 195,889 to 195,901 lookups per rename. Removing the newest-slot check changed warnings and executable bytes.
Removing the name check changed executable bytes and scope references.

Compare e1c9e574 with experimental tree 00285e970bfb2c26ced4e5ff1951280e2204e373 on reserved workhorse.
Use the same twelve renames in A–B–B–A order at 16 threads with the machine procedure cache disabled.
All 48 incremental builds matched full diagnostics, inputs, imports, modifications, procedures, both call graph directions and executable bytes.
The worker used 0.436% more instructions. Medians in milliseconds cover 24 samples per version.

| Operation | e1c9e574 | Experiment | Faster pairs |
| --- | ---: | ---: | ---: |
| Incremental procedure bodies | 105.81 | 106.48 | 6/24 |
| Incremental check | 149.65 | 150.94 | 9/24 |
| Full check | 180.66 | 181.79 | 10/24 |
| Incremental build | 349.02 | 353.75 | 11/24 |
| Full build | 383.03 | 383.73 | 7/24 |

All 64 alternating builds of the experimental sources matched the one-thread reference.
The release compilers took 394.75 and 394.80 ms respectively. The experiment won 14 of 32 pairs.
Separately, `formulatool measure --self-build` verified the experimental fixed point and uncached images after 120 warmups.
For 302,889 lines, 80 samples gave a median of 394.800 ms (767,196 lines/s). None met the 302.889 ms budget.
Reject both implementations. Validating each lookup still visits every reference and adds work to ordinary checks.
Future reuse must amortize validation across multiple references before entering expression dispatch.

### Group dependencies before checking a predicate

For a single return of comparisons joined by logical operators, keep a flat list of sites.
During capture, group reads by parameter and direct field. Discard these temporary identities after grouping.
Keep only source nodes, group positions and primitive leaf types. Require the ordinary check to confirm every annotation.
Replay only unchanged syntax. Exclude integer edits, custom operators, generated nodes, captures and promoted fields.
Resolve one representative per group against the current scope and layout before publishing any annotation.
Require the same primitive leaf type. A changed record offset is safe because the current field supplies the offset.
An invalid last group must leave all earlier sites untouched. Keep the ordinary checker for the entire body on failure.
Short-circuit operands contain only parameter reads and literals. They cannot write state or call a procedure.

### Grouped predicate measurements (978449c6)

The regression covers 513 comparisons of one parameter and two records with the same field name.
An isolated case checked 512 distinct fields. Both cases matched full images at one and sixteen threads.
Grouping by field alone changed the image and the scope references. Omitting the last type check lost E4102.

For a focused test, extend the repeated chain to 2,049 comparisons. Pin a release test to processor 6.
Capture the same plan in both versions. Disable only replay in the control. Time only `checker.check_frozen` at one thread.
Run 32 checks per series in A–B–B–A order. All 128 images matched the parent.
Median time fell from 280,492 to 173,245 ns. This synthetic case measures a single repeated dependency.

On reserved workhorse, compare the release workers from e1c9e574 and 978449c6 on the same twelve driver renames.
Run A–B–B–A at sixteen threads with the machine procedure cache disabled.
All 48 incremental checks matched full diagnostics, inputs, imports, modifications, procedures, both call graph directions and executable bytes.
Each candidate rename resolved 34 groups for 78 reads in 14 bodies. Replayed bodies increased from 788 to 802.
Medians in milliseconds cover 24 samples per version.

| Operation | e1c9e574 | 978449c6 | Faster pairs |
| --- | ---: | ---: | ---: |
| Incremental procedure bodies | 106.19 | 106.59 | 8/24 |
| Incremental check | 150.55 | 151.17 | 10/24 |
| Full check | 181.60 | 181.83 | 10/24 |
| Incremental build | 355.95 | 352.90 | 15/24 |
| Full build | 389.01 | 387.40 | 13/24 |

Worker instructions increased by 0.0023%. The driver shows no consistent speedup. Keep grouping for long repeated predicates.
All 64 alternating builds matched the one-thread reference. Median times were 394.95 and 395.30 ms respectively.
The candidate won 15 of 32 pairs. Separately, `formulatool measure --self-build` verified the fixed point and uncached images.
After 120 warmups, 80 samples gave a median of 392.800 ms for 303,000 lines (771,385 lines/s).
None met the 303.000 ms budget. The throughput check exited with status 1.

### Validate calls before publishing inferred locals

The file binding index rejects a changed declaration or signature. It does not publish a symbol for an individual body.
For a complete sequence of direct calls and inferred locals, retain the primitive parameter and result types.
Group calls by declaration only after ordinary resolution has proved every argument, initializer and return.
Require the same spelling at each grouped call. Exclude aliases, indirect calls, loops, custom operators and edited calls.
Keep primitive arithmetic, assignments and branches in their checked order. Preserve the flow journal at every join.
Check the source range at capture. Workers must reserve space for all locals and all calls, including repeated calls.
Validate the current parameter types and one complete call per group before publishing the first local.
The same exact primitive inputs and results determine each inferred local in declaration order.
Keep local slots relative to the current procedure. Never store a previous program's symbol in the plan.
Publish every use, context edge and effect at its own call site. A failed dependency leaves the whole body available for ordinary checking.

### Call group measurements (f4aa032f)

The regression checks ten calls to three procedures, local shadowing, branches, a shifted local base and a change of target.
Removing the input type check lost E8001 when the parameter changed from int to u64.
Omitting per-site effect checks lost ten context edges. A larger case checked 128 calls, 64 targets and 129 locals.
An isolated variant checked 2,048 calls to 1,024 targets. Images and edge counts matched at one and sixteen threads.

On reserved workhorse, pin a release test to processor 6. Time only the single-threaded `checker.check_frozen` call.
Use 1,024 calls to eight targets with one local per result. Disable only grouped resolution in the control.
Run 32 checks per series in A–B–B–A order. All 128 images and context edge counts matched the parent.
Median time fell from 300,953 to 212,789 ns. This case measures repeated targets.

Compare the release workers from 978449c6 and f4aa032f on the same twelve driver renames.
Run A–B–B–A at sixteen threads with the machine procedure cache disabled.
All 48 incremental checks matched full diagnostics, inputs, imports, modifications, procedures, both call graph directions and executable bytes.
Each candidate rename grouped four calls to four distinct targets and two inferred locals.
Worker instructions increased by 0.00064%. The driver shows no consistent speedup.
Medians in milliseconds cover 24 samples per version.

| Operation | 978449c6 | f4aa032f | Faster pairs |
| --- | ---: | ---: | ---: |
| Incremental procedure bodies | 106.30 | 106.71 | 10/24 |
| Incremental check | 150.39 | 150.48 | 12/24 |
| Full check | 181.01 | 181.14 | 13/24 |
| Incremental build | 350.00 | 350.77 | 10/24 |
| Full build | 385.12 | 381.83 | 12/24 |

All 64 alternating builds matched the one-thread reference. Median times were 397.75 and 400.50 ms respectively.
The candidate won 16 of 32 pairs. Separately, `formulatool measure --self-build` verified the fixed point and uncached images.
After 120 warmups, 80 samples gave a median of 392.050 ms for 303,120 lines (773,167 lines/s).
None met the 303.120 ms budget. The throughput check exited with status 1.

### Keep if conditions on the ordinary expression path

On the first driver rename at c41a9bc5, 1,796 unchanged procedures without a complete answer started with a binary if condition.
Among 6,347 ordinary fallbacks, the trace stopped at 1,187 selectors and 1,130 binary expressions.
These counts describe the first failed trace, not all expressions in each procedure.

The experiment recorded one bit for each accepted condition. Each replay still resolved every comparison
against current bindings before publishing the reads. The extra traversal cost more than ordinary checking on the driver.
Check each condition once through the ordinary expression path. Keep grouped predicate replay for complete return bodies,
where one proof can cover repeated reads. Retain the branch, shadowing and long condition tests.

### Condition replay measurements (0fd7a986)

Compare f4aa032f and 0fd7a986 in A–B–B–A order on the reserved host.
All 48 incremental checks matched full builds and the reference images.
Both candidate runs replayed 3,815 conditions on the first rename and 3,803 on each remaining rename.
The median body pass rose from 106.98 to 110.37 ms. The median incremental check rose from 151.25 to 154.62 ms.
Only three of 24 paired checks improved. The median incremental build rose from 354.62 to 360.73 ms.
User instructions for the rename worker increased by 0.291%. The replay count alone does not justify this work.

All 64 uncached builds of the same candidate sources matched the one-thread fixed point.
Median build times were 395.95 and 395.55 ms. After 120 warmups, the candidate built 303,160 lines in 388.20 ms
at the median of 80 samples (780,938 lines/s). No sample exceeded one million lines/s.

### Publish the expression type in the current file

The expression dispatcher already holds the file that owns the node. Pass that file to the final type write.
Keep the node type lookup after any nested check because the arrays can grow.
Closure adaptation still records the original procedure type for lowering and returns the expected closure type.

### Compare local names inside a hash bucket

The bucket only selects candidates. Compare all bytes even when two names have the same endpoints and middle byte.
For lengths from four to sixteen, compare two overlapping words within the identifier. Keep longer names on the ordinary path.

### Index completed enum members

Large enums and records share the checker’s member index storage. Slots contain one plus the absolute member position.
An enum initializer can read earlier members. Keep declaration order during construction and index the completed range only.
Keep the first position for repeated names. Verify the full spelling after every hash match.
The index belongs to the current program. Never persist positions in a syntax answer.

### Single-thread instruction counts (104a5af2)

The 0fd7a986 profile sampled user instructions every 500,009 events on processor 6.
The twelve incremental body passes contained 30,713 samples. The largest counts were 2,805 in `check_expr_body`,
1,651 in `body_find_local_binding` and 1,252 in `check_selector_reference`. The linear enum scan accounted for 468 samples.

Run 0fd7a986 and 104a5af2 on the same 104a5af2 driver sources in A–B–B–A order.
Pin release checks and uncached release builds to processor 6. Compare each output to the single-thread fixed point.
Mean user instructions fell from 3,230.06 to 3,211.23 million for checking and from 15,863.06 to 15,832.27 million for building.
All four images matched. These counts do not measure elapsed time on a reserved host.

The twelve renamed graphs matched the full builds and the reference images.
The collision test checks both ends of eight-byte and sixteen-byte names after shadowing.
Removing the final eight-byte comparison confused distinct locals in the compiler itself.

### Reserved name lookup measurements (104a5af2)

Compare 0fd7a986 and 104a5af2 in A–B–B–A order on the reserved host.
All 48 incremental checks matched full builds and the reference images.
The median body pass fell from 110.63 to 108.97 ms. The median incremental check fell from 155.29 to 153.16 ms.
Sixteen of 24 paired checks improved. The median incremental build fell from 362.72 to 357.97 ms.
The rename worker used 0.332% fewer user instructions.

All 64 uncached builds of the same candidate sources matched the one-thread fixed point.
Median check times fell from 169.70 to 167.35 ms, but total build times rose from 397.85 to 400.55 ms.
After 120 warmups, the candidate built 303,200 lines in 388.95 ms at the median of 80 samples (779,535 lines/s).
No sample exceeded one million lines/s. Each series uses its own candidate sources for the full builds.
Compare changes within each series.

### Ordinary conditions with the same name lookup code (149ea28f)

Compare 104a5af2 and 149ea28f in A–B–B–A order on the reserved host.
The checker and tool changes relative to c41a9bc5 have the same stable Git patch ID as 0fd7a986 to 104a5af2.
This isolates condition replay while keeping the five lookup changes.

All 48 incremental checks matched full builds and the reference images.
The median body pass fell from 109.03 to 105.55 ms. The median incremental check fell from 153.66 to 149.84 ms.
Twenty of 24 paired checks improved. The median paired change was −3.71 ms.
The median incremental build fell from 359.29 to 356.90 ms. The rename worker used 0.289% fewer user instructions.
Other passes still took 44.24 ms at the median. Reducing the body pass alone leaves only 5.76 ms for it.

All 64 uncached builds of the candidate sources matched the one-thread fixed point and the zero-C bootstrap image.
Median build times were 393.50 and 392.55 ms. After 120 warmups, the candidate built 303,160 lines
in 390.60 ms at the median of 80 samples (776,139 lines/s). No sample exceeded one million lines/s.

### Direct selector answers

Resolve the receiver and namespace in the current body before consuming the parent's direct field answer.
Use the position slice for this block only. Expansion nodes belong to another file even when their node numbers coincide.
Verify the current record kind, finished layout, field bounds and name.
Publish the current field and type. Never carry the parent's field number, offset or type into another program.
An inline compile-time object still needs value projection. A column, missing field or promoted field needs its own lookup.
Keep ordinary expression completion for conversions and diagnostics. Index construction still records positions in the new arena.

### Direct fields in specialized bodies

The driver checks 59 instances of map_set and 57 of map_get per rename. A cloned body has its own node numbers.
Keep optional field positions on the specialization plan. Only the original clone can supply or consume a position.
Generated iterations, expansions and probes cannot populate the plan. A replay never writes the parent's storage.
Resolve the current receiver first. Accept a position only if the current direct field still has the requested name.
Read its type from the current layout. A moved or promoted field goes through ordinary lookup.
Keep local declarations, control flow and compile-time object projection on their existing paths.

### Specialized field measurements (34cfdd6d)

On processor 6, the 149ea28f driver entered ordinary statement checking 8,486 times per rename outside the generic instance checker.
Sampling every 500,009 user instructions placed 1,338 of 30,057 incremental body samples in `check_selector_reference`.
The twelve instrumented renames each reused 11,100 direct field positions.
Removing the name check changed the diagnostics for a missing field in `semantic_specialization_fields.fm`.

Compare 149ea28f and 34cfdd6d in A–B–B–A order without the profiling instrumentation.
All 48 incremental checks matched full builds and the reference images.
The median body pass fell from 106.21 to 105.09 ms. The median incremental check fell from 150.63 to 149.52 ms.
Eighteen of 24 paired checks improved. The median paired change was −0.75 ms.
The median incremental build fell from 352.90 to 349.91 ms. The rename worker used 0.046% more user instructions.

All 64 uncached builds of the candidate sources matched the one-thread fixed point and the zero-C bootstrap image.
The median build time rose from 392.35 to 393.20 ms. Only ten of 32 paired builds improved.
After 120 warmups, the candidate built 303,194 lines in 387.75 ms at the median of 80 samples (781,932 lines/s).
No sample exceeded one million lines/s.

### Selector and call cost (8ed84f17)

Profile the twelve incremental procedure checks on the frozen driver from 87a51238.
Use the release worker from 167664a5, 16 threads and no machine procedure cache.
Use `perf record --clockid mono -e instructions:u -c 500009` with the start of each report and its procedure check interval.
The order alternates between incremental first and full first. Use the incremental interval only.

Of 34,076 samples, 2,828 landed in expression dispatch, 1,576 in selector resolution and 613 in field lookup.
Local lookup accounted for 1,574 samples and token text for 751.
An initial block cache accepted six matching field positions in expansion files. Their names and current layouts matched by coincidence.
Exclude those files. Keep the receiver checks in place. The regression changes layout, field type and promotion and removes a field.

During a call, the generic record test now passes the decoded identifier directly to lexical resolution.
A local procedure alias also masks an outer conversion. Before the fix, the outer type changed a local call to a conversion.
The regression checks the alias inside its block and the conversion after it.
A separate experiment reduced the local hash to just length and first byte. Reject it because numbered names of equal length all share a bucket.

On reserved workhorse, run 167664a5 and 8ed84f17 in A–B–B–A order. Both use the same frozen driver and the same twelve renames.
All 48 incremental builds matched full diagnostics, inputs, imports, modifications, procedures, both call graph directions and executable bytes.
All four runs matched the reference database and output digests.
Each candidate rename completed 88,963 selectors directly out of 114,038 verified field positions. No position failed validation.
The worker used 0.597% fewer instructions. Medians in milliseconds cover 24 samples per version:

| Operation | 167664a5 | 8ed84f17 | Faster pairs |
| --- | ---: | ---: | ---: |
| Incremental edit without projection | 333.42 | 330.98 | 15/24 |
| Incremental procedure bodies | 108.31 | 106.39 | 19/24 |
| Incremental check | 152.93 | 151.40 | 16/24 |
| Full check | 184.16 | 182.24 | 13/24 |
| Incremental build | 360.26 | 357.96 | 14/24 |
| Full build | 390.10 | 387.17 | 11/24 |

The paired median saving was 2.13 ms for incremental bodies and 1.62 ms for the incremental check.
Full builds had a paired median increase of 1.67 ms. The series establishes no consistent full build gain.
The body check alone still exceeds the 50 ms target.

On the same candidate sources, alternate both release compilers for 16 A–B–B–A rounds at 16 threads with caches disabled.
All 64 executables matched the one-thread reference. The candidate won 21 of 32 pairs.
Median build times were 402.65 and 397.60 ms respectively.
Separately, `formulatool measure --self-build` verified the candidate fixed point and each uncached output after 120 warmups.
For 302,804 lines, the median of 80 samples was 387.100 ms (782,237 lines/s). The final 24 had a median of 387.000 ms.
No sample met the 302.804 ms budget. The throughput check exited with status 1.

### Comparisons in terminal blocks

A verified block can return a comparison of direct local or field reads. Resolve both sides in the current scope.
Require the exact same current operand type or a literal valid in the left operand's context.
Keep ordered comparisons to native integers. Equality also accepts booleans, strings and ordinary pointers.
Reject custom operators and promoted fields. Do not copy a previous field offset, constant or local number.
Record operand boundaries before the boolean result. Only publish after every result in the block has passed.
This keeps a failed later comparison from marking locals used or leaving partial types in an earlier result.

### Comparison replay measurements (e1c9e574)

Use the same driver, sampling period and incremental intervals as the selector profile.
On 8ed84f17, expression dispatch took 2,862 of 32,857 instruction samples. Local lookup took 1,531 and identifier checks took 1,290.
On e1c9e574, those counts were 2,803, 1,545 and 1,303 out of 32,877. The profiles show no material reduction in local lookup.
The first rename in each candidate series replayed 118 comparisons. The other eleven each replayed 116.
All twelve included seven complete procedure bodies. These bodies count separately from the earlier trace counters.

Run the release workers on reserved workhorse in A–B–B–A order with 16 threads and no machine procedure cache.
All 48 incremental builds matched full diagnostics, inputs, imports, modifications, procedures, both call graph directions and executable bytes.
Both workers matched the reference database and output digests on all four series.
Medians in milliseconds cover 24 samples per version.

| Operation | 8ed84f17 | e1c9e574 | Faster pairs |
| --- | ---: | ---: | ---: |
| Incremental procedure bodies | 106.36 | 105.76 | 22/24 |
| Incremental check | 150.81 | 149.79 | 20/24 |
| Full check | 181.88 | 180.80 | 17/24 |
| Incremental build | 352.94 | 350.38 | 19/24 |
| Full build | 389.56 | 382.35 | 17/24 |

The paired median incremental check fell by 0.91 ms. The full check also improved and total worker instructions increased by 0.015%.
The timing difference alone does not establish a speedup from replay. The 50 ms target remains open.

Alternate release compilers on the candidate sources at 16 threads with caches disabled.
All 64 outputs matched the one-thread reference. The candidate won 20 of 32 pairs with medians of 394.70 and 394.30 ms respectively.
Separately, `formulatool measure --self-build` verified the fixed point and each uncached output with 120 warmups and 80 samples.
The median was 393.650 ms for 302,845 lines (769,326 lines/s). The final 24 had a median of 391.500 ms.
No sample met the 302.845 ms budget. The throughput check exited with status 1.

### Reuse must account for observations

Separate a source digest, a checked dependency summary and a build cache key.
A correct build key also covers the compiler, target, CPU, ABI, options, collection resolution, configuration, libraries and observed build inputs.
Use the same module options for text builds, capture and verification. Resolve each named collection before capture.
The frozen graph keeps that mapping. A portable capture still rejects input paths outside its allowed roots.
Reject new collection mappings on operations over an existing graph.
Report collection files by their import path. A relative disk path can change when a portable capture moves.
Include the selected revision of every consumed fact. An untracked external observation prevents reuse of the affected result.

A body edit can affect callers through inlining, polymorphic instances, constants, inferred effects and compile-time evaluation.
A type layout change can reach code that never names the type directly. A comment can change a recorded source place.
Start by checking the whole affected project. Narrow invalidation only against clean rebuilds and the [existing evidence for program properties](../infrastructure/program_properties.md).

Count and record integer expression operations with the same iterative walk.
Visit the left operand, then the right operand, then the operator. Keep each leaf's immediate sibling for constant validation.
Keep shallow walks in a fixed local buffer. Grow the pending stack with expression depth, without imposing a separate replay depth limit.
If the walk cannot obtain scratch space, check the body normally and do not cache a syntax rejection.

When a non-primitive specialization has no whole-body plan, retain the verified count of its leading inferred declarations that copy runtime parameters.
A prepared copy of the unchanged template lends only this count. Resolve the names and types again in the current specialization.
Prove the entire prefix before writing any binding. Check each initializer before recording which parameter its declaration hides.
If an initializer needs a type conversion or no longer reads a parameter, check the whole block normally.
Record each read and local initializer in source order. Check the suffix in the same scope with the ordinary checker.
Count these specialization prefixes separately from whole bodies.

For a leading run of inferred local declarations from parameter fields, retain only the count of statements that the ordinary checker verified.
Use current syntax and bindings to resolve every selector in order before publishing the run. Resolve each hop as a direct field of a laid-out structure or plain pointer target.
Leave promoted fields, namespace members, special pointer receivers and initializers that need a type conversion to the ordinary checker.
Track shadowing by current parameter slot so each declaration can hide a receiver without scanning the preceding declarations.
Keep small plans in local buffers. Grow them with the number of declarations and selector operands. If scratch space runs out, check the entire block normally.
Publish the reads and declarations in source order. Check the suffix in the same scope so it sees the new locals and reports its own diagnostics.
Workers use the same proof within their owned body range. A worker that cannot finish the suffix discards the entire attempt.

For specialization conditions, keep only the sites where ordinary constant evaluation confirmed a fixed-array length comparison.
Prove the current builtin and local receiver bindings before reading a direct field of the current record layout.
Compare its current length with the current integer literal. The parent supplies no field, type, length, or branch answer.
Preserve the local read from constant evaluation. Use ordinary evaluation if the shape, visibility or layout cannot be proved.

For repeated generic calls inside a specialization, record which cloned call sites passed the ordinary repeated-call check.
Borrow these sites only from a prepared copy of an unchanged template. A site lends no callee, type, or local number.
Resolve the first matching call normally in the current body. Before reusing its concrete target, verify the current positional arguments.
Resolve each identifier as a direct reference to a current local of the same type. Check that each integer literal needs no range check.
If any proof fails, run ordinary inference and binding. Otherwise run the concrete argument check and the ordinary call checks.
This keeps usage marks, context, effects, and diagnostics current. Count successful early bindings separately from repeated calls found after inference checks.

Report reused bodies and prefixes separately in `bench-source`. A prefix does not prove any statement in its suffix.
For generic procedures, separate the saved signature and body counts from the calls that share a concrete target.
A repeated call can still require argument checks. Count verified argument plans separately.
On the 682-file capture above, the serial index builder at `226ea74f` checked 9,032 bodies through the ordinary path.
Of these, 2,025 returned multiple values. Among the rest, the first unsupported statement in 1,822 bodies
was a conditional with a binary expression. In 753 bodies it was a local declaration with a selector.
Timing the leading selector declarations alone took about 0.9 ms in each of three instrumented runs.
Charging the entire body to the first unsupported statement overstates the available savings.

With `b4f6b03a` as the baseline, the four alternating series on that capture matched across 48 pairs of builds.
Every candidate replay handled 90 whole bodies and 658 prefixes. The baseline handled 90 whole bodies and no prefixes.
On the shared host, median incremental and full checks took 331.5 and 417.9 ms in the candidate series.
The corresponding baseline times were 269.1 and 316.3 ms. Total user instructions rose by 0.05%.
These results establish broader coverage only. The 50 ms target remains open.

### Repeated generic calls on the driver

The 683-file debug capture of `bc3bff71` has SHA-256 `657d02922fe9d68e92fd4ef1de2a857f36ceabcc5c7f61013718bf3fdd6f09de`.
Of 3,633 repeated calls, 3,102 called `compare_swap` inside `sorting_network_sort`.
The candidate bound 3,107 calls before inference and 526 afterwards. Both versions reused 161 complete specialization bodies.
The index arena grew from 31,672,528 to 31,776,528 bytes for the release rename.

On workhorse, two series per version in ABBA order pinned the serial checker to core 4.
Each process built the parent index and checked the same graph twelve times.
User instructions fell from 32.945 to 32.841 billion per process (0.32%).
The separate 16-thread rename workload included both full and incremental builds without a machine-code cache.
All 48 pairs matched on diagnostics, inputs, imports, procedures, incoming and outgoing calls, and executable bytes.
Each rename produced identical executable bytes across all four series.
User instructions increased by 0.03% for this workload.
On the shared host, median incremental and full checks took 258.4 and 309.5 ms before the change, then 317.9 and 325.6 ms.
These measurements establish no elapsed-time gain.

With the release capture and machine-code cache, each of six pairs reused 417 procedures and matched a clean build.
Changing the comparator name in a separate dynamic reader fixture also preserved its executable and result of 42.
The argument checks must still reject an out-of-range literal after a dependency narrows a parameter.
Changing the caller template invalidates its call sites.

After the parameter-copy prefix of `pdq_sort_range`, the repeated-call proof also covers index arithmetic.
Require a concrete `int` parameter and prove the same current inference type without checking the expression twice.
Accept bounded trees of addition, subtraction and multiplication with a typed left operand.
For division, parse a positive literal that needs no range check. Read the current parameter list without a fixed-width mask.
Resolve all local reads in the current scope. Leave conversions, constant expressions and other operators to ordinary inference.
Run the full concrete argument checks in source order. The saved call site carries no argument types, bindings, or division results.
Check both consumers on one frozen graph. Switch the command-line notes and sort element type together.
Compare current diagnostics and executable bytes with clean builds at one and sixteen threads.

### Sorting and map growth on the driver

The default sort has the same parameters and comparator constraints as `pdq_sort`.
An alias lets both spellings share one specialization. A wrapper makes the checker resolve the same constraints twice.
On the driver at `b7db0482`, the alias removed 32 procedures and 7,744 bytes from the release image.
At one thread, the driver build retired 15,841.79 million instructions instead of 15,851.93 million.
Keep the wrapper. The bootstrap seed cannot evaluate the polymorphic alias, so a cold build fails before it can build the driver.

At `f697bef7`, share the capacity calculations for map reservation and growth.
Compare the same release compiler on the driver sources before and after the change, at one thread in A–B–B–A order.
The check retired 3,258.74 instead of 3,261.14 million user instructions.
The build retired 15,839.71 instead of 15,851.93 million. The release image grew by 128 bytes.
An insertion, removal and reservation workload with 32-bit and 64-bit keys cost 0.014% more instructions.
Both key types returned the same checksum of 603,455,488 before and after the change.

All twelve driver renames matched clean builds. Six suites passed in both modes on Linux and under Wine.
The temporary archive with RC1 `711354e7` passed all 43 steps, including 1,569 files and sixteen determinism steps.
Its SHA-256 was `d22f6e8ce0e9635bf858d22f0b0a9fec58d76b8069e23ea4031323aeb3d52770`.
The RC1 matrix ran concurrently. Do not use this run to compare wall times.

The debug capture of `d112bbad` has SHA-256 `12417f624a5c62d6adac0905d56c0f6779756c307d03c908577b77ab711858d5`.
On core 4, twelve serial checks measured the time in each specialized body, excluding nested body checks.
The median sum per check was 6.29 ms for 43 instances of `pdq_sort_range` and 3.48 ms for 59 instances of `map_rehash`.
Only part of each body has a reusable plan. These totals do not predict the savings.

For a separate release comparison, the dynamic reader fixture passed its result through 193 shuffled headers.
The fixture sorted the headers and removed every third key before reserving space for 600 entries.
The maps used `u32` and `u64` keys to exercise both control array lengths.
Compare text and frozen CLI builds with the same name at one and sixteen threads.
Compare workspace builds with and without reuse after renaming the comparator.
Keep those comparisons separate: `image_roots` includes the whole root module for workspace images.

Each incremental driver check reused 53 specialization prefixes, including all 43 instances of `pdq_sort_range`.
It reevaluated 467 length comparisons, including four in each of the 59 instances of `map_rehash`.
The release index arena grew from 31,787,328 to 31,884,904 bytes.
In ABBA order on core 4, building the index and checking the graph twelve times took 32.849 then 32.788 billion user instructions (−0.18%).
The 16-thread rename workload used 0.008% fewer instructions across full and incremental builds.
On the shared host, median incremental and full checks took 331.9 and 394.1 ms before the change, then 317.8 and 372.7 ms.
Neither comparison establishes an elapsed-time gain.

All 48 rename pairs matched on diagnostics, inputs, imports, procedures, both call graph directions and executable bytes.
Each renamed executable also matched across the four runs.
Six release pairs reused 418 machine procedures each. The mixed fixture reused 13, with seven specialization prefixes and 28 length comparisons.
Both release images matched their respective baselines. All CLI builds of the fixture returned 42 with identical service reports and bytes.

### Conditions in unrolled command-line description

The ordinary expression check resolves each descriptor and validates each operand in the current iteration.
The branch check can read its checked Boolean note result, type identifier, or type kind without running the general constant evaluator again.
Type comparisons use the current operands. Type kind comparisons resolve the shorthand member in the current kind enumeration.
Logical conditions read checked values in short-circuit order. Unproved conditions keep the ordinary constant evaluator.
No checked value, branch decision, or identifier is carried across checks.

### Selector declarations in a body

The ordinary statement walk can reuse a single inferred declaration after other statements or inside a block.
In an unchanged procedure, a field position in the parent index selects the site.
The position does not establish a binding or a type.
Resolve the receiver in the live scope and resolve every direct field against the current layout.
The receiver can be a parameter or an ordinary local that is already in scope.
Reject reference bindings, volatile or relative indirection, promoted fields and selectors that can name a namespace member.
If any check fails, check the declaration in the ordinary way and report its diagnostics there.

Publish the read before binding the new local, so the initializer sees the previous name.
Use the ordinary binding and initializer records for shadowing, usage, pending writes and closure state.
The statement walk still controls entry to blocks and branches.
A body worker uses the same proof within its owned range and discards its counts on retry.
Count these declarations separately from those handled by a prefix.
Report the count for the edit and the build separately. The edit produces the next index.
The build only consumes the parent index. Compare the recorded compile-time modifications as well as both call graphs.

### Whole bodies that return parameter reads

For a body with one explicit return, verify each result in source order.
Accept a list of parameter reads and direct field chains, including chains through plain pointers.
Use the selector-prefix resolver for each chain. Check the current binding, each field and the exact type in each result slot.
Reject conversions, promoted fields and reads with effects that the proof cannot reproduce.

The ordinary check confirms the plan before the index records a whole-body answer. The answer stores no local, field or type identifiers.
On replay, resolve the whole list before publishing any reads. Publish the current node types, binding uses and result tuple.
Use the same proof in a worker's owned body range. If a link in the proof fails, check the full body normally.

### Whole bodies that forward record parameters

Extend the existing operation trace for a single return of a direct call in the same module.
Keep only parameter slots, argument shapes and the public identity of the callee.
Use the ordinary check to confirm that the original call and each read need no conversion.

Resolve each argument in the current scope. Allow named structures and plain pointers to named structures.
Compare each argument's exact current type with the corresponding current parameter type of the callee.
Check the current callee, call effects, context requirements and result before publishing any operation.
If a proof fails, check the whole body normally. Reuse the existing call dependency and publication path.

### Terminal blocks in unchanged bodies

The parent index marks checked terminal sites with one bit per syntax slot in files with a verified site.
The bit carries no binding, layout, type or flow state.
Use it only in an unchanged parsed procedure, including a verified rename outside its body.
For a worker, require the entire procedure range to belong to that worker.

A site is a terminal return or a braced list of ordinary inferred declarations followed by a return.
This includes both forms of an `if` arm. The surrounding statement still checks the condition and joins its branches.
Resolve all reads before publishing any result. Use the live lexical scope and current direct field layouts.
Within a list, add each provisional local after resolving its initializer. Check every return slot against the current signature.
Allow plain literals that need no conversion or evaluation.
Leave calls, writes, embedded control flow, named or default results, and special scopes to the ordinary check.
Also exclude implicit, promoted, volatile and relative reads. Grow the provisional declaration list on demand.

The ordinary check confirms each site before it can enter the index.
Publish uses and inferred locals in source order. Use the ordinary scope and initializer operations for a braced list.
Publish the current result tuple and end the same flow path as the ordinary return.
If any part fails verification, check the site normally.
Count terminal sites and the local and field reads within them only after publication.

### Resolve a direct callee once

The generic record test and the conversion test examine the same identifier in the same live scope.
Share the local lookup and any resolved lexical symbol only within that call.
Pass the decoded identifier directly to lexical resolution. Record a completed miss separately from a skipped search.
Reuse that miss for conversion only when no deferred imports, record scopes or namespace extensions can intervene.
An unresolved lexical name still needs namespace lookup for generic records. Do not treat that result as a lexical declaration.
If a local constant names a procedure, it masks an outer conversion with the same spelling.
Keep the normal expression path so the reference belongs to the local alias.
Apply the same rule when the program has no generic records. Keep expression probes first.
For a qualified name with a single identifier as its base, share the local masking check and the import and member lookups in `Call_Lookup`.
Check visibility on the declaration before following its alias. Keep the import use from the ordinary lookup.
A visible generic record in an ordinary import uses the selected symbol for its application. Record the callee reference at the same place.
Use the ordinary lookup for namespace extensions, record scopes and deferred module resolution. Keep intrinsic calls and `#for` note calls on their usual paths.
The next call starts a new lookup, including in an unchanged body. No symbol number crosses a revision or a scope change.

Read ordinary names from the source file by token index. This avoids passing the token and both buffers through the lexer on each lookup.
Add the unsigned span fields in a wider integer before checking the source length. A truncated span returns an empty string.
Use the lexer for aligned names because its parallel name buffer supplies the spelling.

### Slice forwarding in specializations

Retain only a proof marker for a checked body that forwards a slice pointer, its byte count, and unchanged parameters.
Resolve the current callee, parameter reads and intrinsics before publishing any result.
Check the slice element binding and its current layout. Use the current type for the size operand.
Use ordinary size resolution, arithmetic and call effect checks. Leave targets with discarded-result checks to the ordinary checker.
If the shape or bindings fail the proof, check the body normally.

For the overload pass that defers array borrows, a prepared copy without a specialization plan can carry a syntax shape bit.
The bit belongs to a copy of an unchanged declaration. It contains no checked bindings or types.
Under error suppression, use this bit only to try the full proof with the current bindings and types.
Do not restore a specialization plan or record syntax references on this path.
Keep ordinary arithmetic, layout and call effect checks. If the proof fails, leave the body and overload order to the ordinary checker.
Exclude expression probes, syntax use tracking and checks that already have errors.

### Overload selection at f706540e

On 2026-12-23, compare `b7973d08` and `f706540e` on reserved workhorse.
Use sixteen threads and the same frozen baseline driver in A–B–B–A order.
All 48 comparisons matched clean builds, including diagnostics, dependencies, call graphs and executable bytes.
Both workers reproduced the same twelve digests.

| Worker | Incremental check (ms) | Clean check (ms) | Incremental bodies (ms) | Incremental build (ms) | Clean build (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| b7973d08 | 171.52 | 205.52 | 117.00 | 376.76 | 409.12 |
| f706540e | 171.78 | 205.86 | 117.21 | 370.42 | 406.79 |

Each column gives the median of 24 trials. The scenario retired 0.0063% more instructions.
The candidate won 13 of 24 paired incremental checks. These trials establish no sustained latency gain.
Complete specialization replays increased from 309 to 490 on every rename.
A separate instrumented run attributed all 181 additional replays to overload selection for `free_slice`.
All 148 ordinary replays remained active. Checks that track syntax uses still take the ordinary overload path.

The two service providers recorded 12 and 24 bytes. Text and FMDB builds returned 36 at one and sixteen threads in both modes.
The isolated archive with RC1 `a3703af1` passed 15 targeted suites. The last full qualification predates this change.

### Slice forwarding at 2d5e6db3

On 2026-12-23, compare the workers of `d7835f06` and `2d5e6db3` on reserved workhorse.
Use the frozen baseline driver at sixteen threads in A–B–B–A order.
The twelve renames in each run matched the clean diagnostics, dependencies, procedure lists, call graphs and executable bytes.
All four runs reproduced the same twelve digests.

| Worker | Incremental check (ms) | Clean check (ms) | Incremental bodies (ms) | Incremental build (ms) | Clean build (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| d7835f06 | 172.12 | 205.41 | 117.81 | 370.56 | 406.85 |
| 2d5e6db3 | 172.68 | 203.55 | 118.69 | 373.81 | 401.00 |

Each column gives the median of 24 trials. The scenario retired 0.004% more instructions.
Complete specialization replays increased from 161 to 309. The median incremental check outside the body interval was 53.94 ms.
This change extends coverage without a measured latency gain.

In a separate run, count only the replay pass in each rename.
Of 329 instances of `free_slice`, 148 used the proof and 181 reached the checker without a specialization plan.
No instance with a plan failed the current proof.

Tracing the outermost diagnostic suppression on `b7973d08` located all 2,172 missing plans in
`select_group_member`. It instantiates a candidate while testing its arguments.
`take_template_copy` records the request but omits the specialization under suppression.
Compare the real `memory.free` group against a separately indexed direct call to `memory.free_slice`.
Changing the element layout must change the byte count in both builds.
Switching from the group to a direct call must preserve the references of the current graph.
Exercise the same call shape with a service-dependent target. Two lexical providers must keep distinct dispatch targets.
Removing a provider must produce the same diagnostic as a clean check.

The isolated archive of `2d5e6db3` with RC1 `c833db4e` passed all 43 steps in 8 minutes 10 seconds.
The suite covered 1,552 test files and all sixteen determinism steps.
The archive retained the concrete argument adjustments described below. It excludes the later RC1 inference changes in `a3703af1`.

### Sort calls and command-line conditions at 0b1089d1

On 2026-12-23, compare `a9f65993` and `0b1089d1` on reserved workhorse.
Use sixteen threads and the same frozen driver for four release runs in A–B–B–A order.
Each run compares twelve distinct renames with clean builds. All 48 comparisons passed.
The diagnostics, inputs, imports, modifications, procedures, incoming and outgoing call edges and executable bytes matched.
The four runs reproduced the same twelve executable digests.

| Worker | Incremental check (ms) | Clean check (ms) | Incremental bodies (ms) | Incremental build (ms) | Clean build (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| a9f65993 | 171.13 | 204.94 | 117.56 | 369.99 | 403.94 |
| 0b1089d1 | 169.59 | 205.03 | 116.62 | 363.99 | 401.28 |

These are medians of 24 observations per worker. The scenario retired 0.042% fewer instructions.
Early repeated calls rose from 3,107 to 3,545. Repeated calls after inference fell from 526 to 88.
The count of complete specialization bodies stayed at 161. The incremental check remains above 50 ms.

A separate instrumented run excluded nested procedure bodies from each template's counters.
Across the 43 instances of `pdq_sort_range`, early repeated calls rose from zero to 430 per build.
Across the 32 instances of `describe`, checked iteration conditions rose from 250 to 1,012.
Across all templates, the same count rose from 1,211 to 2,807.
An extra fixture placed arithmetic arguments beyond the first 64 parameters and retained all four early calls.

The isolated archive with RC1 `c833db4e` passed eight targeted suites in debug and release.
Its concrete parameters carry no inference input. The archive checked their current declared types before accepting local reads and arithmetic.
The full 43-step qualification predates this change.

### Declaration and warning profiles at 414b09bb

On 2026-12-23, split the declaration and warning intervals of twelve incremental driver checks.
Use the native monotonic clock in an isolated release worker. Compare each rename with a clean build.
The instrumented and ordinary workers reproduced all twelve executable digests.

Under load, the median search for implicit record parameters took 3.86 ms.
Building the name filter and checking possible matches took 3.19 ms in a separate run.
The filter must include aliases from earlier registration waves and preserve the effects of import lookup.

The private procedure index runs on the caller while workers check other rules.
The typed scan took 3.05 ms and the token scan took 6.81 ms.
Testing length buckets before reading ordinary token text reduced the token scan to 4.59 ms in isolation.
These intervals overlap the worker callbacks. Do not add them to the callback durations.

Of the remaining constants, the largest median was 5.78 ms for `WIDTH_TABLE`.
Its initializer reads Unicode data and merges ranges in the interpreter.
Any reuse must account for the loaded file as well as the code that constructs the table.

### Caller scopes and qualified calls at b7db0482

On 2026-12-23, compare `59ba7389` and `b7db0482` on reserved workhorse.
Use the same frozen driver and twelve renames in each of four runs, in A–B–B–A order.
All 48 incremental builds matched clean builds and reproduced the same twelve images. User instructions fell by 0.34%.

| Median of 24 trials | 59ba7389 | b7db0482 |
| --- | ---: | ---: |
| Reused local declarations | 1,535 | 1,877 |
| Reused terminal blocks | 8,891 | 10,245 |
| Body checks (ms) | 109.70 | 107.27 |
| Incremental check (ms) | 153.94 | 151.05 |
| Clean check (ms) | 186.63 | 184.40 |
| Incremental build (ms) | 355.23 | 348.22 |
| Clean build (ms) | 386.10 | 382.14 |

Pair adjacent runs by rename. Incremental checks improved in 22 of 24 pairs (median saving 2.68 ms).
Incremental builds improved in 19 pairs (median saving 6.84 ms).
In a separate profile, the calling thread accounted for 15,736 of 16,310 instruction samples in the ordered body loop.

The isolated archive with RC1 `711354e7` passed 43 steps, including 1,568 test files and sixteen determinism steps.
Its SHA-256 was `884b542d43686b2f1b354b580fbad043c5afc920fd537ee854c0b6f97167e8a0`.
The archive preserves the signature-only expansion check and restores the caller's lookup mode after expansion.

### Parallel work inside specializations

On a shared host, trace each successful serial call to `check_instance_body` during the same twelve renames at `b7db0482`.
All twelve images matched the uninstrumented worker. Each check ran 3,480 instance bodies.
Of these, 1,705 left eight counts unchanged: files, types, fields, symbols, compile-time values, constant objects, instances and expansions.
The median sum of their intervals was 7.25 ms. Unchanged counts do not prove that a body left shared data untouched.
They also say nothing about whether a subsequent caller needs its result before publication.

Scheduling only these bodies cannot close the gap to 50 ms. Include the callers and nested instances in the design.
Separate the work that discovers dependencies from publication of symbols, types and diagnostics in source order.
Keep the current checker as the reference for edits that change overloads, inferred types or the order of template requests.

### Expression checks at 59ba7389

On 2026-12-23, compare release workers on the same twelve driver renames on reserved workhorse.
Run the workers in A–B–B–A order. All 48 builds matched clean builds and reproduced the same twelve images.
The worker retired 2.22% fewer user instructions. Single-threaded driver checks alone retired 4.27% fewer instructions.

| Median of 24 trials (ms) | b8a7baf8 | 59ba7389 |
| --- | ---: | ---: |
| Declaration resolution | 20.49 | 19.26 |
| Body checks | 117.61 | 109.53 |
| Warnings | 9.56 | 9.56 |
| Incremental check | 163.00 | 153.78 |
| Clean check | 197.74 | 186.11 |
| Incremental build | 369.95 | 358.95 |
| Clean build | 401.76 | 390.26 |

Pair trials by rename and adjacent worker runs. Body checks improved in 20 of 24 pairs, with a median saving of 7.71 ms.
Incremental checks improved in 19 pairs, with a median saving of 9.17 ms. They still exceed the 50 ms target.
Direct token reads account for the instruction savings. Splitting the expression dispatch reduced its stack frame from 1,824 to 176 bytes.
The combined change used 0.19% more instructions than direct reads alone on the single-threaded check.

### Generated Unicode ranges at 076ba1db

On 2026-12-23, compare the driver sources at `9398a12c` and `076ba1db` with the same compiler.
In A–B–B–A order, a single-threaded `check src/driver` retired 3,517.39 and 3,435.03 million user instructions respectively.
The reduction was 2.34%. The source change removes the interpreter work for `WIDTH_TABLE`.

On a shared host, run the same release worker on twelve renames per revision.
Median declaration resolution fell from 26.38 to 21.07 ms. Incremental checks took 168.64 and 165.26 ms.
These separate runs do not establish an idle-host latency gain.
Each incremental build matched its own clean build. The two revisions contain different static data.

The terminal test program wrote one byte for each of the 1,114,112 code points.
All sixteen text and FMDB runs matched the independent Unicode 17.0.0 reference at one and sixteen threads in both modes.
The release image shrank from 50,400 to 49,776 bytes.
Six targeted suites passed in the temporary archive with RC1 `56fdcf90`, including the WebAssembly location and compact editor tests.

### Declaration and warning costs at bb7d996a

On 2026-12-23, compare `414b09bb` and `bb7d996a` on reserved workhorse.
Use sixteen threads and the same frozen baseline driver in A–B–B–A order.
All 48 incremental checks matched the clean diagnostics, dependencies, procedures, call graphs and executable bytes.
Each run reproduced the same twelve executable digests.

| Median of 24 trials (ms) | 414b09bb | bb7d996a |
| --- | ---: | ---: |
| Resolve declarations, incremental | 26.43 | 25.89 |
| Check warnings, incremental | 11.61 | 9.49 |
| Check procedure bodies, incremental | 116.08 | 116.76 |
| Incremental check | 169.28 | 167.26 |
| Clean check | 205.22 | 202.61 |
| Incremental build | 371.86 | 367.64 |
| Clean build | 403.56 | 402.51 |

Warning time fell in all 24 pairs. Declaration resolution improved in 18 pairs.
The complete scenario retired 0.614% fewer instructions. The incremental check remains above 50 ms.
On twelve files with 576 private procedures, both compilers emitted the same 192 A2007 diagnostics at one and sixteen threads.
Inactive branches referenced the other procedures through ordinary and aligned names.

The isolated archive with RC1 `a3703af1` passed all 43 qualification steps in 7 minutes 12 seconds.
It covered 1,558 test files and all sixteen determinism steps.

### Work outside procedure bodies at d7835f06

Subtract the body interval from the incremental check in each reserved trial of `0b1089d1`.
All 24 differences exceed 50 ms. The minimum was 51.32 ms, the median 52.97 ms and the maximum 59.28 ms.
This measures the remaining work with the current schedule. Optimizing only the body walk cannot meet the target on this workload.

On the same code, an isolated worker recorded the fifteen check intervals for twelve renames under load.
The median was 29.00 ms for declaration resolution, 11.84 ms for warnings and 6.54 ms for registration.
A second run aligned user cycle samples with the monotonic intervals of each incremental check.
The procedure worker accounted for 318 of 1,510 resolution samples. Token text lookup accounted for 200.
Rule dispatch and node batching in `analyze_rules` accounted for 463 of 2,391 warning samples.
These counts include concurrent workers. They do not measure elapsed time on the critical path.

In the ordered loop, separate ordinary checks from complete replay, prefix replay and the copy worker.
Per rename, 3,088 instances entered the ordinary statement checker, 161 replayed complete bodies,
53 replayed prefixes and 176 used the copy worker. A prefix still checks the remaining statements.
Exclude nested body intervals from the enclosing instance. Among ordinary checks, `free_slice` occurred 329 times,
`make_slice` 178 times and `make_slice_non_zeroed` 91 times.
All twelve executable digests matched across the ordinary worker and the three instrumented runs.

### Body checks and record forwarding at 170e8c87

On 2026-12-23, compare release workers from `4a0ec026` and `170e8c87` on the same frozen driver.
The candidate includes the first-child traversal from `a18329a3` and record forwarding.
Run A–B–B–A on reserved workhorse with sixteen threads and twelve distinct renames per run.
All 48 incremental builds matched their clean builds for diagnostics, inputs, imports, modifications, procedures, call edges and executable bytes.
All four runs also matched the same twelve executable digests.

| Worker | Incremental check (ms) | Clean check (ms) | Incremental bodies (ms) | Incremental build (ms) | Clean build (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 4a0ec026 | 171.89 | 209.64 | 118.90 | 368.98 | 412.72 |
| 170e8c87 | 172.00 | 205.80 | 118.33 | 375.04 | 407.20 |

These are medians of 24 observations per worker. The scenario retired 0.185% fewer instructions.
The incremental check showed no speed gain. Whole bodies rose from 95 to 96 per build.
A separate run identified the additional caller as `x509_verify_self_signed`. Both versions reused 687 prefixes.

Profile the baseline separately under load. Match monotonic sample times to the twelve incremental body intervals.
Of 6,784 user cycle samples, 9.43% fell in `check_expr_body` and 3.35% in `walk_ast_subtree`.
The last worker sample fell within 29 ms of the first sample in each interval. The calling thread continued through the remaining work.

In a separate instrumented run, 7,826 of 9,183 bodies had ready worker results after retries.
The ordered loop took 107.23 ms in median. Its 789 calls that grew the generic instance table took 76.40 ms together.
Across the loop, 1,439 outer calls to `check_instance_body` took 40.41 ms, including nested work.
These intervals overlap. Their durations cannot be added.

### Exclusive instance costs at c10e3fd5

On 2026-12-23, instrument the ordered loop in an isolated release worker built from `de874166`.
Pause the enclosing interval when a nested instance starts and restore it on return.
Count the work before the first cache miss separately from the work after it, including gaps between later misses.
Both caller intervals include inference and cache lookups. Measure only calls that grow the instance table.

The same worker measured twelve distinct renames on each driver under load.
All 789 callers appeared in each trial. The table gives independent medians in milliseconds.

| Work | de874166 | c10e3fd5 |
| --- | ---: | ---: |
| Caller before construction | 12.80 | 12.87 |
| Procedure construction | 10.28 | 10.27 |
| Instance body checks | 36.17 | 35.67 |
| Record construction | 0.33 | 0.33 |
| Resumed caller | 19.06 | 18.85 |

Within body checks, sharing allocator work reduced the median for `array_grow` from 2.45 to 2.25 ms,
`stack_grow` from 1.01 to 0.82 ms and `free_slice` from 1.72 to 0.84 ms.
On core 4 in A–B–B–A order, each release compiler built its own sources without cache.
The mean retired instruction count fell from 16,308,917,233 to 16,240,677,768. The executable shrank by 85,904 bytes.
Each compiler reproduced its own image. These measurements do not establish an end-to-end latency gain.

All twelve incremental builds matched clean builds on each driver. The candidate also reproduced all twelve images without instrumentation.
After restoring the public stack growth comment, the isolated archive of `0157b6c1` with RC1 `c833db4e` passed the same twelve comparisons.
The archive kept the verified conditional flags and service context flag together.
Concrete integer parameters have no inference input in RC1. The replay guard accepts that marker only after checking the current integer type and literal range.
The concrete call still checks every argument. All 43 qualification steps passed in 6 minutes 44 seconds, including 1,547 test files.

### Direct call comparison at 47573468

On 2026-12-23, two instrumented release workers checked the same twelve renames of the frozen `8b1044ca` driver.
Sharing the lookup removed 91,909 local searches per build, from 777,721 to 685,812.
Consecutive searches for the same name fell from 210,464 to 118,555.
In bodies with an active terminal replay range, the median fell from 460,037 to 405,544 searches.
This range identifies candidates. It does not imply a replay hit at each call.

A separate reserved ABBA run used release workers without the counters on all 16 logical processors.
Each worker ran twice without the machine procedure cache. Each median covers 24 samples.

| Worker | Edit without projection (ms) | Incremental check (ms) | Full check (ms) | Incremental build (ms) | Full build (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 8b1044ca | 369.85 | 178.00 | 215.28 | 382.89 | 422.12 |
| 47573468 | 365.96 | 172.68 | 209.25 | 376.96 | 416.35 |

All 48 measured pairs and 24 instrumented pairs matched on diagnostics, inputs, imports, modifications, procedures, both call graphs and executable bytes.
Both scope comparisons passed. The workers reused 111,047 references and 8,858 terminal blocks per build.
Instructions fell by 0.365% over the complete scenario. Both full and incremental checks benefit from the same lookup.
The incremental body pass alone took 118.77 ms. The 50 ms target remains open.
A separate single-thread release build on core 4 used 16,326,829,297 instructions against 16,352,387,064 on the same sources.
Both compilers produced the same driver bytes.

### Terminal block comparison at d41246a6

On 2026-12-23, a reserved ABBA run compared release workers from `fc2d463f` and `d41246a6` on all 16 logical processors.
Both used the same frozen `fc2d463f` driver. The machine procedure cache was off.
Each worker ran the twelve renames twice. Each median covers 24 samples.

| Worker | Edit without projection (ms) | Incremental check (ms) | Full check (ms) | Incremental build (ms) | Full build (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Baseline | 362.35 | 172.78 | 211.15 | 378.16 | 417.94 |
| Terminal blocks | 366.76 | 174.33 | 212.59 | 378.92 | 420.20 |

All 48 incremental builds matched their full builds on diagnostics, inputs, imports, modifications, procedures, both call graphs and executable bytes.
Both scope comparisons passed. Both workers reused 110,952 references per rename.
The new worker reused 8,845 terminal blocks with 1,698 reads per edit and 8,836 blocks with 1,689 reads per build.
The block count includes returns without a local or field read. It does not measure work saved.

Instructions increased by 0.329% over the entire scenario. The incremental body pass took 120.52 ms against 118.99 ms.
This proof extends coverage but gives no speed gain. Index creation still checks each candidate and replay resolves each read again.

### Statement reuse at c86dd719

On 2026-12-23, two reserved ABBA runs compared release workers from `245454bb` and `c86dd719` on the same frozen `245454bb` driver.
Each worker ran twelve renames without the machine procedure cache. Each median covers 24 samples per version.
The first run pinned the process to core 4. The second allowed all 16 logical processors.

| Affinity and worker | Edit without projection (ms) | Incremental check (ms) | Full check (ms) | Incremental build (ms) | Full build (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Core 4, baseline | 346.73 | 284.29 | 298.76 | 1082.86 | 1101.17 |
| Core 4, statement reuse | 351.09 | 285.53 | 299.47 | 1118.73 | 1132.89 |
| All cores, baseline | 356.19 | 170.96 | 210.12 | 371.12 | 412.18 |
| All cores, statement reuse | 358.97 | 171.74 | 209.80 | 374.56 | 408.25 |

Both workers reused 110,933 references per rename. The new worker also reused 1,516 local declarations in each edit and build.
All 96 pairs agreed on diagnostics, inputs, imports, modifications, procedures, both call graphs and executable bytes.
Each rename produced identical executable bytes across runs as measured by its digest.
Both scope comparisons passed. The Workbench also retained the declaration inside a branch across 24 successive renames and index eviction.

The change did not speed up the workload. Instructions rose by 0.048% on core 4 and 0.050% on all cores.
With all cores available, checking bodies alone took 118.38 ms. Replaying individual declarations leaves most statement and expression visits in place.
The next proof needs to skip a larger region, including its references, while detecting changes to every external binding.

### Reserved rename comparison at cbfcb2a0

On 2026-12-23, two ABBA runs compared release workers on the same frozen driver from `3f602674`.
Each worker applied twelve distinct renames on the reserved Linux AMD64 host.
The first comparison changed reference reuse alone. The second included the parameter return proof.
Each cell below gives the median of 24 observations per version, in milliseconds.

| Comparison | Edit without projection | Incremental check | Full check | Incremental build | Full build |
| --- | ---: | ---: | ---: | ---: | ---: |
| First baseline | 366.05 | 171.06 | 210.50 | 366.67 | 407.36 |
| References | 358.54 | 170.99 | 210.35 | 370.53 | 410.78 |
| Second baseline | 364.05 | 170.59 | 211.87 | 370.42 | 412.32 |
| References and returns | 359.49 | 171.82 | 210.29 | 373.45 | 414.66 |

The combined worker reused 110,885 references per rename. Whole bodies rose from 90 to 95 and prefixes stayed at 678.
The worker used 0.21% fewer instructions across the scenario. Neither comparison establishes a faster semantic check.
The combined worker spent 118.58 ms checking bodies alone, above the 50 ms target for the entire check.

All 96 incremental builds matched their full builds on diagnostics, inputs, imports, procedures, call graphs and executable bytes.
Both scope comparisons passed. Each rename produced the same executable digest across all eight runs.
The temporary worker printed the digests outside the measured builds. The combined worker also printed the reference count.

### Reserved host profile at 99c97a41

On 2026-12-23, `formulatool bench-source` ran on the reserved Linux AMD64 workhorse.
Twelve distinct renames of the driver alternated the order of the two builds. Neither build used the procedure cache.
The comparisons of diagnostics, dependencies, procedures, call indexes and executable bytes passed.
Each incremental build reused 90 complete bodies and 678 prefixes.

| Median time (ms) | Parent index | Full check |
|---|---:|---:|
| Resolve declarations | 26.66 | 26.33 |
| Check procedure bodies | 117.74 | 156.98 |
| All semantic checks in the build | 171.72 | 209.73 |
| Build including checks | 368.10 | 410.71 |
| Apply the graph edit without a display projection | 361.12 | 429.41 |

The incremental semantic check reached 182.25 ms at p95. Procedure bodies alone exceeded the 50 ms target.
The separate input test replaced a value in `VALUE :: 17`. Over 41 frames, the median time to pixels was 0.532 ms and p95 was 0.547 ms.
This test measures local feedback before the worker finishes a rename.

In a separate run, pin the release runner to core 4 and record user cycles at 799 Hz with the monotonic clock.
Select the twelve incremental intervals for each check pass. Weight each instruction sample by its period.
Of 1,895 samples in procedure bodies, the largest cycle shares were `check_expr_body` (10.4%), `check_stmt` (5.6%),
`check_selector_reference` (4.5%), `body_find_local_binding` (4.1%) and `check_ident_reference` (4.1%).
The edit intervals also exposed `syntax_binding_references` (5.8% of edit cycles).
These shares exclude callees. They cannot establish a wall-time gain.

The next reuse test must avoid revisiting unchanged statements and references together.
Measure both the semantic check and the complete edit. Invalidate the result when resolution changes in an unchanged body.

## Storage and recovery

Select the history input by type. An in-memory catalog borrows byte ranges without calling file operations.
The allocator and assertion handler remain opaque. Their effects prevent a general no-filesystem guarantee.
A publication file checks its size and owns each range it reads. Both use the same record and catalog validation.
A runtime choice based on a nil slice gave memory callers a false path to the host file API.

Use a portable object model that works in a host directory, in an archive and over the Modus store.
Start with the project's BLAKE3 implementation for object addresses. Specify a distinct domain, schema version and object kind for each encoding.
Use explicit lengths, integer widths, byte order and canonical ordering. Preserve order where the language observes it.
Publish test vectors before another implementation writes the format. A digest identifies bytes; it grants no access or execution rights.

```text
branch -> revision { change ID, parents, snapshot, description }
           snapshot -> modules, unit order, declaration map, inputs, package selections
             module -> source units -> declarations -> syntax objects
             inputs -> assets, declared data and build definitions
checked result (snapshot, configuration) -> bindings, dependency groups, diagnostics
local state -> drafts, selections, view queries, indexes, caches
```

Store small nodes together. Start with one independently addressable source object per declaration and separate unit framing for shared trivia and directives.
A nested occurrence remains selectable without a separate disk object. Compare whole-declaration writes with subtree sharing on real edit traces.
Avoid one file per node. A pack index can move bytes during compaction without changing their address.

**Publish the root last.** Write and verify new objects, make them durable, then replace the branch head only if it still names the expected parent.
A crash before publication leaves the old head usable. A competing writer leaves a proposal against the old base.
A reader pins its snapshot for the duration of a query, build or debug session.

Keep a recoverable draft separately from accepted revisions. Coalesce keystrokes without discarding explicit checkpoints.
Retain branch heads, user pins, active readers, pending transactions and recoverable drafts during collection.
State the retention policy before pruning unreachable objects. An old address cannot recover bytes that no store retains.

Treat imported objects as untrusted input. Bound sizes, nesting, decompression and total traversal work. Refuse unknown versions, missing children and malformed indexes.
Syntax containment must be acyclic. Recursion belongs to the binding graph. Verify the requested digest before exposing an object.
A partial checkout can browse available declarations. A build must identify missing inputs instead of consulting an unrelated working tree.

### Working copy and named changes

Opening a project pins a base revision and starts a private working copy. A user can edit many files before recording one change.
The working copy can contain incomplete syntax, missing references and inconsistent intermediate types.
Keep text input, structural gestures and local undo responsive without waiting for a compiler check or file operation.
Run diagnostics on a worker against a numbered draft. Discard results for superseded drafts.
Recovery can save the draft in the background. Typing, Apply, undo, autosave and checking do not advance the branch.
Never keep a database writer lock while a person edits. Take it only for publication and compare the expected head.

Separate a logical change ID from the immutable revision address, its editable description and any branch name.
For example, start from A. Rename a type, update callers in three files and add a test.
Record one change called "Rename the request type". Its first revision B has parent A and change ID X.
Correct a missed use and amend X. The new revision B2 still has parent A and ID X.
The visible line is A → B2. Retain B in the operation history for undo and for readers that pinned it.
An amendment can also change the description. Descriptions need not be unique.
Start a new change to get ID Y with parent B2. A branch name separately selects a revision.
If another writer moved the head, retain the draft and report the divergence. Never overwrite the winner.

Acceptance: enter 100 characters, undo a gesture and restart after draft recovery. The branch must still point to A.
Record once, amend twice, then start a new change. The visible history must contain exactly two logical changes after A.
Check that the superseded revisions remain recoverable and a concurrent reader still sees its original bytes.
Do not count storage generations or editor checkpoints as logical changes.
The graph editor first separates checked working states from explicit Commit and Amend actions.
Keep one checked graph per undo position. Share unchanged files with the preceding state.
An edit after Undo allocates a separate segment. Retire Redo only after the new projection and history entry succeed.
Remove borrowed index and view pointers before releasing the discarded segments. Keep the history array outside these segments.

Retain the base semantic index and two recent indexes. A scalar edit can use the base layout for later display
only if its checked entry point, ordered scalar identities, kinds, type aliases and resolved references match.
Reconstruct names and integer values from the selected graph. The temporary projection has no scope or semantic cache.
Never use it to edit or publish. Recheck an evicted graph before either operation.
This trades a second check on the first divergent edit for fewer checks during repeated Undo and Redo.
`std:devenv/history` owns the working copy cursor and redo path. It borrows immutable values from the caller.
The worker previews navigation with a local cursor and accepts edits only after validation and projection succeed.
Keep the displayed projection and the previous projection in separate worker-owned arenas.
An edit builds in the inactive arena. Failure can evict a cached view but cannot overwrite the displayed rows.
Local undo and redo reuse matching projections. Resolve selection by ID again. A fold or focus change invalidates the other view.
Commit can reuse the displayed rows because they own their spelling. Clear graph pointers before releasing the checked states.
The number of display buffers is independent of the number of undo positions.
Apply checks the candidate without encoding a snapshot. Failure keeps the previous projection and working state.
Treat a rename as a change to both spellings. A new spelling can capture a local in a caller.
Prove that a reused declaration keeps its bindings before trusting its prior result. Otherwise run the complete check.
Changes to line wrapping can shift rows beyond the edited declaration. Reuse must preserve the order of symbols,
the rows of references and the positions of names, including callers in other files.
Compare consecutive renames against a fresh check and projection, including a rejected edit between two successful edits.
An exact inverse of the last scalar edit can use its checked parent while the index remains resident.
Require identical ordered scalars apart from the edited value, the original entry point and identical resolved references.
Record a new gesture even when the graph matches. Index ownership follows the original state in the retained prefix.
Reuse the inactive projection only when it belongs to that parent and contains no closed delimiter folds.
Keep the ordinary validation path for new names. Measure those separately from exact inverses.
For a direct rename, retain the changed token offsets in the child graph's coordinate system.
An unchanged procedure in a changed file can reuse an answer only after checking its current types and dependencies.
Require the exact parent and child file tables. Invalidate this evidence after any other syntax rewrite.
Keep this evidence in memory. An imported graph must establish its own answers.
Undo and Redo move within the draft before navigating published history. A new edit drops the draft redo path.
Commit publishes one revision against the base. Amend replaces the current leaf using the same parent and visible change number.
Each checked state carries only the splices of its own gesture. Collect the active prefix when recording a change.
Exclude undone gestures. Include the base revision's splices only for Amend.
Bit 7 of the splice kind starts a subsequent batch. The first batch starts implicitly.
Order anchors within a batch. Preserve batch order because later operations can target an earlier copy.
Replay each batch against its checked predecessor. Merge a sequence with independent scalar edits.
Reject competing structural sequences until the merge can establish independence across intermediate states.
For a compound change with splices, replay from the publication parent before writing. Compare the encoded result byte for byte.
If the gestures cannot form one transaction, keep the draft. A scalar edit must never erase the splice journal.
Reject amendment of a root or a merge. In FMDB, replace only the active branch tip.
Other branches keep their original ancestry, including any descendants of the replaced revision.
For session-local checkpoints, require a leaf. Keep the old immutable bytes reachable by address.
Save copy exports the committed state. Refuse it while a draft is pending.
With an output path, keep session-local checkpoints and leave the input untouched.
With `source open --in-place`, require an authenticated FMDB without an output path.
Show a change description field while the working copy is dirty. Commit requires a description.
Amend can retain the current description. Clear the field only after successful publication.
Keep Undo and Redo at fixed positions as the draft changes. A second Redo click must never activate Amend.
Reserve the publication controls even when a clean draft disables them.
At 600 logical pixels, the code, map, history and data views must keep the same selection and actions.
Remove secondary labels first. Keep publication actions distinct and mark clipped digests with an ellipsis.
Copy the full digest even if only its prefix fits. A resize must never submit a change or clear pending input.
When a resize hides a field, keep focus and its selection until the field returns.
Limit horizontal scrolling to the overflow of visible code after the gutter and right margin.
Measure the painted monospace runs, including their indentation, and add the continuation offset once.
Ignore paths and detail rows. Skip measurement at the left edge. During a rename, keep the field and its controls visible.
Start the map transition at the editor offset. Reduce the preview offset continuously to zero at the first map level.
Keep the editor offset for the return trip while the visible code still needs it.
If a selected row was visible, keep it visible when fewer rows fit. Preserve an intentional scroll away from that row.
Show up to two rows before a new selection, but reserve a row for the selection first.
Show the new whole-file pin in Details and print it on publication so the owner can reopen the database.
Undo and Redo in this mode move only inside the draft. Never turn navigation into a database write.
On the worker, prepare the complete suffix against the pinned bytes. Check the replay before taking the file lock.
Use the storage transaction to compare the original bytes under the lock and append only that suffix.
Prepare every required allocation before publication. Leave the draft usable after a failed comparison or write.
Finish recording on a separate path from accepting a gesture. Validate the applied prefix before linking a checkpoint or writing the database.
Only success installs the revision, pin and prepared display. No fallible history edit follows publication.
On conflict or required recovery, invalidate cached history and block further writes. Keep the displayed rows, cursor and Redo path.
Keep only the active base in memory. Load the next base from the new trusted pin when the next edit needs it.
An amendment after restart must find its logical parent through the verified operation chain.
Save draft records the checked gestures, cursor, description and incomplete field in the same file.
On explicit resume, replay all gestures through the worker and return to the stored cursor.
Preserve the visible projection during a save. A changed fold can otherwise move the edit field to a different occurrence.
See [draft recovery](../data/source_database.md#draft-recovery) for the trust boundary and operation chain.
The compact document editor and ordered CLI steps retain their existing checkpoint behavior.

### Compact project widths

The project grammar does not impose a field, argument or local count per declaration.
FMS v4 encodes the declaration count as a u16. Use the actual count for the declaration index,
component stack and projection. Verify the minimum payload before allocating from an untrusted count.
The unit count occupies one byte. A bit matrix sized from that count records direct imports.
An import of unit 64 must never alias unit 0. Check the count before multiplying the dimensions.
Each stored expression consumes at least one source byte. Each token except EOF does too.
Use the text budget and the remaining encoded bytes to check counts before allocation.
Expression names and gaps occupy disjoint parts of the reconstructed source. Count their bytes once in the maximum payload.
Derive signature arity from the declaration body. Do not narrow the count to one byte.
Size validation and emission scratch space from the input. Nested applications need disjoint ranges for their pending operands.
Check duplicate bindings and field names without scanning every preceding name for each new entry.

### Reopening the driver database

At `76b210b7`, a release compiler reopened a portable FMDB capture of the 682-file driver on Linux AMD64.
The database digest was `423ecd8aec7c6725ac4082b672f7cc6c0ae551a2e8fe5f41a8891d87b248305e`.
All twelve debug builds used `--cache never` and matched the uninstrumented executable byte for byte.
The machine also ran qualification tests. These measurements locate work and cannot establish a speed change.

Temporary counters measured six trials per thread count, in the order 1, 16, 16, 1 repeated three times.
Single-thread runs used CPU 6. The parallel runs used CPUs 0–15. Values are medians in milliseconds.

| Interval | 1 thread | 16 threads |
|---|---:|---:|
| Decode the database from memory, including the catalog | 585.2 | 115.9 |
| Open and verify the catalog and generation | 66.4 | 24.4 |
| Install the decoded graph in the compiler | 0.9 | 0.8 |

File workers overlap. These counters sum elapsed time across workers, including preemption.
They exclude uncompressed object checks and other file metadata. Do not add them to the intervals above.

| Work inside file decoding | 1 thread | 16 threads |
|---|---:|---:|
| Verify stored and expanded block digests | 151.6 | 262.4 |
| Expand LZ4 blocks | 33.4 | 76.8 |
| Decode tokens into native slots | 39.1 | 95.2 |
| Decode node shapes and native nodes, including local checks | 134.3 | 368.1 |
| Validate syntax links | 31.1 | 61.5 |

The native decoder fills compiler slots directly. There is no separate whole-tree conversion pass.
The intervals exclude the initial file read. A live session already owns the decoded graph.
Keep both integrity checks when optimizing the node reader.

For tokens with implicit identities, a forward gap and a length below 15 share a byte.
Their sum fits in a byte. Check it against the remaining source before adding it to the previous end.
Keep the extended decoder for backward positions, explicit identities and longer spans.

On the 682-file driver at `6d0556e8`, run the six permutations of text, original FMDB and short-token FMDB.
Use Linux AMD64 release compilers, debug output and `--cache never`. Pin one thread to CPU 6 and sixteen to CPUs 0–15.
All 36 executables matched (SHA-256 `95b3ff14c5fdd37c4bc376fbc3face2260d7d63909d4b075f3669eb6d4f046e9`).
These medians include competing qualification runs. Build time uses the rounded CLI output.

| Threads | Input | Load (ms) | Build (s) | User instructions (billions) |
|---:|---|---:|---:|---:|
| 1 | Text | 283.5 | 3.15 | 9.882 |
| 1 | Original FMDB | 556 | 3.45 | 11.387 |
| 1 | Short-token FMDB | 567.5 | 3.90 | 11.362 |
| 16 | Text | 109.5 | 1.20 | 10.123 |
| 16 | Original FMDB | 126.5 | 1.25 | 11.623 |
| 16 | Short-token FMDB | 112.5 | 1.25 | 11.598 |

The short path saved about 24 million instructions per single-thread build.
It won three of six load comparisons at one thread and five at sixteen. Elapsed time needs a quiet host.

### Worker measurements

Keep the benchmark opt-in under `formulatool bench-source`. Build a separate release runner to keep the project tool independent of editor imports.
Report each trial in nanoseconds. Compare the saved graph with a build of its exported text outside the timed interval.
For distinct renames, alternate full and incremental builds of the same edited graph.
Only the incremental build borrows the parent semantic index. Both builds start without a machine-code cache.
Compare diagnostics, recorded inputs, module and foreign imports, procedures, both call indexes and executable bytes after timing.
Report declaration resolution and procedure bodies separately for each pair. Read the existing trace after both builds finish.
Report reused semantic answers separately from phase durations. A fast edit alone cannot establish build reuse.
For a direct integer field return or comparison, reuse only the checked operation and its primitive types.
Resolve the parameter and direct field again in the current record. A layout change can move the field without changing its type.
If the field disappears or its type no longer matches, run the ordinary checker.

For ordinary selectors, retain the position of a direct field, never its program-local symbol or type.
After resolving the receiver, check the position against the current complete structure and compare the member name.
Direct names are unique. A match proves only the lookup. All later checks still use the current field.
On a miss, run the usual lookup. Only the serial index builder writes positions. Compilation workers read the parent.
Store one-based positions in 16 bits. Zero means no hint. A larger position always uses the ordinary lookup.
Count verified positions separately from whole answers, since an expression can contain several selectors.

On the 682-file driver at `194e4274`, the release runner checked 12 distinct renames on a shared Linux AMD64 host.
Each incremental build reused 73 semantic answers. All 12 comparisons matched, including executable bytes.
The median check took 972.6 ms with the parent index and 1,198.1 ms without it.
The corresponding load, check and generation totals were 2,494.0 ms and 2,711.7 ms.
Replay won 9 of 12 checks and 5 of 12 builds. These loaded-host results establish no consistent build speedup.
The validation and display of the edit are separate from the build. Neither time belongs in the build total.

At `91583e87`, each of 12 distinct driver renames reused 90 answers. All diagnostics, inputs, imports, outgoing calls and executable bytes matched.
The parent index reduced check time in 10 trials and total build time in 11 trials.
On this shared Linux AMD64 host, median checks took 271.6 ms with the parent and 322.5 ms without it.
Median builds took 626.7 ms and 686.5 ms respectively. Compare paired runs only. Host load differed from the earlier measurement.
The separate 41-sample input test took 0.741 ms from key to pixels at the median and 1.114 ms at p95.
The full driver check still exceeds the 50 ms target.

On workhorse, freeze the 682-file driver from `b75e973a` once. The portable database has SHA-256
`3139ad396484c78d2412aa872862153d6d4a3b3317afc23239ccdec2cc7a1c05`.
The isolated rename runner used this same database for both versions, with 16 threads and no machine-code cache.
The first profile on a shared host recorded 2,856 user-cycle samples during incremental procedure checks.
Expression, statement and selector checks accounted for 265, 127 and 115 samples respectively. Direct record probes accounted for 74.

On the reserved host, run the 12 renames in four series: baseline, compact positions, compact positions, baseline.
Alternate full and incremental builds within each series. Each incremental build reused 90 complete answers.
Each candidate build also verified 112,803 field positions. All 48 full and incremental pairs matched.
The executable digest for each rename also matched across the four series.

| Median of 24 trials (ms) | Incremental check | Full check | Incremental build | Full build |
| --- | ---: | ---: | ---: | ---: |
| Baseline | 175.196 | 212.109 | 379.626 | 415.917 |
| Compact positions | 175.183 | 213.273 | 379.053 | 414.637 |

The candidate beat the baseline in 12 of 24 incremental checks. The measured difference establishes no speedup.
Total user instructions per series increased by 0.07%, including index construction and all comparisons.
The two candidate series spent 121.6 and 121.7 ms in procedure checks and about 26.5 ms in declaration resolution.
Meeting 50 ms requires skipping larger units of verified work.
The separate release self-build gate missed the target: 299,715 lines, 421.0 ms median after 120 warmups, 0 of 80 above one million lines per second.

Run `./build/formulatool bench-source` without a window. The runner inherits the caller's CPU affinity.
For the measurements below, use `taskset -c 6 ./build/formulatool bench-source` on the same host. Run two warmups and nine measured trials.
Start each trial with a new worker and arena. Time synchronous calls to `source_view.process` with the monotonic clock.
Load the 587-file compiler database (89,825,906 bytes). Rename `analyzer_registry` to `combined_analyzer_registry`.
Check the draft flag and parent after each action. Save the last revision outside the timed interval.
The table gives medians. It excludes rendering, keystrokes and writing the saved file.

| Action | Rebuild every view | Keep two views |
| --- | ---: | ---: |
| Load | 1,409.665 ms | 1,411.988 ms |
| Rename | 698.333 ms | 695.432 ms |
| Undo | 412.365 ms | 4.005 µs |
| Redo | 409.435 ms | 1.365 µs |
| Commit | 866.824 ms | 461.883 ms |

The slowest cached undo and redo took 4.313 and 1.538 µs. A cache miss still rebuilds a projection.
One separate trial per binary used 36,106,675,007 and 26,650,852,316 user instructions (`perf stat -e instructions:u`).
Peak resident memory in separate single trials fell from 1,836,760 to 1,042,108 KiB.
Both workers saved identical bytes. Direct compilation and compilation of the exported text produced identical executables.
Rename still prepares the whole projection. These measurements do not establish typing latency.

In a separate single-file trial, focus on main, show statements and remove 80 calls to `noop()` in one batch.
The median batch time fell from 1.723 to 0.386 ms. Group deletions by file and rebuild each affected file once.
Local moves separate runs of deletions. Alternate two temporary arenas within each file. Retain the last state in the edit arena.
Copies and transfers between files end a local run. Preserve journal order when checking token joins and recording retired IDs.
Collect touched procedures in one walk per affected file. Test each affected reference against the merged procedure spans.
The 4,096-deletion regression limits the edit arena to 1 MiB. It excludes the input graph and temporary planning storage.
The mixed regression alternates 1,024 deletions and 1,024 local moves in a 1.5 MiB edit arena.

The integrated command on the later 588-file corpus measured 0.417 ms median for the batch (0.441 ms maximum).
The rename took 747.858 ms median and 750.661 ms maximum. Undo took 3.924 µs and redo took 1.306 µs at the median.
Commit took 467.179 ms at the median. Compare revisions on the same frozen input before attributing a difference to the worker.

The in-place case starts each trial with a synchronized copy of the compiler database.
Commit includes parent verification, the lock, the append and both synchronizations. It excludes preparation of the input copy.
On the 592-file project the median was 188.04 ms and the maximum was 206.51 ms over nine trials on CPU 6.
Compile the published file with the returned digest. Compare it with the in-memory change and its text export.
The next edit reloads the published base. This benchmark stops at publication and excludes that reload.

The draft case saves two descriptions and two incomplete names. A new worker must restore the second field and selection.
Before Commit, compilation must match the initial executable. After Commit, it must match the in-memory rename and its export.
Two release runners used byte-identical 593-file inputs (90,486,602 bytes, SHA-256 `2e1e58a8ef3c89d65ea11eefc0a689a035c7cde3cbad46a64a5661abca71431b`).
Both used CPU 6, two warmups and nine trials. Times include the locked comparison and both syncs for each write.

| Worker action | Rebuild index, median (ms) | Reuse opening index, median (ms) | Reuse, maximum (ms) |
|---|---:|---:|---:|
| Commit without saving | 188.614 | 55.492 | 58.058 |
| Save first draft | 192.870 | 54.156 | 62.357 |
| Save second draft | 190.610 | 190.714 | 197.184 |
| Resume and replay | 1424.591 | 1421.843 | 1597.982 |
| Commit after resume | 177.479 | 54.991 | 64.079 |

Reusing only the opening index avoids hashing the same parent again. The second save still reads and authenticates a newer physical parent.
Resume includes loading, checking, replay and projection. These times exclude rendering and interaction with the window.

The next comparison uses the sources of 155bdccf for both runners (90,496,301 bytes, SHA-256 `7e35a7d6d0ba0d0c5edf274ff17e9836248cb749c0a4772ff6048a5aae9b3d6b`).
Use the same protocol and CPU. Advance the index after each save and compare the retained segments under the lock.
The first save pays for preparing the next index. The second save can use it without rereading the parent before locking.

| Action | Opening index only, median (ms) | Advance index, median (ms) | Advance index, maximum (ms) |
|---|---:|---:|---:|
| First save | 54.026 | 59.175 | 68.379 |
| Second save | 195.196 | 48.600 | 51.498 |
| Resume | 1375.428 | 1334.930 | 1443.537 |
| Commit after resume | 55.047 | 54.214 | 57.314 |

The second save took 75.1% less time at the median. Both runners reproduced the initial and renamed executables.
The session retains one copy of each appended generation and two indexes. It releases both indexes and the file bytes on Commit or Amend.

### Visible editor frames

Measure the worker projection and the visible frame separately. Keep the viewport, track count and visible labels fixed.
Compare a short history with 8,192 revisions on 32 tracks. Scroll before timing and check the rendered pixels.
Measure field input separately from the semantic check. Verify the resulting text after each trial.
Report the median, 95th percentile and maximum for interactive samples. Do not enforce time limits in correctness tests.

Run `taskset -c 6 ./build/formulatool bench-source` on Linux amd64. Use two warm-ups and 41 trials with the software renderer.
The 720 by 400 window shows nine tracks. The 32-pixel rows use neutral paths and round nodes.

| Operation | Median (µs) | p95 (µs) | Maximum (µs) |
|---|---:|---:|---:|
| Layout, 256 revisions | 6.729 | 8.792 | 13.279 |
| Layout, 8,192 revisions | 131.345 | 141.096 | 147.339 |
| Draw, 256 revisions | 366.374 | 389.401 | 403.996 |
| Draw, 8,192 revisions | 365.349 | 380.913 | 413.129 |
| Text event through drawing | 531.122 | 544.717 | 545.054 |

These samples exclude native event delivery, display presentation and analysis.
The separate in-place compiler rename took 738 ms at the median. It still rebuilds the projection.
On a private X11 display, close the window immediately after typing `pending_close`. Resume with the printed pin.
The field retained its exact text. A separate resize from 1,200 by 800 to 760 by 480 kept both parent controls visible.

### Recover the compiler from history

The database from the second comparison grew to 90,812,433 bytes after two draft saves and Commit.
On Linux, `strace -e read,pread64` showed one read of those bytes and one end-of-file check for `source history`.
Recover each of the four reported prefixes. Compare its size and bytes with the original prefix, then build it directly.
The initial generation and both drafts reproduced the initial executable. The fourth reproduced the renamed compiler.
The comparison used the same compiler binary for all four builds and disabled the build cache.

On the same input and CPU 6, the release runner read and verified four generations in 152.429 ms at the median.
The maximum was 246.896 ms over nine trials after two warmups. The timer excludes formatting and rendering.
These measurements include checking every physical record length, even for retired records outside the selected catalog tails.
Each trial compared all four prefix digests with the worker's saved digests.

The DAG runner measured 142.822 ms median and 148.346 ms maximum for four operations on CPU 6.
Projecting these operations into two revisions took 3.422 µs median and 3.947 µs maximum.
These times exclude layout and drawing. The small graph does not measure large histories.

### Switch branches in a compiler database

Start with the 90,496,301-byte compiler database above. Create `topic` and set integer 1520418422821 to 17.
Switch to `main` and set 1520418422881 to 65. Merge `topic`. These five operations added 401,650 bytes.
Compile the merge, its text export with the exported library and a direct edit of both integers on the original input.
All three debug executables matched byte for byte with the cache disabled.

Use the same six-generation file for each switch. The measured input had 90,897,951 bytes.
Its SHA-256 was `368e12733bf4aae2ddf96ce996b9a1a6e6dba0e59a78cadb8425acf7a179466d`.
Fresh named changes generate random IDs. Compare readers on copies of one file.
On Linux, alternate two release compilers on CPU 6. Time the entire switch to `topic`, excluding the initial copy.
Discard one warmup pair. Over nine pairs the median fell from 733 ms to 493 ms.
The first reader hashed the file for history, the current index and the selected prefix.
The second authenticated the full input once and selected the earlier catalog under the same index.
Both appended 77,226 bytes. Compare the resulting files after every pair. All ten pairs matched.
One additional pair with `--threads 1` and `perf stat -e instructions:u` retired 10,806,157,703 and 7,100,642,963 user instructions.
On the second reader, `perf record -e instructions:u -c 1500000` collected 4,733 samples.
BLAKE3 compression accounted for 46.02% of the samples. Syntax replay accounted for 5.30%.

The [branch example](../../../docs/structured-source.md#branch-and-merge-in-one-database) also ran on the 596-file compiler.
It renamed a procedure and a constant on separate branches and amended the first description.
The merged release executable reproduced itself. All seven recovered generations matched their exact file prefixes.

For a separate size check, commit one 8 MiB ASCII description and append 512 draft saves with the same published revision.
The 8,638,630-byte database produced 514 JSON rows. Their descriptions totaled 8,388,608 bytes.
GNU time reported 24,168 KiB peak resident memory for the release CLI on Linux. Only the commit row emitted the description.
On Linux, inject ENOMEM during growth of the row buffer and its exact-size retry.
Expect exit status 1 and a single JSON diagnostic. If all further allocations fail, even the diagnostic can be unavailable.

### Interchange with Git and plain text

One representation owns a given working revision. Avoid two independently writable mirrors with implicit last-writer-wins synchronization.
Export deterministic `.fm` files with real module boundaries, aliases, build tags, assets and canonical paths. A stock compiler must build the export.
A separate optional identity map can accompany a round trip. Plain text alone cannot recover every edit lineage.

For external edits, compare the export base, the new text and the current snapshot. Reconcile unambiguous changes and show competing matches.
A project can keep Git as its publishing history. A native store can exchange missing immutable objects from selected roots.
Preview the reachable private definitions and resources before exporting a slice. Sharing a root can disclose more than the displayed declaration.

Treat the entire .fm tree as a build target. A pre-commit hook can invoke the same export command as a developer or CI.
Keep relative paths and module boundaries. A check-only mode reports drift without writes. Protect unrelated paths and external edits.
Do not silently stage files or read a moving branch during export. A hook for a partial commit must export the staged snapshot.
Compilation from the structured source never depends on the presence or freshness of this target.

## Editing a program through views

The editor belongs in the Formula distribution, alongside the build inspector. The graph and operations must also work in a headless client.
The compiler owns language meaning. A workspace service owns objects, revisions, queries and transactions.
An editor owns the projection, selection and navigation history. The kernel of the compiler needs no window or branch manager.

A continuous document is an ordered query over a pinned snapshot. It can contain:

- every module, with folded declarations and a visible scope boundary;
- a type, its constructors, readers, writers and tests across modules;
- a call path expanded inline, with links back to a previously visited recursive component;
- a feature rooted at several procedures, with incoming users at the boundary;
- the changed signatures, affected callers and diagnostics between two snapshots;
- a saved query such as public procedures taking an allocator with a possible filesystem write.

Each visible span maps to its origin, occurrence and revision. A repeated occurrence can have several screen positions.
A heading, an ellipsis and a synthesized qualifier have no editable source span. Show which scope receives a new declaration.
Dragging a row to sort a personal view changes only the view. Moving a declaration across a scope boundary requests a checked edit.

Support ordinary typing, paste and structural operations together. A typed hole carries an expected syntactic role and, when available, an expected type.
An incomplete paste can stay as a recoverable text fragment. Never discard input to keep a tree well formed.
A draft can show the last checked bindings with their revision and a visible stale state.
An unresolved hole cannot become a default value in an executable. Preserve the last successful build separately.

Keep cursor anchors on occurrences. If an edit removes the selected node, move to its nearest surviving enclosing node and explain the invalidation.
Freeze the visible order during an edit that changes query membership. Refresh the results at the edit boundary.
Otherwise a procedure can disappear under the cursor as soon as the user fixes the error that selected it.

Workers read storage, update indexes, analyze revisions and prepare projections. The interface renders visible rows from immutable results.
Discard a late result for another revision. Use the existing [LPF revision and edit rules](lpf.md) for text clients.
A projected document needs an origin map before it can accept range edits. A selection across disjoint origins cannot become one contiguous text replacement.

## Operations for people and agents

Start with the questions behind `find`, `impact`, `diff`, `explain` and rename.
Return structured data from a shared implementation. A human picks a row; an agent passes the same handle.
A handle includes the project, snapshot, declaration, optional occurrence and configuration. A digest alone does not grant permission to edit.

| Operation | Useful result |
| --- | --- |
| Find by name, type, signature, effect or source pattern | Stable candidates with scope and evidence. Give all candidates for ambiguous names. |
| Inspect a declaration | Source, signature, visibility, origins, version history and selected dependencies. |
| Trace uses | Reads, writes, calls, type uses and compile-time observations, with direct edges and paths distinguished. |
| Re-root a view | A slice with chosen roots, direction, edge kinds, depth, cut points and unexplored edges. |
| Plan a change | Expected old bindings, edits, new requirements, public changes, affected tests and unresolved choices. |
| Compare revisions | Moves, copies, insertion order, body changes and changed bindings, including unchanged source with a new target. |

Bound each query by work and output size. Tie continuations to a snapshot. A frontier cut by a limit differs from an empty result.
Return the evidence path for a reported effect. Keep unknown calls and excluded configurations visible.
An agent can fetch signatures first and individual bodies on demand. The context cost then follows the question instead of the size of the containing files.

### Re-rooting has three different meanings

1. **Explore.** Start at `layout_compute` and follow outgoing calls. Switch direction to see its callers. No program changes.
2. **Build a slice.** Select roots for a test, demonstration or benchmark. Include required types, data, initialization, resources and compile-time inputs.
   Report missing host services, foreign libraries and runtime dispatch. A reachable call graph alone does not define a runnable program.
3. **Extract a module.** Move ownership of a selected set. Preserve behavior at the boundary or present the semantic changes for a decision.

For example, extract `layout_measure` and `layout_compute`. Both use a private helper. The renderer also calls that helper.
Compute the incoming and outgoing edges of the proposed set. Keep mutually recursive members together unless an explicit new boundary breaks the cycle.
Classify each dependency as owned, shared, external, generated or unresolved.
Offer choices for the shared helper: keep it in its original scope with an accessible interface, move its other users, or introduce a shared module.
Do not silently widen visibility, duplicate mutable state or create an import cycle.

Re-resolve the candidate. Compare old and new targets for every retained use, including implicit selections and named arguments.
Show changes to exported names, initialization, observable source locations, layouts and effects.
When evidence is incomplete, mark the operation as an unverified proposal. Preserve the old root.

## Divergence, review and publication

An experiment on one declaration is a branch of a coherent project snapshot. Unchanged objects remain shared.
This gives a procedure its own visible history without asking the compiler to assemble a moving collection of independent heads.

```text
base P0: measure M0, compute C0, draw D0
     |-- P1: measure M0, compute C1, draw D0    allocator experiment
     |-- P2: measure M0, compute C2, draw D0    SIMD experiment
     +-- P3: measure M1, compute C0, draw D0    new measurement API

candidate P4, parents P1 and P3: measure M1, compute C1, draw D0
```

The same `C1` source can require a different resolved object under `M1`. The candidate can also fail to type-check.
Keep both parents available. An author can transplant one edit into a new candidate and leave the other proposal open.
Undo followed by a new edit preserves the abandoned checkpoint as a sibling until the retention policy releases it.

A transaction progresses from a pinned base through a draft, a reviewed plan, a checked candidate and a conditional publication.
Cancellation or a failed check leaves the published head intact. Store failed experiments under explicit draft references.
Separate read, edit, execute and publish permissions. A search or a proposed move must never implicitly execute project code.

Use a three-way merge against the common base. Match declarations by persistent identity and operations by origin.
The first merge accepts two stored children of the same parent. Only renames, integer edits and operator edits preserve the required shape.
Require matching IDs in the original order. Reject changes to call targets, signatures and tree shape even if only one child made them.
Check the combined document before writing a fresh snapshot. Keep both inputs immutable. The result has no implicit parent.
A rename and a body edit can combine. Two independent insertions at the same ordered position can conflict.
Delete versus edit, two moves to different owners and different choices of callee need explicit resolution.
A textually disjoint edit can add an overload that changes an existing call. Recheck the combined snapshot even after a clean structural merge.

A plan records the facts it read as well as the objects it writes. If the head changes, recompute affected facts on the new base.
A newly introduced shadowing declaration can invalidate a plan without touching any selected node.
Never apply a stale byte range or choose an arbitrary winner. Report the changed precondition and retain the original proposal.
Publish only the snapshot that passed the selected checks. Attach results to that exact snapshot, target and compiler revision.

## Experiments and rejection criteria

Run the experiments in increasing order of commitment. Each one has a useful result even if the next one fails.

1. **Virtual views over text.** Use the three `grow` declarations as the first fixture. Select each call, trace its uses and rename one private procedure.
   Verify that only its references change. Reject the silent rebinding move. Exercise [location reporting](../../../tests/location_of_declaration.fm) and [rename](../../../tests/checker_rename.fm).
2. **Lossless snapshot.** Import real modules with comments, inactive branches, file-local names, resources and generated declarations.
   Recover untouched bytes exactly. Copy one of two identical helpers, move the other and verify their independent histories.
   Interrupt each publication step and open the last durable head. Recover a draft after restart.
3. **Two compiler inputs.** Compare checked bindings, diagnostics and source spans for valid and invalid programs.
   Compare executable bytes with identical paths and options in debug and release, with one and sixteen threads.
   Repeat with different storage order, pack layout, editor IDs and view order. Reject any difference caused by those details.
4. **Agent transactions.** Reproduce the allocator, SIMD and measurement branches. Include a stale plan, a delete versus edit, a hidden rebinding and a recursive group.
   Restore the base after merging. Verify that every retained branch builds or reproduces its original diagnostics.
5. **Whole projects.** Import the Formula compiler, export plain source and verify self-hosting through both readers.
   Exercise Trame and Modus with their real build inputs. Compare target selection on Linux and Windows.
   Rebuild a retained snapshot on a second machine without the original working directory.
6. **Costs.** Compare against text on the same revision and hardware. Measure cold open, first visible declaration, edit to diagnostics, query latency, peak memory,
   bytes written per edit, retained bytes per revision and garbage collection under active readers. Report median and tail latency.
   Compare an isolated body edit, a shared type change and a configuration change. Use [the compiler speed budget](../infrastructure/speed_budget.md) for ordinary builds.

Keep a minimized regression for every divergence. Include malformed encodings, duplicate IDs, cycles, torn writes, missing objects and large valid inputs.
A structural reader that bypasses a language check, changes source-visible behavior or makes normal text builds depend on a store cannot ship.

## Decisions to leave open

- **Granularity.** Measure a per-declaration object with an occurrence map against persistent subtrees. Use edits to large procedures and repeated copies to expose the costs.
- **Scope.** Keep logical source units until real programs demonstrate an operation they cannot express. A continuous editor does not require abolishing file privacy.
- **Pinned dependencies.** Keep exact selections in snapshots. Investigate simultaneous versions only with a real consumer and an explicit account of nominal types, globals and foreign symbols.
- **Canonicalization.** Begin with conservative equality. Require counterexamples and differential tests before excluding an observable field from an address used for reuse.
- **Distribution.** Compare an optional identity map in Git with native object exchange. Require a plain source escape path in either case.
- **Compiler boundary.** Structured inputs and edits must reach the checker directly. Never reparse an emitted source projection to compile them.
  If a construct cannot yet be validated and materialized, reject it explicitly. Keep the text path independent.

## First executable slice

Start with one module and procedures over machine integers. Support a single return expression, zero or one parameter, calls and arithmetic.
This covers the square example, repeated occurrences, renaming, independent revisions and recursive calls without accepting an unchecked dump of compiler memory.
An ordered list of postfix expression trees has implicit child edges. Calls use stable declaration IDs. Every expression occurrence has its own ID.
IDs are local to the document. Preserve them on edits and keep them out of generated symbols.
Validate the entire document before following references. Build parser nodes and matching token metadata together.
The spelling buffer serves existing source spans and diagnostics. No lexer or parser consumes that buffer on the structured path.

Use the experimental `.fms` input for this subset. Refuse unrepresentable source during import, including trivia that cannot survive a round trip.
Keep the original file untouched. Text import can parse once. Binary reads and subsequent structured edits cannot.
Separate the digest of a stored snapshot, which includes editor IDs, from the digest of the program content.
Keep alternative revisions as immutable snapshots. Expose the same edit operations to the headless client and the graphical editor.
This slice does not stabilize the encoding, introduce new Formula semantics or qualify the complete language.

The [codec](../../structured/codec.fm) accepts a bounded, versioned stream. It validates lexical names, declaration targets, occurrence IDs,
operand counts, tree height and the final digest. The [materializer](../../structured/materialize.fm) constructs tokens and nodes directly.
The [loader](../../checker/loader.fm) passes them to the normal checker. An in-memory caller uses `load_document`.
Only the selected unit bypasses parsing. Other compiler inputs can still be text.
The build cache and input capture assume that the source buffer equals the input file. Refuse explicit cache reuse and capture until they model both representations.

The [resolved digests](../../structured/digests.fm) use declaration order inside recursive groups. They compare positional integer bodies in this subset.
They never authorize machine-code reuse. The [workspace](../../../library/lang/source/workspace/history.fm) verifies both parents and reconstructs branch tips.
The workspace borrows the unchanged catalog prefix. A caller allocator owns the staged table and new payloads.
Keep the original catalog alive until the staged table is released. Append a named head only after all three records are ready.
Two children can share the same parent. A merge advances only the selected branch.
The database retains published changes and saved drafts across restarts.

The [tree converter](../../commands/source_tree.fm) handles a directory as independent units with relative paths. It plans all files before writing.
An adjacent receipt identifies the last generated bytes. It refuses to delete orphaned output or replace a file whose ownership is unclear.
Publication is per file. A crash between publishing a file and its receipt needs explicit reconciliation.
The converter does not read a Git index or freeze a directory against concurrent writers. Export an isolated snapshot for a partial commit.

Before 1.0, identify which existing language observations require preservation. A working structured editor, a public binary format and a new version-control protocol are separate release decisions.

## Closed project prototype

The [project grammar](#persistent-project-syntax) extends the initial integer experiment.
One project snapshot owns the ordered declarations of all its units. An ID is unique across that snapshot.
Each unit owns a contiguous range and a list of imports. A bare document has one implicit unit.
The first project unit is main.fm. Other units are sibling files or files in module directories.
Use literal imports such as `#import "math.fm"` and qualified calls such as `math.square(6)`.
Refuse aliases, ambiguous bindings, duplicate paths, path traversal, platform selectors and unreachable units.
Keep the root first and dependencies in deterministic discovery order. Import order remains visible.
Only the selected closure enters the snapshot. No project import can fall through to a host file.
Use the normal module resolver and checker on directly materialized units. Preserve the logical names on export.
Edits, queries, views and merges share project-wide IDs. A merge cannot change the unit table.
Apply one edit set against one expected snapshot. Reject duplicate or unknown IDs.
Only the final bindings matter: a simultaneous name swap is valid even when either rename alone collides.
Keep call targets by ID and validate the combined document before checking it in memory.
An editor can keep an invalid draft. The command line publishes a checked result or no output.

Re-root queries without changing ownership. Keep a shortest path for each reachable declaration.
Stage complete immutable objects on the destination filesystem. Sync and close them before publishing by exclusive rename.
A competing writer cannot take a published name. An interrupted writer leaves at most a staging path before publication.
Publish the revision last. Readers can ignore objects without a revision. This ordering does not guarantee directory durability across power loss.
Use explicit project conversion so a folder of unrelated snapshots cannot accidentally become one program.
Reject unexpected Formula files in the closed export. Preflight every target before replacing a generated file.
Publish a new project directory by one exclusive rename. For an existing directory, preserve other files and replace only owned outputs.
Updates require a single exporter. Use separate output directories for concurrent agents.

## Lossless module experiment

The three files of `tests/private_files` are one module. The unit is a logical file, not a namespace.
Keep its relative name, module name, declaration range and trivia before each token, including EOF.
The scope of a file-private declaration is its unit. Search that scope before the shared module scope.
Use one document mode throughout import, storage, checking and export. File has no explicit units.
Module groups sibling files into one scope. Project gives each unit its own module and follows imports from main.fm.
Reject a mode that disagrees with the unit table. Never infer scope from the number of files.
Reject a rename if the spelling would bind any existing call to another ID. Keep declaration and occurrence IDs independent of byte offsets.

Use an explicit module mode for this experiment. Sort the files by literal basename. Require the same module header and no imports.
Accept the integer procedure grammar, file-private procedures and named integer constants.
Preserve comments and whitespace as gaps, never as a second editable copy of the program.
Emit minimal parentheses for binary expressions according to precedence and associativity.
Compare the materialized bytes with the original at import. Reject unsupported spellings rather than silently normalizing them.
Check each gap before allowing it to separate tokens. A comment cannot conceal a following token.
Keep the ordered gaps and visibility in the snapshot digest. Keep trivia out of the resolved body digest.
Changing a name must leave all unrelated bytes unchanged. Refuse an edit that cannot preserve its trivia.

## Whole-program differential reader

For arbitrary Formula syntax, keep the parser-owned graph in memory. Capture it immediately after loading the text closure.
Preserve the file order, module graph, imports, lexical tokens and source bytes. Never copy checked symbols or IR.
Rebuild a fresh program from the frozen syntax and check it independently. Compare the output images before publishing either one.
The second reader accepts only the graph produced by the current process. Its compiler-private nodes are not a persistent interchange format.
This tests the whole compiler while keeping the on-disk reader restricted to syntax it can validate independently.
Save a draft in the database to resume it on the active branch after a restart.

## Persistent project syntax

Use the existing project document and ID space. Keep one FMS codec, one validation boundary and one editor.
The reference project is tests/compiler/multi. Copy it to a disposable directory and delete that copy after import.
A new process must build the snapshot without reopening either source. Compare its executable and every exported byte.
Test a record rename and a cross-module procedure rename. Check all occurrence IDs after another decode.

A project can import a sibling file or a directory with one source file. Store the literal import in Unit.imports
and the portable relative file path in Unit.path. Resolve "helper" to "helper/helper.fm" by its first component.
Require a unique module per directory with the directory name as module name. Reject links and ambiguous names.
Keep directory and module identity separate from the path used for diagnostics.

Import every project with gaps for every file and explicit postfix syntax for each declaration.
The choice of a file or a directory for a module must not change its grammar.
Project always uses typed nodes. Gaps affect the spelling only. Reject a project with an implicit integer signature.
Only a root-level file can import a sibling. A nested source cannot import another file in this experiment.
A declaration with a final Record or Procedure node has no shorthand parameter or constant flag.
Each node is an Expression with an ID, a Kind, a u64 value and an optional name. The program stores no parser indexes.
Except where specified, value must be zero and name must be empty. Use this grammar in source order:

- Record: one or more Field(name) nodes, then Record. Fields have type int.
- Procedure: zero or more Argument(name) nodes, one Result, zero or more statements, a final return, then Procedure.
  Argument and Result use value 0 for int, otherwise the ID of a local Record declaration.
Pointer_Argument(name) requires a local Record ID. Derive field, argument and statement counts from the body.
- Statement: expression then Local(name) for an inferred binding; or condition, returned expression, Guard for if ... do return ... .
  The final return is expression then Return. References to arguments and earlier locals use Variable(name).
- Expressions: Integer, Variable(name), binary Add/Subtract/Multiply/Not_Equal, unary Address,
  Select(name) after its base, Call(declaration ID) after the arguments in declaration order,
  Construct(local Record ID) after field values in field order. Emit field labels from that record.
  Only Call, Construct, Argument, Pointer_Argument and Result can reference declarations here, and zero means no reference.
  Distinct records with identical fields are still different nominal types. Include their canonical declaration slots in resolved digests.
  Allow only directly imported calls or local calls. Qualify imported calls with the module name.
- Preserve minimal parentheses and every gap, including EOF. Reject byte mismatch on import.
  Reject ill-formed postfix, hidden names, duplicate bindings and unrepresentable source before publication.
  The normal checker verifies types. Keep semantic indexes and parser memory layouts out of persistent storage.

## Frozen compiler closure

The v5 reader can validate the extent of each fixed-size token or node record once.
Read explicit little-endian fields within that bound. Keep semantic range checks and reject truncated records before reading a field.
Do not cast input bytes to compiler structs. Compare the full `source show` result and a rebuilt executable against the scalar reader.

The editable grammar cannot yet express the compiler. Freeze the full unchecked loader graph as a separate FMS profile.
Capture after loading, before checking. Check the original once to collect its actual file loads.
Both `source freeze` and `source verify` need the root module's `main` procedure.
Check for it before encoding paths. Only `formula test` supplies an entry point for a test module.
Store the selected files, source spellings, token and syntax tables, module and import bindings, configuration and loaded resource bytes.
Use explicit little-endian fields and a schema tag. Never save pointers, native struct padding, semantic symbols, IR or machine code.
Invalidate this experimental profile when the compiler changes its syntax schema. Keep the editable profile independent.

The compiler cannot validate arbitrary parser graphs as editable syntax. Treat this profile like a trusted build artifact.
Require the BLAKE3 digest from a trusted freeze operation, supplied separately, before decoding any graph fields.
A checksum inside the input cannot establish provenance. Never infer the pin from the file or a sibling.
Reject missing resources during replay. Do not let a host copy select another module or satisfy a missing load.
Keep the original logical paths for checking. Export only portable paths into a new directory.
Use workspace-relative names. Map an external built-in standard library to library/ so independent programs can export their complete inputs.
Choose the root before computing a relative path. The Windows installation and the project can use different drives.
Only the built-in collection grants this mapping. An explicit collection named `std` and a sibling with the same prefix remain outside the project.
The first qualification case is the native driver in debug and release, each with its own closed configuration.

## Shared structural transactions

Keep local editing separate from persistence. Only the database records branch tips and merge parents.
Expose canonical decimal integer literals of physical graph files as editable expressions.
Pack the one-based file slot and a persistent node number into a 64-bit ID. Initial numbers match AST slots.
IDs belong to a lineage. A new text capture starts another lineage. Never derive IDs from byte offsets.
Update spelling, token offsets, line offsets and prepared procedure spans together, without parsing.
Reject unsupported nodes. Recheck the closed executable before publishing an edit or a merge.

Require a trusted syntax digest for a graph input. For stored graphs use the trusted revision addresses from record.
Each binds the parent and the snapshot. Verify both before decoding. Never trust a digest read solely from the store.
To merge siblings, replay their expression values on the parent and require the exact child bytes.
This rejects unrelated changes to syntax, configuration, layout and resources, even when all editable IDs match.

## Resolved graph declarations

Give a module declaration the ID of its original syntax node. Give each reference its own node ID.
Rebuild the index from the closed checker run, using the unchecked syntax for token locations.
Keep transient symbol numbers out of the graph. Use a single checking thread when comparing bindings.
Start with named procedures and constants. Preserve the declaration slot across a rename and across sibling merges.
Only rewrite a token when the checker bound that occurrence to the selected declaration.
Leave strings, comments and homonyms alone. Expose references in both directions, including their owning declaration when known.
Keep this index specific to the captured configuration. Unchecked branches have no proven bindings.
Reject a rename when rechecking fails or a resolved occurrence changes target.
Replay declaration names and integer values together on the parent before accepting a child.
Keep spelling, prepared name hashes and all spans consistent with a fresh capture.
During indexing only, record integer constant lookups in a separate table. A folded value in the normal
node table can hide the declaration used by an array length or another constant. Do not change evaluation results.

## Named type references

Use the declaration node ID for a named type. Two declarations can have identical fields or resolve to the same underlying type.
Record the selected module symbol during type resolution, before reduction to a Type_Id. Keep this table local to the indexing check.
Use the original identifier token for both qualified and unqualified names. Preserve qualifiers, fields and shadowing bindings.
Include type declarations as reference owners. A recursive field can refer to its own declaration.
Use the existing graph transaction and sibling replay for type names. Do not infer references from matching text.
Index module type aliases separately from their targets. A chain of aliases records each immediate edge before alias compression.
Use the generic declaration as the target of an application or a procedure value, before specialization.
Several specializations can share a source token. Report a single occurrence only when their bindings agree.
Keep generated instances outside the declaration index. Unchecked template bodies have no proven bindings.
An occurrence identifies a token. A single named type node can hold both the enum qualifier and the member.
Reserve bit 31 of the low word for token IDs. The graph size limit keeps both token and node indices below this bit.

## Transitive queries on captured graphs

Both profiles use one breadth-first traversal. Preserve source order to break ties between shortest paths.
Visit the root once and omit it from the list of results, including when a cycle leads back to it.
Keep the occurrence ID for every step. Reverse queries follow the same occurrences in the opposite direction.
Skip edges with no indexed owner. They remain visible to direct reference queries.
Size traversal storage from the actual declaration count. A compiler graph exceeds the compact document limit.
Report truncation only when a reachable declaration lies beyond the requested depth.

## Editing a captured graph

Use the same window, worker protocol, row selection and branch navigation for both profiles.
The worker checks the pinned graph and projects declaration spans directly from the captured syntax.
Combine files in one list. Keep selection and edits tied to IDs, including repeated identical integers.
Keep the graph and checker workspace off the interface thread. Copy only display data into the published view.
The source surface uses a monospace face. Color runs belong to the immutable projection, including wrapped lines.
Use captured tokens for graph rows. Reuse the compiler's token categories. No checker or lexer runs in a frame.
Keep paths separate from displayed code. The symbol navigator follows source order and uses a sorted prefix index for search.
Build that index on the worker. Draw only visible symbols and code rows. Navigation never creates a revision.
Semantic zoom connects source, declarations and modules. Keep one selected declaration as the anchor through all levels.
Animate from the current position when input reverses direction. Keep motion and menus local to the editor.
Use the same visible rows for the expanding preview and the editor. Open space for details and fade them in as it grows.
Keep a gap between moving cards for their connectors. Derive geometry and opacity from zoom progress in both directions.
Resolve hover against the destination before enabling clicks. Keep outlines separate from fills so link colors remain visible while the grid expands.
Build both directions of the dependency index on the worker from resolved references in the current projection.
Group by module identity, not file or display name. Include isolated nodes. A folded declaration still contributes its edges.
Bound each frame by the viewport. Never traverse the entire project to draw or hit-test the map.
Marker size represents indexed symbol count. Show the scale and the exact count separately from incoming and outgoing links.
Pair action icons with labels or keyboard hints. Keep the revision and the result of the check visible.
Use the white Formula logo from `docs/logo.svg` in both themes. Keep the Source and Build switch visible
on the dependency map and when the window is too small to edit. Keep a pending edit in its field.
Use neutral controls. Reserve color for syntax, symbol icons, relationships and action states.
Show full digests on demand without taking permanent space away from code.
Use the command line transaction and its binding check before publishing a graph checkpoint. Reject invalid drafts.
Keep private checkpoints in memory. Authenticate the database before restoring a saved draft.
Undo and Redo move the draft cursor. Switching branches selects a verified revision and requires a clean workspace.
Install the IR interpreter during editor checks so that `#run` can consume captured resources.
Order rows by file and source span. Match integers to the single enclosing indexed span, independent of syntax node allocation order.

## Statement subtree transactions

Use complete statement lines in braced blocks. Address the anchor and donor by their public statement IDs.
Insert a copy after the anchor, replace the anchor, or delete it. Keep the donor intact. Reject ambiguous spans and unsupported syntax.
Clone the syntax nodes and tokens directly. Update the source mirror and positions without invoking the lexer or parser.
Keep existing node slots and retire removed nodes. Give copies deterministic identities derived from the edit and the donor.
The physical token order can change. Preserve occurrence IDs through explicit token and node identity tables in edited files.
Check for identity collisions. Never redirect a stale ID to an unrelated node.
Store the structural operations of the last transaction for sibling replay. Treat the operations as untrusted until replay from
the pinned parent reproduces the child bytes. Reject overlapping writes and deletion of a donor used by another operation.
Check the combined graph before publication. Do not execute a stored child to infer its edits.
Derive copy IDs from the parent node count, anchor, operation and donor. Use the same parent count across a batch.
Keep retired token IDs alongside the graph. The node table retains retired slots. A collision cancels the transaction.
Replay scalar changes on the parent before structural edits. Reject edits of deleted or replaced literals.
Recover the scalar delta from surviving IDs. Accept a child only when replay reproduces its exact bytes.

## Expressions and moves

Replace a value expression by copying another expression from the graph. Copy its nodes and tokens together.
Preserve grouping when the destination changes precedence. Reject uncertain spans and overlapping trees.
Move a complete statement after an anchor in a braced block. Transfer all node and token identities.
Check the bindings of surviving names and copied occurrences against their original declarations. Reject capture by a local homonym.
Keep the editor on the same checked transaction path as the CLI. A donor selection belongs to the displayed revision.

## Transfers across files

The high word of a public ID identifies its origin. A move can change its current file.
Keep the physical IDs used by the local AST private. Persist the mapping from moved IDs to current locations.
Resolve both endpoints against the parent. Publish only public IDs to clients, scalar edits and binding checks.
Do not expose a second usable ID for a transferred object. Retire the source slots and preserve every descendant and token ID.
Copy from the donor's original AST and token stream. A move deletes the donor in the same transaction.
Reject a changed binding even when both declarations have the same spelling and type.
Renaming a callee before and after a transfer must update the same occurrence in its current file.
Undo, draft replay and branch merging must keep the original statement ID and the new owner.
Check the result after reopening the database without either original source file.
Use captured byte spans across line boundaries. Recompute line offsets from the updated bytes. Never tokenize the exported text.
Use work storage sized by the AST, with iterative traversal for long expressions.

Two top-level procedure IDs in a move select a declaration transfer. Insert the donor after the anchor in
another file. Keep the existing move journal so draft replay and merges use the same path.
Move the signature, body, attributes and their token identities together. Discard prepared registration ranges
in both files because a range can straddle the changed declaration list. Recheck all bindings, including
references to file-local helpers. A same-spelled helper in the destination is a different target.
Keep the public declaration ID selected. Reject mixed statement and declaration endpoints, file-private donors,
incompatible file visibility and non-top-level procedures. Do not expose deletion or copying through this path.

For a transfer between modules, resolve both ends of each reference before and after relocation.
Change the qualifier only where module ownership changed. Keep the referenced name token and its public ID.
A call can become local, need an import or switch imports. The same rule applies to the moved body's dependencies.
Reuse a destination import by target. Derive a missing path from the captured modules, never from the host.
Reject moves of the entry point, module-private declarations and references that the new scope cannot preserve.
Apply qualifier edits together per file before removing unused imports. Never mutate the parent snapshot.
Index all checkable procedure bodies for graph edits. Demand-driven checking can visit different library
bodies after a move changes the symbol order. A reference missing from one visit would look like a lost binding.
Keep executable generation independent of this choice.

## Delivery and recovery

The deliverable includes the installed compiler, editor modules, the compiler database and its pin.
Publish it as a separate archive. Freeze the release driver from its staged source tree.
Map absolute loader paths under the staging root to a fixed virtual root. Leave source bytes and relative paths intact.
Map installed standard library and compiler collections to `library/` and `src/`. Reject other external paths.
Replay the relocated graph before publishing it.
Test the installed tools from an empty directory. Rebuild the graph without the captured inputs, then compare the executable with a fresh export.
Capture the build definitions with the graph. The packaged compiler must reproduce its own bytes, including its commit identifier.
Never replace an existing snapshot. Concurrent writers can share immutable objects. A failed write must leave previously published revisions readable.
Check the entire dedicated export tree before staging it. Extra inputs can change a later text build even when every expected byte matches.
For an update, authenticate the previous prefix and current file from one read. Require identical path sets.
Accept either generation's bytes at each path so an interrupted update can resume.
Stage every changed file before replacing the first. Recheck each destination immediately before its rename.
The directory requires an exclusive writer. The operating system only guarantees atomic replacement of one file.

For transfers between files of a module, carry required explicit imports from the captured graph.
Reuse an existing binding to the same module. Reject conflicting aliases. Never search the host or invent a dependency.
Track references to mutable globals for scope checks even when the editor cannot rename the declaration.

## Rooted graph views

The root is a declaration ID, independent of the current selection and its position in the table.
Compute its dependency closure on the worker. Keep the original slots for visible rows and hide links to excluded callers.
Changing the root, returning to the whole graph and folding rows do not create revisions.
Recompute membership after each edit or history change.

## Input during Apply, Undo and Redo

The worker can replace the projection while the user continues editing. Keep the active text control and its selection on the editor thread.
Give Apply an immutable spelling. Undo and Redo need only the selected identity. Never borrow a row while the worker owns the projection.
Process text, paste and local text history with the same control during the wait. Clipboard bytes can expire when the event returns.

After the reply, match both the occurrence and its kind before restoring a scalar field. A fallback row can name another declaration.
Keep edits made during the wait separate from the accepted gesture. On rejection, keep the corrected text available for another attempt.
Escape cancels the pending field without reversing an accepted gesture. Closing flushes retained input without starting another action.

Check the spelling on input and restoration with the same scalar rules as the worker.
The green check and red cross distinguish acceptance from cancellation. Dim the check while submission is unavailable.
Keep incomplete text in the draft. Only the worker can accept a semantic change.
Reset the diagnostic sink on an allocation retry. Associate the first error with the submitted occurrence and input sequence.
New typing invalidates that message. A successful draft save alone does not clear it.

## Selection across views

Use the declaration's public ID across projections. Keep the exact code row when Data or Build returns to its owner.
For another declaration, reveal its heading. If the heading is outside the focused graph, open the whole graph first.
Resolve branch requests against the old projection before replacing it. Carry both the declaration and any selected occurrence.
Data reads a verified published catalog. It cannot treat a working edit as a stored object.
Build borrows the last checked graph. Confirm pending draft writes before opening it.
Serialize compilation and inspection with graph edits because they share compiler callbacks.
Closing Build cancels pending work. Release the report on the worker before replacing the borrowed graph.
The Source and Build switch and Ctrl+P use the same validation gate. Keep the current field while an edit is incomplete.
Share the window's appearance across views. The build command can inspect source without acquiring an editing session.
