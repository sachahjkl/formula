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

The first catalog is a linear history. Branch publication, concurrent writers, reclamation and a graphical inspector
require separate tests. The directory history remains in use until their guarantees have equivalent coverage.

## Layout and publication

`std:storage/database` stores a sequence of FMDB generations. Each begins with magic, version 1,
generation length, new record count and catalog length in entries. All integers use little-endian u32.
Each new record contains a 32-byte key, byte count and payload. The catalog has one u32 record number per live object.
Record numbers span all generations. An unchanged object borrows its parent's number only if both key and bytes match.
For example, replacing one declaration can also replace its unit, syntax, file metadata, key group and program root.
The other files retain their records. The current catalog still costs four bytes per live object.

The checked edit writes the entire parent prefix and the new generation to a new path.
This keeps the input intact but still copies the old bytes. It does not provide in-place commits or writer locking.
The normal reader verifies the complete file against an external digest. Only recovery accepts an authenticated prefix.
Keep that digest outside the database. The source inspector checks object headers and decodes syntax, without resolving symbols.
The generic catalog does not verify the semantics of its opaque payloads.

## Measured compiler edit

The first self-hosting database held 18,973 objects for 578 files in 89,361,067 bytes.
Two generations of the compiler built from that database alone matched the text executable byte for byte.
Changing `MAX_UNITS` from 64 to 128 added six records and 86,355 bytes.
The new generation contained a 20-byte header, 75,892 catalog bytes and 10,443 bytes of new records including their headers.
The parent extracted from the child matched the original file. The child executable matched the build of the exported text.
These sizes describe file growth, not bytes written by the command.
