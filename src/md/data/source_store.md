# Canonical source and immutable storage

## Compact node experiment

This earlier role 16 experiment kept the eight header fields and the 14-byte token records.
Each node used a little-endian u16 category and u16 mask. The mask selected its nondefault fields.
Flags used u64. Bit 11 selected u32 instead of u16 for the other fields if any value exceeded 65535.

Compare the fixed codec at ab586550 and the compact codec on an unchanged archive of those 573 compiler files.
Freeze both with `--portable --release`. Alternate six pairs on Linux amd64 core 6, one thread and no build cache.
Open the catalog before timing syntax. Re-encode each decoded object once and compare bytes and key, then time three decode passes.
Use the median of those three passes per run and the median across the six runs.

| Metric | Fixed | Compact |
|---|---:|---:|
| Pack bytes | 140,307,085 | 89,053,243 |
| Node bytes | 67,292,850 | 16,031,388 |
| Decode syntax (ms) | 162.576 | 115.610 |
| Load program (ms) | 561.65 | 442.20 |
| Build including load (ms) | 1,981.2 | 1,854.0 |

An independent field comparison covered 1,978,922 tokens and 1,345,857 nodes.
Every identity matched its slot on this corpus. The sparse fixture separately exercises explicit identities.
157,743 nodes required wide fields. All twelve builds produced the same 10,864,136 executable bytes without diagnostics.
These figures isolate the node codec. The database experiment uses a later, larger compiler.

## Contract and scope

This file records the proposed replacement for the two prototype encodings. It does not describe their bytes.
Read [source architecture](../features/source_architecture.md) for consumers, the cutover gate and the division of responsibilities.
Preserve the observations in [structured source](../features/structured_source.md), including the Modus counterexamples.

Use native Formula and the existing standard library. No SQLite, C dependency, SQL interpreter, daemon or external database.
Take immutable content addresses from Git, path copying from persistent trees and indexed reads from binary containers.
Do not adopt the Git wire format. `std:binary/git/pack` reads Git pack v2 with SHA-1 and Git delta rules.
`std:archive/storage` manages writer buffers. Neither module supplies the revision store.

Start with these operations. The names describe responsibilities, not a second API to implement alongside the canonical one:

| Consumer | Input | Result or failure |
|---|---|---|
| Object writer | Object kind, schema, canonical bytes | Immutable address. Repeated writes of identical content return the same address. |
| Object reader | Address, expected kind, size limit, allocator | Verified bytes or a bounded error. Never return unchecked bytes as an object. |
| Snapshot reader | Trusted root, configuration, selected IDs | A pinned snapshot and the required objects. Report unavailable children explicitly. |
| Transaction | Expected branch head, selected IDs, edits | A checked candidate, conflicts or diagnostics. No published change on failure. |
| Publisher | Expected head and durable candidate revision | Atomically advance the named branch or retain the candidate against the old base. |
| History reader | Revision address and store | Parents, snapshot and change description. No implicit branch switch. |
| Exporter | Pinned snapshot, destination, optional check-only mode | A complete deterministic source tree, or a portable archive with the same object bytes. |

The generic store accepts opaque kind codes and bytes. Only the source codec knows the Formula vocabulary.
Use `std:hash/blake3`, `std:encoding/wire` for supported fixed records, `std:bytes` for bounded payloads and `std:memory` for allocation.
Check `std:collections`, `std:sort`, `std:slice`, `std:os`, `std:path` and the existing publication primitives before adding algorithms.
Callers supply allocators. Return owned slices or explicitly pin borrowed storage. Never retain a worker's scratch memory.

## Logical records

The field lists below describe required relationships, not native struct layouts. A reference names immutable content.
A persistent ID names one element in a lineage. A physical slot indexes a temporary table. Keep the three separate.

```text
Program        { modules: ModuleRef[], resources: ResourceRef[], configuration }
Module         { id, name, units: UnitRef[], imports: Import[] }
SourceUnit     { id, path, declarations: DeclarationRef[], trivia: Trivia[] }
Declaration    { id, kind, name, syntax: SyntaxTree }
SyntaxTree     { nodes: Node[], tokens: Token[], strings: StringTable }
Node           { id, kind, children: ChildRange, tokens: TokenRange }
Token          { id, kind, spelling: StringId }
Configuration  { target OS, architecture, minimum OS, modes, defines, roots, collections, package selections }
Resource       { virtual path, observation kind, exact bytes or observed absence }
Revision       { ordered parents, snapshot, named change }
NamedChange    { change ID, description }
```

The [working copy](../features/structured_source.md#working-copy-and-named-changes) accumulates operations before publication.
The change ID survives amendment. The revision address covers the immutable result, including the description.
On amendment, compare the head with the revision being replaced and inherit its parents. Keep the replacement link in operation history.
An undo step, a recovery write and a physical database generation are independent of this ancestry.

The program root is the snapshot. Its address depends on the referenced content, including the captured configuration.
Keep original syntax for type annotations, literals, comments, whitespace, directives, build tags, aliases and foreign declarations.
Keep unit-level gaps, import scope, private visibility and declaration order. Record which unit owns each import.
Use relative positions within a declaration. Recompute absolute file offsets and line starts after assembly.
Otherwise inserting one line in the first procedure changes every later object's address.
Keep comments between declarations in one explicit owner. Round-trip a leading license, a trailing comment and an empty unit exactly.

Capture the selected input closure for one build. Keep resources binary-safe. Preserve observed configuration and negative lookups.
`source freeze --portable` maps staged roots to virtual paths. Preserve installed `library/` and `src/` selections.
Reject external roots outside the permitted capture. Never select files by searching the current host during replay.
Do not promise a different target from a single captured configuration.

Exclude inferred types, symbol tables, resolved bindings, semantic dependency groups, diagnostics, display rows, folding state, search indexes, IR and machine code.
Cache them separately by the relevant inputs and tool version. Deleting the entire cache must leave every published snapshot usable.
Revalidate semantic bindings after a change. Recursive and mutually recursive references belong to the semantic graph.
Never hash dependencies by recursively expanding the call graph. Syntax containment and revision ancestry must be acyclic.

## Element identities

The current full graph uses a public `u64`. Bits 63..32 contain the one-based origin file number.
Bit 31 marks a token. Bits 30..0 contain the persistent local number. File number zero is invalid.
Node number zero is absent. Token number zero is valid. For origin 1, node 1 is `0x0000000100000001`.
Token 0 in that origin is `0x0000000180000000`. Reject overflow before combining fields.
A physical location can change after a transfer. Resolve the map in `std:lang/source` before locating the owner or editing a token.
The map contains only moved elements. Its canonical order is ascending public ID. Derive a second index by physical location on load.
Reject duplicate keys, shared destinations, identity mappings, chains, cycles and changes between node and token.
A private destination cannot serve as a public ID. Unmapped IDs pass through. The checker verifies membership in the captured files.
Apply moves against one immutable parent. Moving the same element twice across revisions replaces the first destination directly.
Retain the parent map if any update fails. Never serialize the derived index.
Never exchange the one-based number for a zero-based array slot without checking it.

- Keep declaration and descendant IDs on rename or move, even across files. The current path follows the destination.
- Give copied nodes and tokens fresh deterministic IDs. Check for collisions and exhaustion. Reserve retired IDs so a stale request cannot select a new node.
- In `x + x`, preserve both occurrences. In a graph, derive their positions and IDs from the file syntax.
- Reject ambiguous identity choices on split or combine. Record an explicit continuation when needed.
- Treat a new text import without an identity map as a new lineage. Neither equal text nor the same file path proves identity.

## Object boundaries and sharing

Start at one independently addressed object per top-level declaration. Pack small nodes with the declaration.
Store framing, shared directives and inter-declaration trivia in the unit. An individual occurrence remains selectable by ID.
Reject one physical file per token. Do not write a second complete snapshot for each keystroke.

```mermaid
flowchart TD
    RA["Revision A"] --> PA["Program A"]
    RB["Revision B"] --> PB["Program B"]
    RB -. parent .-> RA
    PA --> MA["File A"]
    PB --> MB["File B"]
    MA --> UA["Unit A"]
    MB --> UB["Unit B"]
    UA --> X["main()"]
    UA --> Y["calculate()"]
    UA --> Z["display()"]
    UB --> X
    UB --> YY["calculate() after edit"]
    UB --> Z
```

An edit inside `calculate()` writes its declaration, changed unit, file syntax, file metadata, file key group and program root.
A published change also writes its named change and revision.
It reuses the object addresses of `main()` and `display()`. A global rename also rewrites declarations that actually use the name.
Count changed bytes, including ancestor tables. The write cost can grow with the number of siblings in a wide unit.
Compare whole-declaration writes with subtree sharing on large bodies and repeated copies before paying for finer objects.
A declaration's syntactic equality does not prove its compiled result reusable. An import or a negative lookup can change its meaning.

## Working file and transport

The [source database](source_database.md) contains the project, resources, revisions, branch events and drafts.
Transfer the verified file as a unit. The compiler package starts with a single generation.
For the structured Linux distribution, package only directories that contain payload files.
Empty directories left by a test are absent from a clean Git checkout. Normalize archive order, ownership, permissions and timestamps.
Compare two complete archives from different worktrees, then rebuild the compiler from the extracted graph.
The portable file contains the full closure of its selected program. Include additional revisions only when explicitly selected.
One program root can travel without its branch history. A revision export must include the ancestry it promises.
Never include transient locks, caches, personal paths or a hidden dependency on the original project.
Use the address index to read a declaration without deserializing the entire project.
A complete build requires the entire selected closure. Browsing an incomplete store must explicitly identify missing objects.

## Binary envelope

The FMSO envelope has its own role numbers, separate from the compact FMS profile tags.
The following offsets are relative to one object. Keep container and pack headers separate.

| Offset | Bytes | Field |
|---:|---:|---|
| 0 | 4 | Magic |
| 4 | 2 | Schema version |
| 6 | 2 | Object kind |
| 8 | 8 | Payload byte count |
| 16 | 32 | Content digest |
| 48 | N | Payload |

| Code | Source object |
|---|---|
| `0x0001` | Program |
| `0x0003` | Source unit |
| `0x0004` | Standalone declaration |
| `0x0005` | Resource |
| `0x0006` | Configuration |
| `0x0007` | Revision |
| `0x000b` | Module table |
| `0x000c` | Import table |
| `0x000d` | Captured resource table |
| `0x000e` | Edit operations |
| `0x000f` | File keys |
| `0x0010` | File syntax |
| `0x0011` | Named change |
| `0x0012` | Workspace |
| `0x0013` | Saved draft |
| `0x0014` | Graph declaration |
| `0x0015` | File metadata |

Only the listed roles are valid. The generic header reader in `std:lang/source/codec` checks exact role membership.
It refuses gaps and retired roles even when the object has a valid digest.
Catalogues count roles in numeric order in a fixed array sized from the role enumeration.
Validate the wire value before using it as an index. The zero value and holes have no objects.

Use fixed unsigned little-endian fields and explicit lengths. Preserve UTF-8 bytes without normalization. Keep arbitrary resource bytes distinct from strings.
Define permanent wire numbers for node kinds, token kinds and field tags. Never serialize enum ordinals, pointers, compiler slots, allocator state or native padding.
Preserve order where observable. Sort unordered entries by canonical byte keys. Reject duplicate keys and redundant encodings.
Physical offsets, pack names, compression, thread scheduling, machine paths and compaction order must not affect an object address.

Use a distinct BLAKE3 domain for the object contract. Cover schema, kind, payload length and canonical payload.
Exclude the digest field itself. Never use an embedded digest alone to establish trust.
Keep the external digest of a portable file separate from the snapshot root, element IDs and revision address.
Keep `formula structured snapshot v1` for snapshots. Replace the former 64-byte revision with the schema 1 revision object below.
Never reinterpret an old revision as a multiple-parent record.

Before committing the new codec, fix the exact magic, domain strings, nested layouts, count limits and container table order.
Publish byte vectors for an empty unit, non-ASCII identifier, token zero, repeated occurrence, resource with a zero byte and a two-parent revision.
Require a second decode and re-encode to produce identical bytes. Reject unsupported schema versions explicitly.
Use checked absolute file positions. Object and generation lengths use separate 32-bit fields.
Validate bounds before allocation: arithmetic overflow, overlapping ranges, truncated tables, duplicate addresses, bad kinds, cycles, missing children and excessive nesting.
Check expanded lengths and work budgets before decoding [compressed records](source_database.md#compression-and-compaction).

### Schema 1 fixtures

Use ASCII `FMSO` for magic and 1 for the unsigned schema number.
The digest is unkeyed BLAKE3 of ASCII `formula source object v1`, one zero byte, bytes 0 through 15, then the payload.
The payload length excludes all 48 header bytes. The first four hex blocks each contain one complete object.
The fixtures fix the listed records only. They do not assign wire numbers to the entire parser vocabulary.

A string has a `u32` byte count followed by that many UTF-8 bytes. Counts exclude their own fields.
An address has 32 raw bytes. Zero is reserved. All integer fields use little-endian order.

- Unit: nonzero `u32` origin, path string, `u32` declaration count, then pairs of preceding gap string and declaration address.
  End with the final gap string. The empty unit has origin 1, path `a.fm`, no declarations and no final gap.
- Resource: path string, `u8` presence (0 or 1), `u64` byte count and raw bytes.
  Keep the path relative and UTF-8. Reject empty, dot and parent components, backslashes, drive roots and embedded zero bytes.
  Validate the virtual path before applying host export restrictions such as Windows device names.
  Absence requires zero bytes. A present empty file differs from an observed absence.
  The two examples use `a.bin`. The present resource contains `41 00 42`.
- Revision: `u32` parent count (0, 1 or 2), ordered distinct nonzero parent addresses, program root address, named change address.
  Zero denotes an absent named change. Readers verify any referenced named change with the role 17 decoder.
  The example uses repeated bytes 11, 22, 33 and 44 in hex. These are stand-in addresses for a record test.
  A closure reader must reject the example without its referenced objects.

Empty unit:

```text
464d534f0100030014000000000000002ba7eb43d1d3282b764db41ac343547a
e72529c35a5031c6987dedfc197ce0320100000004000000612e666d00000000
00000000
```

Present binary resource:

```text
464d534f010005001500000000000000806296d025a6843f107c7e349b7615e9
79ae37b7d4d94fddd4380f2b534d0c3805000000612e62696e01030000000000
0000410042
```

Absent resource:

```text
464d534f010005001200000000000000a0a9ce4ba74be2fa05f5151de27e9ef9
8b718809b12e27f73b8179a061bfe46f05000000612e62696e00000000000000
0000
```

Two parents:

```text
464d534f010007008400000000000000becefd3305d9c8eaa95e840c0b9d39d8
63cd282190fd635771c0c2a9f9390d7102000000111111111111111111111111
1111111111111111111111111111111111111111222222222222222222222222
2222222222222222222222222222222222222222333333333333333333333333
3333333333333333333333333333333333333333444444444444444444444444
4444444444444444444444444444444444444444
```

A nested token fixture exercises UTF-8, local token zero and repeated occurrences independently of a declaration envelope.
Read the `u32` count, then three records of `u64` identity, `u16` kind and spelling string.
In this fixture 1 denotes an identifier and 2 denotes plus. The two spellings of `é` use the same bytes and different IDs.
This tests representation only. The lexer determines which names a program can use.

```text
030000000000008001000000010002000000c3a9010000800100000002000100
00002b0200008001000000010002000000c3a9
```

### Direct portable graph

Replace the complete FMS v5 stream with one FMPK v1 pack. Do not retain a v5 reader or writer.
The small editable document profile remains separate. The trusted external pin is BLAKE3 of the entire container.
Check it before reading metadata. The pack index verifies boundaries and unique keys.
Records use encounter order. For each file in origin order emit its declarations, optional unit, syntax, then file metadata.
Emit the program metadata last. Require every reference to consume its exact record in order.
Reject surplus records, missing records, aliases, wrong origins, incompatible schemas and trailing bytes.
A source file with nonempty text has a unit. Synthetic and empty files store their text in their metadata.
After the files, emit exactly one configuration (6), module table (11), import table (12),
captured resource table (13) and edit operations record (14), in that order. Empty tables still encode a zero count.
The configuration owns the folder, build options, collections and defines. Keep module and import order because file spans index those tables.
Captured resources retain loader paths and bytes. They differ from standalone relative-path resource objects (5).
Role 13 contains a little-endian `u32` count followed by that many path and data pairs.
Each part starts with its byte length as a little-endian `u32`. An empty file still has a path.
Keep the observed order. The checker normalizes paths and rejects duplicate resolved names when binding the graph.
The codec preserves these names without consulting a host filesystem. It owns the record size and byte layout.
Operations contain splices, retired tokens and relocations. Validate relocations before comparing file occurrences.

Next emit file keys (15) in consecutive groups of 64 files. Each payload concatenates 32-byte file keys in origin order.
Only the final group can be short. A group costs at most 2,048 payload bytes for a one-file edit.
The program (1) contains the five metadata keys in emission order, a little-endian u32 file count, then one key per group.
Derive the exact group count from the bounded file count. Require exact payload sizes and physical order.
Verify both levels of integrity even on the hot path. The pin authenticates the entire pack;
each object digest binds its role and fields to the key that another revision can reuse.
For fixed-width syntax records, check both counts and the exact combined byte length before reading any field by offset.
Validate all identities, links, spans and operand roles after decoding. Never size a table by the largest sparse identity.
Strictly increasing occurrence identities prove uniqueness in one pass. Sort a copy only when the order changes.
Never infer the role from an arbitrary record or accept an unreferenced record. The previous monolithic program layout is obsolete.
For a literal edit, only a declaration, its unit, syntax, file metadata, one group and the program change.
Separating the five records also lets a change to a resource reuse the module and import tables.
A file metadata record owns its path, flags, import span, module name and diagnostic text.
It links the syntax and optional unit by key. Both metadata records use FMSO schema 1 with kinds 1 (program) and 21 (file).
Role 21 rejects the previous layout, which stored text loader procedure groups and line offsets.
Write the path and resolved path, then the u32 module index, the u8 source-input flag and the u8 visibility.
Next write the first import and import count as u32 values, then the 32-byte unit and syntax keys.
When the unit key is zero, write the inline spelling. End with the module name, diagnostic text and diagnostic ID.
Each string starts with its byte length as a little-endian u32. There are no trailing table counts.
Procedure registration reads the restored declaration chain. Line and column come from the restored spelling.
The role 21 fixture for `src/ir/ir.fm` is 160 bytes, including the header:

```text
464d534f010015007000000000000000fa8c9e9cc09d7be7d946f460ba2368f3
09c085b25497f0824706a97af56c40d30c0000007372632f69722f69722e666d
000000000d0000000100fc03000005000000357f8f909e248b39811a95daa9ad
9b2b12221599ff741531484e1094910e251ff6988f3d71822773cabe4cc35701
4de7013ea9141b41d702b9c54f7d018bfb440200000069720000000000000000
```

Keep explicit field widths. Never load a missing object from the host.
Rebuild the source once from gaps and spellings. Construct the parser arrays directly from syntax records.
No text parser, v5 transport buffer, native table serializer or second decode is part of replay.
Validate declaration identities and token spans against the syntax and relocation map. Use per-file scratch space.

Each generation selects physical record numbers in catalog order. Recovery authenticates a complete file prefix.

### Declaration and unit capture

A declaration (kind 4) owns one top-level spelling. Store a nonzero u32 root count, that many distinct nonzero u64 node identities,
a nonempty UTF-8 string of exact source bytes, then a nonzero u32 token count.
Each token has a u64 public token identity, u32 start and u32 length. Offsets are bytes relative to this spelling.
Reject zero lengths, overlapping or out-of-range tokens, duplicate identities and invalid identity classes.
The first token starts at zero. The last ends at the spelling length. The intervening bytes preserve internal trivia.
A group that declares several names in one source span owns one spelling and all its root IDs in source order.
The unit (kind 3) owns everything between spellings, including module framing, comments and separators.
Do not trim, normalize line endings, or convert IDs from current slots after a move.
The unit origin is one-based. Unit paths are virtual relative paths. Declaration addresses within a unit must be distinct.
Validate counts against remaining bytes before allocating. Each envelope must fit its unsigned 32-bit length.

Independent example: node 7 in origin 1, spelling `x :: 1`, token numbers 0, 1, 2.
The unit `a.fm` prefixes it with `#module a\r\n// note\r\n` and ends with ` // end` without a newline.

Declaration:

```text
464d534f010004004a00000000000000b29039625ee214b915d00ebd9bb974d4
0232722bbad42d0a381c11e71b3c366901000000070000000100000006000000
78203a3a20310300000000000080010000000000000001000000010000800100
0000020000000200000002000080010000000500000001000000
```

Source unit:

```text
464d534f01000300530000000000000030e66ff6fdeec223b58d23f96200a183
afc3ce06a6e63e472e58d85ae7f0fa310100000004000000612e666d01000000
14000000236d6f64756c6520610d0a2f2f206e6f74650d0ab29039625ee214b9
15d00ebd9bb974d40232722bbad42d0a381c11e71b3c366907000000202f2f20
656e64
```

The reader starts with the final program record. It checks the metadata and file key groups in physical order.
It then visits file keys in reverse order.
The file key must match the preceding record. Read the syntax record, optional unit and declarations in reverse order too.
Sum actual gap and spelling lengths before allocating the source buffer. Copy them in source order.
Compare the reconstructed declaration spans, public roots and token occurrences with the syntax after applying relocations.
The reader releases its scratch space after each file. Names in a branch can point into the reconstructed source.
Copy changed names before releasing the branch arena. Reuse unchanged names from the common parent.

### Descendant syntax records

Kind 16 owns the syntax of one file, including synthetic files.
Keep one object per file for this measurement. A sibling edit can change the file object while leaving declaration spellings shared.
The first eight little-endian u32 values are origin (one-based), source byte length, root, analysis list, error token,
options, token count and node count. Options bits 0..5 denote imports, typeid or run, context read, parse error,
explicit node IDs and explicit token IDs. Other bits are zero.
Counts include token zero and the reserved node zero.

Each token starts with two bytes. Bits 0 through 6 of the first give the category code minus 0x200.
Bit 7 signals a local ID delta from the previous local ID plus one. The first expected ID is zero.
The low nibble of the second byte gives the gap in bytes from the previous token end.
The first token measures its gap from byte zero. The high nibble gives the length in bytes.
Values 0 through 14 fit directly. Nibble 15 signals an extension.
Write extensions in gap, length and ID order. Encode the signed gap and ID delta as ZigZag ULEB128.
Encode the length minus 15 as ULEB128. Require the shortest varint and omit extensions that have an inline representation.
An escaped gap can be negative. The decoder verifies each span and reconstructs the original token order and local IDs.

After the tokens, write the local node shape count as ULEB128. Write the shapes in order of first appearance.
Each shape is a three-byte little-endian value. The low 11 bits are the field mask. The remaining bits are the category code minus 0x100.
Each node starts with the zero-based shape index as ULEB128. Mask bits 0 through 10 select identity, flags, token, four operands,
next, start, end and attributes, in that order. Identity defaults to the node slot. The other fields default to zero.

Write explicit identity and flags as ULEB128. Write the other selected fields as ZigZag ULEB128 deltas.
The token, start and end fields each predict from their own last nonzero value, initially zero.
All four operands, next and attributes predict from the current node slot, including for fields that do not name nodes.
The mask depends on the reconstructed values. An absent field leaves its predictor unchanged.
Reject duplicate or unused shapes, out-of-order first uses, overlong varints and selected default fields.
Check the expanded size before allocation and each range before adding a delta. Reject truncation and trailing bytes.

A node reference names a local node ID. Zero means absent.
The main token names a local token ID, including zero. Resolve moved identities through the graph relocation map.
Operand roles follow the frozen schema 1 child mask. Other operands retain category-specific numeric values,
including lexical positions and optional token ordinals. Attribute spans hold token ordinals.
For a foreign block only the first operand names a node. The second names a library token.
In the Windows bindings this token can exceed the node count. A sparse node map must leave it untouched.
Preserve encounter order independently of sparse IDs. Rebuild dense indexes on replay. Keep the sentinel at position zero.
With implicit IDs use encounter numbers. Preserve explicit identity maps even when they happen to be dense.
In the dense reader, derive pending links from the validated shape. Every encoded delta must resolve to a nonzero value.
Cache the key and pending links for single-byte shape numbers. Longer numbers use the same rules on demand.
Keep checking each link target and each component for cycles, even when many nodes share a shape.
Pin the flag meanings to the Formula syntax flags at 47defd28. Changing flag meanings requires explicit translation.
Use named category translations in both directions. Assign the initial node vocabulary 0x100..0x16b and tokens 0x200..0x268.
The permanent named tables live in `library/lang/source/categories.fm`. Never derive the wire code from a native enum ordinal.
The earlier isolated spelling example uses its own two labels.
Swapping two native enum values must preserve the snapshot digest. The pack uses the permanent schema codes.

Independent record fixture for source byte `7`: origin 1, root File 1 with child Expr_Int 2, Integer token zero and EOF 1.
This exercises representation only, without imposing top-level grammar on the codec.

```text
464d534f010010003400000000000000f48c9c44136f1ce2eb0f250b9d99
ad7b3ef1b22aa1a54048c38483b1a4518ad7010000000100000001000000
000000000000000000000080020000000300000003100000000100000101
08000200440100020100
```

### Indexed publication

On Btrfs, a cold record of the 034807a5 graph took 104.00 s with loose files versus 0.36 s with a whole snapshot.
The child took 1.33 s versus 0.62 s. Checkout took 0.68 s versus 0.33 s.
These are individual release runs on workhorse, pinned to CPU 3 with one compiler thread.
Replace per-object synchronization with one immutable pack per nonempty batch. Never skip the sync before publication.

The generic pack contains opaque bytes and caller-supplied 32-byte keys. Its header is ASCII FMPK, u32 version 1 and u32 count.
Each record has a key, a u32 payload size and nonempty bytes. A trailing sorted index contains one u32 record offset per key.
Use little-endian fields. Reject duplicate keys, missing or repeated offsets, interior offsets, empty packs, truncation and trailing bytes.
Verify the external BLAKE3 of the entire pack before using its index. Keys need not equal raw payload hashes.
An index lookup borrows the bytes. A reader can rebuild the index by walking the records.

Write records directly into a bounded caller buffer as each file leaves the scratch arena.
Keep only offsets and keys for the sorted index. Finish the index and count before hashing or publishing.
A failed append must leave the previous records intact. A failed finish never publishes a partial pack.
Batch encoding and incremental writing must produce identical bytes in the same encounter order.

The database writer reuses a physical record only after comparing its key and bytes.
Keep addresses of declarations, units, snapshots and revisions independent of the packing order.

## Publication and recovery

Snapshot export uses `std:storage/objects`.
The library publishes opaque bytes at a caller-selected path. It owns bounded regular-file reads and staging.
An exclusive write fails on collision. An immutable put accepts an existing entry only after a byte-for-byte comparison.
Compare an existing entry in bounded blocks before staging. Reuse the same comparison for export checks.
Only a missing entry needs a write. If another writer wins publication, compare the winner before reporting success.
An early existence check never authorizes replacement. Keep the final exclusive rename even after a miss.
The caller supplies the allocator and owns the read result. The source adapter supplies names, size limits and digest checks.

The first reusable primitive is `std:os.rename_new`. A staged file and its destination must be on the same filesystem.
Use Linux `renameat2` with `NOREPLACE` or the Windows move without the replacement flag.
Share path conversion and error mapping with `os.rename`. Never emulate exclusion with an existence test followed by replacement.
On collision preserve the winning entry and leave the losing stage for its caller. Reject embedded NULs before the system call.
Use it for files and directories in project creation, snapshot export and object publication.
This only guarantees visibility and exclusion. A branch update still requires synchronization and an expected-parent comparison.

Before publishing a new export, check the prepared directory with the same inventory as `source export --check`.
A destination filesystem can merge two directory names that have different spellings in the captured paths.
An incomplete inventory must fail. On Windows, only `ERROR_NO_MORE_FILES` ends a directory search successfully.
An incremental export still replaces one file at a time. It requires exclusive access against other writers.

1. Authenticate the database and read the selected branch. Build the candidate in private memory.
2. Check the candidate. Keep unfinished edits in the draft.
3. Under the file lock, compare the complete physical parent against the bytes read at the start.
4. If the parent differs, reject publication. Keep the winning generation and the local edits.
5. Append and synchronize the generation before writing its final marker. Synchronize again before reporting success.

Test failed synchronization, competing writers and recovery of a verified prefix after interruption.
A reader sees one complete root throughout its query, build or debug session. Writers can share immutable objects.
When an object already exists, verify it before reuse. A named export never overwrites an unrelated existing file.

Compaction must preserve logical addresses. Publish the new file before retiring the old one.
Retain branch heads, explicit pins, active readers, pending transactions and recoverable drafts.
Do not prune before defining retention. An address alone cannot recover discarded content.
Rebuild a missing index from verified object records. Refuse an inconsistent root. Never repair it with current host files.

### Historical baseline for identical snapshots

The compiler at `24f77e86` wrote the entire candidate before discovering that another file already held the same bytes.
This experiment used the [reader benchmark corpus](../features/source_architecture.md#first-extraction-measured-baseline).
The current [database](source_database.md) appends generations in one file.

Both release builds used the Nix shell and `--cache never`. Each run returned revision
`b898d948281d9d6d3b2a3615ea9f701e9dfeaefc235cb8a46b5f2e705489342d`.

| Repeat on Linux amd64 | Stage before comparison | Compare first |
|---|---:|---:|
| Bytes written to staged files | 90,456,547 | 0 |
| File synchronization calls | 2 | 0 |
| Exclusive rename attempts | 2 | 0 |
| Median maximum RSS, KiB | 267,720 | 179,696 |
| Median user instructions | 4,244,525,800 | 4,249,797,562 |

Use `strace -f -e trace=write,fsync,renameat2` for the first three rows. Exclude the address printed on standard output.
GNU time reported maximum RSS for three runs per compiler. Use five alternating pairs with `perf stat -e instructions:u`.
The 8 KiB comparison buffer saves 88,024 KiB of peak memory here. The repeated command executes 0.12% more user instructions.
The measurement covers identical snapshots only. At that revision two distinct edits still stored two complete snapshots.
For example, the guide at `8aad90d4` stored 90,468,746, 90,468,767 and 90,468,866 bytes for the parent and two sibling renames.
The three metadata files added 64 bytes each. Use this case to measure sharing between declarations.

### A longer literal in one declaration

Use the portable compiler graph from `034807a5`, 91,047,305 bytes, with pin
`27579d87342cf1396c1c033a661724152cce6964617471079b61d8cdf7422b0a`.
Record it in an empty store. Use its snapshot from `source show --format json` as the edit base.
Set integer ID `1430224109603` in `src/structured/document.fm` from 64 to 128. Record the result with the first revision as parent.
Check out both revisions and compare the files byte for byte. Count each new file once by address.

| Record | Shared | New | New bytes |
|---|---:|---:|---:|
| Declaration | 16,778 | 1 | 132 |
| Unit | 543 | 1 | 1,093 |
| Binary range | 543 | 2 | 56,385 |
| Recipe | 0 | 1 | 39,216 |
| Revision | 0 | 1 | 64 |

These loose files at `4ecd89a4` occupy 123,902,628 logical bytes for the parent, up from 91,047,369.
The child adds 96,890 bytes, down from 91,047,370.
These counts exclude file system allocation and directory metadata. Each loose object still needs a separate sync on first publication.

The indexed parent uses 124,617,396 bytes. Its pack holds 17,868 objects.
The child adds 97,130 bytes: a 57,782-byte pack with four new objects, a 39,284-byte recipe and 64 bytes of revision metadata.
Compare three pairs of release runs on workhorse. Alternate the order, pin to CPU 3, use one compiler thread and start each pair with empty stores.
Measure elapsed time and maximum RSS with GNU time. The table gives medians. Compare each checkout with its original graph.

| Operation | Whole snapshot at 034807a5 | Indexed packs | Whole RSS (KiB) | Packed RSS (KiB) |
|---|---:|---:|---:|---:|
| Record parent | 0.36 s | 0.91 s | 177,068 | 352,108 |
| Record child | 0.65 s | 1.38 s | 351,280 | 476,192 |
| Check out child | 0.34 s | 0.86 s | 177,196 | 218,000 |

The smaller edit saves storage. Reading full packs, verifying their indexes and rebuilding the snapshot still cost time and memory.
The 33-revision test changes one distinct declaration per step. It checks the transition from 32 referenced packs to one.

### Descendant replay qualification

Use the same 034807a5 literal edit and the same CPU binding as above. The version 3 recipe adds 92,881 bytes.
The new pack holds one declaration (132 bytes), one unit (1,093), one syntax record (12,620) and one 60-byte range.
Of 548 file syntax records, 547 remain shared. Of 16,779 declaration spellings, 16,778 remain shared.
The initial store grows from 124,617,396 to 137,758,188 bytes. The extra bytes include explicit IDs in every syntax record.

| Median of three release runs | Version 2 | Version 3 | Version 2 RSS (KiB) | Version 3 RSS (KiB) |
|---|---:|---:|---:|---:|
| Record parent | 0.94 s | 1.07 s | 349,932 | 327,020 |
| Record child | 1.39 s | 1.68 s | 474,108 | 492,932 |
| Check out child | 0.86 s | 1.03 s | 216,428 | 321,032 |

Before incremental pack writing, version 3 needed 461,900 KiB to record the parent.
Checkout still holds the verified pack, reconstructed transport bytes and native nodes together.
Measure this cost again when the portable container can use the records directly.

To check category independence, capture the portable 47defd28 compiler in a version 3 store.
In an isolated compiler checkout, exchange Expr_Int with Expr_Float and Integer with Float in the two native enums.
Rebuild the reader. Check out the existing revision with its original pin. Compare the graph bytes and build with the cache disabled.
The compiler reproduced SHA-256 `6a3e35a9214b2f41fcbc7b84426b494b08853ef693f9b56513943d4064f0a017`.
That pack held 558 syntax records with 1,951,690 tokens and 1,328,207 node records including sentinels.
The remaining 676 unique binary ranges occupied 375,145 bytes.

### Portable pack comparison

Freeze the same clean 1bb9525a tree with each release compiler and `source freeze src/driver --release --portable`.
Use workhorse, CPU 3, one thread and GNU time. Alternate readers for three runs. Disable the build cache.
Record a new root in a fresh directory, then check it out to a new file. Compare each checkout with its input.
Compare each release executable with the build from text. All produced SHA-256
`4eca4e2afa485698277f560679e2cca918b72ac65415105f31647a4093b7d4a1`.

| Median | FMS v5 | FMPK | FMS v5 RSS (KiB) | FMPK RSS (KiB) |
|---|---:|---:|---:|---:|
| Build | 1.54 s | 2.11 s | 384,852 | 436,292 |
| Record root | 1.03 s | 1.10 s | 327,980 | 243,540 |
| Check out root | 1.04 s | 1.17 s | 320,100 | 243,672 |

The portable input grew from 91,913,562 to 139,103,080 bytes. Median loader time grew from 193 to 714 ms.
The loader holds the pack, native arrays and reconstructed file text. It verifies both the pack and its objects.
History now stores the first pack directly. These measurements cover a complete root, not a multi-pack child.

### Sharing program metadata

Use the same 563-file tree at 1bb9525a as in the portable pack comparison.
Change `MAX_UNITS` from 64 to 128 in `src/structured/document.fm`.
Select integer ID `1443109011491` at byte 557. The other 64 at byte 1465 belongs to `MAX_DEPTH`.
Record the original pack. Use its revision as the parent of the edited pack.
Count all additional file bytes under `packs/`, `objects/` and `revisions/`. Exclude filesystem block rounding.

The original graph grows from 139,103,080 to 139,104,760 bytes. The next revision falls from 364,269 to 17,123 bytes.
The new pack occupies 16,883 bytes. The recipe adds 176 bytes and the revision adds 64.
The six records contain 132 bytes for the declaration, 1,093 for the unit, 12,620 for syntax,
190 for file metadata, 2,096 for one group and 500 for the program. Pack framing and the index add 252 bytes.
Eight of nine groups stay shared. All 16,991 other declarations and all five metadata records stay shared.
The resource table alone accounts for 276,765 shared bytes.

Alternate three runs per reader on CPU 3 of workhorse with one thread. Use a fresh store each time.
Measure release builds without the cache. Use GNU time for elapsed time and peak resident memory.
Each pair added exactly 364,269 and 17,123 bytes. The timing ranges overlap.

| Median | One program record | Split metadata | Before RSS (KiB) | After RSS (KiB) |
|---|---:|---:|---:|---:|
| Build original | 2.02 s | 2.02 s | 440,288 | 440,528 |
| Record original | 1.18 s | 1.12 s | 243,544 | 243,432 |
| Record edit | 2.71 s | 2.71 s | 477,636 | 477,632 |
| Check out edit | 1.25 s | 1.21 s | 278,204 | 277,852 |

Compare checkout with the edited pack byte for byte. Build from checkout with 16 threads and from independently edited text with one thread.
Disable the cache and use release mode. Both outputs and the previous two readers produced SHA-256
`d2e2838081c409f24facd0ece162cc7f29dba5662d19eb9fca2b5cdb536b6afe`.

### Canonical decoding profile

Compare f223b128 with the optimized reader. Build both drivers with the same release options in the Nix bench shell.
Use the 563-file portable graph from 1bb9525a, with external pin
`0d2dec08cce13fb7cd30f5b9022e8b4f5f78bced0271ba472e444ad5f944ace6`.
Use the same MAX_UNITS edit as above. Run on workhorse, CPU 3, one thread, with the build cache disabled.
Alternate the order of the two readers over five pairs. Start each history in a fresh directory.
Check every executable and checkout with cmp. The ten revisions each added 17,123 bytes.

| Median | f223b128 | Optimized | Before RSS (KiB) | After RSS (KiB) |
|---|---:|---:|---:|---:|
| Load inside build | 709 ms | 584 ms | — | — |
| Complete build | 2.09 s | 1.96 s | 442,372 | 442,188 |
| Record original | 1.18 s | 0.95 s | 246,120 | 245,868 |
| Record edit | 2.72 s | 2.33 s | 480,452 | 480,192 |
| Check out edit | 1.24 s | 1.02 s | 279,776 | 279,520 |

The optimized reader won all five pairs for each operation. Peak memory stayed within run-to-run variation.
Three separate perf stat pairs gave median user instruction counts of 20,423,380,711 and 18,547,085,318 for the complete build.
The initial perf record sample attributed 16.98% of user cycles to BLAKE3 compression, 2.85% to update,
2.17% to full block conversion and 1.74% to reading little-endian u32 fields.
The final sample still attributed 18.01% to compression. Percentages describe shares of different totals.
The SIMD experiment expanded shifts into scalar lane operations and took 4.3 s to load. Keep the scalar rounds.
Read full blocks with one unaligned aggregate load. Retain the original streaming boundaries and padding rules.
The earlier 1.54 s result used the smaller FMS v5 input. This change does not close that gap.

## Incremental replay within one edit

The verified base owns an immutable pack for the whole transaction. Retain the ordered record range of each physical file.
One range includes its declarations, unit, syntax and file metadata. Keep this table outside the persistent format.
The ordinary build reader needs no table. Never retain an arena from a completed branch.

On a scalar edit, expand a renamed declaration through the checked reference index first.
Invalidate each physical file that receives a changed token, including uses in other modules.
Copy the table on the first write so a failed edit or a second branch cannot invalidate the base.
Rebuild the program tables and file key groups. A splice can affect imports, locations and identities outside the edited span.
After a splice, retain only ranges whose physical syntax storage and import interval are unchanged.
Check the final graph after import planning and identity transfers. Moving a subtree changes both physical files.
Copying a subtree leaves the donor intact. An import insertion can shift the first import of a later file without changing its text.
Keep a clean encoder as the byte comparison oracle. Compare a fresh decode of its output with the edited graph.

For branch replay, verify the revision, snapshot and pack first. Reuse a decoded file only at the same ordinal,
with identical program tables and exactly matching record keys and payloads throughout its range.
Checking just the file key misses a modified descendant under a stale key in a newly pinned pack.
Even on a hit, validate the root links, graph ranges and relocation targets. Compare the entire replay with the child.
When recording a merge, apply the same comparison to the first parent before taking records from its packs.
The history can change between replay and publication. Reopen the packs and verify their current bytes.
An unchanged file shares its verified record slice with the base. Keep its scalar answers from the original index.
Only scan integer nodes in files without that shared range. Independent decodes never share ranges.
An operation table change prevents sharing across relocation maps, even when the source bytes match.
Always check the combined program again. A reference index alone cannot
prove that a negative lookup, compile-time observation or overload selection stayed unchanged.

### Selective invalidation after splices

Start from b6d89e72. The old apply_syntax_splices discarded all 569, 236, 111, 101 and 114 ranges respectively.
The new path clones the retained range table only after the transaction succeeds. Preserve any holes left by earlier scalar edits.
Compare the final file at each ordinal with its parent. All syntax edits replace node or token storage.
This includes removing the donor of a cross-file move. The relocation table itself is program metadata.
The storage comparison is valid only within this copy-on-write transaction. Never use addresses as persistent keys.

The file record also stores first_import and import_count. Compare both, even for empty ranges.
Two synthetic files in each measured graph start with an empty range at zero. Rebuilding the import table assigns the current cursor.
Keeping their original zero would save two more records but changes the pack digest. Reject that optimization:
graph_branch reconstructs historic edits and compares all bytes before merging. A trial changed the compiler edit digest
from eb51000568901fc97e2c43cc845f1e8563ad365356e5b3b0214a37807500634f to 818cb2a66296cd31bb007b6d3d75523b09192a7bdec9b453bbadd8fc26246fe8.

In tests/structured_incremental.fm compare the retained count against unchanged file keys in a complete rebuild.
Exercise expression replacement, statement copy, deletion, same-file and cross-file moves, import addition and removal,
an edited donor and conflicting anchors. Repeat each statement edit from a separate decode without retained ranges.
Removing the first_import comparison retained four ranges instead of two in one case and changed the encoded bytes.
Always verify that the parent still encodes to its original pack.

Build the comparator and pass each frozen path and trusted digest from the loop census:

```sh
./build/formula build tests/structured_semantics.fm --release -D MEASURE_SEMANTICS=true --cache never -o build/measure-splice
taskset -c 6 build/measure-splice "$pack" "$pin" splice-expression clean-first
taskset -c 6 build/measure-splice "$pack" "$pin" splice-statement reuse-first
```

In expression mode, replace the first eligible 1 with a copy of 1 from another file. This exercises identity changes.
In statement mode, replace the first eligible return false with a later return true from another file.
Use six rounds. Alternate the modes and the encoding order. Time only encode_frozen_syntax on the same edited graph.
Compare both packs byte for byte. Decode the full pack independently. Check diagnostics, bindings, scope targets and ELF bytes.
Compare parent and child scopes with the edit ranges. Compare both child indexes without applying the splice a second time.
The statement experiment compiles the modified programs but does not execute them.

| Root | Retained | Expression full / reuse (ms) | Statement full / reuse (ms) |
|---|---:|---:|---:|
| src/driver | 566/569 | 422.38 / 74.51 | 423.26 / 75.13 |
| tools/formulatool/src | 233/236 | 158.92 / 29.60 | 158.48 / 28.40 |
| tools/module_run/main.fm | 108/111 | 58.93 / 11.70 | 58.95 / 11.67 |
| examples/term_demo | 98/101 | 50.26 / 11.94 | 49.62 / 10.43 |
| examples/inspector | 111/114 | 60.27 / 14.60 | 60.23 / 14.58 |

All 60 pairs matched. Reuse won every encoding comparison. Values are medians, including the final pack assembly.
Each operation retained 1,116 of 1,131 ranges across the roots. Other edits can shift more import ranges.
For the compiler statement edit, use --splice 34359741358=replace:38654706643 and the base snapshot from source show.
Pin source edit to core 6. Alternate the installed 45adb878 release and the new release for six pairs.
The compiler sources were unchanged between 45adb878 and b6d89e72. Compare each new output with the original using cmp.
All twelve files matched the original digest. Median wall time including cmp fell from 2.1225 s to 1.7695 s.

### Semantic queries during a transaction

A frozen workspace build can borrow the editor's last verified index during checking.
Use the same file and dependency checks as an edit. [Reverse dependencies](../features/semantic_dependencies.md) identify integer edits that affect each answer.
[Body workers](../features/semantic_workers.md) can replay primitive traces and literal returns with private counters.
A miss never records a new trace during compilation.
Detach the index before generation. The workspace owns all generated code and current bindings.
A cold build has no index. Never trust a projection index or serialize checker answers into FMDB.
An edited file can lack physical records. The same live immutable file table proves that
the editor indexed this exact graph. Never extend that proof to a different file table.

Keep one private [procedure cache](../features/modules.md) per editor worker for Linux amd64 release builds.
The editor can reuse scalar leaf procedures with branches, loops and memory operations.
Before lowering, try a separate key for checked integer and boolean bodies with local bindings
and resolved integer constants. Include the current declaration flags, calling convention, parameter and
result types, local slots, operand edges, token spellings, checked types and constant bindings and values.
For direct scalar fields through ordinary structure pointers, include the receiver slot, record size and alignment,
member name, offset and scalar type. Reject indirect fields, bit fields and special layouts.
For [direct calls](../features/checked_calls.md), verify the ordered sequence of current non-inline targets, signatures and explicit arguments.
The first lowering must confirm the same targets and patch order. On a hit, bind each patch to the corresponding current symbol.
Callee bodies can change independently because the caller never incorporates them.
Only a successful lowering that passes the leaf or direct call checks can populate a checked key.
The two block-count classes use separate keys so a hit can report its original class without rebuilding IR.
Reject unrecognized syntax, bindings and types. For other eligible leaves, key the complete lowered graph,
including predecessor order, phi inputs, memory offsets, flags and scalar ABI.
Reject relocations except for validated direct call patches.
Semantic traces can compare integer subexpressions after validating each operand and its dependencies.
Keep the snapshot independent of the report arena and replace it only after successful compilation.
Collect serial results from the final code buffer before linking. A restored body has no optimizer or selector work.
Debug builds need source locations and always generate fresh code.

Retain successful, diagnostic-free checks for single-return bodies and static boolean conditions.
An isolated return inside a larger body never gets its own entry. Rechecking a literal there costs less
than looking it up, retaining the answer and sorting it again. A block trace can still cover that return.
Scope the answers to one checker binary, target, OS floor and release mode. Use the verified physical file record
at the same ordinal, the original node slot, the question and its expected primitive type. No symbol number or
user type from a previous program can enter a new program. Restore checked primitive node types on a hit.
An independent decode of the same file can reuse the result. A splice excludes each file whose record range it invalidates.

The absence of a declaration is an input. For `#defined`, repeat the definition and file-visible symbol lookup
at the point of use, including a previous miss. A declaration in a sibling file can change that answer.
For literal `#config` defaults compare definition presence and value. For a literal `#load` path, read through
the current closed resource table and compare the bytes. This also registers the load in the new program.
Never keep a pointer into the old program arena. Skip speculative checks, generated files and polymorphic contexts.
Calls, project execution, complex operands and all failures go through the ordinary checker.
Registration, signatures, parameter allocation, contracts and final diagnostics still run on the current program.
For a block containing only one return, certify the body after the statement check succeeds without diagnostics.
Repeat the observations before skipping the block. Reject named results, closures and nested scopes.
The three binding rules depend on current bindings. A saved body must reproduce the reads of each parameter,
including the receivers in field comparisons. Recreate local declarations through the ordinary scope operations
so shadowing uses the current policy. Private procedure analysis reads the reconstructed symbol references.
Never retain diagnostic marks from the previous check. A rule can be enabled between checks.
Use the complete operation trace for a direct primitive parameter return or a supported binary expression.
Check the current signature and any external constant before replay. Keep the smaller literal and field queries.
For modules with warnings, replay straight-line declarations, reads, calls and returns through the current scope.
Register each initializer with flow_declare. Mark each local read through body_binding_use before leaving the scope.
The ordinary warning pass must see the same unread variables and pending writes as a fresh walk.
Begin each traced condition with the current reachability and journal position. Its operands can read but cannot assign.
After the first arm, close its scope before ending its path. A separate boundary is necessary even for a single unbraced statement.
Use flow_branch_end to save reachable writes and undo the journal before the other arm.
At the join, end the final path and call flow_branches_end. Without an else, include the path that skipped the first arm.
Read the right operand before recording a write. A target alone does not read the preceding value.
End the path after reading a return value. Each nested condition has its own frame, bounded by the trace depth limit.
After a guard, a local initializer can combine integer parameters, earlier locals and integer literals.
When an integer parameter and a module constant are siblings, use the same dependency check as a comparison.
Visit the operands before the operator. Restore the checked type at each node, including each intermediate result.
Never reuse the computed value. The current program still evaluates the expression with its current arguments.
Require primitive integers throughout. Exclude shifts, short-circuit operators, casts, calls and implicit user-type conversions.
Beyond eight nested binary operators, leave the statement to the ordinary expression walker.
Never use an old flow journal. Check the suffix with the bindings and flow state built in the child.
Reject unsupported argument shapes before looking up a direct callee. The counting pass has no binding effects.
Remember a short or empty prefix when syntax prevents a longer trace or requires a fresh loop signature check. A failed symbol lookup, an expansion
or a polymorphic callee can change in a sibling file. Never cache those failures or a failed typed capture.
Use the previous file's rejection order as a hint. Require the exact block slot and unchanged canonical file before skipping.
Consult that hint before reading the block and its first statement. Check query eligibility before consuming a match.
The hint can only send a body to ordinary checking. A miss still needs the full signature and local checks before replay.
A different visit order can lose a hit. It cannot suppress a new block. On a hit, still run the ordinary checker.
Each child owns its rejection records. Reading the same parent from two children must not consume the parent's cursor.
Use two 16-bit slots per record. Reserve zero for the end of a chain. If the file contains at most 32768 nodes,
the high block bit is free. Use it for the loop signature requirement. In larger files keep all 16 bits for block numbers
and scan the conditional refusals normally. If the block or record number exceeds 65535,
scan normally. Never truncate a slot. This bounds the live record payload to 256 KiB without limiting source size.
An empty range excludes ordinary keys only. Tagged condition keys still need the search across files.
For expressions such as `count < LIMIT` and `count - LIMIT`, classify the identifiers from the checked bindings, never from their spelling.
Require an integer parameter and an evaluated integer constant of the current module. Either operand can name the constant.
Resolve the name again from the caller file. Compare the public declaration identity, declared type, parameter type
and integer value before restoring the checked operand type. Equal values cannot prove equal bindings. The same declaration
can also change value through a configuration edit without any change to the caller file.
On a hit, publish the current symbol to the reference index. Never evaluate an unresolved constant during validation.
Aliases, weak imports and generated declarations require the ordinary checker.
For a comparison such as `left.id < right.id`, require two named parameters of the same concrete struct type.
Resolve both bases and the direct field again before writing any node. Only compare the same primitive integer field.
Store the field type as the observation. The struct, local numbers and field number belong to the current program.
If the field disappears, changes type or needs promotion, return to the ordinary checker before restoring any binding.
For an identity procedure, require the current parameter and result to have the same type. A slice or pointer
of a primitive uses the current signature's type and local slot. No allocated type number crosses the transaction.
For a context read, resolve the direct field again. Restore its current index, the generated context type,
the procedure's first use location and the program's context use before computing transitive effects.
For a straight-line block, retain the checked local slots relative to the first parameter. Each inferred declaration
copies a local or takes the result of a direct call. The final return reads a local or makes a direct call.
Include a body that only returns a direct call. A rename outside the procedure leaves its syntax intact.
Resolve the callee again and check its identity, arguments, result and effects in the current program.
An unchanged spelling alone cannot prove that the call still has the same target.
Ignore a change to the procedure's own declaration token when testing its span.
For a complete operation trace, match changed call names against the saved dependencies.
Exclude local capture before resolving each saved call. Require the same declaration and signature.
A visible procedure named `compiles` or `is_constant` takes precedence over the expression probe.
After a rename to either name, the fresh check and the replay must retain the procedure and its effects.
If any change lies outside the covered calls, check the body again.
A recursive rename changes both the declaration and its call. Recheck that body.

Warning rules can depend on necessary pairs of adjacent token kinds. For example, a comparison to
true requires either `true ==` or `== true`. A pure rename preserves all token kinds, including in edited files.
Retain pair membership across such edits and across identical file records. Rebuild it on other changes.
Build the table on the first incremental check. A full check runs every enabled rule without building a table.
Only absence can rule out a diagnostic. When a pair exists, resolve types, scopes, effects and fixes again.
Never reuse a previous rule's severity, analyzer settings, diagnostic text or source offsets.

For a direct rename without relocations, check the active declaration IDs before reusing the scalar order.
The edit cannot move an integer token or change its value. Take declaration names from the new graph.
An occurrence owner depends on the active declaration spans. A rename preserves their token boundaries.
Check the ordered token and target IDs against the new resolution in each file, including unchanged files.
If an occurrence disappears, appears or changes target, rebuild that file's owners.
Recompute shorthand and scope-only bindings on each check. A previous local target is only a hint:
verify the current declaration spelling's source offset before accepting it.
Copy retained data into the new index so eviction of its parent cannot invalidate it.

For example, in `part := first(values); result := second(part); return result`, resolve both names in the
current file before allocating either local. Verify the declaration identities, argument and result types,
including the element of a generated slice or pointer. Never retain a numeric procedure type or symbol ID.
If the second dependency fails, the ordinary walk owns the entire block. It must see no effects from the first call.
If an unsupported statement follows at least four supported top-level statements, keep the prefix. Recreate its locals
inside the block scope and resume the ordinary walk there. Count these partial hits separately from complete bodies.
Count an entire condition as one statement. Decide after the syntax scan and before allocating operations.
Shorter prefixes use the ordinary checker. A complete block has no minimum length.
On success, reconstruct local slots, syntax references and call edges in source order. The current callee body
determines transitive context use. Defaults, conversions, overloads and indirect calls require a full walk.

For a runtime condition, visit both arms in source order. Never use a previous runtime value to select a path.
In `result := seed; if choose { result = left(seed) } else { result = right(seed) }; return result`,
verify the boolean condition, both signatures, both writes and the final read before restoring either call edge.
Both writes refer to the same relative slot. The lowering still sees the original branch and chooses the value at runtime.
A declaration inside an arm allocates a fresh slot. Close its scope before the other arm or the following statement.
An unsupported arm stops reuse before the entire condition. A changed dependency rejects the saved sequence.
Record each return separately, including early exits. Check each result against the current procedure signature.
Do not replay flow diagnostics, closure state, writes through aliases or a statement with a compile-time branch.
The output pack contains no answers. Compare against a fresh program with reuse disabled.

The return query accepts primitive expectations from bool through string. It handles integer, boolean and string literals,
binary expressions with two integer literals and the directives above. A condition accepts a direct `#defined` or
`#config` with an optional logical negation. A stored answer never suppresses a failed check.
Sort compact answers by file and node at publication. Each entry holds the primitive types.
Compare the file digest and node count once per child. Limit ordinary lookups to that file's sorted range.
Tagged condition keys occupy a separate tail of the same array.
Only answers with observations, a condition value or block operations need a separate record.
Never put an arena pointer from a parent into the child index. Rebuild the record in the child's arena.
Index scope targets by the public token's origin file and local ID. Reserve one slot per token of each input file.
An edit can move a token to another file or leave a gap in its original numbering. Keep outlying IDs in a map.
Never allocate up to an ID from the pack. Zero means absent. Conflicting bindings keep the unknown sentinel.
Compare both directions across a splice. A token can change storage class without changing its identity or target.
Reserve the previous answer count when checking a child. An answer borrows resource bytes from its own graph.
The checker copies definition values out of the scratch arena. The current program repeats coercion and return checks.

### Semantic comparison on the compiler

Use the 567-file graph and merge below. Build the opt-in comparison with the current compiler:

```sh
./build/formula build tests/structured_semantics.fm --release -D MEASURE_SEMANTICS=true -o build/measure-semantics
./build/measure-semantics driver.fms "$pin" merged.fms "$merged" clean-first
./build/measure-semantics driver.fms "$pin" merged.fms "$merged" reuse-first
```

Supply trusted pins. The original merged graph has pin `8cf9b283bab75a6d13d525f163864bbe4c27b2e68790c2f873f4095f1235d0b0`.
The first line of each run measures capture on the base. The other lines measure the child in the requested order.
The timer starts after loading and enabling binding tracking. It includes query setup. The second time includes indexing.
The Linux amd64 executable comes directly from each checked program. No pack reload or second check intervenes.
Compare all scalar items, the entry, resolved references and the entire executable before exiting.

Alternate the order on workhorse for five pairs with one thread. Separately repeat the JSON merge below
with the de4a629e driver and the new driver. Measure process peak RSS for each merge with GNU time.

| Median | Clean semantic check | With query reuse |
|---|---:|---:|
| Child check | 159.25 ms | 160.97 ms |
| Child check and index | 319.01 ms | 319.85 ms |
| Complete merge | 6.47 s | 6.48 s |
| Merge peak RSS | 757,820 KiB | 758,104 KiB |

Each child reused 4,907 return checks and rejected 218 old answers. No static condition hit on this corpus.
Every pair matched all 90,200 references and 11,614,608 executable bytes. All ten merges matched the stored pack and JSON.
The timing ranges overlap. These small queries give no measured speedup. Whole procedure bodies remain the next cost to isolate.
The ordinary test in `tests/structured_semantics.fm` changes a missing name, a definition and a same-size resource.
It compares diagnostics for the newly failing assertion and an invalid integer definition.

### Single-return procedure comparison

Repeat the same five pairs with the body counter enabled. The clean child disables both levels of reuse.
For the merge comparison, use 9f551909 as the baseline. This isolates the change from expression reuse to body reuse.

| Median | Baseline | With body reuse |
|---|---:|---:|
| Child check | 166.90 ms | 168.01 ms |
| Child check and index | 329.59 ms | 333.58 ms |
| Complete merge | 6.78 s | 6.63 s |
| Merge peak RSS | 756,384 KiB | 757,584 KiB |

Each child reused four complete identity procedures and 4,907 expression checks. It rejected 218 old answers.
The body counter includes promoted expression hits, so do not sum these counters in general.
No context reader qualified on this graph. All five checks matched 90,200 references and 11,614,608 ELF bytes.
All ten merges matched the reference pack and JSON. These measurements establish no speedup.

The small fixture checks six blocks, including a slice identity and a direct read of `context.depth`.
Adding `padding` before `depth` in a sibling file changes the executable. The reused reader must select the new field.
Compare its executable with a fresh check and verify the context use and token on the procedure.
In separate runs, replace the loaded bytes, supply a definition, then supply an invalid integer.
An observation change must force the ordinary return check even though the procedure file has the same digest.

### Direct calls and local declarations

Use the same 567-file base, merged child and five alternating pairs as above.
The child comparison disables all reuse on the clean side. The merge comparison uses 320c6816 for the baseline.

| Median | Baseline | With direct calls and locals |
|---|---:|---:|
| Child check | 166.83 ms | 168.97 ms |
| Child check and index | 329.76 ms | 333.21 ms |
| Complete merge | 6.91 s | 6.80 s |
| Merge peak RSS | 754,244 KiB | 755,540 KiB |

Each child reused 12 complete bodies, up from four, and the initial declarations of 30 other procedures.
The replay restored 31 local slots and 12 direct calls. The 4,907 expression hits and 218 rejected answers remained unchanged.
All five pairs matched the entry, scalar items, 90,200 resolved references and 11,614,608 ELF bytes.
All ten merges matched the reference JSON and pack. Merge times overlap. No speedup is established.

The fixture in `tests/structured_semantics.fm` passes a generated slice through `identity`, copies the local and calls `consume`.
At this revision, `branch` used a restored local in an ordinary condition. The fixture restored four calls, four locals and one partial block.
Switching `consume` to an integer parameter must reproduce the clean argument diagnostic and the same number of call edges.
Keeping the signature and disabling its context read must remove context use from `consume`, `pipeline`, `forward` and `branch`.
The two executables must match for each configuration. Changing that configuration must change the executable.

Only direct calls with one result and all arguments present qualify. Each input must name a parameter or a preceding local.
The retained operations describe primitive values and pointers or slices of primitive elements.
Keep the field type or parameter type kind in the compact entry. These numbers fit beside the four primitive type slots.
For a single return of a primitive parameter, go straight to the ordinary checker. It already resolves the current binding.
Keep the file and expression key for slice, pointer and context returns. A context read also records the current context dependency.
Parameters inside a longer trace still use relative slots. A cache miss for the callee does not invalidate a direct call.
For a trace with only primitive parameters, primitive locals and no external reads or calls, validate the signature once.
The initial capture still validates every operation. A changed parameter or result invalidates the entire saved sequence.
The checked operand types are then fixed by the same syntax and signature. Rebuild local symbols from the current base.
Use the same flow operations and ordinary suffix in both paths. Never store a program-local type or binding in the shortcut.
Reserve a separate answer for variable observations, constant values and operation sequences.
Resolve short sequences in caller-owned scratch space. A nested check must not overwrite an outer procedure's bindings.
Keep the arena path for longer sequences. An operation trace contains no program or source pointers.
After validation and a successful replay, share its immutable answer only within the same arena backing store.
Compare the saved start of the buffer. A caller can reuse an arena descriptor for a different buffer.
Across arenas, copy both operations and metadata. The parent arena can disappear before the next edit.
Resource observations still require the current graph's bytes. Never apply the trace sharing rule to those answers.
The checker verifies each argument against the exact current parameter type. It resolves every callee again in the caller's file.
No call executes during replay. The ordinary call effect check still enforces purity and context availability.

### Runtime conditions and local writes

Use the same 567-file graph, merged child, one thread and five alternating pairs.
The child baseline disables all reuse. Compare the complete merge against the 286da250 driver.

| Median | Baseline | With branch reuse |
|---|---:|---:|
| Child check | 160.85 ms | 162.48 ms |
| Child check and index | 320.56 ms | 322.09 ms |
| Child transaction arena through indexing | 42,308,264 bytes | 43,082,872 bytes |
| Complete merge | 6.45 s | 6.44 s |
| Merge peak RSS | 757,848 KiB | 757,840 KiB |

`check_bytes` and `indexed_bytes` measure the change in the retained arena cursor since the start of the child check.
They exclude the loaded graph, scratch arena and executable. The check retained 691,536 bytes before index publication.
After publication, the incremental child retained 774,608 more bytes than the clean child. GNU time measures the entire merge process.

Each child reused 15 complete bodies and 90 prefixes, up from 12 and 30. Replay restored 84 locals, 13 calls,
40 runtime conditions and one local write. The remaining return expression queries had 4,869 hits.
All five pairs matched the entry, scalar items, 90,200 resolved references and 11,614,608 ELF bytes.
All ten merges matched the reference pack and JSON. The timings show no speedup.

The fixture now checks four runtime conditions and three writes. In `choose`, both arms declare `item` and write `result`.
Changing the second arm's callee to return a boolean must reproduce the assignment error with zero restored writes.
In `resume`, an arm returns its local `item`. The ordinary walk must accept a new `item` after that arm.
The fixture also checks the early return in `branch`. It restores five calls, eight locals and one partial block.

The trace accepts up to eight nested runtime conditions without initializers. A comparison takes local names or integer
and boolean literals. The trace rejects compound writes, parameter writes, aliases and writes to generated types.
At this revision, warnings and flow analysis still used the ordinary checker. The limit only bounds trace capture.

### Query storage and scope lookup costs

Compare adf88903 with the compact query and scope tables on the same base and merged child.
Build both release drivers and both comparison programs in `nix develop .#bench` with `--cache never`.
Use one thread on workhorse. Prefix each command with `taskset -c 6`. Run five pairs.
Alternate the two revisions. Inside each comparison program, alternate `clean-first` and `reuse-first` with the pair number.
Each run compares the checked child with an independent clean check. The new comparison also verifies local scope targets.
The scope comparison runs outside both timers. Use fresh output names for the ten merges.

Sample the comparison program with `perf record -e cycles:u -c 50000`. Inspect `perf report --stdio --no-children`.
The original u64 scope map insertion accounted for 1.72% of samples across loading, checks, indexing and code generation.
Token lookup by declaration offset accounted for 1.03% in the lower bound search. The return query alone accounted for 0.02%.
Use `perf stat -e instructions:u` and GNU time on the complete merge. The instruction counts include the whole driver.

| Median | adf88903 | Compact tables |
|---|---:|---:|
| Clean child check | 167.52 ms | 166.87 ms |
| Incremental child check | 169.11 ms | 166.54 ms |
| Clean child check and index | 332.89 ms | 297.89 ms |
| Incremental child check and index | 336.37 ms | 295.66 ms |
| Clean child arena through indexing | 42,308,264 bytes | 23,419,352 bytes |
| Incremental child arena through indexing | 43,082,872 bytes | 23,666,480 bytes |
| Additional retained bytes for reuse | 774,608 | 247,128 |
| Merge peak RSS | 760,152 KiB | 718,960 KiB |
| Merge user instructions | 80,880,866,282 | 80,509,769,569 |
| Complete merge | 6.67 s | 6.64 s |

The incremental check and index took less time in all five pairs against adf88903. Its median fell by 12.1%.
The shared scope table benefits both modes. Within the new revision, reuse lost four of five pairs against a clean check.
The median paired check overhead was 2.25 ms. The two separate check medians hide that cost.
Merge times overlap. The new merge used 0.46% fewer instructions and 5.4% less peak RSS.

All ten child comparisons matched the entry, scalar items, 90,200 resolved references and 11,614,608 ELF bytes.
Each incremental run reused 4,974 answers and rejected 218. Coverage remained 15 complete bodies, 90 prefixes,
40 runtime conditions, one write, 84 local slots and 13 calls. All ten merges matched the reference pack and JSON.

### Choosing the unit of reuse

On 429697b1, repeat the preceding experiment on core 6. Disable one family at a time in the comparison program.
For literals or binary expressions, return TYPE_INVALID at the corresponding case in semantic_return_query.
For blocks, return false instead of calling semantic_call_block. Keep the ordinary checker and the other families active.
These are experimental builds. The compiler has no switches for these variants.

Run five alternating clean and incremental pairs per variant. Reverse the order of the variants on alternate rounds.
Count user instructions over the entire comparison program in three separate clean-first runs per variant.
Each run includes capture, both child checks, indexing, code generation and comparison.
The instruction differences include capture and publication. They do not measure a single lookup in isolation.

| Disabled family | Hits | Extra child bytes | Median paired check overhead | Median user instructions |
|---|---:|---:|---:|---:|
| None | 4,974 | 247,128 | 1.37 ms | 31,806,327,523 |
| Literal returns | 107 | 53,592 | 1.43 ms | 31,787,639,047 |
| Binary returns | 4,972 | 247,128 | 0.48 ms | 31,806,239,688 |
| Block traces | 4,911 | 224,272 | 1.52 ms | 31,803,886,104 |
| Literal and binary returns | 105 | 53,592 | 1.98 ms | 31,787,567,046 |
| All three | 4 | 27,856 | 0.87 ms | 31,785,316,855 |

The 4,867 literal hits dominate the retained cost. Two binary hits give too little evidence for a separate policy.
Disabling block traces exposes 38 additional returns. Keep the block dependency checks for their coverage.
Their cost still exceeds the work saved on this graph. Four parameter bodies remain when all three families are disabled.
The graph has no static condition hits. Use the independent fixture for conditions, context fields and resource changes.

Remove the expression cache from ordinary return checking. Save a closed return only after checking its entire single-statement body.
In the fixture, the unsupported addition in resume ends the trace. The following conditional return of 7 must get no separate entry.
Only answer, sum, configured and resource contribute to the four closed return hits.

Compare the unmodified 429697b1 binaries with the final implementation. Run two series of nine and fifteen pairs.
Alternate revision order across all 24 pairs. Start each series with clean-first and alternate child order within it.
Subtract the clean time from the incremental time in each run before taking the median.

| Median | 429697b1 | Whole bodies and prefixes |
|---|---:|---:|
| Clean check | 164.31 ms | 164.10 ms |
| Incremental check | 165.54 ms | 164.69 ms |
| Paired check overhead | 1.75 ms | 0.58 ms |
| Paired check and index overhead | 2.17 ms | 0.63 ms |
| Incremental child arena through indexing | 23,666,480 bytes | 23,472,104 bytes |
| Additional retained bytes | 247,128 | 52,752 |
| Comparison program user instructions | 31,806,315,357 | 31,781,836,926 |
| Merge user instructions | 80,509,765,341 | 80,485,733,974 |
| Merge peak RSS | 719,644 KiB | 721,240 KiB |
| Complete merge | 6.40 s | 6.41 s |

The final incremental check lost 19 of 24 pairs against clean replay. The smaller cache saves 78.7% of the extra bytes.
The five alternating merge pairs show no latency or RSS gain. All ten packs and JSON reports match the reference.
All 48 child comparisons matched scope targets, 90,200 resolved references and 11,614,608 ELF bytes.
The 105 remaining hits cover 15 whole bodies and 90 prefixes. They include 40 conditions, 84 locals, 13 calls and one write.

### Prefix length and validation cost

Measure b7c9adb0 on the same 567-file graph. Use two temporary release builds of the comparison program.
In semantic_call_block, identify a prefix by the file and block key. Stop before the successor of the last saved statement.
Count top-level statements from the first statement to that stop. Do not count nested statements separately.
In both builds, enter the same scope and leave the suffix to check_statement_list.

In one build, time resolve_operations and apply_operations together. In the other, time check_stmt for each statement up to the stop.
Measure lookup separately, from semantic_find through the file and parameter checks and identification of the suffix.
For capture, add the initial scan and the second pass through resolve_operations. Exclude the ordinary check and final clone.
Use os.monotonic_nanoseconds. Print the key and durations outside the timed regions.
Alternate both builds for eight pairs on core 6. Take the upper median per key and then the median across keys of each length.
These short intervals include clock overhead. The ordinary path also benefits from the lookup warming the same syntax.

| Statements | Prefixes | Capture (ns) | Ordinary check (ns) | Validate and apply (ns) | Lookup (ns) |
|---:|---:|---:|---:|---:|---:|
| 1 | 73 | 918 | 389 | 548 | 319 |
| 2 | 13 | 1,007 | 565 | 675 | 343 |
| 3 | 3 | 958 | 577 | 785 | 384 |
| 11 | 1 | 3,470 | 2,111 | 1,225 | 547 |

Reject the three short groups before allocating the operation array. The initial scan still distinguishes prefixes from complete bodies.
The only longer prefix had 77 operations. Its hit saved time, but one hit did not recover its capture cost.
No sample covers four through ten statements. Four is the first length outside the rejected groups, not a measured optimum.
In the fixture, short_prefix has two declarations and one condition. Its nested local and return must not qualify it.
In resume, three declarations and a condition qualify. The ordinary suffix reads third and redeclares item outside the arm.
The old checker restored two prefixes, 14 locals and five conditions. The new checker restores one, 11 and four respectively.

Remove the probes. Compare release builds with the same pins, affinity and cache settings as above.
Alternate revisions and child order for 24 pairs. Use three clean-first instruction counts and five pairs of complete merges.

| Median | b7c9adb0 | Minimum of four statements |
|---|---:|---:|
| Clean check | 163.16 ms | 163.03 ms |
| Incremental check | 163.69 ms | 163.47 ms |
| Paired check overhead | 0.553 ms | 0.340 ms |
| Paired check and index overhead | 0.501 ms | 0.024 ms |
| Extra child arena bytes | 52,752 | 33,360 |
| Incremental child arena through indexing | 23,472,104 bytes | 23,452,712 bytes |
| Comparison program user instructions | 31,781,735,485 | 31,781,339,151 |
| Merge user instructions | 80,485,733,910 | 80,485,237,034 |
| Merge peak RSS | 720,984 KiB | 719,900 KiB |
| Complete merge | 6.37 s | 6.39 s |

The incremental check lost 18 of 24 pairs against clean replay, down from 21. The extra arena space fell by 36.8%.
The merge shows no speedup. The compiler retained 15 whole bodies and one prefix, with eight calls and 16 conditions.
The ordinary checker now handles all local declarations and writes on this graph. The fixture still exercises both replay paths.
All 48 comparisons matched scope targets, 90,200 resolved references and 11,614,608 ELF bytes.
All ten merges matched the reference pack and JSON.

### Warning analysis and successive edits

On e16469f9, count the first gate in check_single_proc_body during capture of the 567-file compiler.
Count visits to this gate, not symbols in the executable. Exclude assembly bodies and other earlier exits.
Warnings alone excluded 4,065 visits. Nested scopes excluded 16 more, and five had both restrictions.
The query context excluded six generated blocks. The remaining 2,399 reached the first statement test.
Within that last group, 576 candidate blocks had multiple or named results. The syntax walk stopped at 554 conditions
and 482 variable declarations. These counts describe successive filters and must not be added to the first gate.

Removing the warning gate alone still gave 15 whole bodies on the merged child.
Of the 4,065 newly eligible blocks, 2,049 started with a declaration, 1,118 with a condition and 282 with a return.
Of those 282, 128 returned a binary expression. The 21 examples of direct field ordering included
`left.id < right.id`, `left.token_index < right.token_index` and `a.id < b.id`.
This is why the comparison rule checks the parameter names in declaration order and resolves the field in the current layout.

The fixture starts with warnings disabled and enables them in the child. The old gate restored zero local variables.
The new checker restores the three pipeline locals and the two locals in warning_case.
Compare the full diagnostic text for the unread variable ignored (A0001) and the dead initialization of result (A0002).
The sibling file moves Record.id after padding. The comparison must still match a clean executable.
With BAD_FIELD defined, the sibling removes id. The ordinary and incremental checks must report the same error at left.id.

Build the comparison program with MEASURE_SEMANTICS as above. Pass each pack followed by its external pin.
The last argument is clean-first or reuse-first. Each step retains the incremental index for the next child.
The comparator checks diagnostic text, syntax items, references, scope targets and every ELF byte before advancing.

| Pack | Change from preceding pack | BLAKE3 |
|---|---|---|
| driver.fms | Original compiler | `a33240a6dac3b370cd7f67f900f2b4d95eefdea6c4170d8a05925f5bf526dd94` |
| left.fms | Rename publish_graph to publish_syntax_graph | `5196f7a959c665f75c9c03494f4ad20c5a459d097de1b5fff29e3d95549159d8` |
| merged.fms | Rename MAX_UNITS to MAX_PROJECT_UNITS | `8cf9b283bab75a6d13d525f163864bbe4c27b2e68790c2f873f4095f1235d0b0` |
| right.fms | Undo only the procedure rename | `4a2155970cd5564cccaeca7fdfecad5380e463446f0dc9fc6ca499e481c30507` |

Use the same sequence runner for e16469f9 and the new checker. Alternate revision order and child order for eight rounds on core 6.
Each revision has 24 paired checks. Subtract the clean time within each pair. Average the two central values for each median.

| Measure | e16469f9 | With warnings and field comparisons |
|---|---:|---:|
| Whole bodies in child order | 15, 15, 15 | 34, 33, 34 |
| Field comparisons in child order | 0, 0, 0 | 19, 18, 19 |
| Median clean check | 162.77 ms | 163.55 ms |
| Median incremental check | 163.48 ms | 164.14 ms |
| Median paired check overhead | 0.652 ms | 0.594 ms |
| Median paired check and index overhead | 0.743 ms | 0.509 ms |
| Incremental checks slower than clean | 20/24 | 18/24 |
| Extra child arena bytes | 33,360–33,367 | 35,736–35,743 |
| Median user instructions per sequence | 75,236,798,219 | 75,244,840,707 |
| Median peak RSS per sequence | 1,406,952 KiB | 1,407,116 KiB |

All 48 comparisons matched 90,200 references. The three executable sizes were 11,614,608, 11,614,608 and 11,614,600 bytes.
Each child also reused one prefix. The second child invalidated one comparison. The third child reused the newly captured answer.
Measure instructions and RSS in three separate clean-first runs with perf stat and GNU time over the full four-pack sequence.
The runner keeps the graphs and both output images for each step in its arena. Its RSS differs from a single merge.
The new queries cost 2,376 extra bytes per child. Coverage increased without a demonstrated speedup.

### Branch replay with warnings

The trace records the boundary between the two arms separately from entering or leaving a lexical scope.
An unbraced assignment has no scope of its own. A nested block can leave a scope without ending the outer arm.
The branch frames use the same eight-level limit as capture. They contain only state from the current checker.
Apply the write at End_Write, after the target and the right operand have their current bindings.
If validation fails, the ordinary walk starts without any restored writes.

In the updated fixture, choose reads the initial result in one arm. The nested negative case writes result and returns it.
The other case overwrites `result = 0` before reading it. A0002 must point to this write and identify the replacement.
Both outer arms declare item. In resume, one arm returns its local item. The other assigns third.
Only that assignment reaches the ordinary suffix `item := padded(third, 1)`. Its item must be a new local.
The test captures without warnings, enables warnings, changes the resource, then defines AMOUNT.
Each step checks diagnostic text, scope targets, bindings and ELF bytes against a fresh program.
BAD_WRITE changes the other arm's callee to return a boolean. With either warning setting, the failed check restores zero writes.

Compare cb638b1c and the new checker with the four compiler packs and sequence protocol above.
Also put SEMANTIC_MAIN and SEMANTIC_SIBLING from tests/structured_semantics.fm in main.fm and sibling.fm.
Freeze that folder with one thread and resource.txt containing the three bytes `old`.
Freeze again with `new`, then with `-D AMOUNT=7`, then with `-D AMOUNT=9`. Keep the resource unchanged after the first edit.
Use those four packs in order with both release comparators. These CLI packs include library code.
The fixture alone restores five conditions and six writes. The CLI comparison counts library procedures too.

| Median or count | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Whole bodies in child order | 34, 33, 34 | 34, 33, 34 | 11, 11, 11 | 13, 13, 13 |
| Prefixes per child | 1 | 1 | 1 | 2 |
| Conditions per child | 16 | 16 | 12 | 17 |
| Local writes per child | 0 | 0 | 0 | 6 |
| Clean check | 162.155 ms | 162.280 ms | 1.537 ms | 1.548 ms |
| Incremental check | 163.078 ms | 162.982 ms | 1.566 ms | 1.570 ms |
| Paired check overhead | 0.850 ms | 0.996 ms | 0.025 ms | 0.039 ms |
| Paired check and index overhead | 0.777 ms | 0.906 ms | 0.040 ms | 0.052 ms |
| Slower than clean | 22/24 | 21/24 | 12/24 | 13/24 |
| Extra child bytes through indexing | 35,736 | 35,736 | 5,643 | 8,843 |
| User instructions per sequence | 75,244,924,439 | 75,247,426,509 | 921,698,588 | 921,701,049 |
| Peak RSS per sequence | 1,406,664 KiB | 1,407,244 KiB | 32,168 KiB | 32,784 KiB |

All 96 comparisons matched. The compiler counts and executable sizes match the preceding campaign.
The fixture had 661 resolved references and 13,952 ELF bytes at each step. Neither workload shows a speedup.
In a separate capture probe, 919 warning-enabled compiler bodies starting with an if reached the syntax scan.
Of these, 851 stopped at the first statement. The other 68 stopped after one to three statements.
None reached the four-statement prefix threshold. A common rejected form tests a parameter against a module constant.

### Module constants in comparisons

The constant operation stores the integer and two primitive types in the space used by other operations for local slots and types.
The declared type distinguishes a typed constant from an untyped one. The checked type records the conversion at this operand.
Reject wide values that need a second word. Translate the declaration slot through the frozen node table and relocation table.
Clear the borrowed graph pointer before publishing the query index. Only the public identity survives in the trace.

The fixture's bounded procedure tests `seed == ZERO`, `seed < LIMIT` and `LIMIT == seed` in order.
ZERO is an untyped constant in the caller file. LIMIT is a typed constant in the sibling file.
If either LIMIT observation fails, even the earlier ZERO read must stay unpublished.
The test checks both LIMIT references against the current declaration. BAD_LIMIT selects a string and must reproduce the clean error.

Compare a28605ec and the new checker on the compiler sequence above. Also freeze six packs from the updated fixture.
Use one thread, the same source directory, the default debug target and the following cumulative edits.
Pass the six pack and pin pairs to the release comparator in order. Alternate revisions and child order for eight rounds on core 6.

| Pack | Change | Restored constant reads | Restored conditions |
|---|---|---:|---:|
| 0 | resource.txt contains old, no definitions | Capture | Capture |
| 1 | Replace old with new | 3 | 20 |
| 2 | Define MAXIMUM=7 | 0 | 17 |
| 3 | Set MAXIMUM=3 | 0 | 17 |
| 4 | Add REBIND=true to select a different LIMIT with value 3 | 0 | 17 |
| 5 | Add AMOUNT=7 without changing LIMIT | 3 | 20 |

Build each pack independently with its pin and --cache never. Pack 2 changes the executable.
Packs 1, 3 and 4 produce the same bytes. Only the reference index can distinguish the binding change in pack 4.
Each run compares the diagnostic text, scope targets, resolved references and complete executable with clean replay.
All 80 fixture comparisons matched 664 references and 14,000 ELF bytes. All 48 compiler comparisons matched the preceding corpus counts.

| Median or count | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Paired check overhead | 1.197 ms | 0.978 ms | 0.023 ms | 0.020 ms |
| Paired check and index overhead | 1.058 ms | 1.156 ms | 0.031 ms | 0.003 ms |
| Slower than clean | 20/24 | 22/24 | 22/40 | 20/40 |
| Extra child bytes through indexing | 35,736 | 35,752 | 8,777 | 9,593 |
| User instructions per sequence | 75,247,338,458 | 75,247,879,604 | 1,404,466,604 | 1,404,506,888 |
| Peak RSS per sequence | 1,407,044 KiB | 1,407,244 KiB | 44,644 KiB | 44,952 KiB |

The compiler still reused 34, 33 and 34 whole bodies and one prefix per child. None read a module constant.
In a separate experiment, removing the four-statement minimum restored six, five and six constant reads.
That experiment retained 73,480 bytes during each child check. Keep the minimum. Neither workload establishes a speedup.

### Integer expressions after early returns

On the initial compiler pack, count the first rejected top-level statement after a prefix containing a return.
Count only returns in completed statements. Ignore the four-statement minimum for this probe alone.
In caad3065, 97 prefixes stopped during the syntax scan. Of these, 48 passed both typed capture and dependency validation.
Among those 48, 22 stopped at a local declaration, 16 at another condition, six at a return, three at loops and one at an expression.
Seven declarations had arithmetic at the root, including two with casts or shifts.
With integer replay, 44 validated prefixes still stopped. These included 19 declarations and 15 conditions.
The stopping point can move to another statement. These counts do not measure complete bodies.

The padded fixture reproduces `mask := alignment - 1` followed by `return (value + mask) &~ mask`.
The stored_size fixture divides a rounded size by 65535 and multiplies the block count by five.
The margin fixture subtracts LIMIT from seed. A change to LIMIT invalidates both margin and bounded.
At this revision, casts in resume and short_prefix kept the ordinary suffix reachable. Only resume met the prefix minimum.

Repeat the preceding compiler and six-pack fixture campaigns with caad3065 and the integer checker.
Keep the four-statement minimum. Alternate the checker versions and the order of clean and incremental checks for eight rounds.
All 48 compiler and 80 fixture comparisons matched diagnostics, bindings, scope targets and ELF bytes.
The compiler had 90,200 references and the same three ELF sizes as before. Each fixture child had 667 references and 14,128 ELF bytes.

| Median or count | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Whole bodies in child order | 34, 33, 34 | 40, 39, 40 | 14, 14, 14, 14, 14 | 18, 17, 17, 17, 18 |
| Conditions in child order | 16 each | 24 each | 20, 17, 17, 17, 20 | 24, 20, 20, 20, 24 |
| Paired check overhead | 1.003 ms | 1.118 ms | 0.053 ms | 0.079 ms |
| Paired check and index overhead | 1.030 ms | 1.254 ms | 0.029 ms | 0.126 ms |
| Slower than clean | 18/24 | 21/24 | 21/40 | 21/40 |
| Extra child bytes through indexing | 35,752 | 39,560 | 9,594 | 11,962 |

Each compiler child now restores five locals and one module constant read. The fixture restores four constant reads on edits one and five.
The three intervening edits restore none. Both workloads show more reuse and higher median overhead.

### Cost of rejected blocks

Compare 752f9882 with the same compiler and fixture sequences as above. In the new fixture, resume calls padded(third, 1).
The first argument qualifies as a read. The literal second argument rejects the call.
Reset the operation count to the start of the statement. The ordinary suffix must handle the whole call.
The test checks the prefix count, warnings, local scopes, bindings and executable against an independent check.

Use temporary monotonic clock probes in semantic_call_block. Sum each interval per incremental child.
Time semantic_find, the counting walk through a zero or short prefix, resolve_operations on a saved trace,
and body_push_scope through apply_operations separately. Exclude the ordinary suffix and new trace capture.
Measure an adjacent clock interval after each lookup to estimate probe cost. The table gives raw medians in microseconds
over three sequences on core 6 (nine compiler children and fifteen fixture children per version).

| Interval | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Adjacent clock readings | 429.844 | 428.987 | 3.953 | 3.931 |
| Lookup | 556.115 | 525.041 | 5.706 | 5.660 |
| Rejected syntax walk | 794.157 | 776.293 | 5.234 | 5.028 |
| Validate saved operations | 14.404 | 14.957 | 8.232 | 8.381 |
| Apply saved operations | 7.280 | 6.919 | 8.388 | 8.279 |

The compiler medians were 3,916 lookups, 3,875 rejected walks, 18 validations and 18 applications.
The fixture medians were 37, 23, 14 and 12. Clock cost depends on the interval count. Do not sum these medians.
The compiler spends most of these measured costs on rejected syntax. The fixture spends more on validation and application.
Read nodes by reference during the walk. Check argument shapes before callee lookup and skip searches in empty ordinary ranges.

Remove all probes. Repeat eight alternating rounds with both release comparators and three separate instructions:u runs.
All 48 compiler and 80 fixture comparisons matched. Each fixture child now has 668 references and 14,128 ELF bytes.
Both versions retained the same coverage: 40/39/40 whole compiler bodies and 18/17/17/17/18 whole fixture bodies.

| Median or count | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Clean check | 161.105 ms | 161.869 ms | 1.583 ms | 1.593 ms |
| Incremental check | 162.295 ms | 162.614 ms | 1.610 ms | 1.615 ms |
| Paired check overhead | 1.036 ms | 0.951 ms | 0.014 ms | 0.021 ms |
| Paired check and index overhead | 0.924 ms | 0.717 ms | -0.023 ms | 0.017 ms |
| Slower than clean | 24/24 | 24/24 | 20/40 | 21/40 |
| Extra child bytes through indexing | 39,560 | 39,560 | 11,966 | 11,966 |
| User instructions per sequence | 75,248,555,260 | 75,246,847,254 | 1,410,576,435 | 1,410,561,778 |

Instruction counts cover the complete sequence, including clean checks and emission. They cannot isolate the cost of a single walk.
The paired overhead fell on the compiler and rose on the fixture. Neither workload shows a lower total incremental check time.

### Fixed costs of semantic tracking

Filter unsupported result lists at procedure dispatch. Both body paths require at most one unnamed result.
Use the current procedure type before consulting the previous index. Never cache a refusal based on the resolved type.
Keep zero-result procedures eligible for block replay. A single return expression still requires one result.

On 6fea7165, profile the five unchanged packs from the loop census. Use nix develop, the matching library and
the release MEASURE_SEMANTICS comparator with --cache never. Pin Linux amd64 to core 6 with one checker thread.
Use perf record -e instructions:u -c 100003 to locate semantic_body. The profile includes decoding and ELF generation.
For separate costs use temporary intrinsics.read_cycle_counter probes. Remove them for whole-check timing.

Start body timing after the common quality, closure and scope guards in check_single_proc_body.
Stop before ordinary check_stmt. Count a skipped syntax scan separately from a miss returning false.
A consumed body includes work done by semantic_body and is not pure overhead.
Measure setup in track_semantic_queries and finishing in finish_semantic_queries, including sorting.
Subtract time inside evaluate_condition from semantic_condition per run. Do not charge full evaluation to cache lookup.
Measure append_syntax_rejection inside skips. Its cost overlaps the skip interval.
Adjacent counter reads cost 158,454 units in aggregate across the compiler body probes. Keep raw intervals separate.

Use all six permutations of baseline, early result filtering and a trial writing directly to reserved rejection slots.
Alternate full and tracked order. Each column gives a median in thousands of counter units per child.
The first six cost columns use the baseline. The last column includes the new filter.

| Root | Setup | Conditions excluding evaluation | Skips | Consumed bodies | Finish | Misses | Misses after |
|---|---:|---:|---:|---:|---:|---:|---:|
| src/driver | 91 | 273 | 706 | 127 | 10 | 823 | 466 |
| tools/formulatool/src | 36 | 120 | 215 | 53 | 3 | 285 | 164 |
| tools/module_run/main.fm | 22 | 20 | 39 | 23 | 3 | 63 | 35 |
| examples/term_demo | 19 | 17 | 39 | 13 | 3 | 58 | 35 |
| examples/inspector | 20 | 25 | 79 | 12 | 3 | 104 | 70 |

The unsupported result lists account for 1,330, 498, 101, 84 and 116 of 4,451 total misses.
The filter reduced miss time in all 30 pairs. The compiler still skipped 3,675 scans and reused 31 answers.
Direct writes reduced the compiler append interval from 287 to 237 thousand units after filtering.
They beat the original whole check with tracking only 14 times in 30 pairs. Keep collections.array_append.

Separate binaries won 22 of 30 tracked comparisons after filtering. Check for binary layout effects:
run the full check, the old filter and the new filter in one executable against the same parent.
Repeat each permutation twice per root. Timing includes query setup and check_program, before syntax_index.
The early filter beat the old one in 28 of 60 checks and the full check in 18 of 60.
On the final uninstrumented binary, replay beat the full check in 6 of 30 pairs.
Keep the single result policy and the cheaper misses. These measurements establish no overall speedup.

Compare diagnostics, bindings, scope targets and ELF bytes in every run.
Repeat both orders on driver, left, merged and right, then on the six field revisions.
In tests/structured_semantics.fm, admitting named_result raised the scalar replay count from four to five.
Excluding no_result reduced the branch count from fifteen to fourteen. Both mutations failed in debug and release.

### Remembering syntax rejections

The counting pass can stop at an unsupported statement or after looking up a callee.
Only the latter sets callee_rejected. A successful lookup before a later syntax rejection cannot make that prefix longer.
The syntax limit applies to the whole condition, even if an earlier arm used a valid call.
Do not mark a body when filling typed operations or validating a saved answer fails.

Each file links its records in visit order within the child arena. The child reads one parent link at a time.
If the next block differs, leave the cursor in place and use the normal lookup and capture path.
When an earlier block disappears from the visit order, later hits in that file can be lost for one revision.
The new records follow the new order. A matching record skips only the eligibility scan and query lookup.
It returns control to check_stmt. It never restores a type, diagnostic or binding.

In tests/structured_semantics.fm, the sibling first declares other with #expand. The next revision removes #expand.
The unchanged choose procedure must become eligible again. The third check must reuse five calls and six writes in the fixture.
Temporarily caching the failed callee lookup reduced these counts to four and one in debug and release.
Another edit replaces int(second) + 1 with (second + 0) + 1 in short_prefix.
The node counts stay equal. The file key changes, and the next stable check must restore one more body.
Two children of the initial index also check that the first child leaves the parent's traversal state intact.

Compare 281c3fbf and the new checker with the preceding four compiler packs and six fixture packs.
Use the same release settings, core 6, eight alternating rounds and three separate counter runs.
Read skipped_scans from each incremental check. The compiler skipped 3,800, 3,735 and 3,800 scans.
Each fixture child skipped 21. The initial 32-bit links cost 79,184 extra child bytes through indexing on the compiler.
The 16-bit layout kept the same hits. All 48 compiler and 80 fixture comparisons matched diagnostics, scopes, references and ELF bytes.
The compiler compared 90,200 bindings per child. The fixture compared 668 and emitted 14,128 bytes per child.

| Median or count | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Whole bodies in child order | 40, 39, 40 | 40, 39, 40 | 18, 17, 17, 17, 18 | 18, 17, 17, 17, 18 |
| Clean check | 162.412 ms | 162.330 ms | 1.580 ms | 1.598 ms |
| Incremental check | 163.487 ms | 163.635 ms | 1.618 ms | 1.610 ms |
| Paired check overhead | 1.246 ms | 0.773 ms | 0.074 ms | -0.016 ms |
| Paired check and index overhead | 1.032 ms | 0.965 ms | 0.106 ms | 0.049 ms |
| Slower than clean | 24/24 | 21/24 | 26/40 | 20/40 |
| Extra child bytes through indexing | 39,560 | 58,264 | 11,966 | 12,214 |
| User instructions per sequence | 75,246,735,292 | 75,243,494,287 | 1,410,561,789 | 1,410,527,233 |
| Peak RSS per sequence | 1,406,668 KiB | 1,407,128 KiB | 44,436 KiB | 45,068 KiB |

Compute each paired difference before taking the median. The difference of the two separate medians can have the opposite sign.
Both instruction counts fell. The compiler's median incremental time rose slightly. The fixture split evenly between wins and losses.
These results do not establish an overall speedup.

### Query costs outside block replay

Compare ef8dff9c and the early rejection lookup on the same packs as above.
Pin the release comparator to core 6. Alternate versions for three sequences per corpus.
For each incremental child, sum temporary read_cycle_counter intervals in these locations:

- Time track_semantic_queries and finish_semantic_queries separately. The latter runs during indexing.
- Start at semantic_body. Stop before calling semantic_call_block, entering the single-return path or returning false.
  Add the time from semantic_call_block entry to semantic_find or an earlier exit.
  This combined interval includes the rejection lookup in both versions. It excludes trace capture, validation and application.
- For a single return, start after the statement kind, flags and next link qualify.
  Stop when semantic_body exits. Include any ordinary check that this path performs internally.
- Time semantic_condition. Subtract the nested evaluate_condition intervals for that child before taking the median.
  Only a directive or its logical negation can reach semantic_directive.

The table gives median counter ticks over nine compiler children and fifteen fixture children per version.
The comparator runs on one thread. Counter reads and instrumentation perturb short paths.
Adjacent counter reads at semantic_body entry alone cost 139,043 ticks per compiler child before and 137,779 after.
The early lookup avoids some instrumented calls too. Use these measurements to locate work, not to estimate elapsed savings.

| Interval | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Query setup | 85,742 | 86,212 | 4,671 | 5,089 |
| Finalize queries | 11,099 | 10,448 | 2,569 | 2,878 |
| Select body path and check block eligibility | 1,412,215 | 1,004,993 | 11,330 | 11,045 |
| Single-return path | 145,011 | 134,207 | 22,553 | 21,890 |
| Static conditions outside ordinary evaluation | 265,738 | 253,925 | 17,656 | 14,386 |

The compiler visited 6,470 bodies, 371 single returns and 3,905 static conditions per child.
The fixture visited 76, 10 and 167 respectively. The dominant compiler cost was selecting the body path.
In ef8dff9c, a cached rejection still read the block, first statement, signature and local counts.
Now semantic_body checks the file bounds and previous block slot first. A match still requires semantic_query_allowed.
The single-return path reads the signature and expression by reference. Static conditions bypass directive lookup for unrelated expressions.

Remove all probes. Repeat eight alternating rounds and three separate instructions:u runs as above.
All 48 compiler and 80 fixture comparisons matched diagnostics, bindings, scope targets and ELF bytes.
Compiler coverage stayed at 40, 39 and 40 whole bodies with 3,800, 3,735 and 3,800 skipped scans.
Fixture coverage stayed at 18, 17, 17, 17 and 18 whole bodies with 21 skipped scans per child.

| Median or count | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Clean check | 162.066 ms | 162.058 ms | 1.544 ms | 1.558 ms |
| Incremental check | 162.670 ms | 162.641 ms | 1.565 ms | 1.576 ms |
| Paired check overhead | 0.848 ms | 0.664 ms | 0.028 ms | 0.030 ms |
| Paired check and index overhead | 0.805 ms | 0.517 ms | 0.033 ms | 0.021 ms |
| Slower than clean | 22/24 | 19/24 | 21/40 | 21/40 |
| Extra child bytes through indexing | 58,264 | 58,264 | 12,214 | 12,214 |
| User instructions per sequence | 75,243,463,161 | 75,242,645,770 | 1,410,527,225 | 1,410,456,009 |

Both sequences executed fewer instructions. The compiler's paired overhead fell, while the fixture's check overhead rose slightly.
Neither corpus shows a consistent advantage over a clean check.

### Cost per reused body

Compare 815bf5e3 against the compact entries and shared immutable traces on the two preceding sequences.
Use temporary read_cycle_counter probes in the release comparator, one thread on core 6, four alternating rounds.
Clear the sample table before each child pair. Match the procedure slot, file slot and block node within the pair.
Reject missing or different keys. Keep only successful hits. Both versions matched the same 876 samples per version.

- In check_single_proc_body, measure the clean check_stmt after parameter and flow setup.
- Start the replay interval at the corresponding dispatch. End validation after semantic_previous or resolve_operations succeeds.
- End restoration after the binding and flow updates. For a prefix, include the ordinary suffix and scope exit.
- End retention after the entry reaches the child array. Include allocation and copying when necessary.

The table gives median counter ticks for the candidate. Compute the total within each sample before taking its median.
The last two columns count pairs in which replay cost more than the clean check, before and after the change.
Adjacent reads typically cost 18 to 20 ticks. The extra clock reads affect short paths. Treat small differences with caution.

| Corpus and path | Clean | Validate | Restore | Retain | Replay | Slower before | Slower after |
|---|---:|---:|---:|---:|---:|---:|---:|
| Compiler, whole trace | 1,700 | 2,146 | 935 | 199 | 3,599 | 195/204 | 176/204 |
| Compiler, field comparison | 1,489 | 1,608 | 105 | 93 | 1,801 | 163/224 | 139/224 |
| Compiler, parameter | 493 | 1,086 | 62 | 50 | 1,270 | 47/48 | 46/48 |
| Compiler, prefix | 5,940 | 4,796 | 3,104 | 120 | 7,895 | 12/12 | 12/12 |
| Fixture, whole trace | 2,882 | 1,175 | 952 | 57 | 2,204 | 150/216 | 106/216 |
| Fixture, field comparison | 1,539 | 1,284 | 197 | 84 | 1,642 | 11/20 | 15/20 |
| Fixture, parameter | 953 | 867 | 74 | 105 | 1,042 | 20/20 | 15/20 |
| Fixture, prefix | 6,518 | 1,549 | 6,125 | 56 | 8,946 | 40/40 | 32/40 |
| Fixture, scalar | 3,522 | 1,474 | 60 | 119 | 1,651 | 15/72 | 19/72 |
| Fixture, context | 1,328 | 796 | 154 | 34 | 993 | 0/20 | 0/20 |

Compiler whole traces previously took 2,764 ticks to validate and 880 to retain. The compiler prefix took 4,544 to retain.
The prefix still lost every pair. Its validation rose from 1,840 to 4,796 ticks. Only one compiler prefix qualified per child.
Keep the suffix tests and distinguish this small sample from the full bodies.

The comparator keeps successive indexes in one arena. Only this case benefits from sharing immutable operation storage.
The first 32 operations fit in local scratch space. Longer traces still use the program arena.
The fixture exercises both sizes. A separate test checks a child after releasing its parent's independent arena.
Another test changes the sibling field from int to u64. The comparison must miss, change the executable and hit on the next revision.

Remove the probes. Repeat eight alternating rounds and three counter runs.
All 48 compiler and 80 fixture comparisons matched diagnostics, bindings, scope targets and ELF bytes.
Whole-body coverage stayed at 40/39/40 and 18/17/17/17/18 respectively. Both retained one and two prefixes respectively.

| Median or count | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Clean check | 162.077 ms | 162.873 ms | 1.534 ms | 1.562 ms |
| Incremental check | 162.740 ms | 163.392 ms | 1.559 ms | 1.564 ms |
| Paired check overhead | 0.928 ms | 0.596 ms | 0.025 ms | -0.019 ms |
| Paired check and index overhead | 0.992 ms | 0.512 ms | 0.020 ms | -0.056 ms |
| Slower than clean | 19/24 | 19/24 | 21/40 | 19/40 |
| Extra child bytes through indexing | 58,264 | 47,648 | 12,214 | 3,474 |
| User instructions per sequence | 75,242,674,992 | 75,242,678,978 | 1,410,456,004 | 1,410,411,880 |

The memory reduction applies to the child index. It does not measure total process memory.
Paired overhead fell, but the separate incremental medians rose on both workloads. The results do not establish an overall speedup.

### Parameter returns and primitive prefixes

The compiler's only reused prefix is in heap_slab_class_for_bytes. Eleven guards compare required_bytes with integer thresholds.
Each guard produced Read, Literal, Binary, Condition, Literal, Return and Join. All 77 operations depend on one parameter and one result.
The ordinary suffix starts at the negative return. Resume in the fixture also declares locals and writes third before its ordinary suffix.

On capture, resolve the whole sequence first. Store the result and up to three parameter types in four bytes.
Zero in the result slot selects full resolution. Use it for other signatures and for traces containing a call or module constant.
Check the parameter count independently. Compare all recorded types with current types before applying the first operation.
On a match, read primitive types from the trace and add relative local slots to the current procedure's base.
Use the ordinary flow journal for both paths. Preserve the signature when copying an answer between arenas.

For a direct parameter return, search the file range instead of the full array. Check the current parameter's declared type and using flag.
Compare the local name with the returned identifier. Verify the current local type, parameter flag and result kind.
Only compact entries with a nonzero result kind omit the directive observation comparison.

The regression defines Counter in a sibling file. Relay returns its Counter parameter. Guarded compares it with four integer literals.
The suffix calls relay and adds one. Change Counter from int to u64 with UNSIGNED. The caller file stays identical.
The first child must lose both hits. A second child with the same definition must recover both.
Removing the signature comparison caused different ELF bytes and two prefix hits instead of one in both debug and release.

Compare 02afa49c with this change using the preceding per-body protocol. The same 876 samples matched in each version.
The table gives median counter ticks. Validation includes dispatch and lookup. Total replay includes the ordinary suffix for prefixes.

| Corpus and path | Validation before | Validation after | Replay before | Replay after | Slower before | Slower after |
|---|---:|---:|---:|---:|---:|---:|
| Compiler, prefix | 4,785 | 707 | 7,912 | 3,773 | 12/12 | 0/12 |
| Compiler, parameter | 1,298 | 1,073 | 1,421 | 1,295 | 46/48 | 45/48 |
| Compiler, whole trace | 2,445 | 1,677 | 3,716 | 3,076 | 172/204 | 165/204 |
| Fixture, prefix | 1,544 | 644 | 9,144 | 7,250 | 32/40 | 20/40 |
| Fixture, parameter | 828 | 759 | 1,096 | 939 | 17/20 | 13/20 |
| Fixture, whole trace | 1,178 | 943 | 2,177 | 1,938 | 100/216 | 105/216 |

The compiler prefix won all twelve pairs, but these repeat one procedure across three revisions.
The clean parameter return still took only 485 ticks on the compiler. Even the reduced validation cost exceeds that.

Remove all probes. Repeat eight alternating rounds and three separate counter runs on core 6.
All 48 compiler and 80 fixture comparisons matched diagnostics, scopes, references and ELF bytes.
The compiler retained 40/39/40 whole bodies and one prefix. The fixture retained 18/17/17/17/18 whole bodies and two prefixes.

| Median or count | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Clean check | 163.008 ms | 162.703 ms | 1.577 ms | 1.557 ms |
| Incremental check | 163.993 ms | 163.210 ms | 1.598 ms | 1.556 ms |
| Paired check overhead | 0.726 ms | 0.573 ms | 0.066 ms | 0.002 ms |
| Paired check and index overhead | 0.776 ms | 0.496 ms | 0.097 ms | 0.040 ms |
| Slower than clean | 20/24 | 17/24 | 22/40 | 20/40 |
| Extra child bytes through indexing | 47,648 | 47,648 | 3,474 | 3,506 |
| User instructions per sequence | 75,242,653,370 | 75,242,564,131 | 1,410,411,926 | 1,410,353,658 |

Both incremental medians fell. Neither workload consistently beats a clean check.

### Direct return policy

Compare three policies for single returns of an identifier. Cached is 3ac07091. Ordinary skips the cache for every such return.
Mixed skips it for primitive results and keeps the existing slice and pointer checks. All three still track direct context reads.
Use the declared result type before looking up the parameter. This also sends a primitive module identifier to the ordinary checker.
The old parameter path already rejected that identifier after lookup.

Measure from just before the semantic dispatch in check_single_proc_body through the end of replay or the ordinary check_stmt.
Read the cycle counter twice per body. Match file and block keys within each child and round. Alternate the order over four rounds.
The compiler returns are unsigned_key_u16, unsigned_key_u32, unsigned_key_u64 and root_key. The fixture returns a slice in identity.
No pointer return qualified. Keep the existing pointer policy until a workload measures it.

Each row comes from a separate comparison. Values are median counter ticks with tracking enabled.
Compute the difference within each pair before taking its median. A negative difference favors the second policy.

| Corpus | First | Second | First ticks | Second ticks | Paired difference | Second faster |
|---|---|---|---:|---:|---:|---:|
| Compiler | Cached | Ordinary | 1,144.5 | 661 | -317 | 40/48 |
| Fixture | Cached | Ordinary | 807 | 2,220.5 | 1,452.5 | 0/20 |
| Compiler | Cached | Mixed | 890 | 708 | -251.5 | 36/48 |
| Fixture | Cached | Mixed | 816 | 1,013 | 218.5 | 1/20 |
| Compiler | Ordinary | Mixed | 732 | 769 | -13.5 | 27/48 |
| Fixture | Ordinary | Mixed | 2,356.5 | 995.5 | -1,328 | 20/20 |

Keep mixed for the compiler workload. It avoids four entries per child and preserves reuse of the slice.
The fixture still favors cached even though both policies replay its slice. These samples cover only five distinct procedures.
The regression checks the actual local symbol and type for identity and relay. Changing Counter from int to u64 must
invalidate the guarded prefix. On the next child the prefix returns, while relay still uses the ordinary checker.

Remove the probes. Compare cached against each alternative for eight alternating rounds on core 6.
Each campaign matched 48 compiler and 80 fixture checks, including diagnostics, scope targets, references and ELF bytes.
Each row below gives medians from one campaign in milliseconds. Overhead is the paired difference from a clean check.

| Corpus | Policies | Incremental check | Check overhead | Check and index overhead |
|---|---|---:|---:|---:|
| Compiler | Cached / ordinary | 162.601 / 163.357 | 0.511 / 0.461 | 0.493 / 0.550 |
| Fixture | Cached / ordinary | 1.542 / 1.566 | 0.011 / 0.035 | 0.030 / -0.002 |
| Compiler | Cached / mixed | 163.162 / 162.937 | 0.707 / 0.624 | 0.928 / 0.497 |
| Fixture | Cached / mixed | 1.545 / 1.553 | 0.001 / 0.015 | 0.011 / 0.024 |

Mixed reused 36/35/36 compiler bodies and 18/17/17/17/18 fixture bodies. The compiler still reused nine calls and one prefix.
Mixed lost to clean checks in 17/24 compiler pairs and 21/40 fixture pairs. These results establish no general speedup.

### Pointer returns and short traces

Measure a fixed pointer and a pointer whose element type changes in another file. Keep the caller syntax identical.
Changing the element type must discard the previous binding proof. Rebuild the local symbol and pointer type in the current program.
Compare one and two local copies with the direct call in forward. Count dispatch, validation, restoration and retention together.
Send an isolated call return to the ordinary checker before looking up its callee. Keep calls inside larger traces.
Keep pointer returns eligible. The fixed pointer favored reuse in the isolated comparison.

Use the compiler sequence above without regenerating it. For the fixture, extract SEMANTIC_MAIN and SEMANTIC_SIBLING
from tests/structured_semantics.fm into app/main.fm and app/sibling.fm. Start with the three bytes old in app/resource.txt.
Run formula source freeze app --portable from its parent. Replace old with new. Freeze again after each cumulative edit:
MAXIMUM=7, MAXIMUM=3, REBIND=true, AMOUNT=7. Use -D for each active definition. Keep the six path and digest pairs.
REBIND now changes Count from int to u64 as well as replacing LIMIT. The main file stays unchanged.
Check the current pointer element and local symbol. The three parameter hits must fall to two and return to three.
Forcing the saved element to int produced three hits instead of two in debug and release.

Use the previous two-read measurement around dispatch and check_stmt in a single release executable on core 6.
Select the policy before checking the base. Alternate clean-first and reuse-first. Run policies in AB, BA, BA, AB order.
Match by round, child and procedure. Use 32 rounds on the fixture and eight on the compiler.
The table gives median tracked ticks. Delta is the median paired cost of bypass minus reuse.
The clean checker runs separately in each pair and must produce the same diagnostics, references, scopes and executable.

| Fixture procedure | Reuse | Bypass | Delta | Bypass faster |
|---|---:|---:|---:|---:|
| pass_pointer, fixed ^int | 733 | 752 | 25 | 60/160 |
| pass_count, all children | 401 | 384 | -26 | 104/160 |
| pass_count, unchanged type | 385 | 388 | -8.5 | 72/128 |
| pass_count, changed type | 1,092 | 372 | -720 | 32/32 |
| copy_once | 862 | 929 | 66.5 | 46/160 |
| copy_twice | 1,070 | 1,270 | 209.5 | 6/160 |
| forward | 1,380 | 4,321 | 3,009 | 0/160 |

For the pointer comparison, skip pointer identifiers before semantic_query_allowed. Keep slice checks unchanged.
The type change favors bypass because the old answer fails validation. A stable pointer gives no consistent reason to bypass.
For the copy comparison, reject complete traces of at most six operations during counting, after excluding isolated call returns.
Both local copies favor replay. For forward, vary only the dispatch of isolated call returns.

The compiler has eight complete traces of at most six operations. All eight return a call.
Match file and block keys as in the direct return experiment. In the first comparison, reject short traces during counting.
In the second, bypass isolated calls before scanning the arguments and bypass pointer identifiers. No pointer return hit on this corpus.
The first comparison favored bypass in 172/192 pairs. The table gives the second comparison.

| Compiler procedure | Operations | Reuse | Bypass | Delta | Bypass faster |
|---|---:|---:|---:|---:|---:|
| getdents64 | 4 | 5,141 | 1,560 | -3,483.5 | 24/24 |
| memory_free | 3 | 2,615 | 1,477 | -1,160.5 | 24/24 |
| monotonic_nanoseconds | 2 | 1,405 | 949 | -406 | 22/24 |
| pid | 2 | 6,126 | 1,273 | -4,822 | 24/24 |
| processor_count | 2 | 1,748 | 1,402 | -388.5 | 21/24 |
| thread_cpu_nanoseconds | 2 | 1,210 | 839 | -295 | 21/24 |
| write_standard_error | 3 | 1,452 | 1,081 | -366.5 | 22/24 |
| write_standard_output | 3 | 2,386 | 1,758 | -571.5 | 23/24 |

Prefer the compiler result (181/192) despite the loss on forward. No argument count threshold separates all winners.
Remove the probes. Compare 548384d9 and the isolated-call bypass on identical packs for eight rounds.
All 48 compiler and 80 fixture pairs matched. The compiler compared 90,200 bindings and 11,614,608/11,614,608/11,614,600 ELF bytes.
The fixture compared 675 bindings and 14,320 ELF bytes per child. Run three separate clean-first instruction counts per version.

| Median or count | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Clean check | 163.555 ms | 163.505 ms | 1.604 ms | 1.600 ms |
| Incremental check | 164.415 ms | 164.169 ms | 1.633 ms | 1.609 ms |
| Paired check overhead | 0.813 ms | 0.723 ms | 0.023 ms | -0.011 ms |
| Paired check and index overhead | 0.840 ms | 0.631 ms | 0.073 ms | -0.047 ms |
| Slower than clean | 17/24 | 16/24 | 21/40 | 19/40 |
| Extra child bytes through indexing | 47,648 | 46,880 | 3,508 | 3,508 |
| User instructions per sequence | 75,242,762,673 | 75,242,342,456 | 1,416,210,032 | 1,416,176,785 |

The compiler retained 28/27/28 bodies and one prefix. The fixture retained 20/19/19/18/20 bodies and two prefixes.
The counters cover entire sequences. Their small differences do not establish an overall speedup.

### Conditional loop experiment

Measure the whole checked body before adding a persistent loop operation. Use a zero-trip path and an ordinary back edge.
Include a loop-local declaration, a break after a write, a continue after a write and a return from inside the loop.
Compare the current flow journal and scope targets through diagnostics, resolved references and emitted code.
Keep the experiment separate from production replay. Primitive loops cannot establish the rules for closure capture,
labelled exits, iterators, post statements or writes through pointers.

Use the six packs from the pointer protocol with the extended SEMANTIC_MAIN. Keep the 567-file compiler sequence unchanged.
The four new procedures take one int and return one int. Their only loop is a condition with a block, without init or post.

- loop_count(0) skips the body. loop_count(3) reaches zero through a loop-local next.
- loop_stop(4) writes 7 immediately before break. The return after the loop reads that write.
- loop_skip(4) adds one before continue when remaining equals two. The other turns add three, one and zero. Expect five.
- loop_exit(4) returns the loop-local next when it reaches two. Otherwise the assignment of 91 is overwritten before a read.
  Require A0002 at that assignment. The initial result of the entire application is 53. Loop failures exit with 2 or 3.
  Building and running all six packs gave 53, 53, 49, 53, 53 and 57 in order.

The temporary comparator used the checker at 8c53bd78. It allowed only the four fixture procedures to record a loop.
The ordinary mode kept the existing syntax rejection and checked the same procedures with tracking enabled.
Both modes also ran a fresh check without tracking for every child. Require zero or four restored loops respectively.
Never use the name filter as a production eligibility rule. The experiment assumes no closure state or labelled jumps.

1. In trace_statement, count and then record a loop opener, its condition expression and a body opener.
   Record the body statements in source order. Record a jump at each break or continue. Finish with a loop end.
2. On capture, check the whole block first. Resolve the condition as bool and validate every local slot and write.
   Use the existing primitive signature on a hit. Validate it before restoring the outer scope.
3. In apply_operations, push a scope and call flow_target_begin with Loop before restoring the condition.
   Increment loop_depth and push the inner block scope. Use the existing declaration, branch, write and return operations.
   For a jump call flow_jump with the continue flag, label token and ends_path set to true.
4. Pop the block scope. Call flow_loop_end before decrementing loop_depth and popping the outer scope.
   Guard flow_target_begin, flow_jump and flow_loop_end with flow.on. Share immutable operations only in the same arena.

Build the release comparator with MEASURE_SEMANTICS=true and --cache never. Use one thread on core 6.
Select the mode before capturing the base. Alternate clean-first and reuse-first. Use AB, BA, BA, AB order for 32 rounds.
Match by round, child and procedure. Two counter reads surround the dispatch in check_single_proc_body through the end of check_stmt or replay.
The table gives median ticks. Delta is the median paired replay cost minus the tracked ordinary cost.
Use 16 separate replay rounds for the three phase columns. End validation after resolve_operations and restoration after body_pop_scope.
The final interval includes retaining the answer and returning from dispatch. Do not sum medians from different samples.

| Warnings | Body | Clean | Tracked ordinary | Replay | Delta | Faster | Validate | Restore | Retain and exit |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| On | loop_count | 5,041 | 7,532 | 2,608 | -4,799 | 158/160 | 285 | 2,210 | 58 |
| On | loop_stop | 5,154 | 5,611 | 2,626 | -2,983 | 160/160 | 265 | 2,251 | 59 |
| On | loop_skip | 7,753 | 7,960 | 4,331 | -3,640 | 160/160 | 304 | 3,925 | 59 |
| On | loop_exit | 4,936 | 5,138 | 2,857 | -2,284 | 159/160 | 549 | 2,207 | 58 |
| Off | loop_count | 3,820 | 6,464 | 1,547 | -4,920 | 160/160 | 282 | 1,257 | 56 |
| Off | loop_stop | 4,003 | 4,476 | 1,423 | -3,067 | 160/160 | 261 | 1,074 | 57 |
| Off | loop_skip | 5,429 | 5,622 | 1,689 | -3,902 | 160/160 | 300 | 1,329 | 54 |
| Off | loop_exit | 3,928 | 4,251 | 1,713 | -2,504 | 159/160 | 491 | 1,227 | 52 |

Each child matched 680 references, scope targets, diagnostics and 18,600 ELF bytes.
Disabling flow_write inside the replayed loops reduced the diagnostics from 433 to 266 bytes. The comparator failed on the first child.
The warning for the overwritten 91 makes this difference visible even when the executable stays the same.

Remove the body timers. Repeat 32 rounds with warnings and the hit assertion. All 320 child comparisons passed.
The initial index used 625,928 instead of 622,280 arena bytes. The median paired capture cost rose by 4,195 ns.
Child checks fell from 1.633 to 1.627 ms. The median paired saving was 2,796 ns, with 93 wins in 160 pairs.
Through indexing, the paired saving was 2,028 ns with 88 wins. Both modes used a median of 612,840 bytes per child.
Sum the base and five tracked checks within each round. Replay saved a paired median of 25,026 ns and won 20 of 32 sequences.
Through indexing it saved 22,304 ns and won 19 sequences. These totals exclude decoding and code generation.

Keep the four cases in the differential corpus. Remove the experimental operations and timers.
Check both orders again with the production checker on both sequences. The compiler still compares 90,200 bindings per child.
The repeated fixture hits do not establish how many real loops qualify. Measure that population before extending the checker.

### Conditional loop eligibility

Only retain complete bodies for loop replay. A top-level conditional loop has an explicit block and a binary condition.
Require a single int parameter and an int result. Recheck the whole signature before publishing any operation.
Save only the syntax requirement: this block reaches a loop before it can form an independent prefix.
Recheck the current parameter and result types at every matching visit. A sibling file can change a type alias.
Consume the matching link even if the signature now qualifies. Resume normal capture without copying the old requirement.
On a mismatch copy the requirement to the child and run the ordinary checker. Never retain a rejected type or a failed lookup.
Check the signature before scanning the loop body. A rejected signature must not pay for counting the body at each revision.
Reject external dependencies, nested loops, labels, post statements, iterators and indirect writes.
An unlabelled jump must end its statement list inside the loop. Restore the loop scope and body scope separately.
Use flow_assignment for compound updates to an integer local. It consumes the pending value before recording the new write.
Allow += and /= only with integer literals. Reuse the ordinary read, write and end-of-write operations.
On an unsupported arm, roll back the loop as a unit. An earlier independent prefix can still qualify.

The first statement must enter the existing block path through a declaration or conditional.
Only Stmt_For with NODE_FLAG_FOR_EXPRESSION and a boolean condition qualifies. The body must be an unflagged block.
The loop opener pushes the outer scope and starts the flow target before the condition.
Loop_Body increments loop_depth and opens the block scope. Jump uses flow_jump. Finish_Loop pops the block,
calls flow_loop_end, restores the depth and pops the outer scope. No closure state can enter these primitive traces.
The second capture pass rejects a call or module constant even if the first pass accepted its syntax.
Only a nonzero primitive signature permits retention. A mismatch falls back to ordinary checking before any write.

#### Real programs

Freeze the following roots with source freeze --portable at 87aca431. Pass the same path and digest twice to
the release comparator to maximize possible hits. Count visits to check_statement_for_loop for Stmt_For with
NODE_FLAG_FOR_EXPRESSION before resolving the condition. This counts visits, including iterable expressions,
and shared modules can occur in several programs. It does not count distinct source locations.

| Root | Visits | Initial candidates | Retained loops | References | ELF bytes |
|---|---:|---:|---:|---:|---:|
| src/driver | 1,674 | 1 | 1 | 90,742 | 11,710,824 |
| tools/formulatool/src | 804 | 1 | 0 | 27,050 | 4,271,208 |
| tools/module_run/main.fm | 87 | 0 | 0 | 4,792 | 333,704 |
| examples/term_demo | 67 | 0 | 0 | 4,110 | 224,040 |
| examples/inspector | 120 | 0 | 0 | 5,185 | 2,390,792 |

Both candidates count decimal digits with 18 operations. Neither qualified without compound assignments.
Measure dispatch through completion with two counter reads, one thread on core 6, cache disabled for builds.
Alternate the two policies and the order of the clean and tracked checks over twelve rounds.
With primitive signatures enabled, digit_count in library/term/widgets/diagnostic.fm won 12/12 pairs.
Its median tracked cost fell from 5,889 to 3,842 ticks. tar_decimal_u64_length in library/archive/tar/tar.fm
won only 3/12 pairs. Its median rose from 4,157 to 4,302. Combining the literal and target into one operation
gave 7/12 wins. Reading operations by reference gave 2/16. Keep the existing operation layout.

Limit the first policy to the measured int signature. This sample cannot establish a general cost difference between integer widths.
With the final gate, digit_count won 11/12 pairs. The tracked medians were 5,902 versus 3,972 ticks.
For the excluded u64 procedure, checking the signature before counting the body reduced the median from 7,117 to 5,615
across separate runs. Bypassing loop capture entirely took 4,464 ticks in the final run. All twelve refusals cost more.
Do not treat one hit in 2,752 visits as evidence for a suite-wide speedup.

#### Differential checks

Add loop_digits to the fixture with Count as its input type. Add loop_post with an initializer and a post statement.
Only the first can qualify. With warnings enabled, check the loop hit sequence 5, 4, 4, 4, 5:
unchanged int, REBIND selecting u64, stable u64, restored int, stable int. Compare each child with its clean check.
Ignoring the signature yielded five hits instead of four and different executable bytes. Replacing flow_loop_end
with flow_stop lost the warning for the overwritten 91. Both mutations failed in debug and release.

Rebuild the six packs as above. All executables returned 53, 53, 49, 53, 53 and 57 in order.
The five children replayed 5/5/5/4/4 loops. The fixed compiler sequence replayed one loop in each child.
Compare 87aca431 with the final checker without probes. Alternate the policies in AB, BA, BA, AB order twice.
Alternate clean-first and reuse-first. All 48 compiler and 80 fixture comparisons matched diagnostics, references,
scope targets and executable bytes. The fixture compared 683 references and 18,696 bytes per child.

| Median or count | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Clean check | 164.586 ms | 164.166 ms | 1.638 ms | 1.644 ms |
| Incremental check | 165.232 ms | 164.725 ms | 1.644 ms | 1.659 ms |
| Paired check overhead | 0.916 ms | 0.825 ms | 0.019 ms | 0.053 ms |
| Paired check and index overhead | 1.446 ms | 0.467 ms | 0.014 ms | -0.001 ms |
| Slower than clean | 15/24 | 13/24 | 20/40 | 22/40 |
| Extra child bytes through indexing | 46,880 | 46,888 | 3,512 | 3,520 |
| User instructions per sequence | 75,242,438,993 | 75,242,909,608 | 1,432,890,531 | 1,432,809,037 |

Take instruction medians from three separate clean-first runs. The compiler instruction count rose slightly.
Timing changes exceed the saving on a single loop. The comparison does not establish an overall acceleration.

### Nested loop experiment

Use the five packs above at 64dec023. Instrument the initial tracked check in stmt.fm on one thread.
Save the current Body_Checker, enclosing loop node and depth on entry to each for, range, iterator or zip loop.
Start at zero when the checker changes. Restore all three on exit. Count visits, including generated bodies.
Subtracting switch_depth from loop_depth gave invalid unsigned depths in nine visits. Use the explicit stack instead.
Two runs agreed on every row. The largest depth was five (six loops including the outermost).

| Root | Visits | Nested | For / range / iterator | Both conditions eligible | Nested in int → int |
|---|---:|---:|---:|---:|---:|
| src/driver | 6932 | 1866 | 814 / 756 / 296 | 228 | 0 |
| tools/formulatool/src | 2111 | 514 | 292 / 112 / 110 | 131 | 0 |
| tools/module_run/main.fm | 226 | 49 | 17 / 17 / 15 | 8 | 0 |
| examples/term_demo | 166 | 33 | 18 / 13 / 2 | 3 | 0 |
| examples/inspector | 361 | 100 | 47 / 47 / 6 | 11 | 0 |

Of 2,562 nested visits, 381 had an immediate enclosing loop with the same eligible condition form.
Require a binary boolean expression, an unflagged block and no initializer or post statement on both loops.
Join the enclosing node by file, procedure and node number after checking the condition types.
This upper bound ignores intervening branches and unsupported statements. No nested visit passed loop_signature_allowed.

In trace_statement, temporarily accept depth == 1 && in_loop in addition to depth zero.
Keep the signature guard and the complete-body requirement. Use the existing Loop, Loop_Body, Jump and Finish_Loop operations.
The inner break and continue must target the inner loop. After its scopes close, break must target the outer loop.
In tests/structured_semantics.fm, loop_nested(0), loop_nested(3) and loop_nested(5) return 0, 12 and 4.
Each completed inner loop adds 1, then 2 before continue, then 3 before break. The outer loop stops at 1.
The last input returns from inside the inner loop. Only the assignment total = 93 must warn among these three paths.
Ignoring flow_jump at depth two passed the original test with bare jumps. Adding the two writes before the jumps
made that mutation fail in debug and release. Compare warning text and scope targets with the full check.
The prototype raised the fixture counts from 5 to 7 loops, 28 to 32 locals, 14 to 18 branches and 16 to 22 writes.

Build the MEASURE_SEMANTICS comparator in release mode with and without the change. Pass the same pack and pin twice.
Pin to core 6. Alternate clean-first and reuse-first. Run the two binaries in AB, BA, BA, AB order, then repeat.
Use six pairs per real root and 24 pairs for the fixture with resource.txt containing old and a trailing newline.
All 108 checks matched diagnostics, syntax items, bindings, scope targets and ELF bytes. Both fixture builds exited with 54.

| Root | Full check (ms) | Current replay (ms) | Prototype (ms) | Prototype wins vs current |
|---|---:|---:|---:|---:|
| src/driver | 164.481 | 165.358 | 164.871 | 4/6 |
| tools/formulatool/src | 59.617 | 59.880 | 59.893 | 4/6 |
| tools/module_run/main.fm | 14.916 | 14.979 | 15.021 | 2/6 |
| examples/term_demo | 12.632 | 12.747 | 12.716 | 4/6 |
| examples/inspector | 517.675 | 517.707 | 520.163 | 1/6 |

Report median check_ns before index construction. The full column uses the control binary.
The prototype won 17 of 24 fixture pairs but added no real matches. Both binaries replayed one loop in the compiler and zero elsewhere.
Current replay beat the full check in 9 of 30 real pairs. These unchanged revisions establish no overall checker speedup.
Keep the regression and the ordinary checker for nested loops. Revisit the signature constraint before expanding loop syntax.

### Byte slice loop signatures

At c0179126, repeat the nested census with append_program_type_name on every procedure parameter and result.
Both runs matched the original 381 visits by file, symbol, node, depth and enclosing loop.
There were 150 displayed signatures and 159 combinations of file, procedure and displayed signature.
Type names are for grouping only. In particular, proc(...) hides the callback signature.
Of these visits, 272 used a file ordinal below syntax_file_count. Generated visits still count in the census.

The largest group, scan_tokens (32 visits), returns two results. semantic_call_block rejects multiple results before scanning.
The 11 visits in lower_prescan_visit take four parameters and have no result. Test three frequent forms with one integer result:
one byte slice, a byte slice and an integer, or three byte slices. They cover 29 visits in ten procedure checks.
All ten passed the experimental signature check. None completed the outer loop.

| Procedure | Visits | Complete statements before loop | First rejected child |
|---|---:|---:|---|
| rune_count_bytes | 15 | 3 | Stmt_When: #if compiler.HAS_SIMD |
| deflate_rle_code_lengths | 8 | 3 | Stmt_Var_Decl: current := combined[index] |
| validate_prefix_scalar | 6 | 2 | Stmt_If: if data[offset] < 0x80 |

The prototype admitted a second loop directly inside the first for these signatures.
It recorded a parameter read followed by Length for len(data). Capture required BUILTIN_LEN and an int result.
Before replay, validate every parameter against the current program. Reject indexed and structure-of-arrays slices.
Resolve the read against current locals and restore the builtin symbol on the call. Require a complete loop without external dependencies.
The first rejected child discarded the loop. Each remaining prefix fell below the four-statement threshold.
Do not infer a real match from the signature count. Keep the ordinary checker for these bodies.
Before extending replay again, measure the full sequence of unsupported operations in each procedure.

Use the same unchanged packs, core, ordering and comparator as the nested experiment.
The full column uses the full check paired with the prototype. All columns show median check_ns in milliseconds.
The last column counts paired wins over that full check, not comparisons between column medians.

| Root | Full | Current replay | Prototype | Prototype wins |
|---|---:|---:|---:|---:|
| src/driver | 166.302 | 166.241 | 167.205 | 2/6 |
| tools/formulatool/src | 59.722 | 59.977 | 59.995 | 0/6 |
| tools/module_run/main.fm | 14.727 | 15.012 | 14.805 | 1/6 |
| examples/term_demo | 12.447 | 12.644 | 12.536 | 2/6 |
| examples/inspector | 510.479 | 519.343 | 511.177 | 3/6 |

The prototype won 8 of 30 real comparisons. Both binaries replayed one loop in the compiler and zero in the other roots.
The new fixture replayed 11 loops instead of 5, 41 locals instead of 28, 17 branches instead of 14 and 26 writes instead of 16.
It won 12 of 24 pairs against current replay. The median paired cost increased by 1.67 microseconds.
All 108 differential checks matched diagnostics, bindings, scope targets and ELF bytes.
The fixture compared 713 references and 19,272 ELF bytes. Both debug and release packs produced programs that exited with 54.

Keep byte_count, byte_offset and byte_groups in tests/structured_semantics.fm.
Three bytes give 9 after three continue paths. Starting at the end returns 0. Starting at zero returns 1 inside the inner loop.
Lengths 3, 3 and 2 give 12 through the inner break. The assignment total = 95 must warn.
Ignoring jumps in the experimental byte loops changed diagnostics. Omitting the len symbol broke code generation.
Both mutations failed in debug and release. Remove the prototype and retain the tests.

<details>
<summary>All candidate visits by procedure and displayed signature</summary>

Counts follow the root order above. An empty result list denotes no result.

| Visits | Per root | Procedure | Parameters -> results | File |
|---:|---|---|---|---|
| 32 | 16 / 16 / 0 / 0 / 0 | `scan_tokens` | `string,int,int,[]Token->Token_List,bool` | `library/lang/lexer/lexer.fm` |
| 15 | 3 / 3 / 3 / 3 / 3 | `rune_count_bytes` | `[]u8->int` | `library/text/utf8/utf8.fm` |
| 11 | 11 / 0 / 0 / 0 / 0 | `lower_prescan_visit` | `^Lowerer,u32,bool,bool->` | `src/ir/lower.fm` |
| 8 | 4 / 4 / 0 / 0 / 0 | `deflate_rle_code_lengths` | `[]u8,[]u8,[]u8->int` | `library/compress/deflate/deflate.fm` |
| 8 | 4 / 4 / 0 / 0 / 0 | `compress_into` | `[]u8,[]u8,Options,Allocator,Source_Place->int,Error` | `library/compress/deflate/deflate.fm` |
| 6 | 6 / 0 / 0 / 0 / 0 | `find_top_level_chunks` | `string,int,[]int->int` | `library/lang/lexer/lexer.fm` |
| 6 | 2 / 2 / 0 / 0 / 2 | `validate_prefix_scalar` | `[]u8,int->int` | `library/text/utf8/utf8.fm` |
| 6 | 3 / 3 / 0 / 0 / 0 | `scanner_skip_whitespace` | `^Scanner->bool` | `library/encoding/json/json.fm` |
| 4 | 4 / 0 / 0 / 0 / 0 | `check_statement_switch` | `^Body_Checker,u32->` | `src/checker/stmt.fm` |
| 4 | 2 / 2 / 0 / 0 / 0 | `os_path_normalize_alloc` | `string,Allocator,Source_Place->string,Error` | `library/os/dir.fm` |
| 4 | 2 / 2 / 0 / 0 / 0 | `pdq_partition_left$std:os.File_Info$proc(std:os.file_info_name_less)` | `[]File_Info,proc(...)->int` | `library/sort/sort.fm` |
| 4 | 2 / 2 / 0 / 0 / 0 | `pdq_partition_right$std:os.File_Info$proc(std:os.file_info_name_less)` | `[]File_Info,proc(...)->int,bool` | `library/sort/sort.fm` |
| 4 | 2 / 2 / 0 / 0 / 0 | `platform_read_directory` | `string,Allocator,Source_Place->[]File_Info,Error` | `library/os/dir_linux.fm` |
| 4 | 1 / 1 / 1 / 0 / 1 | `index_string` | `string,string->int` | `library/strings/strings.fm` |
| 4 | 4 / 0 / 0 / 0 / 0 | `format_source` | `^Arena,string,Fmt_Style->string,Fmt_Status` | `src/commands/fmt.fm` |
| 4 | 2 / 2 / 0 / 0 / 0 | `parse_param_list` | `^Parser,Token_Kind,^bool->u32` | `library/lang/parser/parser.fm` |
| 4 | 2 / 2 / 0 / 0 / 0 | `parse_bit_field_fields` | `^Parser,^bool->u32` | `library/lang/parser/parser.fm` |
| 4 | 1 / 1 / 1 / 0 / 1 | `decimal_right_shift` | `^Decimal,int->` | `library/text/strconv/strconv_decimal.fm` |
| 4 | 1 / 1 / 1 / 0 / 1 | `decimal_left_shift` | `^Decimal,int->` | `library/text/strconv/strconv_decimal.fm` |
| 4 | 2 / 2 / 0 / 0 / 0 | `normalize` | `string,Allocator,Source_Place->string` | `library/path/path.fm` |
| 4 | 2 / 2 / 0 / 0 / 0 | `encode_into` | `[^]u16,string->int` | `library/text/utf16/utf16.fm` |
| 4 | 1 / 1 / 1 / 0 / 1 | `format_template_to_writer` | `Writer,string,[]any->int,Error` | `library/format/format.fm` |
| 4 | 4 / 0 / 0 / 0 / 0 | `parse_resolv_conf_nameservers` | `string,[][4]u8->int` | `library/net/http/client.fm` |
| 4 | 2 / 2 / 0 / 0 / 0 | `ppmd_encode_symbol` | `^Ppmd_Range_Encoder,^Ppmd_Model,int->i32,i32` | `library/compress/ppmd/ppmd.fm` |
| 3 | 3 / 0 / 0 / 0 / 0 | `check_pattern_switch` | `^Body_Checker,u32,Type_Id,Type_Id->Type_Id` | `src/checker/pattern.fm` |
| 3 | 3 / 0 / 0 / 0 / 0 | `win_parse_command_line` | `^Arena,string,int->[]string` | `src/commands/system.fm` |
| 3 | 3 / 0 / 0 / 0 / 0 | `scan_chunk_balance` | `string,int,int->Chunk_Scan_Summary` | `library/lang/lexer/lexer.fm` |
| 3 | 3 / 0 / 0 / 0 / 0 | `ra_split_try` | `^Ra_Split,u32,u32,u32->bool` | `src/backend/register_allocate.fm` |
| 3 | 3 / 0 / 0 / 0 / 0 | `scan_file_collections` | `string,^[]string,^int,^[]string,^int,Allocator->bool` | `library/vendor/commands.fm` |
| 3 | 3 / 0 / 0 / 0 / 0 | `valid_chunk_extensions` | `[]u8->bool` | `library/net/http/http.fm` |
| 3 | 3 / 0 / 0 / 0 / 0 | `ppmd_decode_symbol` | `^Ppmd_Range_Decoder,^Ppmd_Model->int,i32,i32,bool` | `library/compress/ppmd/ppmd.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_left$std:devenv/edits.Text_Edit$h751ae4b365cf312c` | `[]Text_Edit,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_right$std:devenv/edits.Text_Edit$h751ae4b365cf312c` | `[]Text_Edit,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `register_modules` | `^Program->` | `src/checker/registration.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_left$../checker.Semantic_Entry$proc(../checker/semantic_queries.fm.semantic_entry_less)` | `[]Semantic_Entry,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_right$../checker.Semantic_Entry$proc(../checker/semantic_queries.fm.semantic_entry_less)` | `[]Semantic_Entry,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `switch_expr_check` | `^Body_Checker,u32,Type_Id->Type_Id` | `src/checker/stmt.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_left$../structured.Expression$proc(../checker.syntax_expression_less)` | `[]Expression,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_right$../structured.Expression$proc(../checker.syntax_expression_less)` | `[]Expression,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_left$../checker.Targeted_Edit$h0e3b190ef724d3b4` | `[]Targeted_Edit,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_right$../checker.Targeted_Edit$h0e3b190ef724d3b4` | `[]Targeted_Edit,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `make_directory_all` | `string,bit_set[Permission]->Error` | `library/os/dir.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `linux_remove_all_directory` | `string,int->Error` | `library/os/file_linux.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_left$ptr_../commands.Inspection_Row$he1d5e9630cf8446c` | `[]^Inspection_Row,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_right$ptr_../commands.Inspection_Row$he1d5e9630cf8446c` | `[]^Inspection_Row,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_left$../commands.Inspection_Reference$he05add04e010305c` | `[]Inspection_Reference,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_right$../commands.Inspection_Reference$he05add04e010305c` | `[]Inspection_Reference,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `lpf_encode_signature` | `^Lpf_Server,^Document,[]u8,[]u8->[]u8,bool` | `src/commands/lpf.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_left$../commands/test_runner.fm.Test_Dispatch$proc(../commands/test_runner.fm.test_dispatch_less)` | `[]Test_Dispatch,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_right$../commands/test_runner.fm.Test_Dispatch$proc(../commands/test_runner.fm.test_dispatch_less)` | `[]Test_Dispatch,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `cfg_intersect` | `^Ir_Cfg,Block_Id,Block_Id->Block_Id` | `src/ir/cfg.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `parse_attributes_into` | `^Parser,^u64,^u32,^u32,^Attribute_Tokens,^u32,^u32,^u32->` | `library/lang/parser/parser.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `parse_statement_body` | `^Parser->u32` | `library/lang/parser/parser.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `build_line_offsets` | `string,Allocator,Source_Place->[]u32` | `library/lang/lexer/lexer.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `find_next_safe_boundary` | `string,int,int,int,int,int->int` | `library/lang/lexer/lexer.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_left$../backend.Dispatch_Priority$proc(../backend.ra_allocate_dispatch$literal8106)` | `[]Dispatch_Priority,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_right$../backend.Dispatch_Priority$proc(../backend.ra_allocate_dispatch$literal8106)` | `[]Dispatch_Priority,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `write_const_expr_into` | `^Codegen,[]u8,^Data_Reloc_List,File_Id,Type_Id,u32,u32->` | `src/backend/state.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_left$std:storage/pack.Index_Entry$proc(std:storage/pack.index_entry_less)` | `[]Index_Entry,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_right$std:storage/pack.Index_Entry$proc(std:storage/pack.index_entry_less)` | `[]Index_Entry,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_left$std:storage/pack.Entry$proc(std:storage/pack.physical_entry_less)` | `[]Entry,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_right$std:storage/pack.Entry$proc(std:storage/pack.physical_entry_less)` | `[]Entry,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `decode_count` | `[]u16->int` | `library/text/utf16/utf16.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `decode_into` | `[^]u8,[]u16,Unpaired->int` | `library/text/utf16/utf16.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_left$../buildcache.Procedure_Record$proc(../buildcache/procedures.fm.procedure_record_less)` | `[]Procedure_Record,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `pdq_partition_right$../buildcache.Procedure_Record$proc(../buildcache/procedures.fm.procedure_record_less)` | `[]Procedure_Record,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `escape_into` | `^Builder,string,Source_Place->Marshal_Error` | `library/encoding/json/json.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `dce_visit_stmt` | `^Dce_Walk,u32->` | `src/codegen/reachability.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `emit_asm_procedure` | `^Codegen,u32->` | `src/backend/amd64/asm_procedure.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `wasm_cfg_intersect` | `[]u32,[]u32,u32,u32->u32` | `src/backend/wasm/structure.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `adler32_bytes` | `[]u8,u32->u32` | `library/hash/hash.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `reduce_expressions` | `^Reduction,int->bool` | `library/lang/reduce/reduce.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `parser_skip_ws` | `^Parser->` | `library/encoding/lex/lex.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `deflate_decode_huffman_block` | `^Deflate_Bit_Reader,[]u8,^int,^Deflate_Huffman_Table,^Deflate_Huffman_Table->Error` | `library/compress/deflate/deflate.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `bzip2_build_code_lengths` | `[]u8,[]u32,int,int->` | `library/compress/bzip2/bzip2.fm` |
| 2 | 1 / 1 / 0 / 0 / 0 | `bzip2_encode_block` | `^Bzip2_Bit_Writer,[]u8,Allocator,Source_Place->u32,Error` | `library/compress/bzip2/bzip2.fm` |
| 2 | 2 / 0 / 0 / 0 / 0 | `server_handle_client_hello` | `^Server_State,[]u8,[]u8->[]u8,Tls_Error` | `library/net/tls/tls.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$./commands.Procedure_Source$h51c566f390498502` | `[]Procedure_Source,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$./commands.Procedure_Source$h51c566f390498502` | `[]Procedure_Source,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$./commands/glibc_exports_cmd.fm.Glibc_Export$h853d28bd34822e6c` | `[]Glibc_Export,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$./commands/glibc_exports_cmd.fm.Glibc_Export$h853d28bd34822e6c` | `[]Glibc_Export,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$string$proc(./commands.ir_dump_test$literal1584)` | `[]string,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$string$proc(./commands.ir_dump_test$literal1584)` | `[]string,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$string$proc(./commands.ir_dump_test$literal1959)` | `[]string,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$string$proc(./commands.ir_dump_test$literal1959)` | `[]string,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$string$proc(./commands.ir_dump_test$literal2528)` | `[]string,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$string$proc(./commands.ir_dump_test$literal2528)` | `[]string,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$ptr_./commands/linux_syscalls_cmd.fm.Syscall_Table$h9ab85239e7e60cb0` | `[]^Syscall_Table,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$ptr_./commands/linux_syscalls_cmd.fm.Syscall_Table$h9ab85239e7e60cb0` | `[]^Syscall_Table,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `lex_record` | `^Lex_Cursor,^Modus_Module->bool` | `tools/formulatool/src/commands/modus_modules_cmd.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$./commands.Modus_Module$proc(./commands/modus_modules_cmd.fm.modus_modules_select$literal11223)` | `[]Modus_Module,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$./commands.Modus_Module$proc(./commands/modus_modules_cmd.fm.modus_modules_select$literal11223)` | `[]Modus_Module,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$./commands.Site_Module_Info$h496f0b90bc12d9da` | `[]Site_Module_Info,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$./commands.Site_Module_Info$h496f0b90bc12d9da` | `[]Site_Module_Info,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `append_formula_gap_html` | `^Builder,string->bool` | `tools/formulatool/src/commands/site_highlight.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$./commands/windows_exports_cmd.fm.Windows_Reference$h3db16bce8c5b058e` | `[]Windows_Reference,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$./commands/windows_exports_cmd.fm.Windows_Reference$h3db16bce8c5b058e` | `[]Windows_Reference,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `migrate_strip_code_line` | `^Growing_Arena,string,int->string,int,bool` | `tools/formulatool/src/migrate/migrate.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `migrate_scan_struct_rules` | `^Growing_Arena,string,[]string,[]string,Migrate_Options,^Array$./migrate.Migrate_Finding->bool` | `tools/formulatool/src/migrate/migrate.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$./migrate.Migrate_Finding$h72d5643dd67caaa4` | `[]Migrate_Finding,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$./migrate.Migrate_Finding$h72d5643dd67caaa4` | `[]Migrate_Finding,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `range_has_comment` | `string,int,int->bool` | `tools/formulatool/src/modernize/ast_helpers.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$./modernize.Modernize_Finding$hcf6611c2b187d514` | `[]Modernize_Finding,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$./modernize.Modernize_Finding$hcf6611c2b187d514` | `[]Modernize_Finding,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_left$./modernize.Text_Edit$h0722a803b2482646` | `[]Text_Edit,proc(...)->int` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `pdq_partition_right$./modernize.Text_Edit$h0722a803b2482646` | `[]Text_Edit,proc(...)->int,bool` | `library/sort/sort.fm` |
| 2 | 0 / 2 / 0 / 0 / 0 | `scan_block_defer_on_error` | `^Scan_Context,u32->` | `tools/formulatool/src/modernize/rules.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `parse_arguments$../commands.Global_Options$../commands.Commands` | `^Global_Options,^Commands,[]string,Allocator,Source_Place->Result` | `library/command_line/command_line.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `closure_count_exits` | `^Body_Checker,u32,u32->u32` | `src/checker/closure_branches.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `module_sym_hash_rehash` | `^Program,^Module_Info,u32->` | `src/checker/decls.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `validate_asm_proc` | `^Program,u32->` | `src/checker/decls.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `register_decl_list` | `^Program,Module_Id,File_Id,u32,[][]Prepared_Procedure,^Module_Registration->` | `src/checker/decls.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `sys_list_fm_files` | `^Arena,string->[]string,bool` | `src/checker/host_fs.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `sys_list_dir_entries` | `^Arena,string->[]Dir_Entry,bool` | `src/checker/host_fs.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `switch_needs_pattern_engine` | `^Body_Checker,u32,Type_Id->bool` | `src/checker/pattern.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `stmt_can_fallthrough` | `^Program,File_Id,u32,bool->bool` | `src/checker/stmt.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `stmt_or_block_diverges` | `^Program,File_Id,u32,int,int,u32,[]string->bool` | `src/checker/stmt.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `body_lookup_local_in_scope` | `^Body_Checker,Scope_Id,string,bool->int,bool` | `src/checker/stmt.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `syntax_splice_gap` | `string,u32,u32,u32->bool` | `src/checker/syntax_splice_tokens.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `workspace_has_attribute` | `^Program,u32,string->bool` | `src/checker/workspace.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `plan_action_documents` | `^Program,[]Targeted_Edit,Allocator,Allocator,bool,bool->[]Document_Plan,bool` | `src/checker/workspace_actions.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `detect_module_name` | `string->string` | `src/commands/build.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `command_build_or_check` | `^Arena,^Build_Plan,^Compile_Settings,Streams,^Build_Observation->int` | `src/commands/build.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `write_decl_attributes_json` | `^Json_Writer,string,u32->` | `src/commands/docs.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `write_decl_where_json` | `^Json_Writer,string->` | `src/commands/docs.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `write_decl_refs_json` | `^Json_Writer,^Program,Symbol_Info,string->` | `src/commands/docs.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `fmt_find_protection` | `string,[]Token,Allocator->[]Fmt_Protected_Range,Fmt_Status` | `src/commands/fmt_directives.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `fmt_group_boundary` | `string,u32,u32->int` | `src/commands/fmt_groups.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `emit_comment_spans` | `^Json_Writer,[]u8,^u32,u32->` | `src/commands/tokens.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `upgrade_parse_trusted_comment` | `string->Trusted_Meta,bool` | `src/commands/upgrade.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `upgrade_sanitize_entry_path` | `string,string->string,bool,bool` | `src/commands/upgrade.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `json_colors` | `^Display,string,^Builder->` | `src/sinks/json.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `american_flag_pass$u64` | `[]u64,u32->` | `library/sort/radix.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `american_flag_pass$u32` | `[]u32,u32->` | `library/sort/radix.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `american_flag_pass$i32` | `[]i32,u32->` | `library/sort/radix.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `american_flag_pass$i64` | `[]i64,u32->` | `library/sort/radix.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `american_flag_pass$f32` | `[]f32,u32->` | `library/sort/radix.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `american_flag_pass$f64` | `[]f64,u32->` | `library/sort/radix.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `valid_gap` | `string,bool->bool` | `src/structured/trivia.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `writer_emit_escaped_string` | `^Writer,string->Marshal_Error` | `library/encoding/json/json.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `relocations_size` | `[]int->int` | `library/binary/pe/pe.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `relocations_write` | `[]u8,[]int->` | `library/binary/pe/pe.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `read_comments` | `^Expectations,string,string,bool,Allocator,Source_Place->` | `library/testing/annotations/annotations.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `resolve_host` | `string,i32->Ip_Address,Client_Error` | `library/net/http/client.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `resolve_host_os` | `string->Ip_Address,bool` | `library/net/http/resolve_linux.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `parse_semver_tag` | `string->u64,u64,u64,bool` | `library/net/git/git.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `bzip2_decode_block` | `^Bzip2_Bit_Reader,^Byte_Writer,int,int,Allocator,Source_Place->u32,Error` | `library/compress/bzip2/bzip2.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `parse_ip6` | `string->[16]u8,Net_Error` | `library/net/address/address.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `x509_parse_subject_cn` | `[]u8->string` | `library/net/tls/x509.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `x509_parse_extensions` | `^X509_Certificate,[]u8->` | `library/net/tls/x509.fm` |
| 1 | 1 / 0 / 0 / 0 / 0 | `problem` | `string->Tag_Problem` | `library/binary/modus/text.fm` |
| 1 | 0 / 1 / 0 / 0 / 0 | `parse_arguments$formulatool.Global_Options$formulatool.Commands` | `^Global_Options,^Commands,[]string,Allocator,Source_Place->Result` | `library/command_line/command_line.fm` |
| 1 | 0 / 1 / 0 / 0 / 0 | `statement_diverges` | `^Ast,u32,int,int->bool` | `tools/formulatool/src/modernize/ast_helpers.fm` |
| 1 | 0 / 1 / 0 / 0 / 0 | `scan_statement_list` | `^Scan_Context,u32,bool->` | `tools/formulatool/src/modernize/rules.fm` |
| 1 | 0 / 1 / 0 / 0 / 0 | `extract_fenced_blocks` | `string,string,Allocator,Source_Place->[]Fenced_Block,Allocator_Error` | `library/devenv/project/project.fm` |
| 1 | 0 / 1 / 0 / 0 / 0 | `lzma1_encode_window` | `^Byte_Writer,^Lzma_Model,[]u8,int,int,u32,bool,Allocator,Source_Place->Error` | `library/compress/lzma/lzma.fm` |
| 1 | 0 / 0 / 1 / 0 / 0 | `parse_arguments$module_run.Global_Options$module_run.Commands` | `^Global_Options,^Commands,[]string,Allocator,Source_Place->Result` | `library/command_line/command_line.fm` |
| 1 | 0 / 0 / 0 / 0 / 1 | `editor_pointer` | `^Text_Field,int,int,bool,bool->` | `library/ui/editor.fm` |
| 1 | 0 / 0 / 0 / 0 / 1 | `key_token` | `^Keymap_Reader->string` | `library/windowing/wayland/keymap_linux.fm` |

</details>

### Indexed loop replay experiment

At bd44e81e the 381 candidate visits came from 202 bodies across the five packs.
Measure each file and procedure symbol once per pack on the initial tracked check.
Start at the outer block. Use the block node count bounded by the actual file size for generated specializations.
Follow parser.node_child_mask and next from the root, visiting each node once. All child edges resolved.
All 381 candidate nodes were reachable. A span filter misses identifiers with no span.
A linear scan alone includes 3,283 extra Stmt_Expr refusals from parser scratch nodes.

Run trace_expression independently on each expression, even after the first rejection.
Probe each non-block statement with an empty Semantic_Trace, depth zero and in_loop true to allow jumps.
Count only the syntax pass. A successful probe still needs the ordinary checks on types, bindings, nesting and dependencies.
Overlapping refusals count separately. For example, an indexed operand can also reject its comparison and its enclosing loop.
See the [complete refusal counts by procedure](loop_refusals.md) for all 65 combinations of node kind and operator.

| Root | Bodies | Reachable nodes | Failed probes |
|---|---:|---:|---:|
| src/driver | 121 | 60924 | 27062 |
| tools/formulatool/src | 66 | 23370 | 9312 |
| tools/module_run/main.fm | 6 | 2302 | 939 |
| examples/term_demo | 1 | 169 | 48 |
| examples/inspector | 8 | 2111 | 726 |
| Total | 202 | 88876 | 38087 |

The smallest set belonged to wasm_cfg_intersect in src/backend/wasm/structure.fm.
Its 13 failures comprise six indexed reads, two comparisons, two assignments and three loops.
The two inner loops advance different block numbers through the same parent slice.
The order slice selects which block to advance. Neither slice receives a write.

Test two plain []u32 parameters, two u32 parameters and a u32 result. Exclude typed indices and structure-of-arrays slices.
Allow one directly nested loop. Record only reads whose base and index are identifiers. Retain local slots and resolve them in the current body.
Keep assignment targets local. Require the complete body and reject external dependencies.
The first variant resolved every operation. The second compared the signature once and restored slice types from current locals.
The third stored both slots on each Index and restored both reads, including warning analysis, in one operation.
This removed twelve Read operations. Never retain a numeric user type from the earlier program.

A separate probe at the full-body counter printed **complete 42 Stmt_Return** and then **complete 30 Stmt_Return** for the compact version.
The compiler pack went from 30 to 31 complete bodies, one to four loops, seven to nine locals and two to four writes.
All 90,742 references and 11,710,824 ELF bytes matched the full check. The other four projects gained no loops.

Time the body dispatch in body_checking.fm between flow_begin and the polymorphic-call check with intrinsics.read_cycle_counter.
Run without the printing probe. Alternate full and incremental order on core 6. Interleave the first two binaries in AB, BA, BA, AB order.
The last column counts wins over the full check in the same process. Report medians in counter units.

| Variant | Initial capture | Full | Replay | Paired replay minus full | Wins |
|---|---:|---:|---:|---:|---:|
| Resolve each operation | 23729 | 8618.5 | 14391 | +5692 | 1/16 |
| Compare signature once | 23579 | 8637.5 | 8712.5 | +145.5 | 7/16 |
| Combine indexed reads | 18882 | 8489 | 8403 | -35.5 | 13/24 |

For whole checks remove both probes. Use six pairs per project, with the same pack for parent and child.
Alternate control and compact binaries as above. Report median check_ns in milliseconds before index construction.
Compare compact replay to its own full check for each win.

| Root | Control replay | Full | Compact replay | Wins |
|---|---:|---:|---:|---:|
| src/driver | 166.548 | 165.302 | 166.339 | 2/6 |
| tools/formulatool/src | 59.847 | 59.486 | 60.101 | 1/6 |
| tools/module_run/main.fm | 14.931 | 14.925 | 15.029 | 0/6 |
| examples/term_demo | 12.685 | 12.570 | 12.692 | 1/6 |
| examples/inspector | 530.891 | 521.295 | 522.370 | 1/6 |

All 56 isolated and 60 whole-check comparisons matched diagnostics, bindings, scopes and executable bytes.
The compact variant won 5 of 30 whole checks. The isolated difference does not establish a reliable gain.
Remove the prototype. Keep the meet regression in tests/structured_semantics.fm.
Check both traversal directions and equal inputs. Substituting the parent slice for the order slice changed ELF bytes in debug and release.
The fixture matched 716 references and 19,312 debug or 23,408 release ELF bytes. Both executables returned 54.
With the ordinary checker, the unchanged four-parameter body adds one cached signature refusal. Editing its file clears that refusal.

### Repeated loop signature checks

The loop signature gate runs before scanning the body. Reaching it used to require another walk from the first statement
through the declarations and conditions before the loop. The child now checks the signature directly on a matching block.
The hint cannot authorize replay. It can only skip the search for a trace and go to check_stmt.
Record the requirement only where the normal prefix policy already declines capture. A useful independent prefix still wins.
Keep callee failures separate. Never infer a loop requirement from an unresolved callee.

The key uses 0x8000 only if the canonical file has at most 32,768 nodes. Its largest valid node index is then at most 32,767.
First compare the original key directly. On a miss, check the file size and compare the tagged key.
Both paths require semantic_query_allowed before advancing the cursor. Copy the encoded key into a new child link on refusal.
The parent remains immutable. The record still uses four bytes. A separate counter adds eight bytes to the tracked index.
An earlier experiment capped all block numbers at 32,767. It lost 32 existing shortcuts on the compiler sequence.

In tests/structured_semantics.fm, loop_digits first takes int. REBIND changes Count to u64 in the sibling.
The first u64 child rejects the saved trace. The second skips the scan. Editing the same file at equal node count resets the hint.
A second child of the unchanged parent still skips the scan. Switching back to int must capture the trace immediately.
The next int child restores all five loops. Treating the hint as unconditional left only four hits in both debug and release.

For the size check, prepend a padding array of N u8 literals to the fixture after the module line.
Freeze with REBIND=true and compare the same pack twice. For N of 31,000, 33,000 and 66,000,
the original skip counts were 18, 18 and 15. The new totals were 20, 19 and 16, including 2, 1 and 1 loop hints.
The large main file fell back to ordinary scanning while the other files kept their hints.
All six comparisons matched 683 references and 18,696 executable bytes.

#### Cost of a repeated refusal

Compare 18fa3d3a and the new checker on the five frozen roots from the preceding section.
Build release comparators without a build cache. Pin one thread to core 6. Pass each path and digest twice.
Alternate AB, BA, BA, AB twice and alternate clean-first with reuse-first. Measure only the tracked child.
In check_single_proc_body, read the counter before dispatch, after semantic_body returns and after ordinary check_stmt.
Emit the sample after the last read. Match by round, project, file slot, block node, procedure name and ordinary path.
Require the new checker to use a loop hint for every repeated refusal. The rows count repeated visits across eight rounds.

| Root | Pairs | Decision before | Decision after | Paired total delta | Faster including check_stmt |
|---|---:|---:|---:|---:|---:|
| src/driver | 320 | 1,254 | 299 | -759.5 | 241 |
| tools/formulatool/src | 224 | 1,201 | 286 | -995.5 | 188 |
| tools/module_run/main.fm | 56 | 1,014 | 264 | -739.5 | 42 |
| examples/term_demo | 48 | 856.5 | 243 | -578.5 | 34 |
| examples/inspector | 56 | 1,142 | 304.5 | -426 | 40 |
| All | 704 | 1,155 | 290 | -781.5 | 545 |

Values are median counter ticks. The decision alone won all 704 pairs. The median paired decision delta was -848.5 ticks.
For tar_decimal_u64_length, the decision fell from 1,551.5 to 347 ticks. The total fell from 5,898 to 4,553 ticks.
All eight pairs favored the shortcut. Each version still checked the body ordinarily.

#### Full sequences without probes

Repeat the two edit sequences for eight rounds. All 48 compiler and 80 fixture comparisons matched diagnostics, references,
scope targets and executable bytes. Reuse stayed at 29/28/29 compiler bodies and 25/24/24/22/24 fixture bodies.
The compiler skipped 39 additional scans per revision: 3,626/3,562/3,626 total. The fixture skipped 1/1/1/1/2 additional scans.
Loop hits stayed at 1/1/1 and 5/5/5/4/4 respectively. Use three separate clean-first runs for user instruction medians.

| Median or count | Compiler before | Compiler after | Fixture before | Fixture after |
|---|---:|---:|---:|---:|
| Clean check | 163.580 ms | 163.214 ms | 1.647 ms | 1.643 ms |
| Incremental check | 164.140 ms | 163.811 ms | 1.658 ms | 1.642 ms |
| Paired check overhead | 0.353 ms | 0.570 ms | -0.002 ms | 0.012 ms |
| Paired check and index overhead | 0.420 ms | 0.599 ms | -0.002 ms | -0.015 ms |
| Slower than clean | 15/24 | 17/24 | 20/40 | 21/40 |
| Extra child bytes through indexing | 46,888 | 46,896 | 3,520 | 3,528 |
| User instructions per sequence | 75,242,843,293 | 75,243,047,702 | 1,432,809,042 | 1,432,827,540 |

The isolated decision is cheaper. Both incremental medians fell, but paired check overhead and sequence instruction counts rose.
These results do not establish an overall speedup.

### Indirect assignment experiment

Separate a write through a pointer from rebinding the pointer. The target expression reads a local pointer.
Its pointee can coincide with another parameter's pointee at runtime. Never retain an address or infer non-aliasing from different symbols.
Check both alias arrangements against fresh diagnostics, bindings, scope targets and executable bytes.
Changing the pointed-to type or the source type must reject the entire sequence before the first binding is restored.
Keep the prototype outside the production checker until the measured shapes justify integration.

#### Real programs

Use the five unchanged packs from the loop census. Count visits on the initial tracked check only.
In check_statement_assignment, count the single-target path immediately after check_assignment_target.
This excludes multiple targets and special cases that return earlier. Shared library code can contribute to several roots.
Classify by the outer target expression. A field with a pointer base is a subset of selectors.
An index can designate an array, a slice or another indexable value. Do not count it as an explicit dereference.

| Root | Visits | Explicit dereference | Of which compound | Selectors | Of which pointer base | Index |
|---|---:|---:|---:|---:|---:|---:|
| src/driver | 32,150 | 702 | 372 | 9,227 | 5,545 | 5,845 |
| tools/formulatool/src | 9,365 | 248 | 166 | 2,262 | 1,120 | 1,232 |
| tools/module_run/main.fm | 1,505 | 23 | 6 | 268 | 162 | 140 |
| examples/term_demo | 679 | 26 | 4 | 137 | 103 | 84 |
| examples/inspector | 2,093 | 50 | 3 | 823 | 578 | 240 |
| Total | 45,792 | 1,049 | 551 | 12,717 | 7,508 | 7,541 |

Of the 498 simple explicit assignments, 456 dereferenced an identifier. Of those, 211 named a local pointer to a primitive.
Requiring an identifier or integer literal on the right left 69 visits: 57 in the compiler, nine in formulatool and three in inspector.
On the initial check, mark entry into semantic_call_block, completion of counting and entry into typed capture.
Six visits never entered the block path. Six stopped before counting completed. The prefix policy rejected the other 57.
None reached typed capture. Comparing each pack with itself confirmed zero replayed stores in all five programs.

#### What the temporary checker restored

Use 45adb878 and the extended fixture in tests/structured_semantics.fm. Enable the prototype before checking the base.
Admit a first Stmt_Assign with an Expr_Deref target in semantic_body. For a single unflagged assignment with the plain
assignment operator, record the pointer identifier read, the dereference, the source operand and the store in order.
Allow the same dereference on a return. Keep calls, compound stores, field targets and indexed targets outside this extension.

Force full resolution for a trace with a dereference. The primitive signature shortcut cannot validate pointer attributes.
Resolve the identifier in the current frame. Require a single nonvolatile pointer with the recorded primitive element type.
Require the source operand type to equal the dereference type. Restore the dereference type and the ordinary identifier use.
Do not call flow_write on the pointer binding for a store. The assignment changes the pointed-to value.
Do not evaluate the store in the checker. The executable performs the writes in source order.

- store_value takes ^Count and Store_Value. REBIND changes both from int to u64 in the sibling file.
  BAD_STORE changes only Store_Value to bool. Require the same error at target^ = value on both paths.
- store_alias copies left into destination. Its only use of destination is the store through that local.
  After writing 3 through destination and 7 through right, distinct targets contain 3 and 7. Reading left returns 3.
  With the same address for both arguments, the second store wins and the read returns 7.
- store_warning overwrites both `pending := value` and `pending = 93` before reading the replacement through `pending`.
  Require A0002 on the first write only, as in [the full check](../features/diagnostics.md).
  Suppressing identifier uses in store_alias introduced a false A0001 on destination := left. The first comparison failed.
- store_branch writes the argument on one arm and 11 on the other. Execute both paths. Count both static stores during checking.

Freeze the six revisions with the pointer protocol. Require 6/6/6/5/6 restored stores across the five children.
Only store_value misses on REBIND. Each child matched 694 references, scope targets, diagnostics and 18,888 executable bytes.
With warnings enabled, both checks produced 592 bytes of diagnostics. With analysis disabled they produced zero.
Building and running the six packs returned 53, 53, 49, 53, 53 and 57. The fixture reserves exits 5 through 9 for failed store checks.

#### Cost before integration

Build one release comparator without the build cache. Pin one thread to core 6. Select ordinary tracking or the prototype
before base capture. Alternate AB, BA, BA, AB for 32 rounds. Alternate clean-first and reuse-first.
Time dispatch through completion with two counter reads in check_single_proc_body. Match by procedure, child and round.
Keep the clean check without tracking as a separate reference. Delta is the median paired prototype cost minus tracked ordinary cost.
Each warning mode passed 320 differential comparisons. The numbers below are median counter ticks.

| Warnings | Body | Clean | Tracked ordinary | Prototype | Delta | Faster |
|---|---|---:|---:|---:|---:|---:|
| On | store_value, stable | 1,655 | 3,116 | 1,744 | -1,385 | 128/128 |
| On | store_value, type change | 1,693 | 3,150 | 6,173 | 2,996.5 | 0/32 |
| On | store_alias | 2,551 | 2,928 | 2,361 | -590.5 | 150/160 |
| On | store_warning | 3,479 | 4,414 | 2,609 | -1,735.5 | 160/160 |
| On | store_branch | 2,187 | 2,416 | 2,274 | -156 | 126/160 |
| Off | store_value, stable | 1,485 | 2,687 | 1,567 | -1,222.5 | 125/128 |
| Off | store_value, type change | 1,550 | 2,838.5 | 5,740.5 | 2,887 | 0/32 |
| Off | store_alias | 2,475 | 2,802 | 1,989 | -830 | 155/160 |
| Off | store_warning | 2,718 | 3,565 | 1,620 | -1,918.5 | 160/160 |
| Off | store_branch | 2,054 | 2,386 | 1,829 | -541 | 159/160 |

Remove the body timers. Repeat 32 rounds with warnings and the store count assertion. All 320 comparisons passed.
Base capture added 3,552 arena bytes. Each child added a median of 768 bytes over ordinary tracking.
The paired median child cost rose by 83.5 ns. The prototype won 80/160 pairs.
Sum the base and five tracked checks within each round. The paired median rose by 14,894 ns with 15/32 wins.
Through indexing, the paired median rose by 6,889.5 ns with 14/32 wins.
The individual hits do not justify adding this path to the checker. Keep the fixture and remove the temporary operations.
Investigate the enclosing statements and pointer-based selectors before increasing the number of replay operations.

### Pointer field validation

Resolve each selector against the current parameter and record layout before publishing any binding.
Two parameter slots can refer to the same object. Preserve both writes in source order and read the first field after both writes.
Moving the field must use its new offset. Removing it or changing its type must produce the ordinary diagnostic.
Keep this extension experimental until real procedures benefit.

#### Capture barriers

Start from 0228428f and the five packs used for the indirect assignment census. Count visits on the first tracked check.
Filter pointer-based selectors successively by plain assignment, identifier bound to a parameter, primitive field and simple source.
Simple sources are identifiers, integer literals and Boolean literals. The last column counts static stores restored on an identical child.
That column measures the prototype independently of the census. The two counts can include shared library procedures in several roots.

| Root | Pointer base | Plain | Parameter | Primitive | Simple | Restored |
|---|---:|---:|---:|---:|---:|---:|
| src/driver | 5,545 | 4,609 | 3,244 | 1,909 | 1,470 | 16 |
| tools/formulatool/src | 1,120 | 830 | 702 | 456 | 365 | 9 |
| tools/module_run/main.fm | 162 | 119 | 105 | 66 | 59 | 0 |
| examples/term_demo | 103 | 81 | 60 | 34 | 25 | 0 |
| examples/inspector | 578 | 523 | 432 | 323 | 199 | 4 |
| Total | 7,508 | 6,162 | 4,543 | 2,788 | 2,118 | 29 |

Record the first statement at dispatch. On entry into semantic_call_block mark the eligibility checks.
If trace_statement fails, record the top-level stop before discarding the partial count. Attribute a stop only to its owning procedure.
Check the file against syntax_file_count when the owner differs. Otherwise a generated procedure inherits an unrelated stop.
These counts describe the enclosing body. A rejected condition can contain a rejected statement in either arm.

| First barrier | All visits | Simple candidates |
|---|---:|---:|
| Outside the canonical file range | 1,434 | 565 |
| Block eligibility before counting | 1,084 | 197 |
| Local declaration | 2,171 | 496 |
| Conditional | 1,865 | 534 |
| Assignment at the target itself | 89 | 27 |
| Another assignment | 442 | 147 |
| Stmt_For | 176 | 81 |
| Expression statement | 94 | 29 |
| Other | 153 | 42 |

Of the 496 declaration stops, 172 initializers were selectors, 130 calls and 73 unary expressions.
Of the 534 conditional stops, 406 had binary conditions, 56 unary conditions and 51 selectors.
Only 27 simple candidates were themselves the first barrier. Supporting the store alone leaves most bodies unreachable.

#### Validation and alias tests

For the isolated measurement, time check_assignment_target. Immediately afterwards resolve the parameter slot in the current procedure.
Require a single nonvolatile pointer to a structure. Read the selector spelling again and look up the direct field.
Compare its primitive type and byte offset. Across 2,788 visits, median target checking took 379 counter ticks.
Validation took 139 ticks and won 2,783 pairs. The probe used a warm lookup after checking the target and preparing the expected offset.
It omits capture, source validation, binding publication and flow analysis. Do not extrapolate it to a complete check.

In the temporary release comparator, allow a selector assignment as the first statement and inside the existing trace grammar.
Record a member operation with the parameter slot, primitive field type and offset. Use the selector node to recover the name.
Record the source operand and a store. Accept the same member operation on return. Disable the primitive signature shortcut.
Resolve every selector and source before applying the trace. Require the store operand to match the field type.
Restore the current parameter symbol and pointer type, mark the parameter read, then restore the current field symbol and type.
Never infer address inequality from slot inequality. No runtime alias test is necessary because the checker preserves statement order.

In tests/structured_semantics.fm, write_fields stores 13 and 17 through distinct pointers. The first field must still contain 13.
Passing the same address twice with 14 must leave 17. Exits 10 and 11 distinguish these failures.
BAD_FIELD removes id. FIELD_TYPE changes it to u64. Compare both errors at first.id = value against a fresh check.
MOVE_FIELD inserts padding before id without changing other declarations. Require different executable bytes and agreement with a fresh check.
REBIND also moves id during the six-pack sequence. The prototype restored 2/2/2/0/2 stores. The executables returned 53/53/49/53/53/57.

#### Paired measurements

Pin a single release comparator to core 6. Switch the extension before base capture. Alternate AB, BA, BA, AB and clean-first or reuse-first.
For each real root, pass the same pack twice for 12 rounds. Time dispatch through completion of each tracked child procedure.
Match by root, file slot, block node and procedure name. Each row gives median counter ticks and paired wins.

| Root and procedure | Ordinary tracking | Prototype | Faster |
|---|---:|---:|---:|
| Compiler: ir_operand_buffer_end | 1,280 | 4,050 | 0/12 |
| Compiler: ra_split_constraints | 39,619.5 | 42,180.5 | 2/12 |
| Compiler: fail | 932 | 1,149.5 | 0/12 |
| Compiler: lzma_model_reset_state | 14,288 | 14,890.5 | 3/12 |
| Compiler: ppmd_model_reset_root | 13,955 | 11,222 | 12/12 |
| Tool: lzma_model_reset_state | 13,995.5 | 15,009.5 | 1/12 |
| Tool: ppmd_model_reset_root | 11,229.5 | 11,006 | 7/12 |
| Inspector: close_popup | 3,076 | 5,238 | 0/12 |

The prototype won 25/96 procedure pairs. In 32 fixture rounds, stable write_fields checks fell from 5,206 to 2,166 ticks (128/128 wins).
The layout change raised the median from 6,031.5 to 9,471.5 ticks (1/32 wins).
Remove the procedure timers and repeat. The tracked check won 4/12, 7/12, 6/12, 5/12 and 6/12 pairs in root order.
The compiler's paired median rose by 456,168 ns. The fixture won 85/160 checks with a paired median change of -1,009.5 ns.
Both campaigns matched fresh diagnostics, references, scope targets and executable bytes in 120 real and 320 fixture checks each.
Keep the tests. Remove the prototype. The whole-check results give no evidence of a general speedup.

### Sharing a receiver across local declarations

Only share the resolved structure type within one validation pass. Key it by the current parameter slot.
Resolve every selector name, primitive type and byte offset separately. A change can affect only the second field.
Never reuse the first field binding for the second selector. Restore both reads and local declarations in order.
The experimental path must reject the entire trace before publication if either field changes.

#### Opportunities in local declarations

Use c24ab407 and the same five frozen roots as the pointer field census. Count visits after check_statement_variable_declaration
on the first tracked check. Restrict the sample to canonical files and inferred declarations with a single name.
Require an unflagged selector on a named parameter, a single nonvolatile pointer to a structure and a direct primitive field.
Verify that lookup_struct_field returns the checked field. Group by file, procedure and parameter slot within each root.
Shared library procedures can contribute to multiple roots. These counts do not require a replayable procedure.

| Root | Reads | Groups | Multiple reads | Distinct fields in group | Reads in distinct groups |
|---|---:|---:|---:|---:|---:|
| src/driver | 492 | 316 | 77 | 59 | 182 |
| tools/formulatool/src | 119 | 73 | 19 | 10 | 38 |
| tools/module_run/main.fm | 11 | 10 | 1 | 1 | 2 |
| examples/term_demo | 10 | 8 | 1 | 1 | 3 |
| examples/inspector | 30 | 26 | 4 | 4 | 8 |
| Total | 662 | 433 | 102 | 75 | 233 |

Pair each read with the preceding qualifying read of the same parameter in that procedure. The statements need not be adjacent.
The probe kept the last sample for each of the first 256 slots. It found all 662 - 433 = 229 pairs.
Time both validations immediately after checking the second declaration. Resolve the parameter twice in A and once in B.
In both modes, read both names and check both field types and offsets. Alternate AB, BA, BA, AB twice for each pair.
These are warm lookups. The timer excludes trace construction, binding publication and flow analysis.

| Root | Pairs | Separate ticks | Shared ticks | Faster shared validations |
|---|---:|---:|---:|---:|
| src/driver | 176 | 169 | 157 | 775/1,408 |
| tools/formulatool/src | 46 | 155 | 143 | 194/368 |
| tools/module_run/main.fm | 1 | 185 | 186.5 | 5/8 |
| examples/term_demo | 2 | 153 | 120 | 10/16 |
| examples/inspector | 4 | 168.5 | 162.5 | 18/32 |
| Total | 229 | 166.5 | 155 | 1,002/1,832 |

The median paired delta was -14 counter ticks. Repeat with different field indices required within each pair.
This second run covered 149 pairs. The median fell from 181 to 169.5 ticks with 677/1,192 wins.
Neither run rejected a sampled pair. The small roots contain too few pairs to infer a project-wide gain.

#### Second field invalidation

In tests/structured_semantics.fm, read_pair initializes left and right from source and returns left - right.
With 31 and 12, require 19. Exit 12 detects a wrong result. The sibling file defines Pair.
MOVE_RIGHT inserts padding after left. Compare the changed executable with a fresh check and require different bytes from the parent.
Check the next unchanged child against the same fresh result. MISSING_RIGHT removes the second name.
WRONG_RIGHT changes only its type to bool. Require the missing selector diagnostic at right := source.right and the type error
at return left - right. Compare all diagnostics. Forcing both lookups to use left and ignoring the offset broke these tests.

The temporary checker admitted the selector only as a local initializer. It recorded the parameter slot, primitive type and offset.
It resolved the member before the declaration. On a hit it restored the receiver use, selector binding and type before declaring the local.
The shared variant kept the last validated slot and structure type on the stack of resolve_operations.
It discarded both at the end of each pass. An invalidation can run validation again during capture.
Count applied reads separately from attempts to share a receiver. With REBIND moving right, applied reads were 2/2/2/0/2.
The six executables returned 53/53/49/53/53/57. The fixture compared 702 references and 18,984 executable bytes per child.

#### Whole checks

Use one release comparator without procedure timers. Pin one thread to core 6. Select the mode before base capture:
A uses existing tracking, B resolves each receiver separately and C shares the last receiver.
Repeat ABC, BCA, CAB, CBA, BAC, ACB twice per root and four times for the fixture.
Alternate clean-first and reuse-first. Reverse the starting order every six rounds.
Compare each real pack with itself. For the fixture, run the five successive edits from the pointer protocol.
All 180 real and 360 fixture comparisons matched fresh diagnostics, references, scope targets and executable bytes.

| Root | B minus A (ns) | C minus A (ns) | C minus B (ns) | C faster than A | C faster than B |
|---|---:|---:|---:|---:|---:|
| src/driver | 131,298 | 484,172.5 | 147,346.5 | 3/12 | 4/12 |
| tools/formulatool/src | -144,778 | -71,043 | -64,349.5 | 10/12 | 9/12 |
| tools/module_run/main.fm | 2,140 | -12,237.5 | -93,398 | 7/12 | 9/12 |
| examples/term_demo | -27,847 | -50,064.5 | -34,308 | 9/12 | 8/12 |
| examples/inspector | -209,843.5 | 468,456 | 890,085 | 6/12 | 5/12 |
| Fixture | -1,342.5 | -2,394 | -2,310 | 61/120 | 68/120 |

Each delta is a median of paired child times. The three medians need not add up.
Only the compiler replayed a local field read, once per child. No real validation shared a receiver.
The measured differences on real roots cannot establish a benefit from sharing. Including indexing, C beat A in 38/60 real checks
and 66/120 fixture checks. The median paired change in indexed arena bytes was zero on each root.
Keep the regression tests and remove the extension. Investigate capture boundaries before optimizing the lookup further.

### Replaying adjacent field declarations

The unit of reuse is two adjacent inferred declarations in the same statement list.
An unsupported statement before the pair must not hide a reusable pair. Resume ordinary checking immediately after it.
Require the same visible parameter for both receivers. Check each local name and both fields before creating either binding.
Recreate flow declarations in source order so later writes and reads still affect diagnostics.
If either field changes, check both declarations normally in the original scope.
Check the selector symbols directly. An incorrect second symbol can survive both executable and reference comparisons.

#### First rejection for each parameter group

Use the five frozen roots from the receiver experiment. Restore its temporary whole-body selector reader on ee126bf8.
On the initial tracked check, record the dispatch, result check, counting walk, typed walk and resolution separately.
At each trace_statement entry, record its node. Keep the last operand visited on the first failed walk.
Join the 233 qualifying reads by root, file, procedure and zero-based parameter slot. Require at least two distinct fields.
A second run with operand probes must agree on all 75 procedures, slots, stages and statement nodes.

The syntax walk stopped 42 groups. Multiple results stopped 22 before the walk. Three started with an expression statement.
The callee test rejected len in three groups. The typed field check rejected three. The loop signature rejected two.
The table reports the first barrier for the body, even when it occurs outside the declarations of interest.
A slash separates the outer expression shape from the last operand or operator examined.
For a selector initializer the second shape can describe its receiver. These are observations of the failed path.
They do not imply that every use of that operand kind fails.

Compiler, Tool, Runner, Terminal and Inspector mean src/driver, tools/formulatool/src, tools/module_run/main.fm,
examples/term_demo and examples/inspector. Locations use the file slot and statement node in the frozen root.
Entry means signature rejection before any statement. Pairs counts successful non-overlapping replays on one unchanged child.

| Root | Procedure | Slot | File:node | First barrier | Pairs |
|---|---|---:|---|---|---:|
| Compiler | arena_allocate_rest | 0 | 4:entry | Multiple results | 0 |
| Compiler | eval_compiles | 0 | 21:entry | Multiple results | 7 |
| Compiler | check_run_operand | 0 | 22:4154 | If: Selector | 1 |
| Compiler | eval_comptime_run | 0 | 22:entry | Multiple results | 1 |
| Compiler | eval_const_symbol_isolated | 0 | 24:entry | Multiple results | 0 |
| Compiler | eval_const_symbol | 0 | 24:entry | Multiple results | 1 |
| Compiler | const_symbol_evaluate | 0 | 24:entry | Multiple results | 2 |
| Compiler | check_proc_defaults_early | 0 | 27:3282 | Assign: Selector | 0 |
| Compiler | resolve_signatures_parallel | 0 | 27:13652 | Callee lookup: len | 0 |
| Compiler | load_program_root | 0 | 46:8122 | If: Selector | 0 |
| Compiler | resolve_declarations | 0 | 49:245 | If: Binary / Selector | 1 |
| Compiler | check_single_proc_body | 0 | 49:2515 | Var_Decl: Unary | 1 |
| Compiler | check_bodies_parallel | 0 | 49:5174 | Callee lookup: len | 0 |
| Compiler | check_reachable_bodies | 0 | 49:9286 | Var_Decl: Binary / Call | 0 |
| Compiler | instantiate_record | 0 | 51:3387 | Var_Decl: Index | 0 |
| Compiler | eval_poly_modify_clause | 0 | 51:9142 | If: Selector | 0 |
| Compiler | expand_macro_call | 0 | 51:14568 | If: Selector | 0 |
| Compiler | resolve_bake_arguments | 0 | 51:entry | Multiple results | 0 |
| Compiler | resource_loop | 0 | 55:490 | Defer | 1 |
| Compiler | check_stmt | 0 | 76:10296 | If: Branch_Hint | 0 |
| Compiler | check_statement_for_loop | 0 | 76:18741 | Var_Decl: Unary | 1 |
| Compiler | check_statement_zip_loop | 0 | 76:19623 | Var_Decl: Unary | 1 |
| Compiler | parallel_alloc_pending_tuple2 | 0 | 95:911 | If: Binary / logical OR | 0 |
| Compiler | resolve_type_symbol_isolated | 0 | 95:18048 | Field check: poly_bindings | 0 |
| Compiler | ensure_type_layout_isolated | 0 | 95:22743 | Field check: poly_bindings | 0 |
| Compiler | ensure_type_layout_poly | 0 | 95:22811 | Var_Decl: Index / Selector | 0 |
| Compiler | ensure_type_layout_body | 0 | 95:23156 | If: Unary | 0 |
| Compiler | workspace_check_decls_and_bodies | 0 | 100:3932 | Var_Decl: Call / Int | 0 |
| Compiler | command_code | 2 | 159:1708 | Multiple local names | 1 |
| Compiler | command_run | 4 | 159:2195 | Var_Decl: String | 1 |
| Compiler | command_build_or_check | 2 | 159:3808 | Assign: Selector | 1 |
| Compiler | ir_compact | 0 | 227:6487 | If: Binary / logical AND | 1 |
| Compiler | lower_stmt | 0 | 237:3679 | If: Binary / logical OR | 0 |
| Compiler | opt_inline_calls | 0 | 247:1859 | If: Binary / Selector | 1 |
| Compiler | optimize_release | 0 | 254:1551 | Assign: Ident / Bool | 0 |
| Compiler | sroa_promote_slots | 0 | 257:1708 | Var_Decl: Call | 0 |
| Compiler | values_pair | 0 | 260:3346 | Return | 0 |
| Compiler | parse_type_arg_list | 0 | 281:4611 | Loop signature | 3 |
| Compiler | parse_postfix_loop | 0 | 281:12092 | For | 6 |
| Compiler | round_decimal_to_ieee_bits | 0 | 321:entry | Multiple results | 0 |
| Compiler | allocation_verify | 0 | 323:entry | Multiple results | 1 |
| Compiler | verify_liveness | 0 | 323:entry | Multiple results | 1 |
| Compiler | split_call_free_loop_exits | 0 | 329:802 | If: Binary / Selector | 1 |
| Compiler | ra_collect_uses | 0 | 329:entry | Multiple results | 1 |
| Compiler | ra_mark_clobbers | 0 | 329:7101 | Field check: ops | 0 |
| Compiler | ra_linear_scan_pass | 0 | 329:entry | Multiple results | 0 |
| Compiler | register_allocate | 0 | 329:entry | Multiple results | 1 |
| Compiler | final_xof | 0 | 351:4581 | If: Binary / logical OR | 0 |
| Compiler | cache_hash_bytes | 0 | 379:178 | Callee lookup: len | 1 |
| Compiler | line_next | 0 | 386:entry | Multiple results | 1 |
| Compiler | style_or_scan | 1 | 414:256 | Var_Decl: Selector | 0 |
| Compiler | style_or_candidate | 1 | 414:1576 | Var_Decl: Selector | 0 |
| Compiler | ssa_emit_instruction | 0 | 443:17810 | Var_Decl: Index | 0 |
| Compiler | parser_parse_call_args | 0 | 517:entry | Multiple results | 1 |
| Compiler | deflate_emit_tokens_with_codes | 0 | 528:2613 | If: Selector | 1 |
| Compiler | deflate_decode_huffman_block | 0 | 528:5773 | Var_Decl: Call / Selector | 1 |
| Compiler | ppmd_encode_symbol | 1 | 532:2779 | Initial expression statement | 1 |
| Compiler | ppmd_decode_symbol | 1 | 532:3233 | Initial expression statement | 1 |
| Compiler | client_build_client_hello | 0 | 539:entry | Multiple results | 0 |
| Tool | round_decimal_to_ieee_bits | 0 | 119:entry | Multiple results | 0 |
| Tool | line_next | 0 | 130:entry | Multiple results | 1 |
| Tool | final_xof | 0 | 148:4581 | If: Binary / logical OR | 0 |
| Tool | parse_type_arg_list | 0 | 154:4611 | Loop signature | 3 |
| Tool | parse_postfix_loop | 0 | 154:12092 | For | 6 |
| Tool | block | 0 | 164:19 | Assign: Selector | 1 |
| Tool | parser_parse_call_args | 0 | 221:entry | Multiple results | 1 |
| Tool | deflate_emit_tokens_with_codes | 0 | 226:2613 | If: Selector | 1 |
| Tool | lzma1_encode_window | 1 | 227:2611 | Explicit local type | 0 |
| Tool | ppmd_encode_symbol | 1 | 228:2779 | Initial expression statement | 1 |
| Runner | final_xof | 0 | 27:4581 | If: Binary / logical OR | 0 |
| Terminal | line_next | 0 | 28:entry | Multiple results | 1 |
| Inspector | write_bgra8 | 0 | 11:685 | If: Binary / logical OR | 1 |
| Inspector | editor_paint | 1 | 15:2930 | Var_Decl: Call / Selector | 0 |
| Inspector | round_decimal_to_ieee_bits | 0 | 37:entry | Multiple results | 0 |
| Inspector | decode_grapheme_iterate | 0 | 39:entry | Multiple results | 1 |

#### Pair capture and invalidation

Run the second experiment without the whole-body selector extension. In check_statement_list, try a pair before checking
a local declaration. Require two consecutive unflagged declarations with one inferred name each. Reject a discard,
a repeated name, an already visible name, a using binding, a local constant or a yield block.
Require both initializers to select directly from the same visible parameter. Check its slot against the current procedure.
Require a single nonvolatile pointer to a structure. Apply semantic_query_allowed to both statements.

On a miss, check both statements in order. Retain the two member and two declaration operations only after a clean check.
Key the entry by file and first statement. A hit requires an unchanged canonical file, the same receiver slot and both selector nodes.
Resolve each direct field by name in the current structure. Compare its primitive type and byte offset.
Restore the receiver and field symbols, types, local bindings and flow declarations. Advance over both statements.
As with other traces, share only in the same arena. Copy operations into an independent child arena.

Match the two declaration nodes of each hit against the census. All 60 pairs used distinct fields.
They reached 39 of the 75 groups: 29/59, 7/10, 0/1, 1/1 and 2/4 in root order.
The counts of pairs were 43, 14, 0, 1 and 2. For example, eval_compiles recovered seven pairs despite multiple results.
The two occurrences of parse_postfix_loop each recovered six pairs despite the earlier loop.

In tests/structured_semantics.fm, read_middle starts with an explicitly typed bias of 3.
It reads 31 and 12 through the pair, adds the bias to 31, then overwrites left = 97 with the second value.
Require the unread-write diagnostic and a result of 22. Exit 13 signals a wrong result.
Check both read_pair and read_middle against the current parameter symbol, pointer type, field symbols and selector types.
The first field is left. The last is right, even when padding separates them.
Giving the second selector the first symbol passed the earlier comparisons. The direct assertions caught the mutation:
one layout expected field 25 and got 23. Remove the mutation before timing.

The six executions returned 53/53/49/53/53/57. The five children restored 2/2/2/0/2 pairs.
The layout change rejected both pairs. The next child restored both.
Each child matched 704 references, 742 diagnostic bytes and 19,032 executable bytes.

#### Time for a pair

Build the release comparator with the build cache disabled. Use one thread on core 2.
Collect the file and first node of each retained pair during base capture. Select the same sites before starting either timer.
In A, run check_stmt twice. In B, include eligibility, lookup, validation, application and child retention.
Stop the counter before printing. Match by root, round, file, procedure and both statement nodes.
Alternate AB, BA, BA, AB twice. Reverse the clean and tracked order on alternate rounds.
An earlier probe warmed both field lookups before timing A. Discard that comparison.

| Root | Ordinary ticks | Pair ticks | Median paired delta | Faster pairs |
|---|---:|---:|---:|---:|
| Compiler | 1,402.5 | 2,518 | 1,170 | 6/344 |
| Tool | 1,492 | 2,141 | 656.5 | 0/112 |
| Terminal | 1,324 | 4,506.5 | 3,193.5 | 0/8 |
| Inspector | 1,485 | 3,557.5 | 2,066 | 0/16 |
| All real pairs | 1,425 | 2,510.5 | 1,077 | 6/480 |
| Fixture, stable | 1,738 | 1,892 | 133.5 | 9/64 |
| Fixture, layout change | 1,756.5 | 3,723 | 1,903.5 | 0/16 |

#### Whole checks with pair replay

Remove the pair timers and site list. Use the same frozen inputs and core 6. A is the ordinary tracking binary.
B is the experimental binary with the extension disabled. C enables pair replay in that binary.
Use all six orders twice for real roots and four times for the fixture. Reverse clean-first and reuse-first after each round.
Reverse the starting order every six rounds. Require the exact pair counts for every child.
The 180 real and 360 fixture comparisons matched fresh diagnostics, bindings, scope targets and executable bytes.
Times below are medians of paired differences in nanoseconds. Bytes include base capture and all children through indexing.

| Root | C minus A check | C minus B check | C minus A with index | C faster than A | Extra arena bytes over A |
|---|---:|---:|---:|---:|---:|
| Compiler | 2,488,173 | 1,490,694 | 2,836,582 | 1/12 | 15,512 |
| Tool | 639,771 | 319,389 | 889,914 | 1/12 | 3,952 |
| Runner | 71,006.5 | -715 | 112,844 | 4/12 | 0 |
| Terminal | 2,408 | 62,531.5 | 20,959 | 6/12 | 200 |
| Inspector | -4,482,121 | 89,248.5 | -4,259,013 | 12/12 | 400 |
| Fixture | 14,187.5 | 3,053.5 | 30,555.5 | 39/120 | 800 |

The inspector gain against A disappeared against B. It cannot be attributed to the two restored pairs.
C won 24/60 real checks against A and 23/60 against B. Even the isolated successful hits usually cost more.
Keep the regression tests. Remove the prototype and the probes. Two declarations do not amortize the extra checks.

### Longer runs of field declarations

Measure maximal runs within one statement list. A run ends when the next initializer changes the parameter or stops selecting a field.
Use a single lookup for the parameter and validate all field names, types and offsets before restoring the first local.
The last selector is the critical case. An invalid last field must leave no partial bindings in the current scope.

#### Census and capture

Use 55ff82da and the same five frozen roots as the pair experiment. Start from the 662 checked initializer reads.
Within each file, procedure and parameter slot, link a declaration only to the node named by its next statement link.
Start at declarations without an incoming link. Keep chains of at least three. Count shared library code once per root.
The 17 runs contain 79 declarations. Every field within a run is distinct. Runner and Inspector have no qualifying run.
Locations below name the frozen file slot and the first and last declaration nodes.

| Root | Procedure | File:nodes | Length |
|---|---|---|---:|
| Compiler | eval_compiles | 21:225–233 | 3 |
| Compiler | eval_compiles | 21:241–289 | 13 |
| Compiler | resource_loop | 55:475–483 | 3 |
| Compiler | parse_type_arg_list | 281:4494–4514 | 6 |
| Compiler | parse_postfix_loop | 281:11331–11351 | 6 |
| Compiler | parse_postfix_loop | 281:11440–11460 | 6 |
| Compiler | line_next | 386:157–165 | 3 |
| Compiler | parser_parse_call_args | 517:2902–2910 | 3 |
| Compiler | deflate_emit_tokens_with_codes | 528:2627–2635 | 3 |
| Compiler | deflate_decode_huffman_block | 528:5785–5793 | 3 |
| Tool | line_next | 130:157–165 | 3 |
| Tool | parse_type_arg_list | 154:4494–4514 | 6 |
| Tool | parse_postfix_loop | 154:11331–11351 | 6 |
| Tool | parse_postfix_loop | 154:11440–11460 | 6 |
| Tool | parser_parse_call_args | 221:2902–2910 | 3 |
| Tool | deflate_emit_tokens_with_codes | 226:2627–2635 | 3 |
| Terminal | line_next | 28:157–165 | 3 |

Use the pair experiment's scope and receiver checks. Resolve the visible parameter once.
Require the same receiver spelling and check each new local name against the current scope.
Check the primitive field type while collecting nodes. Keep the resolved field index in scratch space for this pass only.
The first prototype collected selectors before checking their types. It lost both runs in eval_compiles.
The active_bc selector at node 221 precedes the first run. The place_file selector at 237 separates the two runs.
The poly_bindings selector at 293 follows the second. Stop at these unsupported types and leave the boundary statement to ordinary checking.

The probe used 16 statement slots and 32 operation slots. The longest observed run used 13 and 26 respectively.
On a miss, check the statements in order and capture one member and one declaration operation per statement.
On a hit, require the same length and unchanged file. Compare each selector node, parameter slot, field type and offset.
Publish the operations only after the last check. Advance to the statement after the last declaration.
The compiler restored 49 declarations in ten runs. The tool restored 27 in six. Terminal restored three in one.

#### Last field regression

In tests/structured_semantics.fm, read_six reads left, top, width, height, depth and right.
Require 31 - 2 + 5 - 11 + 17 - 12 = 28. Exit 14 identifies failure.
Keep the earlier two-read procedures. Check each receiver and selector symbol and type directly in each successful program.
The first five fields retain their positions. MOVE_RIGHT inserts padding immediately before right.
MISSING_RIGHT and WRONG_RIGHT respectively remove the last name and change its type to bool.

With the extension enabled, the stable local replay count rose from 28 to 34. MOVE_RIGHT restored 28, then 34 on the next child.
Removing the offset comparison produced 34 instead of 28 on the changed child in both debug and release.
These count assertions belong to the temporary prototype. The ordinary checker retains the symbol and executable comparisons.
The six packs returned 53/53/49/53/53/57. The five children restored 6/6/6/0/6 declarations from the new run.
Each child matched 706 references, 742 diagnostic bytes and 19,080 executable bytes.

#### Time per run

Use one release comparator pinned to core 6. Record the first node and length during base capture.
Select identical sites outside both timers. Time ordinary check_stmt calls in A. In B, include eligibility, validation,
application or fallback and child retention. Stop before printing. Match by root, round, file, first node, last node and length.
Repeat AB, BA, BA, AB three times. Alternate clean-first and reuse-first. Verify the sites against the census.

| Declarations | Ordinary ticks | Replay ticks | Paired delta | Faster runs |
|---|---:|---:|---:|---:|
| 3 | 2,103 | 4,058 | 1,879.5 | 0/120 |
| 6 | 4,142.5 | 5,290 | 1,063 | 20/72 |
| 13 | 7,890.5 | 9,361.5 | 1,500 | 0/12 |
| All real runs | 2,280 | 4,600 | 1,582 | 20/204 |
| Fixture, stable | 5,099.5 | 4,665 | -500.5 | 43/48 |
| Fixture, last field moved | 5,305 | 9,330 | 4,105.5 | 0/12 |

Values are medians. The twelve observations at length 13 all come from one site.
The stable fixture advantage did not extend to most real runs of the same length.

#### Whole checks with longer runs

Remove the timers and site list. Use the same three modes, six orders, rounds and core as the whole checks with pair replay.
A is the unmodified checker. B disables the extension in the experimental binary. C enables it.
Verify declaration and run counts on every child. All 180 real and 360 fixture comparisons matched fresh diagnostics,
bindings, scope targets and executable bytes. The table gives paired median differences in nanoseconds.
Extra arena bytes include the base and all tracked children through indexing.

| Root | C minus A check | C minus B check | C minus A with index | C faster than A | Extra bytes over A |
|---|---:|---:|---:|---:|---:|
| Compiler | 2,063,485.5 | 1,273,661.5 | 2,193,980.5 | 0/12 | 6,160 |
| Tool | 594,587 | 381,377 | 665,024.5 | 1/12 | 3,312 |
| Runner | 77,580 | -360 | 114,451 | 3/12 | 0 |
| Terminal | 30,093.5 | -27,289 | 39,873.5 | 5/12 | 264 |
| Inspector | -5,373,806.5 | 349,060.5 | -5,358,471 | 10/12 | 0 |
| Fixture | 11,144 | 8,467 | 27,062 | 37/120 | 912 |

C beat A in 19/60 real checks and B in 21/60. Inspector replayed no declarations.
Its apparent gain against A disappeared against B. Neither the per-run nor the global results justify a length threshold.
Keep the tests and remove the extension.

### Replay measurements on the compiler

Use the portable graph from fe4504f1 on workhorse (567 files, 139,313,856 bytes).
The external pin is `a33240a6dac3b370cd7f67f900f2b4d95eefdea6c4170d8a05925f5bf526dd94`.
Follow the [merge example](../../../docs/structured-source.md) without the source tree.
Rename `publish_graph` to `publish_syntax_graph` on the left and `MAX_UNITS` to `MAX_PROJECT_UNITS` on the right.
Time the right edit alone. Then time the merge of the stored heads with JSON output.
The history already contains the merge, so this measures repeat publication, including verification of existing objects.
Use release drivers, one thread and a new output file per run. Alternate order across five pairs for each command.
Measure elapsed time and peak RSS with GNU time. The baseline driver matches the original executable byte for byte.

| Median | Full replay | Incremental | Full RSS (KiB) | Incremental RSS (KiB) |
|---|---:|---:|---:|---:|
| Rename MAX_UNITS | 2.05 s | 1.71 s | 526,460 | 528,436 |
| Merge both renames | 8.68 s | 6.50 s | 859,352 | 759,956 |

The retained record table costs space during a single edit. Sharing decoded files reduces the peak during merge.
Compare each edit with the original right pack. Compare each merged pack and JSON report with the original merge.
The ten merges reproduce revision `c179da4d575de5021d6adb495d08935d703088ed23575b02548fe43f239ccfb0`.
With the build cache disabled, one and sixteen threads reproduce the original edited compiler:
SHA-256 `171cacc5055b3e85b3533c5aaaafafafa17c5f929a411b1614a6e4eed21b68e7`.
See `tests/structured_incremental.fm` for direct comparisons with clean encoding and indexing, including a repinned corrupt child.

## Divergence and qualification

For heads B and C, find their unique best common ancestor A. Reapply each graph transaction to A.
Compare all encoded bytes against the trusted children. Refuse changes that cannot be replayed exactly.
For example, B renames `pair_make` and C replaces `19` with `20`. The combined call is `make_pair(20, 23)`.
Identical changes coalesce. Two different replacements of one ID conflict. A removed donor, overlapping cuts or captured name must fail.
Store the checked result as a two-parent revision. Preserve command order: Undo follows the first parent.
Both parents participate in ancestor discovery. A root has no parents. A normal edit has one.
Use the immutable revision address as the visited key. Read only reachable metadata. Size the walk from the visited revisions.
During branch discovery, retain verified metadata and release the temporary bytes of each record before reading the next.
An allocation failure must stop discovery. Never present an incomplete history as a successful scan.
Propagate reachability from both heads in child-before-parent order. A common ancestor is best if no descendant is also common.
Reject missing or corrupt metadata, cycles, unrelated roots, duplicate heads and multiple best bases.
The graph pin must match the selected base before checking or running any compile-time code.
Publish immutable data before the revision. A checkout verifies the requested revision and its own snapshot independently.
Deleting an ancestor record must prevent further merges through it but must not prevent checkout of an intact descendant.
Check the merged program again even if both children compiled. Keep declaration identity, content address and revision address separate.

| Test | Required observation |
|---|---|
| Interrupt each publication step and reopen | Old or new complete root. No head refers to incomplete data. |
| Two writers start at A | One writer advances the branch. The other retains a candidate based on A. |
| Same content from different parents | One content object, distinct revision addresses. |
| Reader spans compaction | Its bytes remain valid until the pin is released. |
| Corrupt payload, index, parent or external pin | Bounded refusal before publication. No unrelated host lookup. |
| Cache removed or compiler table layout changed | Old canonical fixture reads, re-encodes and builds without a format change. |
| Rename, copy, move, undo and divergent redo | Stable surviving IDs, fresh copies and a recoverable original branch. |
| Large history and repeated edits | Record objects touched, total bytes, memory and latency. Compare with full snapshots and clean analysis. |
| Relocate the standalone archive | The pinned compiler rebuilds in an empty directory and matches its packaged executable. |
