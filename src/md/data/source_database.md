# One project file

Use the same file for work, inspection, compilation and transfer. A project can contain multiple generations.
The first slice uses an ordered catalog of immutable records. Never wrap a complete FMPK inside a database row.
Each generation lists its own records in source order. Unchanged records retain their physical offsets.
The compiler reads the current catalog. A reader can also open a previous generation without exporting source.
The caller supplies the trusted digest. Check all offsets before borrowing bytes from the input.
An interrupted append must leave the previous generation readable with its original digest.
Publish a generation only after its data and catalog are complete.

The generic storage layer knows keys and bytes. It has no Formula dependency.
The language layer owns the record roles. Compact syntax stores nondefault fields only.
Keep persistent source IDs separate from transient handles. A reused pool slot must reject the old handle.
An inspector can count records by role and report payload sizes without parsing a text export or checking a program.
Physical layout, compiler tables and view state must evolve independently.

The first catalog is a linear history. Branch publication, reclamation and a graphical inspector
require separate tests. The directory history remains in use until their guarantees have equivalent coverage.

## Named changes and draft recovery

The CLI and the in-place editor publish named heads. Copy sessions keep private checkpoints.

Keep the FMDB envelope unaware of changes. A program catalog is a build input.
A workspace catalog adds history records after the program. It ends in an authenticated workspace record.
For a named head without a draft, the last four entries are the program, change (role 17), revision (role 7) and workspace (role 18).
The change payload contains a nonzero 32-byte ID and the remaining UTF-8 description bytes. Reject NUL and empty descriptions.
The workspace payload contains the program, head revision, previous workspace and draft keys in that order.
The last two keys can be zero. Reject a nonzero draft until a draft object is present and verified.
The implicit base of an unnamed program is the revision of its program key with no parents or change set.
The first named commit uses this base as its parent. A named head needs an explicit commit or amendment for further edits.
Do not silently remove its metadata through the unnamed edit path.
Never insert these records before the files. A metadata edit must preserve file slots and the program key.
The selective reader verifies the revision to locate the program before reading a file group.
Verify both object roles and their keys. Reject a program slot outside the catalog or overlapping the history records.

Use the program key as the snapshot in the existing FMSO revision. A revision cannot contain the digest of the file that contains it.
The revision links its ordered parents and a change record through `change_set`. The change record holds a stable ID and a UTF-8 description.
Do not derive the ID from the description, file position, branch name or current revision.
Allocate the ID once at creation. Reuse it for each amendment. Two independent creations must have distinct IDs even if the programs match.
Keep the caller's choice of identity outside compilation. A repeated build must never allocate a new identity.

The workspace identifies the checked program, selected branch head, previous workspace operation and optional draft.
Keep revision ancestry separate from the operation chain. Commit B on A, amend B to B2, then commit C.
The revision path is C → B2 → A. The operation chain also reaches B. Retain the old generation and verify B after restart.
Amending by dropping the last generation would lose B. Appending B2 with parent B would count the amendment as another logical change.
Use generation offsets only as lookup hints. Verify the referenced record address so compaction can move it.

Read up to five catalog slots per generation to check the linear chain. The first generation must be unnamed.
An amendment keeps the previous change ID and logical parent. A new change names the previous revision as parent.
Once a change exists, each generation must identify the preceding workspace. Reject missing links and resets.
Keep the end offset of the logical parent for replay. A code amendment combines the old journal and the new gesture.
Replay structural changes from the logical parent, then encode against the current physical database and compare the resulting suffix.
For a named change, resolve the values of copied integers after replay creates their persistent IDs.
Only a new integer can differ at that point. Reject a difference in a declaration or an existing scalar.
Validate these edits with the ordinary checker. Keep the splice journal across the scalar update.
The directory merge path only represents scalar changes in its common ancestor. Keep its stricter replay check.

### Generation history

Use the same verified sequence for the editor and `source history INPUT --syntax-digest PIN`.
List physical generations oldest first. Distinguish initial, edit, commit, amend, save-draft and discard-draft.
Classify each row in the history verifier. Keep the revision and its logical parent separate from the previous workspace operation.
An amendment that restores identical program bytes still has a physical generation. Never group rows by snapshot.
Hash the successive byte ranges once. Finalize a copy of the running hash at each boundary.
Verify the last digest against the trusted pin and validate the whole chain before exposing any row.
Check every physical record length against the index, including records outside the catalog tails.
Reuse the preceding verified program and change only for the same key, address and length in immutable input.
An equal key at another address still needs verification. A separate copy can have damaged bytes.
Format each row into a reusable buffer before emitting anything. Keep the largest capacity for the output pass.
An allocation failure during formatting cannot leave an unfinished JSON array on standard output.
Emit one verified row at a time. Include the published description only on commit and amend rows.
Each row's digest works with `source recover`. A history read must not replay drafts, disclose pending input or decode syntax.
Only the selected prefix needs a full syntax check when the user builds it.

Open History on demand from the editor sidebar. Use the worker's current trusted digest.
Keep only display rows after verification. Release the input bytes and temporary tables on the worker.
Show the newest row first and draw only visible rows. Keep the selected code, pending field and undo cursor unchanged.
Invalidate the rows on publication. Never show an old list as the history of a new digest.
History owns a separate result and error. It cannot reset a diagnostic buffer or acknowledge an unsuccessful save.
While its read runs, the worker can write only those history fields. Closing the panel returns input to the editor immediately.
If an edit replaces a pending read, completing the read must not clear the edit request.
Consume a close event inside the panel. Keep read errors visible there, including when opened from the dependency map.

### Description-only amendments

Verify the whole-file pin, snapshot, current head and file directory under the same lock as a code edit.
Reuse the program entries without decoding syntax. The command cannot change code or establish semantic validity.
On a 590-file compiler database (90,273,442 bytes), five runs on CPU 6 used fresh copies of the same named head.
With release compilers, median elapsed time fell from 592 to 301 ms. Maxima were 595 and 316 ms.
Both paths appended 77,262 bytes and produced identical files. The measurement includes both syncs and excludes copying the input.

### Draft recovery

A saved draft adds one record (role 19) between the revision and the workspace.
If the base is unnamed, materialize its implicit revision without a change record.
The catalog then ends with program, revision, draft and workspace. A named base also has its change before the revision.
Read the revision at a known distance from the workspace. Its change key determines the position of the program.
Require a valid workspace, revision, draft and base before offering to resume. Never infer a draft from trailing bytes.

The draft stores its nonzero identity, base revision, previous draft key and positive sequence number.
The first sequence is 1 and has no predecessor. A successor retains the ID and base, names the preceding draft and increments the sequence.
Save a self-contained list of gestures and a cursor between gestures. An empty list can represent unfinished typing.
Each gesture is either one scalar replacement spelling at a persistent ID or one simultaneous batch of ordered splices.
Keep the original order. A scalar after a copy can address the new token. Flattening all scalars before all splices loses this edit.
Keep the description and pending field separate from accepted gestures. Store the target occurrence, raw field bytes and selection offsets.
An empty field with a target represents an incomplete deletion. A missing target means there is no pending field.
Use byte offsets for the caret and anchor. The worker checks grapheme boundaries before saving or restoring the field.

Save a draft explicitly without publishing code. Resume only on request, under the current trusted file digest.
Restore the checked states through normal worker validation. Rebuild Redo and return to the saved cursor.
Refuse ordinary CLI edits while a saved draft is active. Commit or Amend consumes the draft from its owning or resumed session.
An explicit discard clears the draft and keeps the selected revision. A stale operation cannot clear another writer's draft.

Reserve space for a discard before saving. Its catalog loses the draft slot and replaces only the fixed-size workspace record.
Keep the last checked graph distinct from unfinished input.
Do not execute the draft when opening, inspecting, compiling or exporting the published head.
Autosave can advance the operation chain without changing the branch. A diagnostic result applies only to its exact draft and sequence.
Save a new edit after Undo as a new successor. Retain abandoned redo states until an explicit retention decision.

Under the writer lock, verify the expected head and draft sequence against the latest authenticated workspace.
Reject a stale editor without replacing the winning head or clearing the local draft.
Publish the records and catalog with the same two syncs as an ordinary edit. Report the new whole-file pin only after success.
After a crash, an older trusted pin authenticates only its prefix. Never trust a newer suffix on the strength of its internal hashes.
Offer newer draft bytes separately for inspection. Require explicit acceptance before checking or running recovered input.

Acceptance requires restart after each transition, stale concurrent writers, interruption before each sync, and a reader pinned to B.
Compare compilation and export before and after autosave. Repeat selective lookup after a description-only amendment.
Check the entire revision and operation paths again after compaction.

## Persistent record index

FMDB version 2 places one little-endian u32 offset per new record between the last payload and the catalog.
Offsets are relative to the generation start. The first is 20. The next offset or the index start bounds each record.
Check every offset against the physical record boundary and each stored length against the indexed span.
The catalog still names records by global number. No later generation duplicates the index of earlier records.
Read the headers and indexes before selecting the current records. Never trust a count or extent before checking it.
Keep opaque records ordered by the last catalog. Skip retired payloads in the working set.

The external pin still covers every byte, including history. Authenticate inactive records through a bounded buffer.
Only active records need to stay resident. Compute the snapshot digest and the parent hash from the same byte stream.
Reuse that verified hash state and the active index for the new generation.
For an in-memory editor, keep the index from opening with the checked base. Compare every parent byte under the lock.
After a draft save, the checked states still refer to the same revision. Keep their original bytes alive.
Keep the opening bytes and one immutable suffix per successful save. Their total size equals the current database size.
For a draft, prepare the next index with `advance_indexed` before taking the writer lock.
For Commit and Amend, check the generation and digest without retaining an index that the worker will immediately release.
Compare the opening bytes and every saved suffix in order under the same lock. A same-length replacement must fail this check.
Install the prepared index only after both syncs succeed. Retain the opening index and the latest index. Release intermediate indexes.
An undo state borrows only the opening graph. For publication, substitute the latest physical index and operation.
The logical parent prefix stays in the opening bytes: a draft cannot change the selected revision.
Use a heap allocator that reclaims individual frees for the session. An arena can accumulate temporary indexes during retries.
If a write fails, discard the staged suffix and index. After successful rollback, retry with the unchanged pin and working copy.
On Linux, inject EIO separately into each fsync of the second save. Both trials restored the 137-byte parent with ftruncate and fsync.
The installed index and file kept the first digest. Retrying the same suffix produced the expected second digest in both trials.
For an in-place command, take the nonblocking writer lock before reading and keep the same handle through both syncs.
This trades a longer lock for one pass over the file. Other participating writers fail immediately.
Do not treat the lock as protection against external tools that ignore it.

## Cold file inspection

The whole-file digest cannot authenticate a partial read. Keep it mandatory for compilation, export, edits and recovery.
Issue a separate index digest during trusted full inspection. Never accept that digest in place of a whole-file pin.
Use it for `source inspect --index-digest HEX --file-number N`, with one-based physical file numbers.
Authenticate the generation headers, relative offset tables, catalogs and last record key in order with domain separation.
Keep the hash state before the last key when reading for an edit. Extend it with staged generation metadata
and the new last key to issue the next index digest without reopening the file. The last key can be reused.
Check actual file length and all spans. Verify the root payload against that key before following any references.
The program root authenticates a group of at most 64 file references. Each database reference stores the 32-byte
file key and its zero-based u32 catalog slot. The file object authenticates the preceding syntax object.
Read the program root, one group, one file and one syntax object. For workspace catalogs, also verify the workspace and revision.
Do not load the draft payload for selective inspection. Verify every selected object before reporting counts.
Check the physical origin. Keep the existing key-only group format for portable packs.
Full database decoding must also check every recorded slot against the actual file boundary.
An unrelated damaged payload is outside the selective guarantee. A changed index, wrong key or corrupt selected object fails.
Regenerate older source databases with their previous compiler. The generic FMDB v2 envelope stays unchanged.

The index stream starts with the ASCII bytes `FMDB v2 index` without a terminator. For each generation,
hash the 20-byte header, then the offset table and catalog. Finally hash the 32-byte key in the last live catalog slot.
All offsets are bounds-checked before use. The typed FMSO decoder recomputes the digest at each edge.
The generic reader only checks record framing and the root key. It cannot authenticate opaque payloads by itself.
The index cost grows with generation metadata. An edit that moves a file slot can also change later file groups.

### Cold inspection measurements

Freeze the release driver from 372c9413 again with the new file references. The 578 slots add 2,312 bytes.
The file digest is `2e665aed1ade5d605d33b65fcb64af7dd7f7d7dc7d4cb2a445414c647d11eb2a`.
The index digest is `f1b02d0b078fea1fcb0a83f7da3b8007e6af35d33560932116de9709cae4f428`.
Use `source inspect --format json` on Linux amd64 core 6. Compare the full report with file 349, `src/structured/document.fm`.
Start a new process for each of 20 runs per case with hyperfine 2.0.0, without a shell.
For cold runs, evict only the database with `vmtouch -e` before each run. For warm runs, use two warmups.
Trace reads separately with strace. The counts measure bytes returned by the kernel, excluding device read-ahead.

| Report | Database bytes read | Cold median | Warm median |
|---|---:|---:|---:|
| All 578 files | 89,439,271 | 282.875 ms | 279.933 ms |
| File 349 | 161,238 | 1.695 ms | 0.640 ms |

Keep the first cold sample of 9.9 ms. A separate eviction check found zero resident database pages before inspection
and 87 of 21,836 pages afterward. The 11 reads include 151,804 bytes of generation metadata and a 32-byte root key.
After changing MAX_UNITS to 128, the second generation increases the targeted read to 237,174 bytes.
These commands have different scopes. This measurement gives no edit or compilation speedup.

Opening each file individually gave exactly the full totals: 1,350,477 nodes, 1,985,998 tokens, 18,359 declarations,
94,850 binary expressions and 28,816 returns. The parent and edited executables matched their text builds.
The duplicate declaration test gave the same E6063 diagnostic and location as the previous compiler.
Separately, two successive builds from the new compiler's 583-file database matched its text executable byte for byte.

## Ordered edit steps

Use repeated `--step ID=value` for scalar edits that must each pass validation and retain their own generation.
Unlike simultaneous changes, a later step can target the same ID. Hold one writer lock across all steps.
Authenticate the complete file once. Keep the verified catalog, payloads, streaming hash and checked graph in the command arena.
After each check, encode a suffix and advance the view using only its indexed new records and catalog references.
Verify the expected cumulative digest before exposing that view. Old records must come from the authenticated live catalog.
Never reuse an arbitrary record number from retired history. Borrow payloads only while their immutable owner remains alive.
Use the previous checked Syntax_Index as the next baseline. Recheck each candidate with the ordinary semantic query guards.
Never skip a candidate check because a previous edit passed. Reuse ends when the command exits.
Carry an integer into the next index only when both graphs share the same immutable file records.
Rescan the edited files. Rebuild all literals if either graph has relocations: the origin ID can then name a different physical file.
Always rebuild declaration bindings and scope information from the checked candidate.
Stage every generation before writing. Publish only the final digest, with the old digest available for interrupted append recovery.
The byte sequence must match independent edits. A validation failure must leave the parent unchanged.

## Ordered edit measurements

Use the 578-file version 2 input and snapshot from the indexed edit measurements below.
Set occurrence 1498943586339 to 128 and back to 64. Use the same release compiler on Linux amd64 core 6.
Alternate eight pairs. Compare two independent in-place commands with one command containing both steps.
Supply the known intermediate digest and snapshot to the second independent command. Exclude input copies and result comparisons.
Sum both process times for each independent run. Trace file operations separately with strace.

| Metric | Independent | Ordered |
|---|---:|---:|
| Median elapsed time (ms) | 2,524.5 | 1,608 |
| Database bytes read | 178,960,297 | 89,436,959 |
| Database bytes written | 172,757 | 172,757 |
| File synchronizations | 4 | 2 |

Ordered edits won all eight pairs. Both paths produced identical files, including history, with final digest
`a1d1675ce00c2aa35efa3aed79817b9b18c8f637bfa95ffb44a3ec623bc0b1ed`.
The intermediate and final executables matched their text builds. Renaming MAX_UNITS to MAX_TEXT_BYTES at step two
gave the same E6063 diagnostic and source location as an independent edit. The original database stayed intact.
Injecting ENOSPC at the final write or EIO at the second sync restored the parent. After SIGKILL at the first sync,
recovery with the original digest reproduced the parent exactly.

The reduction combines one fewer startup, read, decode, baseline check and publication.
It does not isolate a speedup from semantic query reuse. The first open still authenticates every byte.
Each candidate still invokes the checker. The transaction arena retains intermediate indexes and changed payloads.

## In-place transactions

Opt in with `source edit --in-place`. Prepare a generation suffix from the authenticated immutable parent.
Keep the file locked during semantic validation. No transaction writes to the original records.
Check the actual length before reading so a stale length cannot authenticate a prefix.
Check the length again before publication. Refuse concurrent or stale edits before writing.
Write the suffix except its last catalog word. Sync before writing that word, then sync again.
Only report the new digest after both barriers. The digest covers the old bytes followed by the suffix.
Keep the streaming hash from parent verification during preparation. Finalization leaves that state intact.
Continue with the suffix to avoid another full pass. Do not retain hash state across edits.
If a write or sync fails, try to truncate back to the original length and sync before unlocking.
If the process stops, a trusted old digest still selects the complete prefix with `source recover`.
Normal opens never guess which prefix to trust. The protocol coordinates participating writers, not external file replacement.

## Layout and publication

`std:storage/database` stores a sequence of FMDB generations. Each begins with magic, version 2,
generation length, new record count and catalog length in entries. All integers use little-endian u32.
Each new record contains a 32-byte key, byte count and payload. The catalog has one u32 record number per live object.
Record numbers span all generations. An unchanged object borrows its parent's number only if both key and bytes match.
For example, replacing one declaration can also replace its unit, syntax, file metadata, key group and program root.
The other files retain their records. The current catalog still costs four bytes per live object.

With `-o`, the checked edit writes the entire parent prefix and the new generation to a new path.
With `--in-place`, `database.append_indexed` allocates only the suffix for publication.
`database.commit_indexed` seeks to the end of the same locked file before writing.
Linux uses advisory flock. Windows locks the full byte range with LockFileEx. Other targets refuse the operation.
The normal reader verifies the complete file against an external digest. Only recovery accepts an authenticated prefix.
Keep that digest outside the database. The source inspector checks object headers and decodes syntax, without resolving symbols.
The generic catalog does not verify the semantics of its opaque payloads.

## Indexed edit measurements

Freeze the release driver from 372c9413 in version 2. Compare two release compilers on this same input.
The control uses the version 2 codec with the original full reader and byte comparison under lock.
The indexed reader uses the same generation encoder. Both change occurrence 1498943586339 from 64 to 128.
Use digest `012b8227ae363626f04449c105b30352699f2dad19ae8a57c636dfb9a21772e2` and snapshot
`d6596aaa02701cab08530bd493233aa8f154d0523a5da8243f761dee4e3f082c`.

Alternate order for eight pairs on Linux amd64 core 6. Copy the parent before timing the process.
Compare each child byte for byte after timing. Trace file reads and writes separately with strace.

| Metric | Full reader | Indexed reader |
|---|---:|---:|
| Bytes read from database | 178,873,918 | 89,436,959 |
| Bytes written to database | 86,379 | 86,379 |
| Median elapsed time (ms) | 1,334.5 | 1,292.5 |

The indexed reader won all eight pairs. The median paired reduction was 42.5 ms.
The index adds 75,892 bytes for 18,973 original records and 24 bytes for six new records.
The edit still authenticates the complete history and checks the program. These counts measure system calls, not physical disk traffic.
All 302,080 IDs across the four lists from `source show` retained their order.
The edited executable matched the text build. A second edit restoring 64 produced identical third generations with both readers.
The test in `tests/storage_database_index.fm` retires a payload larger than 4 MiB under a 128 KiB read budget.

## Measured compiler edit (version 1)

The first self-hosting database held 18,973 objects for 578 files in 89,361,067 bytes.
Two generations of the compiler built from that database alone matched the text executable byte for byte.
Changing `MAX_UNITS` from 64 to 128 added six records and 86,355 bytes.
The new generation contained a 20-byte header, 75,892 catalog bytes and 10,443 bytes of new records including their headers.
The parent extracted from the child matched the original file. The child executable matched the build of the exported text.

## Publication measurements (version 1)

Use the 578-file database from 372c9413. Its trusted digest is
`522f38f8630e1cb7a6605afe5bc583450d351c2bd60e627e9ed107bea2d39a2e`.
Edit integer 1498943586339 from 64 to 128 at snapshot
`178629e38840996dc513c3671f849afe2d8e1f4f94ced35c28ba1d804925e79e`.
Each trial starts with an independent copy prepared outside the timer.
Alternate command order for eight pairs on Linux amd64 core 6 with the same release compiler.
Compare each result against the complete child from 372c9413. Measure elapsed process time without tracing.

| Publication | Median edit time | Bytes accepted by file writes |
|---|---:|---:|
| New path | 1,676.5 ms | 89,447,422 |
| In place | 1,527.5 ms | 86,355 |

In-place edits won seven pairs. The median paired reduction was 108 ms.
An earlier version rehashed the parent after verifying it and won only two of six pairs.
Separate strace runs showed a write of 86,351 bytes, fsync, a write of four bytes and fsync.
These counts exclude standard output, filesystem metadata and device-level write amplification.
Both methods produced digest `7370ac9deedea971e8bd233481d7ede0d548e78ec0d129ac045786864a3cb77c`.

Inject EIO at each fsync separately and ENOSPC at the final write. Each failure restored the exact parent.
Inject a second EIO at ftruncate to force the recovery path. Kill the process at each fsync in separate runs.
In all three cases, `source recover` reproduced the parent byte for byte. No failed command printed a new digest.
Two simultaneous edits of the same parent produced one success and one lock refusal. The result matched one edit.
