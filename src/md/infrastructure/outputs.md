# The outputs

## Purpose

This file says what the compiler gives, what the build program writes, and how a module runs on a Linux host.

## Native images and WebAssembly

A native workspace and a direct build can use the same writers because they supply the same `image.Image` from `std:binary/image`.
It records bytes, rebases, references, procedures, globals, exports and line information.
Keep target and library selection in the compiler. Keep native file layout in `std:binary`.
The workspace passes references as `u32` triplets in place, kind, target order.
The image module owns that layout and can expose complete triplets as a typed view with the same alignment as the words.
The view shares the input storage. Reject a partial triplet before any writer uses the view.
Use the same check when counting imported pointers. Count in words to avoid an intermediate byte length on a 32-bit host.
The image gives the required base alignments of the constants and writable data in bytes.
An offset inside either region is relative to that region. A writer must preserve its alignment when it places or merges regions.
An alignment request belongs to a single slot. The end offset includes all preceding slots and their padding.
Identify the slot in an alignment error and the region in an offset error.

An imported variable denotes storage owned by another image. A local zero-filled copy silently changes both its value and its address.
For example, passing a local zero to CoreText in place of `kCTFontURLAttribute` loses the file URL of a font.
Keep each reachable import in `Image.foreign`. A procedure owns a stub. A variable has `image.FOREIGN_DATA` in place of a stub.
Direct builds and child workspaces publish the same order and the same names. Imported storage has no `global_place` in this image.
Only the native writer knows the final address of the import table. A reference to a variable names its index in `Image.foreign`.
The generated code reads the address from the loader's slot. A subsequent load or store accesses the variable itself.
This distinction also preserves aliases, address comparisons and updates made by the library.
An AMD64 reference reserves `MOV` to load the address through the GOT or IAT.
Only the COFF writer changes it to `LEA` for storage in another object (`#foreign _`).
A workspace can feed both writers. Keep its input bytes unchanged.
Keep instruction validation in `std:arch/amd64` so the ELF and PE writers agree on the displacement field.
Reject a foreign thread-local variable when the target has no external TLS model. Local TLS would address the wrong thread block.
An initializer that needs an imported address must execute at startup unless its output format can relocate the pointer directly.
The checker rejects an imported address in a constant, including a field or element of a constant aggregate.
The loader's address is unknown during constant evaluation. A zero field or a reference to local storage gives a different value.

An object without startup can initialize a mutable pointer or view of external storage at link time.
Use the same address rules for `&`, array views and `raw_data`. A view changes the addend and records its length.
Keep the symbol and field or element offset separate until the writer knows the linker's representation.
An `image.IMPORT_POINTER` record names the pointer's place in writable data and an index in `Image.foreign`.
The 64-bit little-endian word at that place holds the addend. It occupies space even when the addend is zero.
The compiler emits both imported pointers and local rebases in increasing address order.
The shared image reader merges the lists by address. It rejects out-of-order or overlapping words, including a rebase after the last import.
Each writer checks the section and target constraints of its format.

ELF moves the addend into the `R_X86_64_64` relocation. Mach-O and direct COFF references keep it in the word.
In COFF an import library for a DLL exposes the address of the import slot. A pointer to that slot denotes different storage.
Require startup for that case. An executable with startup keeps its normal initializer and reads the loader's slot at runtime.
Keep these link-time addresses out of immutable constants, compile-time execution and thread-local storage.

The [Darwin writer](darwin.md) consumes the same image for a Mach-O object and a signed executable.
The child workspace owns its deployment version, thread storage and hosted entry.
The build program can run on a different system. Reading these values from its target gives the wrong load commands.

The root `build.fm` compiles `src/driver` in a workspace that inherits the selected target.
Its headless path selects Mach-O on Darwin, PE on Windows and ELF on Linux.
On Darwin the root program and a direct build must produce the same bytes.
Keep the code of implicit platform modules in both executables. Omit their local procedure names
from both symbol tables. An explicit import makes the module visible again.
An empty driver misses this difference because it never calls the system failure handler.
Keep the pack entry points [outside the root module](../features/analyzers.md) and use the same
[body checks](../features/metaprogramming.md) so both builds assign the same order to specializations.
The regression uses a small driver to test the writer without interpreting a compiler self-build.

Native images and Wasm use the same reachability walk. Allocate one mark per symbol.
The roots can also include the startup procedure. Widen the symbol count before adding this slot.
At the last 32-bit count, adding first gave the native writer empty tables.

For a native relocation, take procedure membership from the procedures emitted for this image.
The list includes foreign stubs, cached bodies and serial retries. Its entries survive the release of worker storage.
Reachability requests emission. Only a successful emission publishes a place, which can be zero.
An empty `#abi(abi.Naked)` body can occupy zero bytes at that place. Its address remains a valid relocation target.
Keep its symbol in ELF and COFF objects. A caller in another object resolves an exported name even when it marks an empty range.
Identify the object entry by its procedure, not by its offset. Several empty procedures can share the entry's address.
Each keeps its own name. Only the entry can receive the internal name used by the startup code.
`image.Procedure.name` holds the output name, including any `@(link_name)` the checker resolved.
An image constructed by a library caller follows the same rule. A second name once let the global symbol and its debug record disagree.
Use the output name when reserving and emitting exported symbols. Apply the startup rename to local symbols and their debug records together.
Do not invent an instruction or a source line for that range. A foreign declaration still has no local definition.
If the unit has no subprogram entries, its DWARF abbreviation declares no children. Omit the terminator for a child list in that case.
An external declaration ending in `---` needs the same import and stub as a declaration inside `#foreign _`.
An object names the external symbol. An executable must resolve it through the target linker.
Treating a missing body as a local definition once gave unrelated declarations the same address at the start of the image.
Never infer membership from a byte count or a place left in a symbol by an earlier image.
Check the same membership before applying a code reference, a jump table entry or a pointer in read-only or writable data.
If the symbol has no place in this image, reject the relocation before writing the field or recording a rebase.

On Linux amd64, `commands.emit_linux_executable` selects `elf.executable_file` for a standalone program.
For system imports, `commands.link_linux_executable` resolves the libraries and calls `elf.dynamic_executable_file`.
Windows uses `pe.windows_file`. Relocatable objects use `elf.object_file` or `pe.object_file`.
Modus modules use `std:binary/modus`.
Each native writer owns its section placement rules. The compiler places regions before it resolves any image references.
Formats with a static alignment limit reserve one byte for an addressable empty object. Its address must belong to its region even at the end.
Startup can leave the backing storage of a slice in writable data. Align each static slot and its block before placing that region.

The static Linux amd64 executable keeps its code at `elf.IMAGE`. Place each data region at an independently aligned virtual address.
Start writable data after read-only data, including its padding. Load segments keep page congruence between file offsets and virtual addresses.
The fixed virtual addresses supply higher alignment. Keep the existing layout for alignments up to one page.
The largest alignment is 1 GiB. The next power of two leaves no room for a full aligned slot in the signed 32-bit image span.
For alignments above one page, check the span after placing both regions. Keep the signed displacement checks for each reference.
The static writer checks the input region addresses. The executable prefix and symbol storage bound stay the same.
Use the same placement for a Linux amd64 workspace and for executables with system imports.
Dynamic tables precede the code and vary with the imports. Move the complete image by a multiple of
the largest section alignment from its static position. This preserves both section alignments and every
internal displacement. Keep page alignment when neither section needs more.
Modus modules retain their page placement. An ELF object leaves placement to the linker.

An amd64 PE executable uses the greater of 4 KiB and its two data alignments for all section boundaries and the first section RVA.
Moving the entire flat image by the first RVA preserves the relative references that the compiler already resolved.
Keep file alignment at 512 bytes and base-relocation pages at 4 KiB.
The preferred image base and loader rebasing guarantee alignments up to 64 KiB.
The [PE format](https://learn.microsoft.com/en-us/windows/win32/debug/pe-format) limits the mapped image to 2 GiB, including sections added by the writer.
A Windows workspace uses PE placement. Its caller can select COFF, whose writer checks the stricter alignment limit.
COFF uses its alignment flags to tell the linker how to place `.rdata`, `.data`, `.bss` and `.tls$M`.
Keep the 16-byte minimum and reject requests above the 8192-byte limit of those flags.
The PE TLS template has its own 64-byte limit.

The Linux amd64 ELF object writer keeps the image constants in one section.
If a constant holds an absolute address, emit `.data.rel.ro` and `.rela.data.rel.ro`.
The linker can then apply load-time relocations and protect the constants with RELRO.
A PC-relative jump table needs no load-time relocation. It alone leaves `.rodata` and `.rela.rodata` unchanged.
Reclassify the section in place. Keep section indices, offsets within the image and relocation addends.

The line table names instructions inside a source procedure. Its last line stops at the end of that procedure.
Alignment bytes, foreign stubs and the C startup code have no Formula source line.
A single DWARF sequence for all of `.text` assigned the last line to the return address in the C startup code.
Use a separate sequence for each procedure with source rows. Reset the DWARF state at each start.
The object keeps a relocation for each start. The executable resolves the same addresses directly.
CodeView and DWARF select rows by the same half-open interval. Only the rows have a guaranteed address order.
The native PDB reader in LLDB skips `S_GPROC32` with type index zero. It can stop at the right address and still lose the procedure name.
An image carries names and lines without source signatures. Use one empty CodeView procedure type for the line tables.
It carries no argument or result information. Do not use it to reconstruct a Formula call.
CodeView stores the line in 24 bits. Two numbers in that range are stepping directives (`0xf00f00` and `0xfeefee`).
Refuse an unrepresentable source line, including a declaration without statement rows. Truncation mapped line 16,777,216 to zero.
An aligned symbol or type record must fit the CodeView limit of `0xff00` bytes.
An oversized procedure name once wrapped the length and made the next record unreadable.
The Modus debug file uses the same file indices for declarations and rows as the two object formats.
A generated procedure can have a symbol and no declaration file. Keep its file index at -1 in the image.
Omit the declaration location from its DWARF entry. Do not invent a CodeView line for it.
Store the absent file as 0xffffffff and the absent line as zero in the Modus debug file.
File zero identifies the first real file. Assigning it to a generated procedure sends the debugger to unrelated source.

WebAssembly needs structured control flow and function indices.
The `freestanding-wasm64p32` target uses `formula:backend/wasm` to encode the checked IR directly.
If the module needs initialization, its start function runs global initializers and `@(init)` procedures at instantiation.
The backend imports functions. It has no binding for storage in foreign linear memory.
Reject a reference to a foreign variable when the output needs its address, including in the start function.
Address zero cannot stand for an unresolved import.
When the prelude type table is reachable, reserve its global in the active data segment.
Both writers use [the same descriptor table](../features/runtime_type_info.md) and a private view of the image constants.
The checked program owns the diagnostics and the original constant objects. Neither writer changes their bytes.

| Output | Who writes it | User |
|---|---|---|
| A module | `std:binary/modus`, the one writer of the format, which modus imports (step 5 of [backends.md](backends.md), landing 7): `formula build --target modus` and `std:binary/module_image` of a build program write through it | modus, and a Linux host through the ELF wrapper |
| The debug object of a module | The writer of modus, `modus:contract/debug_object`, translated, run by the build program | The stop reports and the debugger of modus |
| The ELF wrapper of a module | A source module of formula, run by the build program | A Linux host: the tests of the compiler, the host tools |
| An EFI application (PE32+) | `library/binary/pe` (`std:binary/pe`), run by the build program | The firmware: the boot program of modus |
| A Windows executable (PE32+ `.exe`) | `std:binary/pe` with `std:sys/windows` for a direct build or a build program | Windows amd64 console and GUI programs |
| A standalone Linux executable (ELF64) | `std:binary/elf` | Linux amd64 programs without a dynamic loader |
| A dynamic Linux executable (ELF64) | `std:binary/elf` writes the image for the compiler or a build program | Linux amd64 programs with shared libraries and a dynamic loader |
| A Darwin executable (Mach-O) | `std:binary/macho` for a direct build or a build program | Darwin arm64 programs |
| A relocatable object (ELF64, COFF or Mach-O) | `std:binary/elf`, `std:binary/pe` or `std:binary/macho` | Linkers and tools that read object files |
| A WebAssembly module | `formula:backend/wasm` | WebAssembly runtimes |

An object without `main` uses each concrete procedure and global of the root module as a reachability root. A top-level `#run` does not change those roots or suppress the object writer.

On a procedure, an explicit `@(export)` promises a global definition to the object linker.
If an emitted import takes that name, the compiler reports E7105 at the export declaration and does not write the object.
The object writer can return the index of the first displaced procedure from its symbol table after filtering and transforming imports.
ELF and COFF reserve imports in a separate table. Mach-O keeps imports and definitions in one table.
Only the Mach-O writer interprets the range of import indices in that table.
COFF emits `ExitProcess` for hosted startup and `_tls_index` when the object has thread-local storage.
Mach-O emits `_tlv_bootstrap` for thread-local storage. ELF has no synthetic object imports.
Startup definitions and names reserved for the runtime do not count as imports unless the writer emits them as undefined symbols.
`image_is_library` permits implicit exports only when the image has no entry or explicit export.
`procedure_is_global` uses that decision, and `image_record` excludes imports and the hosted entry from the export flags.
The compiler can therefore test only the reported procedure for `@(export)`: explicit and implicit exports never coexist in its image.
The optional result does not change symbol precedence or the bytes a writer returns to a direct caller.

Select the startup procedure once per native image. Layout, lowering and the merge of worker data must use the same symbol. An object without `main` is a library. Calling a procedure named `entry` in that library must not reset its globals or static locals. A build program can use a parameterless `entry` in a workspace without `main`. A Modus module has no startup procedure.

Without a startup procedure, fold checked initializers to values and constant objects without resolving names or executing code again. Materialize slice backing in the initialized part of writable data. Use the same relocation records for initializer values and constant objects. Reject an initializer that needs execution. Substituting zero changes the first read.

An object or a child workspace without startup can store the program's context defaults in initialized writable data, as a Modus module does.
`context_default()` and `push_context()` can read those defaults on the first call from C.
Fold the program defaults with the static initializers. Use their data relocations for pointers, including the program's assertion handler.
The startup procedure still owns context initialization when present. Its writable record can start zeroed.
Publish the writable record's image offset separately from the read-only zero record. Report -1 when a record has no place.
Use the same offset contract for a direct object and for the child workspace. Writers cannot infer the writable record's place from its bytes.

A reachable deferred aggregate folds with the same checked bindings as a static global initializer. Use the named constant's checked type to realize a byte slice from an untyped string. Read the stored value and retain its backing and offset. A loaded file has one writable allocation, even when it is empty or a view starts inside it. Aggregates that the image does not reach stay deferred.

The checked program owns the constant objects that exist before image generation.
One image borrows those object IDs and owns the objects it adds for initializers, context defaults, constant arrays and runtime type descriptors.
Materialize them in a private view of the checked program. Keep the existing IDs as a read-only prefix.
The prefix includes unused slots linked by the checker's probe allocator. The image must not write these links.
Start with empty free lists so the first append detaches the image's table, even when the checker has spare slots.
Keep that view until the last relocation has its target. The output contains bytes and relocations, never references into the private tables.
Discard the view on success and on refusal. A second image of the same program starts with the original objects and type IDs.
If the header allocation fails, the view is nil. Its destructor accepts this result so both paths can share one cleanup.
Do not reset the program arena. The program can still own diagnostics, line indexes and the checked declarations in that arena.
Report a storage refusal to the program that requested the image. Never substitute a missing name, an empty result or an initializer that needs execution.
WebAssembly writes the descriptor table while the checker suppresses speculative diagnostics from lowering.
The image writer must still report its own refusal once. A failed scratch allocation need not set a refusal in the private constant view.

Emit string and slice addresses from the text descriptor, even when the visible length is zero. Only a `cstring` needs a NUL after its visible bytes. It can borrow a file's terminator at the end of the file. An earlier range uses a separate terminated copy.

Fold a fixed `len` from the checked type. For a type operand, read the type in its binding because the operand itself has type `typeid`. Count declared enum members and use the element or lane count of a fixed array or SIMD type. A fixed length never needs the operand's value.

If no IR entry initializes the global storage, the image stores static initializers for globals and `@(static)` locals in its initialized data prefix. Use the checked aggregate defaults for omitted fields and elements. An explicit field or element replaces both the default bytes and their relocations. For a structure-of-arrays layout, place each field of an explicit element in its column. Read saved `#run` values during emission. An IR entry keeps responsibility for initialization when present.

## Native image bounds

Compute each aligned extent before storing it in the image's 32-bit offsets. Check the writable data, thread-local block and page-aligned image separately. The zero tail needs no initializer buffer.

Each code patch contributes at most one rebase or one code reference. Each data relocation contributes at most one rebase. Reserve these bounds before applying patches. Losing a rebase after an allocation failure leaves an invalid pointer in the image.

Check each relative displacement against its signed field at its actual origin. A large zero tail does not make an earlier reference invalid. For a relocatable object, the linker decides the distance between sections. The compiler checks references it resolves within a section.

The Windows entry stub follows the zero tail. Use the same entry references to check that distance before allocating the image and to write the stub. The PE writer checks the references to its own sections after it places those sections.

The static and dynamic ELF writers check the signed fields they resolve. These include startup references to program data, offsets from the thread pointer, and jumps through the import table. Measure each distance from the instruction that uses it. Keep ELF segment sizes independent of the range of an instruction.

Startup temporaries can back a global slice after startup returns. Keep their full type alignment inside the
block, align the block within writable data and propagate its requirement to the image. A stack alignment
limit does not apply to static storage.

## Relocatable ELF data

The linker chooses each section address independently. Carry the image's two base alignments in `sh_addralign`,
including for zero-filled data and constants that need relocations. Keep the file compact: padding a file offset
cannot constrain the address chosen by the linker. Reject invalid requirements before writing the object.

## Native Linux programs with system imports

Use the static writer unless the executable reaches an imported procedure or variable. For native Linux
amd64, resolve system imports against the target glibc tables. Read third-party
exports from the shared objects in the configured search path.
Record each symbol's kind with its version. A procedure and a variable with the same spelling require different machine instructions.
Accept default-visible object definitions in valid allocated sections without thread-local storage.
Exclude absolute version labels and non-default versions.
If an object has a default version, record it in the executable to select the same definition at run time.
Reject a mismatch at link time. Never use the host's current exports to fill gaps in the target ABI.
Reject missing symbols before writing the file. The compiler and build programs share the
dynamic ELF writer. Neither an external linker nor C startup objects are required.

For a named import, check the export in the declared shared object. A global search
let `cos` declared in libc bind to libm and hid incorrect bindings from the author.
Only an unnamed import can search the default libraries. The C startup adapter
requires `__libc_start_main` from libc independently of the user's imports.
Checking an export at link time does not control ELF symbol interposition at run time.

### Linux amd64 compatibility target

Qualify glibc 2.28 separately from the Linux 4.18 kernel floor. Neither floor
implies the other. Keep standalone executables free of a loader and shared objects.
For hosted executables, expose the glibc floor through `target.GLIBC_MINIMUM`.
Changing `target.OS_MINIMUM` does not select a different glibc.

The host's default symbol version can be too new. For example, on amd64 glibc 2.44
exports `__libc_start_main` at both GLIBC_2.2.5 and GLIBC_2.34. The latter is the
current default. A former default can have a different calling contract. Select
the default for the target ABI by architecture, SONAME and symbol, including
Formula's startup imports. Record that choice in the ELF version tables.
Reject missing versions at link time. Do not patch a finished executable.

On glibc 2.28, dynamic loading and POSIX threads need libdl and libpthread.
Newer hosts can supply those symbols in libc and ship empty compatibility libraries.
Checking only the current host cannot establish which library supplied an older ABI.
Verify the loader path, search paths, required libraries, versioned imports and CPU
requirements of the final ELF on both the minimum and a recent system.
Check third-party objects and runtime-loaded drivers independently.

Revision `8b421834` ran on the Rocky Linux `4.18.0-553.201.1.el8_10.x86_64` kernel
with the Debian `2.28-10+deb10u1` loader and libraries. A recent NixOS host built the executables.
The standalone fixtures had no interpreter or library dependencies. The hosted fixtures exercised
`getenv`, `statx`, `cos`, dynamic loading, initializers, argument passing and thread-local storage.
The thread tests passed with both raw Linux threads and `libpthread.so.0`.
The guest rebuilt the release compiler from text and a portable FMDB at one and sixteen threads.
All four outputs matched the host compiler byte for byte with the implicit Linux minimum.
This tests the distribution kernel, including its backports. It does not qualify every driver or third-party library.

Use the default procedure and object exports of the target distribution, indexed by architecture,
SONAME and symbol. For amd64 the reference is Debian 10 libc6 2.28-10+deb10u1.
Only the defaults in that reference define the target contracts. Older non-default
aliases, private exports and versions found only on the build host are not candidates.
Keep the four system libraries separate. A modern loader can satisfy a versioned
libdl or libpthread reference from libc even when the compatibility object has no code.
`std:sys/linux/glibc` owns the portable tables, row validation and lookup.
The linker selects the target and minimum. The generator and `formulatool check` share the row validator.
Use `#load` so table edits invalidate cached analyzer drivers like other file inputs.
Validate at generation and repository check time so importing the tables does not execute `#run`.
For E7060, distinguish the target's system exports from libraries found on disk.
Changing the search path cannot add an export to the target's glibc tables.

The linker passes a version string for each selected procedure to the ELF writer.
The writer also takes a separate version for the implicit libc startup procedure.
It assigns version indices per library and version in first-use order. Unversioned
third-party imports keep the global index. Static files need no version tables.

### Native startup

The loader owns the thread pointer. Describe Formula's zero-filled thread block with
`PT_TLS`. Pass the same C entry adapter as an ELF object to `__libc_start_main` so libc
initializes the environment before initializers, `getenv` and library loads. A workspace
with an explicit entry can still start without libc.

When the program reads `posix.environ`, static ELF startup finds `envp` after the null
terminator of `argv` on the initial stack. Dynamic executables and objects use the
third argument of C `main`. The seed passes only the original argument vector to
`src/bootstrap`, so that entry derives the environment before it calls the compiler.
An impure build script runs as a separate executable with the same startup rules.
A pure build script names its entry after compilation. The workspace reports the
argument initializer and environment slot by offset to avoid collisions with user
symbols. Both ELF writers use the same startup code for an explicit entry.

Keep the interpreter and its libc together. The package specifies both paths with
`FORMULA_LINUX_INTERPRETER` and `FORMULA_LINUX_LIBRARY_PATH`. Local compilers can read
the same environment variables. On NixOS, obtain the store interpreter from the ELF
header of `/bin/sh` when neither is set. Include the configured library path in
`DT_RUNPATH` for libraries loaded at run time, including Vulkan.

The host libraries and loader are outside the build cache key. Do not cache their output.
When the program also starts threads, require `--define THREADS_PTHREAD=true`: raw clone workers
lack the C library's thread control block.

## One writer of the module format

The Modus driver exports a synchronous build. The caller lends sorted files and a buffer. A short buffer receives no writes. The result gives the required size.

A named build must emit exactly one nonempty file with the requested name and no executable flag. Stage it until all checks pass. The consumer can inspect the bytes and workspace symbols before the compiler releases the arenas. A refusal discards the result.

## Inspecting a closed build

The Build window runs a pure build program from a user-selected project folder on request.
The worker reads regular files into a sorted, closed input table before compilation. It
adds the Formula standard library under a reserved virtual folder. Missing files stay
missing. Skip symlinks, Git metadata and the root build folder. Collection paths must
refer to supplied files. The closed loader does not discover vendor pins.

Use the standard directory walker. Skip excluded folders before it opens them.
A failed walk changes the inputs of a closed build, so reject the entire table.
Keep file bytes and logical paths in growing storage until the compiler finishes.
Release each listing when its subtree ends. A large asset need not fit in the
compiler arena. Reserve the usual command arena for library lookup and compilation.
Never bind a partial table, even when the allocation for an error message fails.
The host can represent an entry name that the compiler reads as a path or a drive.
Reject that component before joining it to a virtual path. Migration must also refuse
such names before composing a path for an edit. Otherwise a file outside the selected
folder can receive an edit intended for a file inside it.

Capture named writes through the compiler's output callback. Keep each write in order
and retain only its size, flags and a bounded prefix. Report workspace procedure ranges
in image coordinates. The callback has no workspace identity, so do not claim that a
procedure range identifies bytes in a named output file. Mark writes collected before
a failure. Copy the report before releasing compiler storage. The window reads only
the published report and visits visible rows. A new request replaces the last report.

The ELF64 linker takes an ordered list of objects and an entry symbol. It returns a module and can retain relocated copies for disassembly. It never changes the input objects. Section permissions and the relocation set belong to the module format. The caller chooses the sources and the entry.

Keep non-allocated debug sections and their relocations outside the module. Map each nonempty allocated section on separate pages.
Map `.text` as executable, `.data` and `.bss` as writable, and `.rodata` and `.data.rel.ro` as read-only after loading.
An ELF `SHT_NOBITS` section reserves zero-filled memory without file bytes.

Allocate one static GOT slot per defining ELF symbol, in order of first use. Resolve plain and relaxable GOT references
as a signed displacement from the relocation place to the slot, plus the ELF addend. Do not relax instructions.
The loader rebases each slot and each absolute pointer before it removes write access from the GOT and read-only sections.
Resolve references to local symbols or to one strong global definition. Reject overlapping relocation fields and writes to zero-fill data.

The design of modus refuses a second writer of the module format: "Two writers drift apart" (`src/md/features/first_compiler.md` of modus).

- **Formula's writer is the one implementation, and modus uses it** (decided by the owner on 2026-12-10). `std:binary/modus` is the one tested writer of the format, the union of what `src/codegen/modus.fm` and the writer of modus (`modus:contract/module_file_writer`) did: version 9, RELR rebases, exports, the debug data. `formula build --target modus` writes through it, and modus imports the same writer. **A change of the format lands in formula first**, with its tests, then in modus through the pin. Step 5 of [backends.md](backends.md), landing 7, builds it. It stands alone: the compiler builds with no collection `modus:`, so `std:binary/modus` holds its own types of the format and imports nothing of modus (decided by the owner on 2026-12-10, after the measure of [backends.md](backends.md): the writer calls `module.validate` and about 15 checks of the contract, most of the 8,119 lines of `modus:contract/module` and parts of 11 other packages). It ports the whole writer of modus, each table, with the checks of the parts that it makes itself; the check of the written file by `module.validate` and the checks of the readers become tests, which the steps `modus_direct`, `module_run` and `modus-modules` run with the readers of modus. Refused: porting the readers too, a second copy of them in formula.
- Before, from 2026-12-01: the build program called the writer of modus, the same source that the tool of modus and the module `assemble` use, translated to formula and run by the interpreter of the compiler; and `formula build --target modus` wrote with `src/codegen/modus.fm`, a second writer. The points below describe that form until landing 7.

- **The cost.** The main cost of the writer is the copy of the bytes of the segments, which the interpreter runs as a native copy. The rest is the tables of a module: thousands of records, not millions. Plan value: under 2% of the build of modus. The measure decides ([../features/metaprogramming.md](../features/metaprogramming.md), "Refused forms", native execution).
- **The description of the exports.** The tool of modus reads the Odin sources to describe the exports today. With formula, the build program reads the typed declarations of the message `Typechecked` and gives the writer each description. The code that maps a type to a `module.Type` is a source module of modus, in formula.
- **What the compiler gives** is the form of `Module_Parts` of the writer: the build program makes no format, it copies fields.

## A module on a Linux host: the ELF wrapper

The wrapper belongs under `std:binary/elf/wrapper`. It consumes the ELF writer, but only the wrapper needs the Modus contract.
Keep that dependency out of the parent. Site discovery, warnings and language tooling must distinguish both paths.

A Linux program in formula is a module in an ELF wrapper. So the code that a test runs on the host is the same bytes that run on modus, and the cache holds modules only.

- **The wrapper maps the module in place.** The wrapper is one page of ELF headers and stub, then the module file unchanged. Each segment of a module file starts on a page, so one program header of ELF maps each segment from the file, with no copy. One more program header maps the whole file read-only, for the stub. The executable is position-independent (`ET_DYN`): Linux chooses the load address.
- **A stub applies the rebases, binds import slots, then calls the entry.** The rebases of a module use the RELR form, the form of ELF too. The stub is written once in `library/binary/elf/wrapper`: it reads the rebase words from the mapped file and adds the load address of the module, binds each `Import_Slot` of a supported system import to the runtime address of its Linux syscall shim in page 0, makes each `Read_Only_After_Load` segment read-only with `mprotect`, sets `r15` to the default context when provided, calls the export `entry`, and exits with its result. The build patches displacements and counts into the stub. Machine bytes and not formula: a stub in formula needs a second workspace and a call form for its arguments, for a small fixed routine that does not change.
- **The tail of a page.** The program header of a segment maps whole pages, so the bytes of the file after `file_size` fill the rest of its last page. Linux sets them to zero in a writable segment only. The build refuses a module where these bytes are not zero in a segment that is not writable; the writer of modus pads the segments with zeros.
- **Linux host imports (`std:sys/linux`).** A module that computes only runs on both systems with no change: the tests of the compiler, `assemble`. A Modus module imports `modus:system` directly (Modus rejects POSIX, `ioctl`, `fcntl`, and negative `errno`). A Linux-hosted Formula program (host tools, compilation visualisers, X11/Wayland programs) imports `std:sys/linux` (`library/sys/linux`), whose global `linux_slots` table holds `"c"` procedure pointers for Linux x86-64 syscalls: files, memory (`mmap`/`munmap`/`mprotect`), monotonic time and sleep, pipes, sockets, polling, `ioctl`/`fcntl`, and process control. `library/binary/module_image` detects `compiler.global_place(w, "linux_slots")` and writes `.Imports` (`linux.IMPORT_HASH`) and `.Import_Slots` records into the module file. `library/binary/elf/wrapper` validates the import hash and fills the slots in its startup stub with position-independent x86-64 Linux syscall shims embedded in page 0.
- **A table of symbols.** `base:compiler` exposes `procedure_count`, `procedure_name`, `procedure_start`, `procedure_size`, and `global_place`. Both `library/binary/elf/wrapper` and `library/binary/elf` append non-loaded ELF64 `.symtab`, `.strtab`, `.shstrtab`, and section headers after the image/module bytes (keeping the module file at offset `0x1000` byte-for-byte unchanged), so `gdb`, `perf`, `nm`, and `readelf -s` resolve `_start`, every Formula procedure, and the syscall shims.
- **Source breakpoints in Linux executables.** With `-g`, share the ELF object's DWARF v4 writer. Resolve its references to final code addresses and section offsets when writing an executable. Keep the debug sections outside the loaded segments. Without `-g`, preserve the executable bytes. A project created by `formula init` must stop at its source line in GDB without an external linker.
- **Source breakpoints after external linking.** With `-g --emit obj`, keep the same amd64 statement locations in ELF and COFF. A declaration alone cannot distinguish two statements in a procedure. DWARF uses section offsets. CodeView groups consecutive rows by source file and uses offsets relative to the procedure. Preserve source changes within a procedure, including expanded calls. Debug data must leave the code bytes unchanged.
  Each CodeView line contribution names its own procedure symbol. A relocation against the common `.text` symbol gives LLVM the same linkage name for all contributions. LLVM then rejects the second one.
  A Formula object can be the only source of debug records in a Windows executable. LLDB's native PDB reader requires an ID stream even when the program has no type information. Emit CodeView build information for the source unit so LLD creates that stream. Use the recorded source path and omit host-specific build paths. A second object from another compiler can hide this omission.
  Windows qualification must stop the running program at a source line and resume it. A resolved breakpoint alone does not test the loader's addresses.
- **No second reader for modus.** The wrapper reads the module format only in the stub, at the start, for the rebases and the import slots; the modus loader is the reader that `validate` defines. The test of the wrapper runs `module.validate` on each module that it wraps.

## The in-memory runner of the tests

The tests of the backend run its code with no file. The test harness of the compiler takes the message `Output`, copies the segments into executable memory of the test process, resolves the relocations, and calls the procedure.

- **It is not a writer of a format.** Nothing is written, and nothing leaves the test process.
- **It makes native code testable from the first layer**, before the interpreter, the translator and the writer of modus exist (`ROADMAP.md`).
- **It stays.** It is the fastest way to test the backend: no file, no process.
- **It is Linux code of the tests only**: `runner_linux.c`.

## The first executable

- **Read-only data is temporary until assembly.** A load just above 1 GiB can grow the encoder buffer to 2 GiB.
  Keep that buffer in a separate growing arena. The input, the checked program and the assembled image must
  survive the encoder. No output can borrow its temporary bytes. Name the growing arena procedures explicitly:
  the seed-built compiler refused the initial 512 KiB allocation with the overloaded allocator.
- **The static Linux build can give the ELF writer its image buffer.** It reserves room before the image for
  the ELF header and entry stub. A release build without debug information can also reserve room for the symbol
  tables and section headers. The checker measures the same names that the image records. The ELF writer owns
  the bound, including terminators and padding. Use the same bound if data outgrows the code buffer.
  Keep the extended file buffer in separate pages so it cannot consume the compiler arena's remaining capacity.
  Keep these pages through the file write and any cache use. The emitter owns them if the caller only needs a file.
  Otherwise the caller owns the executable output and releases it after its last read.
  A direct image caller can omit file storage or copy any bytes that must outlive it.
  The encoder still grows in the compiler arena.
  If the bound or separate allocation fails, use the compiler arena with only the original prefix.
  If the image and file do not fit together, the writer copies the image. A compile that exposes its image
  keeps the original allocation path so the observer retains the original lifetime.
  Separate pages do not guarantee that the host has enough memory for a build.
- **A build program writes it.** `library/binary/elf/elf.fm` is formula code: it takes the image of a workspace from `base:compiler`, applies its rebases at the fixed address `0x401000`, and writes a static executable of Linux with three segments (code, constant data, data) and a stub. The stub aligns the stack, puts the address of the default context in `r15`, calls the entry and exits with its result. Trailing zero bytes in `.data` (beyond the last non-zero byte and last `.data` rebase) are omitted from the file and mapped as `.bss` (`p_memsz > p_filesz` in static/dynamic ELF and `elf/wrapper`, `VirtualSize > SizeOfRawData` in PE32+, `SHT_NOBITS` `.bss` for zero-only `.data` in `ET_REL`, and trimmed segment payloads in Modus `.module`). `examples/hello` is the test: the debug and `--release` builds write the same bytes, and the program prints its line.
- **It is not the ELF wrapper of a module.** It writes the image itself, with no module file. The system calls come through `intrinsics.syscall`.

## The first module

The direct Modus writer describes each parameter as one integer word. Each result occupies one word or no word.
A callable export must match this description. A by-value array can consume a whole stack block even when the procedure has only one parameter.
The old wrapper called the body without that block. It read the saved frame pointer as the first argument.
Refuse call forms that the writer cannot describe. Report the export by name. Preserve pointer arguments and the kernel entry that never returns.
The compiler and `module_image.module_file` must reject the first parameter past `modus.PARAMETER_CAPACITY`.
Dropping the tail changes the call even though the file passes the format checks.
The loader supplies no Formula context. Reject a procedure that reads the incoming context, including a read through a callee.
An indirect call through a procedure type with an implicit context can read it too. Preserve that requirement through direct calls.
An assignment to the context or a fresh local context supplies the register within its scope.
An export can establish a context of its own. Validate the use that the checker propagates through the call graph.
An implicit check in a Formula procedure can also need the failure handler. The caller has no context register to lend.
Use the module's default record for that path. Preserve the caller's register on return. A local context still takes precedence.
The loader maps data before the first call. It does not run the startup code of an executable.
The loader binds explicit import slots by module hash and export index. It does not resolve a foreign variable by library and symbol name.
Reject image references that load a foreign variable from code or initialize a pointer to one in data.
An import slot writes the address of an export without an addend. Preserve explicit slots for module imports, including the Linux syscall table.
Store the program's constant context defaults with the initialized globals, including their relocations.
An `any` that borrows a global needs its address and its concrete type ID. Resolve the address in the same way as `&global`.
Keep the addend for a field or array element. Do not copy the value into a second object.
Refuse a default that needs execution with E7096. Leaving the slot at zero changes the result of `context_default()` and `push_context()`.
The format carries an integer word with no boolean tag. Convert a boolean argument from the entire word at the export boundary.
Zero means false. Any other word means true. Return a boolean as zero or one.
The host test runner passes no arguments. It must check the entry description before calling it.
A boot loader can supply an argument to a kernel entry. The compiler must keep that parameter in the module.

`examples/first_module` is the first module of modus that formula writes. Its build program compiles the module `src`, whose procedure `entry` returns 42, then:

1. **`library/binary/module_image` makes the parts and writes them with `std:binary/modus`.** The parts are three segments from the image (code with Execute; constant data with Write and Read_Only_After_Load, which the writer removes when no rebase is there; data with Write), the rebases of the image, and one export `entry` (`modus.ENTRY_EXPORT_NAME`) with the result `Integer`, a signed integer of 64 bits in a register. A part of the image with no byte gives no segment. The file is `answer.module`.
2. **The build program checks the file** with `module.written_file_check`. The loader and the contract readers check the bytes against the original parts. Writing the same parts twice with the shared writer cannot detect a format mismatch.
3. **`library/binary/elf/wrapper` writes the ELF wrapper** `answer`: the module file in place and the stub ("A module on a Linux host", above). At the build it reads the module with the readers of `modus:contract/module` (`validate`, `header`, `record`, `table`, `export_address`): no second reader of the format. It refuses a module with imports, an own-hash place or record streams: the stub does not write them.

`formula test` builds it in debug and `--release`, checks that `answer` holds `answer.module` byte for byte after its first page, and runs `answer`: its exit code is 42. It also builds the pure-Formula host runner `tools/module_run/build.fm` with zero `MODUS_SOURCE` dependency and runs `build/module_run` on Modus v9 `.module` files (including `answer.module`). `module_run` validates the Modus v9 header, table directory, segments, imports, RELR rebases, own-hash place, record stream places, and entry export, maps `memory_size` via `std:sys/linux`, copies segments, applies RELR rebases, writes the BLAKE3 hash into the own-hash place via `std:crypto` when present, writes record stream indexes, applies W^X segment protections, calls `entry` as `proc "c" () -> i64`, prints `entry gave 42` and exits with 42. The test checks that `answer` holds `answer.module` byte for byte after its first page: the two runs use one file. The translated tree comes from `formula translate`, which converts the source of modus that the pin of `flake.nix` names (`MODUS_SOURCE` of the dev shell) into `build/modus`; the build file names it with `#collection modus "../../build/modus/library/sys/modus"`.

Measure (2026-12-01): the build program takes 0.09 s with the compiler built by clang `-O2`, 0.15 s with `-O0`, and 0.60 s with the compiler built by chibicc. The module file has 8,401 bytes. The writer needed no change of the compiler.

The open points of this first layer:

- **The entry takes no context.** It is `proc "contextless"`. The default context of formula is in the data of the image, and nothing on modus puts its address in `r15`: an entry that uses the context needs a start that does it, in the module or in the stub. modus starts the entry of a process as `proc "c" (ctx: ^system.Context) -> !`, so the entry of a real process of modus waits for that decision too.
- **The floor is a value of the first layer**: the pages of the module and 16 pages of stack, one process and one thread. The category is `Test`.
- **The host loader runs it on Linux, not modus**: `tools/module_run` implements the Modus v9 loader contract in pure Formula in a Linux process. A running modus machine has not loaded it: the call through the remote service of a running machine is the next step (`ROADMAP.md`).
- **The imports on Linux**: the stub binds no import slot. A module that uses the system needs the procedures of Linux system calls in its import slots, and `module_run` needs the modules that it imports.

## An EFI application

A closed build can embed an entire system image. The desktop input occupies 67,084,352 bytes. Its EFI build exhausted a 256 MiB workspace and a 128 MiB interpreter arena independently. The same build passed with 512 MiB and 256 MiB. Keep the small build budgets as a floor. Allow eight times the largest file for the workspace and four times for interpreter storage, rounded up to whole MiB. The input table determines these reservations even when the caller first asks for the output size.

The boot program of modus is an EFI application: a PE32+ file that the firmware loads, not a module. `library/binary/pe` writes it from the image of a workspace, in formula, as `library/binary/elf` writes a Linux executable.

- **The layout.** The headers fill the first 0x400 bytes: the DOS header (`MZ`, the place 0x40 of the PE signature), the COFF header (x86-64, no time stamp, so the same inputs give the same bytes, an executable image with addresses past 2 GiB), the optional header of PE32+ (the base 0x140000000, sections on 0x1000 in memory and on 0x200 in the file, the subsystem EFI_APPLICATION, 10, a dynamic base, NX compatible) and the table of the sections. Then one section for each part of the image, in its order: `.text` (code: run, read), `.rdata` (constant data: read), `.data` (data: read, write); `.bound` (run, read) for the bound code; `.reloc`. The image starts at 0x1000 from the base, and each part of it starts on a page, so the sections follow each other with no gap, as PE asks. A part with no byte has no section.
- **The rebases are base relocations.** Each rebase of the image is an entry DIR64 (type 10) of `.reloc`, in one block for each page of 4 KiB; a block of an odd count ends with an entry ABSOLUTE (type 0). The words of the file hold the addresses at the preferred base; the firmware adds the difference when it loads the file elsewhere. The data directory 5 names `.reloc`. The compiler gives the rebases in increasing order, so the blocks follow the pages.
- **The workspace is compiled for `.Freestanding`.** `pe.file` and `pe.write` refuse a workspace of another system at the call ([../features/metaprogramming.md](../features/metaprogramming.md), "The system of a workspace"):

  ```
  build.fm:15:9: error: an EFI application needs a workspace compiled for `Freestanding`, and this one is compiled for `Linux`
      help: call `compiler.workspace_create({system = .Freestanding})` before `compiler.workspace_compile`
  ```

  Reason: the firmware has no system calls. A workspace of Linux holds the handler of the system of Linux, which calls `write` of Linux where a check fails ([../features/context.md](../features/context.md), "The handler of the system"), and its other procedures may call the system too.
- **The entry is a procedure of `"win64"`**, `efi_main` of the boot program: the firmware calls it with the image handle and the system table in `rcx` and `rdx`. No stub: the procedure is the entry.
- **The bound code.** A declaration with no body (`boot_jump` of the boot program) is bound by its name to machine bytes that the build program gives (`pe.Binding`): the bytes go to `.bound`, on 16 bytes, and the place of the declaration in `.text` gets a `jmp rel32` to them. The code must hold no rebase.
- **Tests.** `examples/efi_hello` prints a line on the console of the firmware through the table of the system, calls a declaration with no body bound to `mov eax, 42; ret`, then turns the machine off with the runtime services. `formula test` builds it, and `examples/modus_boot` (the boot program of modus, [translator.md](translator.md), "The boot program"), in debug and `--release`, checks that the bytes do not depend on the thread count and reads their headers back: the signatures, x86-64, PE32+, EFI_APPLICATION, the sections in their places, the entry in a section that runs, and each base relocation on a word that holds an address of the image. No firmware runs in `test`. The opt-in command `efi-run`, in the dev shell `nix develop .#efi` (QEMU and the OVMF firmware of Nixpkgs), runs each file in QEMU with no window, the console on the serial port: `hello.efi` prints "hello from formula" and turns the machine off; `boot.efi` starts and stops at the check of its placeholder key.
- **Measure (2026-12-01).** `hello.efi` has 14,336 bytes; `efi-run` takes 36 s, most of it the 30 s bound of the run of `boot.efi`, which waits on its boot display.

## A Windows executable

`library/binary/pe` also writes standalone native Windows x86-64 executables (`.exe`), with no `lld-link`, MSVC, or MinGW: `pe.windows_file` writes each one, from the image of `formula build --target windows` and from the image of a workspace of a build program (`pe.file_windows`, `pe.write_windows`), so both have the same bytes for the same program (`tests/windows_executable_writer.fm`).

Aliases of the same kind can share an import slot. A DLL export cannot be both a procedure and a variable: the loader supplies one address per DLL and export name.
Check this at the output boundary, where bound procedures and unused variable declarations do not count as imports.
COFF checks the linker name on the relocation because its undefined symbols have no DLL qualifier.
An executable must resolve a variable at load time. If the DLL lacks the variable at the Windows minimum, name the variable, the DLL and the first version if known.
Only procedures can use weak import slots.
The workspace query and the writer check the same referenced variables against the child image's minimum.
A binding supplies procedure code. It cannot provide storage for a variable with the same name.

- **Subsystems and versions.** `pe.file_windows` and `pe.write_windows` accept `SUBSYSTEM_WINDOWS_CUI` (3) or `SUBSYSTEM_WINDOWS_GUI` (2). `MajorOperatingSystemVersion` and `MinorOperatingSystemVersion` are the major and the minor of the oldest Windows of the program (`target.OS_MINIMUM`, 10.0 from the default 10.0.17763), in `formula build --target windows` and in `pe.file_windows`; the subsystem version stays 6.0 ([../features/windows_availability.md](../features/windows_availability.md), "The PE header"). EFI output is unchanged.
- **DLL imports (`.idata`).** A module declares Win64 DLL procedures with no body (`#foreign _ { WriteFile :: proc "win64" (...) -> i32 --- }`), as in `library/sys/windows` (`std:sys/windows`); each name goes to the DLL that its block names (below). `pe.windows_file` emits a writable `.idata` section containing the Import Address Table (Data Directory 12), the Import Directory Table (Data Directory 1), the Import Lookup Table, DLL name strings, and 2-byte aligned Hint/Name entries. Each imported declaration in `.text` is patched in place with a 6-byte `jmp qword ptr [rip + iat_slot]` (`FF 25 rel32`).
- **A Windows executable imports each foreign symbol from the DLL that its `#foreign` block names, and only what that DLL exports** (`pe.windows_file`, and `windows_exports_check` of `formula build`; decided by the owner and built on 2026-12-10 for `formula build`, and in step 5 of [../features/windows_availability.md](../features/windows_availability.md) for build programs). Reason: the loader of Windows refuses at its start a program that imports a name that its DLL does not export (0xC0000139, `STATUS_ENTRYPOINT_NOT_FOUND`), while Wine gives the name a stub that traps only when it is called. So on 2026-12-10 `tests/win64_parameter_homes.fm` passed under Wine and stopped on the Windows job of CI: the writer bound every foreign procedure to kernel32.dll, and the fiber reactor imported `WSAPoll` of ws2_32.dll from it.
  - **The block names its library**: `ws2_32 :: #foreign "system:Ws2_32.lib"` at the top of the file, then `#foreign ws2_32 { WSAPoll :: proc "win64" (...) -> i32 --- }`. The checker keeps the library on the symbol (`Symbol_Info.foreign_module`). The DLL is the library with no `system:`, folder or extension, in lower case (`ws2_32`, file `ws2_32.dll`; `pe.windows_import_dll`); `#foreign _` is kernel32. A block whose alias no import of its file declares is an error at the block: before, it bound its procedures to kernel32 with no error, and `std:net/socket` declared WinSock 2 so.
  - **One import descriptor for each DLL.** The DLLs come in the byte order of their names, and the procedures of a DLL in the order of the foreign procedures of the image, then of `start.PROCEDURES`, so the bytes do not depend on the order of the files ("Determinism" in [compiler_architecture.md](compiler_architecture.md)). The IAT holds the table of each DLL in that order, each ended by a zero entry, and the ILT has the same shape. `ExitProcess`, which the entry stub calls, joins kernel32. A program that imports only from kernel32 has the bytes that the writer gave before the change (checked on `src/driver` and two tests, debug and release).
  - **Each name is checked against the exports of its DLL.** `library/sys/windows/exports/<dll>.txt` holds the exports of each DLL that the library and its examples use, one name on each line, in the byte order of the names (17 DLLs, 8,845 names, 182 KB). A name that the floor of formula (10.0.17763) does not export has its version after a space: `SetProcessDefaultCpuSetMasks 10.0.20348` ([../features/windows_availability.md](../features/windows_availability.md)). `windows.dll_exports(dll, name)` reads them by `#load`, searches a list by halves on the names, and gives the version of a name, 0 for the floor. The writer refuses, at the declaration, a name that the list of its DLL lacks, and names a listed DLL that exports it. A name whose version is above the oldest Windows of the program (`--os-minimum`) is a weak import (below), and the checker asks a guard at each use of it. `windows.import_check` decides each import, so the writer of build programs can call the same code. A DLL with no list (a library that the program ships, such as `raylib.dll`) is imported as written: the loader checks it.
  - **A name is in a list when mingw-w64 declares it and a current Windows exports it** (decided by the owner on 2026-12-10). The first source is the import library of mingw-w64 14.0.0: the documented API, with no private export of a DLL. The second is the DLL of the runner of CI. `formulatool windows-exports <mingw folder> --references <folder> --versions <win32json folder>` writes the intersection with the newest reference, the runner, whose folder holds the DLLs of a Windows or their lists, as the artifact of CI gives them; the older references give the versions. Reason: the first CI run on the real DLLs (run 48554180301) found 354 names of mingw-w64 that windows-2025 does not export, among them the `Elf*` and `Wmi*` families of advapi32, `SaferiReplaceProcessThreadTokens`, 43 names of kernel32, 79 of shlwapi and 29 of winmm. A program that imported one of them would build and then fail at its start. Refused: **mingw-w64 alone**, which holds such names; **the DLLs alone**, which hold private exports that no header declares, and which tie the lists to one machine with no reviewed source.
  - **The lists give the first Windows of each name that the floor lacks** ([../features/windows_availability.md](../features/windows_availability.md)). The references are 10.0.17763 (the floor, Server Core `ltsc2019`), 10.0.20348 (Server Core `ltsc2022`) and 10.0.26100 (the runner `windows-2025` of GitHub, Windows Server 2025, the base of Windows 11 24H2). On 2026-12-10, 174 names of the lists come after the floor: 130 from 10.0.20348 and 44 from 10.0.26100. The library declares none of them (`tests/windows_dll_exports.fm`, `NEWER_THAN_THE_FLOOR`). The seven procedures that the library declares and Windows 10 1607 lacks (`GetThreadDescription` of kernel32, `GetDpiForWindow`, `GetSystemMetricsForDpi`, `AdjustWindowRectExForDpi`, `SetThreadDpiAwarenessContext` and `SetProcessDpiAwarenessContext` of user32) are older than the floor.
  - **The lists follow Windows.** `formulatool windows-exports <file|folder>` writes a list from a DLL or an import library, and writes every list again from a folder. The Windows job of CI runs `formulatool windows-exports --check C:\Windows\System32`, which fails on each listed name that the DLL of the runner does not export. That guard sees a name that a new image of the runner drops. On a failure, CI uploads the lists that the DLLs of the runner give (artifact `windows-exports-of-the-runner`). `windows_exports <mingw folder> --references <folder> --versions <win32json folder>`, with the artifact as the reference `10.0.26100`, then writes the lists again.
  - **An import library can name several DLLs.** The Windows SDK import library `runtimeobject.lib`
    groups WinRT API sets. No `runtimeobject.dll` implements it. Resolve each linked name to its
    API set before recording the symbol, using the import records of mingw-w64 14.0.0. Match exact
    names: even two procedures starting with `Ro` can belong to different API sets. An explicit DLL
    name still names that DLL.
  - **Publish a foreign block only when its library is known.** The declaration waves own
    condition evaluation and insertion. Library lookup never schedules a directive or interprets
    a path expression. The constant checker resolves that expression, including calls and cycles.
    Library binding follows the [declaration waves](compiler_architecture.md#the-pipeline).
    A body that reads `windows.available` waits before execution. Otherwise an unresolved
    import looks eager, or a retry repeats effects before the read. After progress stops, a closed
    build reports the remaining dependencies. A workspace can still receive declarations.
    Prefer explicit aliases in source order over inserted aliases. The first pending `#insert`
    can supply the first matching alias. It cannot depend on that alias from a later insertion:
    choosing the later alias before the first insertion finishes can reverse their priority.
    Report a blocked availability query separately from a known weak import. An alias in a selected top-level
    branch serves every active block in that file, regardless of order or nesting. Use the recorded
    branch choices because evaluating a condition again can repeat a compile-time effect. Share list
    validation across branches so an invalid entry has one diagnostic even with several users.
    Request path constants before alias compression so the constant graph retains every cycle
    member. This first read cannot execute project code. Leave effects in declaration order.
    A pending list has no cached result. Cache success or failure only after its inputs are ready.
  - **A foreign library list belongs to its file-local alias.** For Windows, select the first declared library
    whose export list contains the final link name, including a prefix or explicit rename. Do this before
    checking the minimum Windows version so the checker and the PE writer use the same DLL. If no list
    confirms the name, keep the first library as the primary DLL. This covers SDK libraries such as DXGI
    without a built-in list. A missing export of a checked primary DLL still fails at link time.
  - **The library names its DLLs.** `std:threads/fiber` declares `WSAPoll` in a block of ws2_32, with no lookup at run time; `std:net/socket` names ws2_32; `gui.fm` names user32, gdi32, dwmapi, shcore and winmm; `shell_com.fm` names ole32, shell32, comctl32, comdlg32, shlwapi, advapi32, dbghelp, psapi and ntdll. Before step 5 of [../features/windows_availability.md](../features/windows_availability.md), build programs passed the hand lists of `std:sys/windows` (`KERNEL32_PROCEDURES`, `USER32_PROCEDURES`, ...) to `pe.Import_Library`, since the image of a workspace gave no library; `compiler.foreign_library` gives it now, and the lists are gone.
  - Refused: **one DLL for every procedure**, the form before, which gives a program that Windows refuses at its start for any procedure of another DLL. **A lookup at run time for each procedure of another DLL** (the stopgap of `WSAPoll` from 75405fa): it costs a load and a lookup at the first call, and hides a missing export until that call, as Wine does. **An import library at the link**: `formula build` runs no linker. **Lists read from the folder of the library at compile time**: `#load` keeps the check a function of the sources of the compiler, with no file to find.
  - **The tests.** `tests/windows_imports_by_dll.fm` builds a program that imports from kernel32, user32 and ws2_32 and reads back its descriptors (with the one of ntdll, which `start.startup` imports), and on Windows runs it; it checks the error of a name that its DLL lacks (both ways between kernel32 and ws2_32), the error of an unknown alias, a DLL with no list, and that a program with fibers imports `WSAPoll` from ws2_32 and runs. `tests/windows_dll_exports.fm` checks that the DLL of each foreign block of the library for Windows exports each of its procedures, that the hand lists name exports, that each list is sorted by name and that `dll_exports` finds each of its names with the version of its line, that each version lies after the floor and at most at the newest reference, which foreign procedures of the library come after the floor, and that `EXPORT_LIST_DLLS` names the files of the folder. `tests/windows_weak_imports.fm` builds the programs of the weak imports: the guards and the error at each use, the table of the start, an eager import from its version, and on Windows the answer of `windows.available` against `GetProcAddress` and the stop of a program whose minimum is above the running Windows.
- **Entry stub.** A 44-byte position-independent entry stub in `.bound` (`start.STUB` of `std:sys/windows/start`) aligns `rsp` on 16 bytes with 32 bytes of Win64 shadow space, calls `start.startup` with the table of the start in `.idata` (it checks the running Windows against `target.OS_MINIMUM` and resolves the weak imports, [../features/windows_availability.md](../features/windows_availability.md)), loads the default Formula context into `r15` via RIP-relative `lea`, calls the Formula entry procedure, moves its exit code into `ecx`, and calls `ExitProcess` through the IAT (`kernel32.dll` / `ExitProcess` is added automatically if not already imported). The loader adds `std:sys/windows/start` to each program of Windows, so each one imports from kernel32.dll and ntdll.dll the procedures of `start.PROCEDURES`, which the start calls through its table: the start declares no foreign procedure.
- **Weak imports.** A foreign procedure that only a Windows newer than `target.OS_MINIMUM` exports is not in the import table. It has a slot of 8 bytes in `.data`, its foreign stub jumps through that slot, and `start.startup` fills the slot with `LoadLibraryExW` and `GetProcAddress`, or leaves it zero. `windows.available(procedure)` reads the slot.
- **The sections hold the bytes that they use.** `pe.windows_file` writes in the file the bytes of code and of constant data that the image uses (`Workspace_Compile_Output.code_size` and `rodata_size`), rounded to the file alignment of 0x200, and `.data` up to its last byte that is not zero. The virtual size of `.text` and `.rdata` is the bytes that they use: the loader rounds it up to a page, where the next section starts, so the sections stay adjacent as PE asks. Before, `.text` and `.rdata` held the zeros up to their next page: a program whose `main` only returns takes 5,632 bytes, and took 10,240; `formula.exe` in release takes 6,144 bytes less.
- **Windows bindings (`std:sys/windows`).** `library/sys/windows` provides canonical Win32 `kernel32.dll` declarations and constants alongside Formula wrappers with full English names for console I/O, files, virtual memory, monotonic time, sleep, process identity, and exit.
- **Verification.** `formula test` builds `examples/windows_system` in debug and `--release` and structurally validates the PE32+ headers, subsystem, version fields, Data Directories 1, 5, and 12, `.idata` descriptors, ILT/IAT Hint/Name tables, and base relocations.

## A refusal names its reason

A build never stops with no reason. Each refusal of the code generator and of a writer is an error that names its subject and its cause.

- **A write of the file** gives the path and why the system refused (`codegen.output_file_write`, `checker.sys_write_file_failure`): ``cannot write `build/program`: a running program holds it``. The reasons are: its folder does not exist, it is a folder, the access is denied, a running program holds it, the disk is full, the file system is read-only, and the name is too long; another one gives its number. `compiler.output_write` of a build program gives the same error at its call, and still returns false. A refused name (`..`, an absolute path, an empty name) names itself.
  On Linux, a write beyond `RLIMIT_FSIZE` sends `SIGXFSZ` to the writing thread and returns `EFBIG`.
  The compiler blocks that signal on the writing thread so the staged IR can report E7039 and remove the incomplete file.
  After `EFBIG`, consume one pending `SIGXFSZ` before restoring the mask if the caller did not already block it.
  Linux takes the writing thread's pending signal first. Leave an already blocked signal pending for the caller.
  The wait matches the signal number. It cannot distinguish an unrelated concurrent `SIGXFSZ` if the write did not queue its own signal.
- **An allocation** that the arena refused names its size and what it holds (`codegen.codegen_allocated`): ``the arena of the code generator cannot give `1048576` bytes to the code``. A growth of a buffer of the main thread that failed (`failed`, `overflowed`), or a relocation of the data that was lost, gives the same error after the emission (`codegen_buffers_kept`, `Data_Reloc_List.lost`). Until 2026-12-10 nothing read these after the emission, so such a program was written with lost bytes.
- **An import** that its DLL lacks names the procedure and the DLL that exports it (`windows_exports_check`).
- **An error counted with no text** is a fault of formula: `build_failed` then says so with its phase, ``the phase `generate` failed with an error that has no text``. Until 2026-12-10 such a build ended with "generate stopped" alone.
  - The cause on the Windows job of CI: the guesses of the lowering set `suppress_errors` on the one program that the workers share. Two workers that saved and restored it at once left it set, so the next error was counted with no text.
  - A guess in the code generator now writes no field of the program (`checker.suppress_begin`), as the code generator keeps no error of a guess (`program.codegen_mode != .None`).
  - `tests/stress/codegen_guesses.fm` builds 400 programs, 8 at once on 16 threads: master failed it in 2 runs of 4.
- An error of the code generator is given on the main thread while no worker runs (`checker.codegen_error_message`).
- **A native value read can require a constant that has a type but no value.** Report the constant where lowering demands its value.
  Keep the symbol and source place in the procedure failure. The ordered emission step reports it on the main thread.
  Do not evaluate the declaration again. A type inquiry, an omitted body, or an argument that replaces its default makes no value request.
  The checker can use the declaration's type without publishing a value. It checks operand types, conversions and bounds before lowering.
  The interpreter uses the same value classification. A probe or pending dependency keeps its existing failure path.
  Lower each settled missing read during `#run` to a typed IR instruction, regardless of its position in the source.
  If execution reaches the instruction, stop the run with the existing E6321 outcome. The instruction never produces a value.
  An earlier executed fault still reports its own diagnostic. A read on a path that execution skips has no effect.
  Cache a procedure with such an instruction only in the current run. A later run lowers it again against the values then available.
  When a logical operator's left IR value proves a short circuit, do not lower the right operand even without the checker's `.Short_Circuit` annotation.
  This does not change native reachability. If the image still includes a procedure named in a skipped operand, its native reads must lower.

## Refused forms

- **A writer of the module format in the C of the compiler.** A second writer. A check that compares its bytes with the bytes of the writer of modus finds a drift, but the drift then exists. The writer of modus run by the build program cannot drift: it is the same source.
- **A Linux ELF executable written by the compiler in C.** A second output format beside the module, a second kind of entry in the cache, and code on the host that is not the code on modus.
- **A PE file through `lld-link`**, the build of the boot program today. An object file of COFF, a linker and its version in the chain, for one file whose layout the image already fixes.
- **The text of the assembler of modus as the output**, assembled by the module `assemble`. That route keeps one writer, but each instruction is printed and parsed again, and the assembler knows a subset of the instructions (no AVX). It is the route of chibicc in modus, where the speed of the compile is not a goal.
- **An ELF object and the linker and converter of the tool of modus.** That is the build of today, with `lld` and the converter, and their cost. The compiler places the code itself.
