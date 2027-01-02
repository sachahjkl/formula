# Darwin on Apple Silicon

The first consumers are the compiler and the quad renderer. Both must run from a Linux cross-build.
The compiler on the Mac must then build the next compiler without a C compiler, a system linker or an SDK.
Use macOS 13 as the floor. This is the oldest environment supported by the AIR generator for the existing Bento shaders.

## Code and calls

`darwin` resolves to `darwin-arm64` on every host. Host services and the target of a build are separate choices.
The source loader uses `Darwin` and `arm64` for built-ins, suffixes and tags. A captured graph keeps the same target.
A child workspace that changes its system to Darwin must also select arm64, even when the parent builds for amd64.
On a system change, use the new system's deployment floor. Preserve a version override only within the same system.
Use the same destination for file selection, the machine table and the image writer.
The short system names select a target that writes an executable. Keep `linux-arm64` explicit for allocation tests.
The parent still runs the build program. The child's `output_layout` owns the hosted entry and the thread descriptors.
`macho.write` and `macho.write_object` use that layout. Deriving it from a procedure named `main` loses the C entry.
Both inputs follow the existing checker, lowering, optimization, allocation and verification path.
Linux arm64 keeps its reach test until it has a Linux entry and writer.

`std:arch/arm64` encodes instructions. `src/backend/arm64` selects them after allocation.
Use the fields of the [A64 instruction formats](https://developer.arm.com/documentation/ddi0602/latest/) in the encoder.
Each operation selects its own fields. Keep the fixed bits of a format in one place.
The encoder owns the ADD and SUB immediate width and shift. The selector uses them to split address offsets.
The stack probe step follows the target's page size, independently of the instruction's shift.
Give every non-obvious value a name and a reason. Keep a single-use constant local to its procedure.
Shared constants belong to the module that defines their meaning. This applies to test inputs and expected results too.
Full instruction words from an independent assembler belong in tests. A change to a field must leave unrelated fields intact.
The Mach-O writer asks the encoder to read and rebuild address pairs. It owns relocation records and symbol order.
The encoder has no knowledge of the file format, the platform or the compiler.
`std:arch` owns the code buffer. Its allocator, overflow state, little-endian writes and patch bounds are common to both encoders.
The code buffer treats an instruction as bytes. The two encoders own their instruction fields and branch ranges.
Keep x18 for the system, a valid frame chain in x29, and SP aligned to 16 bytes.
The implicit Formula context travels in x28. Preserve the caller's value across a context change.
Copy all sources on an edge before overwriting a source that another copy needs.
The same constraint applies to argument registers. Every implicit call must respect the allocator's live values.
Check the range of a branch or address before encoding it. Reject an unsupported operation before publishing the image.
ARM64 keeps a dense switch and its branch table together in text. A table entry is a branch instruction.
The amd64 ELF and COFF relocation test expects data references. Check each ARM64 destination and both bounds by execution.

The machine tells the slot allocator whether the selector can adjust the base of its local slots.
When a placed local or temporary needs more than 16 bytes of alignment, keep its full alignment on this target.
Use the largest alignment of the placed slots to round x29 down for every local slot address.
Reserve the greatest possible adjustment once, below the local slots, before allocating register spills and argument homes.
The adjustment is at most the largest alignment minus 16 bytes because x29 already has 16-byte alignment.

Keep x29 itself at the frame record. Incoming stack arguments, the saved result pointer, and register spills still use x29.
The existing frame limit and stack probes include the extra bytes. The local base does not depend on SP during a call.
Reused places keep the largest size and alignment of their occupants. Static slots use the separate static layout.
A procedure with only ordinary slots uses its original frame and address instructions.

An atomic access remains observable to all IR passes. A second flag distinguishes it from ordinary volatile memory.
An aligned atomic load uses acquire and an aligned atomic store uses release, even for a relaxed request.
When a floating conversion overflows the unsigned 64-bit range, keep the same high bit as the native amd64 conversion.
The A64 conversion alone saturates and loses this distinction.
The existing sequential store fence stays explicit. A volatile access can be unaligned and must keep its ordinary addressing mode.
Darwin's thread resolver preserves every SIMD register and all general registers except x0, x16, x17 and LR.
Save the live operands before the call. The frame record already owns LR.

Use one layout for both ends of a call. An address in the IR can represent an aggregate passed in registers.
Materialize its exact bytes. An indirect result uses x8, including the tuple of multiple Formula results.
For a native C result, x8 must point to [aligned result storage](../features/calling_conventions.md), even inside a packed literal.
Keep that storage separate from the by-value argument copies. The saved frame record and the first stack argument stay in place.
The AAPCS64 rules for homogeneous aggregates apply to the Darwin selector and the Linux verifier.
The checker owns the classification in `src/checker/abi_arm64_layout.fm`. It uses the target to select Apple's layout rules.
The file name avoids the `_arm64.fm` build tag so that every compiler host includes the classifier.
The selector uses that classification directly. It still owns register encodings and frame construction.
A homogeneous aggregate can contain up to four floats or 8- or 16-byte vectors of the same kind and size.
Classify the full aggregate before applying the two-register size limit for integer results.
Clang rejects HFA and HVA classification if an array field has a zero-length dimension.
The rule applies on Darwin and Linux arm64. It applies inside each nonempty nested record or union.
When all array dimensions are positive, ignore an empty element record, even if it contains a zero-length array.
An aggregate with no storage of its own takes no argument or result slot.

Follow [Apple's arm64 ABI](https://developer.apple.com/documentation/xcode/writing-arm64-code-for-apple-platforms)
for narrow integer extension, homogeneous aggregates, stack packing and unnamed C arguments.
Darwin passes a standalone 2- or 4-byte vector in one general register, or in one 4-byte stack slot aligned to 4 bytes.
Only the low bytes of that argument carry the vector. A struct with those fields follows the ordinary aggregate rules.
Darwin returns a standalone 2- or 4-byte vector in the low 8 bytes of v0, with its lanes spread evenly across those bytes.
For example, four byte lanes occupy register bytes 0, 2, 4 and 6. Pack those lanes before storing the result.
Keep the memory transfers at the vector's declared size. Neither the stack slot nor the widened lanes enlarge the object.
An unnamed 128-bit integer occupies 16 bytes at a 16-byte stack boundary, even after an eight-byte slot. Use the same stack cursor for named and unnamed arguments.
Objective-C sends use the exact fixed prototype of the method. A variadic declaration changes the argument locations.

## One image, two Mach-O files

`compile_image` owns reachability, deterministic procedure order, worker logs and offsets in the flat image.
Keep the text indivisible. Resolve branches within it after merging worker buffers.
Each foreign procedure owns a 12-byte stub in the text. Calls and function pointers name the same stub.
The object writer branches from it to an undefined symbol. The executable writer binds a pointer through dyld.
An imported variable uses an `ADRP` and `LDR` pair without a branch or stub.
An object names the external symbol in `GOT_LOAD_PAGE21` and `GOT_LOAD_PAGEOFF12`. A local page relocation loses the indirection.
In an executable, use the same table of bound pointers as the procedure stubs. The pointer addresses the variable, even for a pointer-valued constant.
An install name names a dylib or a framework. A symbol in the image lacks the Mach-O leading underscore.
Use the install name supplied by the binding. Framework versions differ, so the file writer cannot infer a path from a framework name.
Assign dyld library ordinals in first-use order after libSystem.

An external name identifies one kind of import in both files. A procedure and a referenced variable cannot share a name.
Check the implicit thread resolver as a procedure even when only thread descriptors refer to it.
Skip unreferenced variables. Aliases of the same kind and provider share an import slot.
The first exported procedure owns a name only if neither an import nor the hosted entry already owns it.
Local procedures do not claim names. Write their symbols without a name lookup, even when an export shares the name.
A foreign procedure's import remains in the undefined symbol group.

Use `image.Image` for both files. The hosted entry at `entry` has the C signature of `_main`.
The compiler supplies this entry. It preserves the incoming arguments, installs the context, initializes `os.args` when needed,
calls the Formula entry and returns the status or zero. An object without an entry has `entry == -1`.
Keep 64-bit pointers as image offsets until the writer applies `rebases`.
The existing reference triples carry the position of an `ADRP` and its following `ADD` as one reference.
Make one typed view at the writer entry. Reuse it for validation, import planning, symbol planning and relocation writing.
This keeps image order and avoids slicing the word list for each record.
`ARM64_ADDRESS` identifies a target byte offset in the image. `ARM64_THREAD_ADDRESS` identifies a thread descriptor by index.
Both instructions must use the same general register. Reject a malformed pair before applying the relocation.
Read and write each pair as one little-endian word. The first instruction occupies the low 32 bits.
A pair needs only instruction alignment, so the byte access must support an unaligned 64-bit word.
Check ranges in start order, with the length in the low word of each key.
The compiler usually supplies two ordered runs: import stubs, then references followed by rebases.
Their addresses can interleave. Merge the runs while checking for overlap, without copying their keys.
For more runs, use radix sort. This accepts arbitrary input order and bounds the work for reversed tables.
Validate link-time pointers only for objects. Reject them during the executable's reference walk.
Scan references for live data imports only when the image declares a data import.
The writer accounts for the final position of each section.
This keeps the architecture's pages of 4 KiB separate from Darwin's segment alignment of 16 KiB.

The compiler records the required alignment of each data region separately from its flat image offset.
Mach-O merges the regions in `__data`. Align the section to the largest requirement of its contents.
Align the writable region within that section, and use its final offset for every address and relocation.
An empty region adds no alignment or padding. An addressable zero-sized value still needs a location inside its region.
Limit static alignment to the 16 KiB guaranteed by the arm64 image slide.
Apply the same limit to objects: a link-time address alone does not guarantee a run-time address.
Reject a larger request before reserving storage. Check the file layout after adding padding and before allocating the file.
Startup can leave a pointer to a temporary in a global. Preserve the alignment of the static slot that holds the temporary.
Align the startup block within writable data and include its alignment in the image.

In an object, the segment file range starts at the text. Align this start to the largest section alignment
of its file-backed sections. Use the same offset from that start and from virtual address zero for each section.
This keeps padding inside the segment the same in both ranges. Zero-filled thread storage extends only the virtual range.
Exercise both the direct writer and the writer called from a build program on Apple Silicon.
Compare their bytes before executing the result. Check the same globals in a standalone program and through a Clang caller.

`std:binary/macho` produces a relocatable object for the system linker and a position-independent executable for dyld.
The object is an independent interoperability check. Linking it with Apple tools is optional for normal builds.
Apple's [linker](https://github.com/apple-oss-distributions/ld64/blob/main/src/ld/OutputFile.cpp#L5841-L5909)
requires each site of a `DYLD_CHAINED_PTR_64` or `DYLD_CHAINED_PTR_64_OFFSET` fixup to be a multiple of four bytes.
After placing the sections, the object writer checks each absolute pointer relocation at its final offset in `__data`.
The section base already meets this alignment. The check applies to rebases and imported pointers.
It does not apply to pointer targets, zero fields without relocations, or jump differences.
The kernel also needs the entire eight-byte pointer on one page. A site four bytes before a page boundary crosses it.
If `__data` requires page alignment, the section offset fixes the offset in the linked page. Reject a crossing in this case.
For weaker alignments, the linker chooses the final page offset. The object's file offset cannot predict it.
Do not require eight-byte alignment for every site. A four-byte slot offset is valid when the pointer fits in its page.
The executable writer uses classic dyld opcodes and keeps its existing behavior.
Before writing bytes, the object writer can report the first invalid offset and the violated boundary to its caller.
The [pointer fixture](../../../tests/data/import_pointer/library.fm) has no entry procedure or code reference to the C storage.
Clang must resolve both a context default and a global pointer before the first call, including the offset of the second field.
End an object at the end of its string table. Only an executable needs alignment before its signature.
Put the signature command last, as the Apple linker does. Finalize every load command before hashing the executable pages.
The build UUID identifies the bytes before the signature, with the UUID field set to zero.
Derive it from SHA-256 of the concatenated code-page digests in file order. Reuse the CodeDirectory slots for this pass.
Use the first 16 digest bytes with the existing version and variant bits.
Load command lengths can place the UUID across a code-page boundary.
After writing the UUID, hash every page that contains any of its bytes again.
This keeps every CodeDirectory slot equal to the SHA-256 digest of the final bytes of its page.
The final page covers only bytes before the signature. Relocatable objects have no UUID or CodeDirectory.

The root `build.fm` signs the compiler within the step limit of one `#run`.
Each SHA-256 block needs hundreds of rotations. A call for each rotation can exhaust that limit on a debug image.
Expand the private rotation in `std:crypto/sha256`. Keep the shifts because the bootstrap seed cannot parse `>>>`.
Compare the signed output of the root build with a direct build in both modes.

Describe on-disk fields with fixed-width records. Derive their offsets and sizes from the records.
Write each field in the file byte order. The embedded signature uses big-endian fields inside a little-endian image.
Only a stub needs a separate pointer slot. Bind the thread resolver directly into each descriptor.
Use Mach-O thread descriptors and per-thread zero-filled storage. A global shared by threads cannot implement a temporary arena.
Dyld allocates the block with `malloc` or `calloc`. Section alignment alone cannot guarantee alignment above 16 bytes in every copy.
The descriptor names the start of the slot. Reserve at least one byte, even for an empty variable.
For alignment `A > 16`, align the slot to 16 bytes and reserve `A - 16` extra bytes.
The possible residues modulo `A` are `0, 16, ..., A - 16`. Rounding up therefore fits inside the slot.
Apply field and slice offsets to the rounded address in both objects and executables.
Keep the saved value of `x0` intact during rounding, even when the bias exceeds the range of two ADD immediates.

Dyld stores the template length in an unsigned 32-bit field, despite the 64-bit offset in each descriptor.
For an object, the final length also depends on the other inputs to the linker.
The linker aligns each template section to the largest template alignment.
An initialized C thread-local variable can precede the zero-filled slots without changing their alignment.

## Recognize a Mach-O prefix

Trame checks application resources for embedded native code. Trame owns the distribution policy.
Keep prefix recognition in `std:binary/macho` so Trame can check the bytes it already has.
`has_magic` checks the first four bytes for thin 32-bit and 64-bit headers and universal headers with 32-bit or 64-bit offsets.
Accept either byte order. Reject shorter input and ignore all bytes after the prefix.
The universal prefix `ca fe ba be` also starts Java class files. A match does not validate a Mach-O file.
Use Apple's [loader.h](https://github.com/apple-oss-distributions/xnu/blob/main/EXTERNAL_HEADERS/mach-o/loader.h)
and [fat.h](https://github.com/apple-oss-distributions/cctools/blob/main/include/mach-o/fat.h) for the constants.
Keep this check separate from executable inspection, which requires a complete thin little-endian 64-bit executable.
The runnable prefix example uses incomplete files so it shows exactly what recognition accepts.

## Inspect a linked executable

Trame checks each installed application before it ships. The compiler emits classic dyld bind opcodes.
Apple's linker can instead emit chained fixups. Inspect the records dyld uses in both cases.
An undefined symbol table can be stripped. A selector string can describe an optional method with a runtime guard.
Neither tells the packager which symbols the loader requires.

Keep the file format in `std:binary/macho`. Trame decides which platforms, loaders, paths and APIs it accepts.
Read a thin little-endian 64-bit executable with a build version and one source of import metadata.
Require the header and commands in `__TEXT` and all link-edit records in `__LINKEDIT`.
Check nonempty file and memory ranges in segment order. This bounds the work even for a long command table.
The address of `__TEXT` anchors the chain starts. The pointer format bounds the import count before allocation.
Keep load commands in file order. Bound each embedded path by its own command, including the terminating zero.
Reject empty paths, ambiguous metadata, invalid ranges, reserved operand bits and compressed symbol pools.
When `LC_DYSYMTAB` partitions the symbol table, require contiguous local, external and undefined groups.
Check the sum against `LC_SYMTAB` in either command order. Never use these groups as a list of imports.
Reject legacy relocation tables alongside dyld fixups. Otherwise the result can omit a second source of bindings.
Inspection covers load commands, segment ranges and import metadata. It does not follow pointer chains, load the image or verify its signature.

Preserve the exact symbol spelling, the signed library ordinal and the weak-import flag independently.
The weak lookup ordinal selects a search scope. It does not set the weak-import bit.
Report a chained import once per table entry. Report a classic bind once per operation with at least one site.
Never expand a repeat count into a list of addresses. Equal targets can appear more than once.
Borrow command bytes and names from the input. The caller owns the two result arrays and the input separately.
If decoding or allocation fails, release all intermediate storage and return an empty result.

Use Apple's [load commands](https://github.com/apple-oss-distributions/xnu/blob/main/EXTERNAL_HEADERS/mach-o/loader.h),
[link-edit checks](https://github.com/apple-oss-distributions/dyld/blob/main/mach_o/Image.cpp),
[chain records](https://github.com/apple-oss-distributions/dyld/blob/main/include/mach-o/fixup-chains.h)
and [bind interpreter](https://github.com/apple-oss-distributions/dyld/blob/main/mach_o/BindOpcodes.cpp).

## Host and graphics

Use libSystem for Darwin services. Keep its ABI details in the system layer.
Temporary directories protect executable publication and test runs. Their names need random bytes before either operation can start.
Use libSystem's `arc4random_buf` for nonempty buffers. It fills the full buffer without a separate seed or allocator.
Reserve and protect memory in host pages. Compiler table sizes and file format alignments have their own units.
Preserve the file publication rule: replace a path only after the new image is complete.
Run temporary executables through `std:os` so they inherit the process environment and open streams on each host.
Use `std:format` to print a procedure result. This keeps system calls and number formatting out of the generated harness.
On Darwin, output from the formatter and the failure handler must work before the caller installs a context or an allocator.

Launch Services starts the installed application for Trame. The process that checks its window does not own the child.
Use `EVFILT_PROC` with `NOTE_EXIT` to observe termination. Request `NOTE_EXITSTATUS` when the caller can inspect the status.
Require both flags before interpreting `data` as a wait status. A notification alone cannot prove a successful exit.
Keep the filter and flags with the XNU event layout in `std:sys/darwin`.

Trame replaces documents by descriptor, checks private directories and handles broken pipes. Wren maps files and reads modification times.
Expose the common Unix operations in `std:sys/posix`. Keep Darwin declarations and the layout of system records in `std:sys/darwin`.
Use one file status record for libSystem, POSIX and the compiler. A copy can lose the inode, the birth time or bits of the mode.
Darwin has a 16-bit `mode_t`. Promote the mode to C `int` for the variadic argument of `open` or `openat`.
Keep Darwin's own flag bits and errno values. Read errno on the calling thread immediately after a failed call.
Use the public `sigaction` layout. The kernel's private trampoline field has no place in the record passed to libSystem.
For Wren's helper pipe, a thread mask cannot protect the process.
On a broken pipe, [XNU sends SIGPIPE to the process](https://github.com/apple-oss-distributions/xnu/blob/xnu-8792.61.2/bsd/kern/sys_generic.c#L611-L613).
Set `F_SETNOSIGPIPE` on the private write end before the first write.
The [flag belongs to the open file description](https://github.com/apple-oss-distributions/xnu/blob/xnu-8792.61.2/bsd/kern/kern_descrip.c#L2922-L2958).
Duplicates share it. The read end and the process signal disposition stay unchanged.

Wren bounds calls into Wasmtime with the usable stack of the calling thread. Darwin reports the top of a downward-growing stack.
Read its bounds on each thread before entering its event loop. A configured worker size says nothing about the main stack.
Use [pthread QoS](https://github.com/apple-oss-distributions/libpthread/blob/main/include/pthread/qos.h) for scheduling requests.
The requested class and the effective priority can differ during a join.

Ardoise and Trame connect to other processes through Unix sockets. Darwin stores a byte length before the address family.
Reserve a terminator inside `sun_path`. Reject embedded NULs and names that need more storage instead of silently contacting another endpoint.
Read the connected peer's identity from the socket. The directory owner alone does not identify a process.
Keep name resolution on a worker. In [Darwin's addrinfo](https://github.com/apple-oss-distributions/Libinfo/blob/main/lookup.subproj/netdb.h)
the canonical name precedes the address. Both belong to the result list until `freeaddrinfo`.

Classeur publishes files relative to open directories. Moving a directory must not redirect an operation to its former path.
Finder can spell the same name differently from the directory stream. Ask the volume for `ATTR_CMN_NAME` with `FSOPT_NOFOLLOW`.
`realpath` also replaces symbolic links with their targets. For example, it changes `/var` into `/private/var`.
That would give an open tab a second path and can select a target instead of the link.
Keep the name lookup separate from path resolution. Reject a truncated attribute record before reading its relative offset.
The caller supplies child names and owns the directory descriptors. Reject absolute paths and `..` before calling libSystem.
Use `O_NOFOLLOW_ANY` to refuse symbolic links in any component. Use `AT_SYMLINK_NOFOLLOW` to inspect the link itself.
With `RENAME_EXCL`, publication cannot overwrite an existing destination.
Plume also needs `RENAME_SWAP` to keep the previous entry available for verification and undo.
An exchange changes both names atomically. The caller still checks which file each name denotes.
Keep the flag values, `AT_FDCWD`, `NAME_MAX` and the Finder visibility bit in the Darwin bindings.
Opening a candidate file with `O_NOCTTY` keeps a terminal from becoming the process's controlling terminal.
Plume also checks that a second hard link prevents replacement and that an explicit timestamp change invalidates a saved snapshot.
Successful `fdopendir` transfers the descriptor to the stream. Close it with `closedir`. On failure the caller still owns it.
See the [XNU headers](https://github.com/apple-oss-distributions/xnu/tree/main/bsd/sys) and the [libc directory interface](https://github.com/apple-oss-distributions/Libc/blob/main/include/dirent.h).

Trame and Classeur need volume flags and mount points. Keep the public `statfs` record in `std:sys/darwin`.
Use the [Ventura 64-bit inode layout](https://github.com/apple-oss-distributions/xnu/blob/xnu-8792.41.9/bsd/sys/mount.h) and the unsuffixed libSystem symbols on arm64.
`statfs` looks up one path. `fstatfs` checks the open directory that the watcher owns, even after a rename.
`getfsstat` takes a signed byte capacity and returns a record count.
A null buffer counts mounts. A non-null buffer returns at most the number of whole records that fit.
The mount table can change between calls. The caller owns buffer sizing and retry decisions.
Use `MNT_NOWAIT` alone to list cached records without refreshing mounted filesystems.
Keep volume selection and access policy outside the bindings.
Document the unit, lifetime and return convention at each binding. LibSystem calls return
errors in different ways: some set errno, while POSIX spawn and pthread calls return the error number.

Timed waits use `__ulock_wait2`. macOS 13 lacks `os_sync_wait_on_address`.
With `ULF_NO_ERRNO`, [XNU](https://github.com/apple-oss-distributions/xnu/blob/xnu-8792.81.2/bsd/kern/sys_ulock.c) returns a waiter count on success and a negative errno on failure.
Like [libplatform](https://github.com/apple-oss-distributions/libplatform/blob/main/src/os/lock.c) and [libpthread](https://github.com/apple-oss-distributions/libpthread/blob/main/src/pthread_cond.c), treat interrupts and copy-in faults as transient.
Allow one retry per wait to recover from a transient error without spinning on persistent errors.
Check the word again before retrying and on failure. A negative status alone cannot report a wake.
Keep one monotonic time budget across retries and stolen semaphore permits. A zero kernel timeout waits forever.
On the last check, consume an available permit even at expiry.
Read the condition sequence with the mutex held again, so a signal during reacquisition is observable.

For `kill_tree`, keep the group leader waitable until close. Its identifier must stay reserved while descendants can receive a signal.
On macOS, `waitid` can report a stop even with `WEXITED`. Wren saw a suspended shell reported as exit code 145.
Only `CLD_EXITED`, `CLD_KILLED` and `CLD_DUMPED` end a wait. A normal exit can itself have code 145.
Only `CLD_KILLED` and `CLD_DUMPED` set `Process_State.signal`. Wren can use this field without a second `waitid`.
With `WNOWAIT`, consume a stop or continuation separately. Exclude `WEXITED` from that call so a concurrent exit stays waitable.
Otherwise a blocking wait can repeatedly read the same notification. A bounded wait keeps its original deadline.
An exited leader does not imply an empty group. Always signal the group before reaping the leader.
XNU's [killpg1](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/kern/kern_sig.c) reports `EPERM` if no member accepts the signal.
This includes groups whose members have all exited. A pipe can reach EOF while a descendant still appears in `proc_listpgrppids`.
The [exit path](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/kern/kern_exit.c) drops process references before it closes files.
Both [getpgid](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/kern/kern_prot.c) and
[pgrp_iterate](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/kern/kern_proc.c) look up live members with `proc_find`.
Accept `EPERM` only if a complete list includes the reserved leader and every lookup reports `ESRCH`.
An incomplete list or any other lookup result leaves the permission error intact.
Test this with two children in one group. Hold both exit statuses until the group closes, independent of launchd's schedule.
On a real signal error, report the error and still arrange to reap the direct child. Close consumes the handle in both cases.

Inspecteur needs parent IDs for the process tree, nice values for scheduling and paths for the Properties view.
Keep the public libproc records in `std:sys/darwin`. Image lookup and directory lookup share the same vnode record.
Darwin uses signed `char` arrays. Interpret their storage as bytes before reading a path, including non-ASCII names.
Treat `proc_listpids` results as byte counts. Retry a full buffer with a larger one, with a fixed retry limit.
Discard nonpositive identifiers. The API has no generation number or truncation flag for changes inside the kernel.
Use `PROC_PIDTBSDINFO` for the parent identifier, the signed nice value and the process start time.
Before publishing paths, read the start time again. Reject a missing or changed identity instead of mixing records.
Path reads are separate snapshots. The same process can change its executable or working directory between calls.
Use `proc_pidpath` for the executable and `PROC_PIDVNODEPATHINFO` for the working directory.
XNU can return a partial working directory path because it ignores the path builder's status.
Require an absolute path that resolves to the device and inode returned with the directory.
Keep an unavailable path absent if the process identity is still valid. Never infer arguments, environment or user names.
Allocate results only after validation. If allocation fails, release any owned partial result.
See Apple's [libproc wrappers](https://github.com/apple-oss-distributions/xnu/blob/xnu-8792.81.2/libsyscall/wrappers/libproc/libproc.c),
[ABI records](https://github.com/apple-oss-distributions/xnu/blob/xnu-8792.81.2/bsd/sys/proc_info.h),
[process queries](https://github.com/apple-oss-distributions/xnu/blob/xnu-8792.81.2/bsd/kern/proc_info.c)
and [path builder](https://github.com/apple-oss-distributions/xnu/blob/xnu-8792.81.2/bsd/vfs/vfs_cache.c).

Compile the existing `quad.bento` entry points to AIR libraries. Load the libraries through Metal without a shader compiler on the user's Mac.
Use the GPU of the main display when available. On a headless Mac request the default Metal device.
This keeps the [required CoreGraphics dependency](https://developer.apple.com/documentation/metal/mtlcreatesystemdefaultdevice()) in command line programs.
The two stages read the same command buffer at index zero. Blend premultiplied color into a BGRA8 target.
Read [`MTLDevice.maxBufferLength`](https://developer.apple.com/documentation/metal/mtldevice/maxbufferlength) once when opening the device.
Keep this byte limit with the renderer. The device property and the command status use the same unsigned Objective-C getter.
Closing a nil handle has no effect. Submission rejects nil handles, negative command counts and vertex counts above the unsigned 32-bit limit.
A clear-only pass needs no upload buffer. A draw must have command words.
Compare the word count with the byte limit divided by the word size. Multiply only after that check, in the unsigned type used by Metal.
Invalid submissions leave the output intact. Keep the upload buffer until submission returns.
Test rejected submissions and synthetic byte limits in the Metal module without a GPU.
When a device is available, submit the same valid one-pixel draw with a real renderer at both sides of the upload limit.
One byte below the upload size, require refusal and unchanged output. At the exact size, require the expected BGRA8 pixel.
With a zero upload limit, require a clear-only pass to replace that pixel.

Only a missing device skips the Metal test (exit 77). Recreate the offscreen target at each size and reject an oversized axis.
Compare every BGRA channel against immediate software rendering after completion. Keep translucent layers shallow:
allow two byte levels for intermediate BGRA8 rounding in overlapping draws. Require exact bytes for opaque samples and padding.
Overwrite borrowed image and mask bytes before submission. Replay the same commands to catch stale payload offsets.
A short destination must stay untouched. Run the [same scene](../../../tests/data/render_scene/scene.fm) with software tiles
in the ordinary test suite. Tile output must match immediate software rendering exactly.
Include the scene source in the development archive. Run the tile, frame and upload tests even on a Mac without a Metal device.

The offscreen example shares a CoreGraphics bitmap with the Metal readback. Verify the actual row stride and bitmap flags before viewing its memory as packed BGRA8.
Fill the entire bitmap with opaque red through CoreGraphics and check for BGRA bytes `00 00 ff ff`. A red and blue swap fails this check.
Run the CoreGraphics checks before probing Metal so that exit 77 confirms the bitmap checks passed but no device is available.
If a device is available, reuse the same storage. Every Metal pixel must differ from the initial red so that a skipped write fails.

Clipping can leave one visible pixel between distant signed edges. Two distinct right edges can round to the same float
but select opposite source pixels. Check those colors independently of the software reference, also near signed limits on the vertical axis.

Check cross-builds with independent object readers. On Apple Silicon verify the signature before execution,
run the hosted programs, link a Formula object with Apple tools and rebuild the compiler.
Compare bytes across worker counts. A successful cross-build alone establishes neither execution nor GPU support.
The [Mac test archive](../../../docs/darwin.md) keeps the compiler next to its library and source.
Run each counted suite with the compiler of the same mode. Pass that compiler to tests that launch a child.
Build and run the LPF snapshot suite outside the archive. Its temporary executable embeds the compiler but has no installation.
When `FORMULA_ROOT` is empty, test builds start the library search at `FORMULA_TEST_BIN`.
Use the ordinary installation search without changing the environment or the working directory inside the test.
Keep the embedded compiler's own path and digest for the analyzer snapshot.
Write both test streams to a regular file. A descendant can outlive a timed-out suite and keep a pipe open.
Check the suite exit status and the expected summary independently.
For each mode, build the compiler on Linux with one worker and with sixteen workers. Require identical bytes.
Build it again on Apple Silicon with each worker count. Each native build must replace its running image with a new file.
Keep the old file open during the build so the file system cannot reuse its identity.
Check the signature, version and bytes against the original cross-build before running the next compiler.
Keep the cross-built images intact so both native builds have an independent reference.
Pass the complete Git revision as `FORMULA_COMMIT` on both hosts. Keep that input in `revision.txt` for local rebuilds.
This identifies the tested development build even after a user extracts the archive outside the checkout.
On each host, run the root `build.fm` once per mode with the verified release compiler.
Use a fresh output directory and compare the entire image with the direct build.
The small writer test cannot detect a lost revision, an extra workspace root or an exhausted `#run` budget on the compiler itself.
Check the native signature of each image with the same system tool used for the C witnesses.
Run a build outside that directory with `FORMULA_ROOT` unset to detect accidental use of the checkout.
Include the [configuration example](../../../examples/config/) with both input files.
Convert one file with the native compiler and compare the result with the other file.
This tests local library discovery, argument forwarding and file access together.
Include the nested workspace and protocol fixtures in that archive. The native driver must reject Linux system calls
for a Darwin child and accept the portable X11 protocol without a display or the Linux transport.
Compare each C ABI witness object between Linux and the Mac in both optimization modes, with one and sixteen workers.
Compile the C part independently with Apple Clang. Check the signature of the linked executable before running it.
An inlined variadic call must deliver both words and leave the next argument in the correct slot.
Two specializations of one foreign declaration must call the same C function. Its ninth and tenth arguments check packed stack slots.
Calls in both directions check short vectors, nested records, wide vector alignment and zero-length array fields.
The stack bank witness leaves one register free in each bank. A pair that cannot fit goes to the stack and closes its bank.
Check the values that follow aligned and packed records, an HFA and an HVA. These values expose padding errors in the mixed stack layout.
Pass the same aligned record twice after the general registers fill. Check that the caller provides two aligned, independent copies.
Run the relative pointer, slice and nil tests on Apple Silicon. An argument can change storage when it crosses a register or stack boundary.
Check internal links after a record copy, external links through a borrowed record and the final address of a packed Formula result.
Use independent callers to check the static data and local stack addresses. Run the standalone static data program too.
Build and run the Metal pixel test and the CoreGraphics example in both modes.
A skip needs independent confirmation that the host has no device. A release needs a successful pixel check.

Run the [LPF transport tests](../features/lpf.md#shared-channel-descriptors) with both native compilers.
Use the matching compiler as the child provider. A zero-byte pipe read must prove that the provider excluded unrelated descriptors.
Check the kernel wake independently of the protocol: the shared word must remain unchanged while the child waits.
Stop an editor before attachment and after readiness. Keep the observer's mapping live so it cannot hide a missed exit.
The controller owns the only writer on the editor's standard input. An explicit token opens the launch gate.
Before the token, EOF cancels launch. After launch, EOF makes the editor exit and lets the provider's owner watch act.
The legacy wrapper reads the gate itself, so the controller can release it after the editor dies and the kernel reparents it.
For an approved project, register the launcher, the generated driver and a ready, passive descendant in the dedicated group.
The launcher signals its group and calls `_exit(0)` on owner exit. Accept either SIGKILL or that clean exit for the launcher.
The driver can also exit cleanly through its own watch.
Require SIGKILL for the passive descendant. It has no LPF watch and its own time limit.
Check the private directory. An exit event and ESRCH establish process exit. Only wait for and reap the controller's direct children.
Keep the editor's group identifier reserved until cleanup. Never signal the approved group from a reported PID.
Keep an ordinary startup as a control. Only the selected initializer can run before the imported pack's globals.

Cross-compile the [security service](../features/security_services.md) tests with the compiler that produces the archive.
Run both modes on the Mac. Check the signatures before any test loads a library.
The host must supply Homebrew OpenSSL and AWS-LC. Do not copy a host library into the archive.
The executable-relative test uses a sibling `Frameworks` directory to reproduce the bundle layout.
Keep Homebrew OpenSSL available while testing invalid paths. Otherwise a fallback to that library can pass unnoticed.
