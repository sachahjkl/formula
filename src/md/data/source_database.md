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

## In-place transactions

Opt in with `source edit --in-place`. Prepare a generation suffix from the authenticated immutable parent.
Do semantic validation before taking the writer lock. No transaction writes to the original records.
Take an exclusive nonblocking lock on the open database file. Keep the same handle until close.
Compare its exact length and bytes to the parent under the lock. Refuse concurrent or stale edits before writing.
Write the suffix except its last catalog word. Sync before writing that word, then sync again.
Only report the new digest after both barriers. The digest covers the old bytes followed by the suffix.
Keep the streaming hash from parent verification during preparation. Finalization leaves that state intact.
Continue with the suffix to avoid another full pass. Do not retain hash state across edits.
If a write or sync fails, try to truncate back to the original length and sync before unlocking.
If the process stops, a trusted old digest still selects the complete prefix with `source recover`.
Normal opens never guess which prefix to trust. The protocol coordinates participating writers, not external file replacement.

## Layout and publication

`std:storage/database` stores a sequence of FMDB generations. Each begins with magic, version 1,
generation length, new record count and catalog length in entries. All integers use little-endian u32.
Each new record contains a 32-byte key, byte count and payload. The catalog has one u32 record number per live object.
Record numbers span all generations. An unchanged object borrows its parent's number only if both key and bytes match.
For example, replacing one declaration can also replace its unit, syntax, file metadata, key group and program root.
The other files retain their records. The current catalog still costs four bytes per live object.

With `-o`, the checked edit writes the entire parent prefix and the new generation to a new path.
With `--in-place`, `database.append_generation` allocates only the suffix for publication.
The source reader still loads the parent. Under lock, `database.commit` reads it again in 16 KiB chunks.
Linux uses advisory flock. Windows locks the full byte range with LockFileEx. Other targets refuse the operation.
The normal reader verifies the complete file against an external digest. Only recovery accepts an authenticated prefix.
Keep that digest outside the database. The source inspector checks object headers and decodes syntax, without resolving symbols.
The generic catalog does not verify the semantics of its opaque payloads.

## Measured compiler edit

The first self-hosting database held 18,973 objects for 578 files in 89,361,067 bytes.
Two generations of the compiler built from that database alone matched the text executable byte for byte.
Changing `MAX_UNITS` from 64 to 128 added six records and 86,355 bytes.
The new generation contained a 20-byte header, 75,892 catalog bytes and 10,443 bytes of new records including their headers.
The parent extracted from the child matched the original file. The child executable matched the build of the exported text.

## Publication measurements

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
