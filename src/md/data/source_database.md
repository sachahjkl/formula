# One project file

Use the same file for work, inspection, compilation and transfer. A project can contain multiple generations.
Each generation uses an ordered catalog of immutable records. Never wrap a complete FMPK inside a database row.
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

Physical generations form a linear operation log. Revision parents form a directed acyclic graph.
FMDB is the only persistent revision store.
Keep local editing and undo independent of persistence. Read branch tips and ancestry from the authenticated file alone.
Use the same file for the packaged compiler, branch operations, recovery and direct builds.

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

### Generation history

Use the same verified sequence for the editor and `source history INPUT --syntax-digest PIN`.
List physical generations oldest first. Distinguish initial, edit, commit, amend, merge, branch, switch, save-draft and discard-draft.
Classify each row in the history verifier. Keep the revision and its logical parent separate from the previous workspace operation.
An amendment that restores identical program bytes still has a physical generation. Never group rows by snapshot.
Hash the successive byte ranges once. Finalize a copy of the running hash at each boundary.
Verify the last digest against the trusted pin and validate the whole chain before exposing any row.
Check every physical record length against the index, including records outside the catalog tails.
Reuse the preceding verified program and change only for the same key, address and length in immutable input.
An equal key at another address still needs verification. A separate copy can have damaged bytes.
Format each row into a reusable buffer before emitting anything. Keep the largest capacity for the output pass.
An allocation failure during formatting cannot leave an unfinished JSON array on standard output.
Emit one verified row at a time. Include the published description only on commit, amend and merge rows.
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

### Revision DAG and branches

Keep the physical log for recovery. Ctrl+H opens the revision DAG. Operations opens the log.
Use neutral paths and round nodes. Keep each revision on a single line without a card or side border.
Mark the active branch by name and a filled node. A double ring distinguishes a merge without relying on color.
Use color only for a specific operation or status. Do not assign a persistent meaning to a reused track.
Reserve horizontal space only for visible tracks. A compact window keeps keyboard navigation and a complete selected row.
One node represents one revision address. Each parent edge points to an earlier node.
Keep replaced revisions visible. Amend B to B2 on A: B and B2 both point to A.
Saving a draft, discarding it or switching branches adds no revision. The selected node can precede newer nodes.
An anonymous snapshot has no encoded parent. Do not invent ancestry from physical adjacency.

Start with branch `main`. Store branch events after the four workspace keys.
The event byte selects create (1), switch (2), rename (3), delete (4) or fast-forward (5).
Each event carries a nonempty UTF-8 name without control characters. Rename also carries the new name.
Rename keeps the tip and updates the active name when necessary. Delete requires an inactive tip reachable from the active tip.
Fast-forward advances the active branch to the named descendant. It creates no change or revision.
Ordinary workspaces end at the fourth key and advance the active branch. Branch names compare by exact bytes.
Create selects the current revision or any verified earlier revision. Switch selects the recorded tip of an existing branch.
Refuse duplicate names, unknown targets, redundant switches and branch operations during a saved draft.
Replay the events in order. Never infer a switch from a changed parent. Keep the active branch on each operation row.
Full inspection reports the active branch from this replay and both parent addresses. A commit carries no branch event.
Reuse the selected catalog's record numbers under the current physical stream and record count.
Authenticate the full input once. Resolve branch selection against verified operations without computing individual recovery pins.
Allow an earlier catalog only at a generation boundary in the same immutable allocation. Preserve the hash state of the complete file.
After a switch, Amend must still load the first logical parent's verified prefix.

Merge the named branch into the active branch. Use the active tip as first parent and the other tip as second.
Require distinct known parents and a unique best common ancestor. Reject unrelated histories, ambiguous bases and redundant merges.
Resolve addresses to verified revision indices once. `std:devenv/history` visits the highest pending index first.
All children precede their parents in this walk. A common ancestor dominates all its own ancestors.
Stop when only dominated entries remain. Reject a second undominated common ancestor.
Reuse one work array across the log. Clear pending marks on every exit, including ambiguity.
Build a dense node table in first-publication order. Resolve both parents before inserting a node.
Group branch tips by node in branch creation order. The worker borrows names until it copies the display rows.
Check edits against the ancestor by persistent identity. Reject changes that cannot be replayed without loss.
Independent copies must commute. Derive new identities from the operation and persistent source and destination IDs.
The physical node count changes when another branch adds a statement. It cannot identify a copy.
Reserve retired IDs too. Repeating the same copy at the same anchor must allocate distinct IDs.
When both sides contain the same copy, keep it once. Amending its description does not duplicate its effect.
Example: if both parents return 23 after copying an addition of 3, a merge returning 26 is incorrect.
The merge journal records the edits relative to the first parent. A later merge must replay only that contribution.
Walking both histories and concatenating their edits would restore copies removed by deduplication.
When the base is reachable only through the second parent, reconstruct both contributions and verify the first-parent journal.
Plan dependencies in reverse order. Evaluate earlier journals first. A long sequence of merges must not grow the call stack.
Check the merged program before publication. Keep the other branch at its tip. Reject amendment of a merge.
Compare the trusted physical parent under the writer lock. On conflict publish nothing.
Example: branch topic at A, commit B, switch to main, commit C, merge topic as M. M points to C and B.
Reopen the file, check both edges and branch tips, build M and recover each input independently.

### Description-only amendments

Verify the whole-file pin, snapshot, current head and file directory under the same lock as a code edit.
Reuse the program entries without decoding syntax. The command cannot change code or establish semantic validity.
On a 590-file compiler database (90,273,442 bytes), five runs on CPU 6 used fresh copies of the same named head.
With release compilers, median elapsed time fell from 592 to 301 ms. Maxima were 595 and 316 ms.
Both paths appended 77,262 bytes and produced identical files. The measurement includes both syncs and excludes copying the input.

### Automatic draft saves

Only an in-place editor with a verified base can schedule a save. Opening or browsing a project must leave it untouched.
Track input changes independently of the durable draft sequence. Include the description, pending field, selection and working cursor.
After a gesture, Undo or Redo, save the new cursor with the complete gesture list. Preserve Redo after a restart.
If the user clears the last pending field, save the cleared state when a previous save can restore obsolete input.

Use one writer. Coalesce typing for 500 ms after the last edit. Under continuous input, checkpoint at least every five seconds when idle.
Use monotonic time on the worker. Ctrl+S bypasses the delay. Never append unchanged automatic snapshots on ticks.
Send an immutable snapshot. The worker must not borrow a mutable text field while the editor accepts input.
An in-flight save must leave the projection, text, focus and selection usable. Keep result storage separate from visible buffers.
Return the confirmed pin even if the user has typed again. Mark Saved only when the confirmed input number is still current.
Example: save `12`, type `x` during the write. Acknowledge the first pin, keep `12x` dirty and save it next.

Serialize Commit and Amend with saves. A successful publication invalidates pending requests for its old base.
If the physical parent changes, keep the local input and stop automatic retries. Preserve the existing recovery diagnostic.
On a native close request, flush the latest pending input. Keep the event loop responsive until the worker confirms publication.
If the write fails, keep the window open and offer retry or explicit exit without saving. A forced process exit can lose unconfirmed input.
An explicit exit without saving ends a verified in-place session successfully, even after a rejected edit.
A failure to open, load or restore the editor still returns a failure status. Without explicit discard, a rejected edit needs a confirmed draft.
Test deadlines with an injected clock. Hold a save in flight while typing, pasting and selecting a multibyte character.
Check the recovered draft, the published executable and the operation log after each transition.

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

FMDB places one little-endian u32 offset per new record between the last payload and the catalog.
Offsets are relative to the generation start. The first is 20. The next offset or the index start bounds each record.
Check every offset against the physical record boundary and each stored length against the indexed span.
The catalog still names records by global number. No later generation duplicates the index of earlier records.
Read the headers and indexes before selecting the current records. Never trust a count or extent before checking it.
Keep opaque records ordered by the last catalog. Skip retired payloads in the working set.

Expand each verified catalog run once. After resolving the last offset, reuse the offset table for one-based entry positions.
Use the first key word to select a slot and compare all 32 bytes on a collision.
If collisions exhaust a linear probe budget, sort all keys. Opaque keys can share an arbitrary prefix.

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

The index stream starts with the ASCII bytes `FMDB v3 index` without a terminator. For each generation,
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
Keep one slice per staged suffix. Check the remaining file size before each advance.
Join the slices once at their exact total length. A single step can publish its suffix directly.
Size the shared metadata buffer for the largest resource table, operation table or file key group.
If the configuration needs more space, rewind scratch storage and grow the buffer. Keep one encoder for its variable fields.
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

`std:storage/database` stores a sequence of FMDB generations. Each begins with magic, version 3,
generation length, new record count and a tagged catalog count. All integers use little-endian u32.
Each new record contains a 32-byte key, byte count and payload. The catalog stores record numbers or contiguous ranges.
Record numbers span all generations. An unchanged object borrows its parent's number only if both key and bytes match.
For example, replacing one declaration can also replace its unit, syntax, file metadata, key group and program root.
The other files retain their records. Their consecutive record numbers can share a single catalog range.

With `-o`, the checked edit writes the entire parent prefix and the new generation to a new path.
With `--in-place`, `database.append_indexed` allocates only the suffix for publication.
`database.commit_indexed` seeks to the end of the same locked file before writing.
Linux uses advisory flock. Windows locks the full byte range with LockFileEx. Other targets refuse the operation.
The normal reader verifies the complete file against an external digest. Only recovery accepts an authenticated prefix.
Keep that digest outside the database. A new pin can authenticate damaged bytes.
Before reporting an index digest, full inspection verifies the active catalog with the source codecs.
Each file range must contain the referenced syntax and optional unit in physical file order.
The unit must name exactly the preceding declarations in order. Gaps and spellings must account for the syntax source length.
Use physical origins for syntax and units. A moved declaration can retain an identity from another file.
Discard temporary data after each file. Do not reconstruct text or resolve symbols.
Selective inspection checks only the index and the records needed to reach and decode the selected syntax.
The generic catalog does not verify the semantics of its opaque payloads.

The storage library uses a file operation table so simulation does not add a compiler or service dependency.
A supplied provider owns every operation on its handle, including rollback. Only a nil provider uses native I/O.
Indexed reads, selective reads and catalog-tail reads share positional I/O and reject invalid transfer counts.
Keep the provider and its state alive with the selective index for later slot reads.
Opening the selective index reads only generation metadata and the root key. Catalog tails require authenticated input.

Select the catalog input by type. An in-memory catalog borrows byte ranges. A file reader checks the file size and owns each range.
A runtime choice made `formula explain` report file access for both paths. The allocator can still have unknown effects.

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

## Compact syntax tokens

The syntax record (role 16) encodes the tokens and nodes of one file in encounter order.
The eight header fields keep their layout. The options contain only the existing syntax flags.
Use one representation without a format marker or a reader for earlier development bytes.

The first token byte stores the category code minus 0x200 in bits 0 through 6.
Bit 7 signals an identity delta. The expected local ID is zero for the first token and the previous local ID plus one after it.
Predict the next ID even after an explicit ID. A transfer can shift a run of sequential IDs away from their slots.

The second byte stores the gap from the previous token end in the low nibble and the length in the high nibble.
The first gap starts at byte zero. A nibble stores values 0 through 14 directly.
Nibble 15 signals an extension. Store the signed gap as ZigZag ULEB128 and the length minus 15 as ULEB128.
A signed gap preserves overlapping or out-of-order spans. Append any identity delta as ZigZag ULEB128 after the geometry extensions.
Reject overlong varints, redundant gap extensions and explicit zero identity deltas.
Check the span and ID bounds before adding each delta. Keep the existing identity, reference and expanded size checks.
One file provides all the state that a selective reader needs.

For nodes, reference a local table of category and field-mask pairs in order of first appearance.
On the 1,369,815-node corpus, direct packed category and mask values would use 4,091,777 bytes.
The table and its references use 1,485,963 bytes, including the table count for each file.
Use three bytes per pair so decoding a shape requires one indexed lookup.
The mask depends only on the fields and their defaults. It does not duplicate the language's operand rules.

Predict token, start and end from the last nonzero value of each field. Predict operands, next and attributes from the current slot.
Store the signed deltas as ZigZag ULEB128. Store an explicit identity and nonzero flags as ULEB128.
Check reconstructed values before applying the existing reference and graph checks.

A present field must differ from its default. Check that when reading the field. Omitted fields already have their defaults.
The decoder checks token bounds and categories while consuming the stream. Track identity density in that pass. Encoding still validates the caller’s arrays.
Decode fields directly into the node. Omitted fields keep their defaults without building a second array of widened values.
Prepare the outgoing edge mask while checking each node. A leaf requires no traversal.
Check every incoming attribute link against the target category even if the traversal already finished that target.
For an authenticated and validated record with implicit identities, every link is already a checked array slot.
Copy those slots directly into the compiler. Explicit identities still require a mapping. A caller supplying raw syntax must also pass the range checks.

### Token measurements

Freeze the same 596-file release compiler tree with each codec. Only the syntax codec differs between the two builders.
Both use FMDB v2 catalogs.

| Metric | Fixed tokens | Compact tokens |
|---|---:|---:|
| Token bytes | 28,215,684 | 4,128,351 |
| Syntax record bytes | 44,554,734 | 20,467,401 |
| Database bytes | 90,727,325 | 66,639,992 |

Both files contain 2,015,406 tokens and 1,369,815 nodes. The average token record is 2.048 bytes.
The database saves 24,087,333 bytes. Every other role keeps its previous size.
An independent reader compared every token field and verified that the node streams are identical.
Full inspection gives the same counts, and selective inspection of file 349 gives the same report.
The release builds from the two databases are identical byte for byte.

## Self-contained catalogs in FMDB v3

Use a 20-byte header and relative record offsets.
A save that changes two records must not repeat thousands of consecutive physical numbers.
Keep each catalog independent so recovery and branch selection never need a chain of differences.

The last header word selects one of two encodings. With bit 31 clear, it counts physical record numbers in caller order.
With bit 31 set, the low 31 bits count pairs of little-endian u32 values.
Each pair gives the exclusive logical end and the last physical number of one ascending contiguous range.
For example, numbers 0, 1, 2, 8, 9 become (3, 2), (5, 9). The first logical start is zero.
Logical ends must increase. Check both ends of each physical range against the records available at this generation.
Each new record must occur once, in publication order. Reject split adjacent ranges.
Use maximal ranges only when two words per range cost strictly less than the dense catalog. Ties stay dense.

The final word still selects the root. The preceding logical end gives the expanded count for a range catalog.
Locate any tail slot by its logical end. Validate prior catalogs without allocating their expanded copies.
Keep the public in-memory catalog dense. Hash the exact header, offsets and encoded catalog in the `FMDB v3 index` domain,
then the root key. Full pins still cover every byte. Size publication from the actual physical numbers before allocating.
A reservation without physical numbers can only give a dense upper bound. Size a replacement from the retained prefix
and its new record number so a saved draft leaves exactly enough space for discard.

### Storage measurements before compression

Freeze the same release driver twice with `FORMULA_ROOT=.`. The original v2 pin was
`074b8bfe7418d99eac340a96ba9f62a56b755aae57418525e67420a0029e8f54`.
The 596 files contain 2,015,406 tokens and 1,369,815 nodes. The 615 exported files total 11,043,754 bytes.
Use the [branch example](../../../docs/structured-source.md#branch-and-merge-in-one-database) through the merge.
Before applying a rename, type `analyzer_registry_changed` in the first field. Wait for the first confirmed draft.

| Bytes | Original v2 | Compact v3 |
|---|---:|---:|
| Initial database | 90,723,698 | 34,296,189 |
| Declaration objects | 42,948,694 | 10,685,690 |
| Syntax objects | 44,554,734 | 20,467,401 |
| Database after the merge | 92,630,296 | 34,909,350 |
| Additional bytes for the draft | 77,681 | 829 |

The initial catalog shrank from 77,180 bytes to eight. The draft catalog used 344 bytes after the two independent renames.
The exported files matched byte for byte. The original and merged release executables each matched their respective v2 builds.
Recovery reproduced all seven prefixes through the merge.

Before the catalog change, the two codec changes alone reduced the database to 34,373,361 bytes.
On Linux amd64, build the release driver with `--threads 1 --cache never` on CPU 6.
Alternate the two readers after one warm-up pair. Across nine pairs, the medians were 5,105 and 5,101 ms.
Machine load varied too much to infer a time improvement. A separate pair retired 18,284,696,249 and 15,824,991,617 user instructions.

## Compression and compaction

Keep the address of the uncompressed FMSO. For roles 3, 16 and 20, encode each object as an independent LZ4 block.
Keep the compressed form only when the complete stored record shrinks. Verify the stored block before allocating its output.
Check the expanded length and canonical address before exposing the object. Selective reads need no preceding block.

On the same 596 files, compact node shapes reduced the database from 34,296,189 to 24,410,602 bytes.
LZ4 reduced it to 15,674,687 bytes. Of 19,295 objects, 8,531 shrank. All canonical addresses matched.
Across nine paired runs, median creation rose from 1,366 to 1,462 ms and loading from 303 to 330 ms.
In a separate nine-pair build comparison, medians were 1,807 and 1,802 ms. These timings do not establish a compilation speedup.

Compaction writes a separate database. Preserve revisions, change IDs, branches and the active draft, including Redo.
Drop superseded draft saves. Restart the retained draft sequence at one and rebuild physical links and catalog offsets.
Compare output sizes with and without global deduplication. Reusing an old number can split a contiguous range.
If there are no obsolete drafts and neither layout saves space, keep the input bytes.
One compiler history fell from 21 to 9 generations and from 15,936,196 to 15,875,057 bytes.
Repeating the operation produced identical bytes. Recovery pins for the original prefixes still require the original file.
