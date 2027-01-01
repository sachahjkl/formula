# The bootstrap of the compiler

## Purpose

The Modus entry point starts with an empty context. The build supplies both allocators from its own arena.
No allocation in the compiler depends on a host context or outlives the synchronous call.

On Modus an arena charges its capacity to the process before the first write. The caller can limit each worker or interpreter scratch arena.
Each nested workspace inherits the outer program's arena capacity for both disk and borrowed inputs.
The four checker tables need stable addresses across the full index space. Reserve uncommitted objects for them.
The process pays for their frame lists at reservation and for data pages at commit. A nested build owns a separate reservation.

Use the full reservation for a nested workspace. On Windows the buffer length counts only the pages committed so far.

Build programs write to the output procedure of the caller. The procedure sees the file name and borrows the bytes only for the call. It can refuse an unexpected name or size. The caller publishes the results only after the entire build succeeds.
The compiler inside Modus has no host file writer. Refuse a host path if a call lacks its output procedure.
Keep that refusal separate from the Linux and Windows writers so the module imports no host file operations.

The native compiler receives a closed table of borrowed files. The caller keeps the paths and bytes alive through code generation. Paths use the same normalized spelling as imports. Strict byte order rejects duplicate names and gives each folder the order of a host build. An absent path stays absent. Project discovery, disk caches and editor overrides cannot supply a missing input. Nested workspaces inherit the table. The caller binds collections explicitly and receives the same module bytes that the command line writes.

Formula bootstraps from plain-text hexadecimal seeds to a self-hosted native compiler with zero C compiler, zero assembler, zero linker, and zero external libraries. This document records why the bootstrap moved from C11 to the zero-C Trusting-Trust seed chain and how Formula integrates with `modus`.

## History: C11 seed (Phase 1) to zero-C seed (Phase 2)

1. **Initial C11 stage**: On 2026-12-01, the compiler started in freestanding C11 (`bootstrap/*.c`), compiled identically by `clang` and `chibicc`. That kept the early compiler small while the language stabilized.
2. **Phase 1 freeze**: Once the pure-Formula compiler in `src/` reached 100% test parity and cryptographic debug and release fixed points, `bootstrap/*.c` was reduced to a debug-only Stage 0 seed whose sole job was compiling `src/` into `stage1`.
3. **Phase 2 cutover (current)**: `bootstrap/` replaced the C11 compiler completely with a zero-C Trusting-Trust seed chain (`hex0 -> hex2 -> m0 -> proto -> bridge -> seed -> bootstrap`) on both Linux x86-64 (ELF64) and Windows x86-64 (PE32+). All `bootstrap/*.c`, `bootstrap/*.h`, `bootstrap/system_linux.s`, `bootstrap/formula.rc`, `bootstrap/formula.ico`, and `src/build.fm` files were deleted.

## Current zero-C bootstrap chain

The seed has no deployment flag. Its synthetic `base:target` uses the supported floors for Linux and Windows.
The host can reach version guards through `std:os.process_start`, including Linux `close_range`, before self-hosting.
Keep those floors consistent with `std:sys/linux`, `std:sys/windows` and `checker.program_glibc_minimum`.

Check procedure bodies of at least 32 tokens across the library, compiler and project tools.
Compare source tokens, not lines or procedure names. Keep literals and references
to other procedures significant. Name both locations so the author can choose the
shared implementation. Include the signature for a single return expression. For
example, single and double precision dot products use the same expression.

The compiler, tests and tool use the same host queries. Check direct procfs paths for
data already supplied by startup, CPUID or uname. Keep procfs for Linux interfaces
that need it, such as the running executable and the task list.

The release workflow verifies two builds with the same commit input. It passes that commit to
`formulatool package` so the tool stages the verified binary. The local build cache has no record
of these builds. Asking it for a fresh compiler would replace the binary with an unmarked build.
The extracted archive must report the requested commit before publication.
Package both archives from that binary. Use a fresh release directory for each platform.
Keep the ordinary names for `formula upgrade`. Use `formula-structured` for the archive that includes FMDB.
Both variants require the license, README, wordmark, icon, guide, compiler sources, library and all listed examples.
Check the common files again after extraction. The README needs `docs/wordmark.svg` even when the reader is offline.
Keep links to bundled files relative. Link to the repository for files that only a checkout contains.
Each listed example needs its build file. An incomplete checkout once produced a valid checksum for an archive without a license.
The [Metal example](../../../examples/metal/) builds directly from its folder and has no build program.
Require its source and the [Apple Silicon guide](../../../docs/darwin.md) in both variants on all hosts.
This also lets Linux and Windows users cross-compile the example from an installed release.
Always run the extracted `stdlib_os` example. Its absence used to disable its own check.
Ship the configuration example in both archives and the Nix package.
Run it on both bundled files after extraction. Both must give the same provider name without loading a provider.
Require `src/driver/main.fm` and check the extracted `src/driver` with its bundled compiler and library.
An ordinary archive without the main file once passed the installed compiler tests.
Share the version line parser with [the installer](../features/upgrade.md#verification-order). An expected commit must match the complete build metadata.
Both variants share a directory. Each invocation owns a private staging directory and four output files.
Never remove the caller's directory. Keep unrelated files and the other variant intact, in either build order.
Build and test the archive in staging before replacing any output. Replace each file by rename on the same filesystem.
The four renames do not form a transaction. Publish only after both commands and the checksum checks succeed.

The same input files for one target must give identical archive bytes across hosts.
The system archiver preserved the build account, file times, permissions and directory enumeration order.
Use the standard library to write both variants in a fixed order with relative paths and fixed metadata.
Use the UTF-8 order of `os.read_directory`. In tar archives, set directories and the compiler to mode 0755 and all other files to 0644.
The ZIP writer identifies Unix as the originating system. Zero external attributes make Info-ZIP create directories with mode 000.
Set the Unix file type and permissions in the central directory for every entry, independent of the build host.
Use 0644 for regular files and 0755 for names ending in `/`. Set the DOS directory bit on those names.
Keep this rule in `std:archive/zip` so that callers never have to edit writer metadata.
Use the platform extractor as an independent check of the archive before running the extracted compiler.
Compare the extracted executable byte for byte with the executable in staging. Use the staged rebuild for a local structured package.
A different executable can report the same version. Reject it before running any probe.
Clear `FORMULA_ROOT` and `FORMULA_ANALYZER_BUILD_PROJECT` in each child on all platforms.
An inherited installation can hide a missing library in the archive. Only a build from a staged source tree selects its local library explicitly.
Stop EditorConfig and project discovery at the private staging directory. Both the bundle and the extraction tests run below that directory.
A rule in the output directory once turned A1004 into an error in the standard library test.
It can also change the settings recorded in `compiler.fms`. Use the default settings for this staged release tree.
A parent `lexicon.lex` once selected an unrelated analyzer for the extracted compiler.
Keep both boundary files outside the bundle. Test both variants with conflicting settings and an unresolved analyzer in the parent directory.

After download, check each SHA-256 file against the expected name and bytes. Compare each stable archive with its versioned copy.
Stage only those files for publication. A manual run stops after verification, even when it targets a tag.
Only a push of the matching version tag can publish the archives.
When a signing key is available, sign and verify each archive under its own name.
The trusted comment contains the file name, so one signature cannot describe both names.
Ship `.project/image.png` beside the `src` and `library` trees. The generated GUI driver needs this
relative path when it builds the Windows application from an installed compiler.

With `formulatool package --structured`, freeze the staged compiler with `--release --portable --database`.
For an unmarked local build, compile `src/driver` relative to the staging directory with the verified compiler.
An absolute `--root` can otherwise embed host paths in the executable that the portable source cannot reproduce.
Use the same commit definition as the packaged binary. Ship one FMDB file, `compiler.fms`, and its BLAKE3 pin, `compiler.fms.blake3`.
The file contains the complete revision history. The pin authenticates every byte, including the catalog.
After extraction, isolate the compiler, the database and the pin from all source and library folders.
Clear inherited paths to the compiler sources. Check that `source history` reports one initial generation with that pin.
Build directly from `compiler.fms` without the cache. Compare the executable with the packaged binary byte for byte.
Run `source recover` with the same pin and compare the recovered bytes with `compiler.fms`.
Resolve the existing smoke directory to its canonical path before choosing the export destination.
The output directory can have a symbolic link in its path. Keep the export command's checks for symbolic links.
Export the recovered database. Use the rebuilt compiler and the exported library to compile the exported driver without the cache.
Pass the original commit definition to the text build. Require the same executable from all three builds.

```text
hex0.hex -> hex0 -> hex2 -> m0 -> proto -> bridge -> seed -> bootstrap -> debug-1 == debug-2 (build/formula-debug) -> release-1 == release-2 (build/formula)
```

- **Linux**: `sh bootstrap/linux/bootstrap.sh` writes `build/bootstrap/seed/*` and `build/bootstrap/stages/bootstrap`, requiring only POSIX `sh`, `awk`, `printf`, `cat`, `chmod`, `cmp`, and `mkdir`. `formulaPackage` in `flake.nix` builds inside `pkgs.stdenvNoCC` with `nativeBuildInputs = []`.
  The Nix compiler carries the interpreter and library paths for dynamic Linux programs.
  Keep the loader paired with glibc. Include Vulkan and XCB for native rendering.
  The install check runs a program with an empty tool search path and no display.
  This catches accidental dependencies on a developer shell, system linker or GPU.
- **Windows**: `bootstrap\windows\bootstrap.ps1` (or `bootstrap\windows\bootstrap.cmd`) requires zero installed build tools (only stock PowerShell + `certutil`).
- **Fixed points**: `bootstrap --threads 1 build src/driver -o debug-1`, then `debug-1 build src/driver -o debug-2` verifies `debug-1 == debug-2` -> `build/formula-debug`. Then `debug-1 build src/driver --release` -> `release-1` and `release-1 build src/driver --release` -> `release-2` verify `release-1 == release-2` -> `build/formula`. Pass `--test` / `-Test` to run the seed tests (capturing negative-test output so passing builds stay clean).
- **Diverse double compilation proof**: `debug-1` built from the zero-C `hex0 -> ... -> seed -> bootstrap` chain reproduces the exact same SHA-256 hash (`d73eea97289ff4c2a152099eadb0ed5b8250aef4c17de62064118821542edfc7`) that the deleted C11 `clang`/`chibicc` seed previously produced, proving equivalence across independent bootstrap lineages.

Read [bootstrap_seed.md](bootstrap_seed.md) for stage-by-stage technical details and W^X binary invariants.

## WebAssembly checks on the host

The test suite validates and executes WebAssembly output with WABT on both hosts.
This catches differences in the address layout that the host compiler uses for `#run`.
Keep WABT outside the bootstrap. The Linux development shell supplies it.
For Windows CI, verify the release archive against a pinned digest before adding its tools to the search path.

## Native Windows checks

The Windows runner supplies NTFS, LLD and LLDB. Keep the tests in `tests/windows_native` separate from the portable suite.
Wine can change a security descriptor during creation. Run the inherited and protected permission checks on native files.
Remove `FORMULA_TEST_TRAP` and clear `FORMULA_TEST_FILTER`. An empty trap variable still selects the trap child.
Check the volume of the test directory and the number of tests that ran in each mode. A filter can select zero tests and still return success.
Load the PDB with the native reader. Keep the debugger transcript for each build mode so a line lookup cannot stand in for a stop and resume.
Keep the transcripts on failure too. Each test shares a deadline across its child tools. Reserve time for job cleanup within the runner's limit.

## The pin of modus

The pinned revision predates error enums. Apply the status declarations in
`nix/modus-error-enums.patch` to the integration source. Each enum already names zero
as success. The second patch records explicit discards from `migrate --rule E5087`.
Generic bodies need explicit discards for `system.call` and two deferred calls to `memory_unmap`.
Include the font adapter in `modus:trame_host`. Only a run with `TRAME_SOURCE` checks its six collection writes.
The pinned Git source reader imports the former flat module names. Apply `nix/modus-git-imports.patch`
to select the nested paths with explicit aliases. Keep the vendor snapshot and the pin unchanged.
Constant array projections retain the element type in arithmetic. The pinned Intel Wi-Fi code
uses the resulting `int` constants at four `u64` boundaries. Apply
`nix/modus-iwl-firmware-u64.patch` to convert the byte and page counts at those boundaries.
Remove this patch when the pin contains the four conversions.
An enum can hold an unnamed value even when a switch covers every named member.
Apply `nix/modus-unnamed-enum-values.patch` to reject these values in eight procedures.
Return after each switch so the checker still reports missing named members.
An unknown Git method has no media type. Reject it before comparing response headers,
since an empty Content-Type can otherwise match the empty result.
Remove this patch when the pin handles all eight exits and rejects unknown methods in Git responses.
Check the patches against the pinned tree. Remove each patch when the pin contains its edits.

- **One checkout supplies both hashes and the reader.** `lexicon.lex` names `sachahjkl/modus`. `formulatool pin-modus <full-git-revision>` checks the revision that Nix returns before it updates `pins.lex`. It keeps the explicit fields and replaces only the commit, Nix archive hash and tree hash. It hashes the Nix store path with `std:vendor` so Formula needs no vendored copy of Modus.
- **The reader of the pins is a copy of `tools/modustool/pins/pins_reader.nix` of modus**, in `nix/pins_reader.nix`. Nobody edits the copy by hand. A flake check refuses it when it differs byte for byte from the reader in the pinned modus tree.
- **Modus integration verification (`formulatool modus-tests`)**: compiles the pinned kernel as a relocatable ELF64 object with `--no-simd`. The build program exports only `entry` for the bootloader and `kernel_interrupt` for the assembly. It passes the compiler image to the standard ELF writer without hosted startup. The tool assembles the pinned `processor.asm` with `std:arch/amd64/assembler`. Pass both objects and `entry` to `std:binary/modus/linker` so it resolves their references and records the image rebases. The compiler's direct module output has no assembly input and must still refuse unresolved symbols.
- Compare the original kernel objects and linked Modus v9 modules from one and four compiler threads in debug and release. Check `--no-simd` in both modes by disassembling the linker's inspection copy of the compiler object. The copy contains the final relocated code without `processor.asm`, which deliberately reads and restores vector state. Keep the original object for byte comparison. Run the Modus module reader over both linked kernels and the compiler export samples from both modes. Build the UEFI bootloader as x64 COFF in debug and release with both thread counts. Embed the linked release kernel. The step also executes the freestanding Modus `@(test)` suites.
- **Refused: a second pin of modus or of its reader.** Two pins of one thing can disagree.

## The modules of modus

- **The step `modus_modules` of `formulatool test` builds each module of `src/modules/` of the pinned modus**, in debug and `--release`. `modus_tests` builds the kernel and the boot. Decided on 2026-12-10: the suite built 16 test packages and no module, so the lowering stopped with an internal error on three of the 186 modules of modus, and no step saw it.
- **The modules are the ones that modustool builds with formula** (`build_modules_formula` in tools/modustool/commands/build.fm of modus):
  - each `module.lex` under `src/modules/` gives one module, or one for each item of its `let ... in [...]` (`script_fonts_planner` gives two);
  - the module has the target `Freestanding`, a form that is not `Kernel`, no source outside, and no `.asm` file;
  - each module that it imports is such a module.
  The toolkit demo also needs a Trame checkout for this language revision.
  Use `TRAME_SOURCE` for that integration. Keep the toolkit out of the compiler's
  dependency graph. Modus pins its own toolkit for the native compiler.
- **Each module builds as modustool compiles it**:
  - its folder of the tree that `MODUS_SOURCE` names;
  - the collections `modus`, `driver`, `internal`, `lex` and `modulus`. Bind `std` to this compiler's library. The source checkout also holds the library of the native Modus compiler, which has its own language revision;
  - `--define TARGET_OS=Freestanding` and each define of its `module.lex`. The Trame demo needs `TARGET_OS=Modus` to select the Modus window driver;
  - an object (`--emit obj`), as a module calls the procedures of the modules that it imports, which modustool binds after the compile.
  - Refused: the copy of `modus_stage`, as a module reads its fonts with `#load` from a path relative to its folder (`../../../../resources/fonts`), which holds only in the tree of the repository. The compiler loads no test file in a build, so the tree gives the files of the view of modustool.
  - Refused: running modustool itself. It passes `--release`, `--collection` and `--out` before `build`, which the compiler refuses since its flags follow their command.
- **All selected modules must build in both modes.** The current pin fixes the last three failures in `panel_display`, `gears` and `code`. Report each failure with its module, folder, mode, exit code and log.
  - On 2026-12-10 the list held `panel_display`, a fault of modus, and the three internal errors of the lowering of formula, in `assemble`, `display_conformance` and `settings` (`store$T` of the writer of modules), `root` (named arguments) and `probe` (a conversion of a slice in a call). The first went the same day: `unaligned_store` of a record (`tests/memory_intrinsics_aggregates.fm`); then `root`: a named argument that takes the address of a local (`tests/named_argument_places.fm`); then `probe`: a constant of a body that a union takes (`tests/union_constant_variants.fm`). The faults of formula in the list are gone.
  - The step found a SIGSEGV of `--release` in `drawing` and `text_rendering`, fixed the same day ([one_ir.md](one_ir.md), "A failed lowering reads no table at NO_VALUE").
- **Time**: 22.5 s on 16 processors, alone, and 94 s of processor. The compiles of a mode run as many at once as the machine has processors, each on one thread. Each worker takes the next module, so a long compile holds one worker only. The first form, which waited for the oldest compile, took 36 s.

## Candidate checks with Modus 75bb7574e

The host compiler and the compiler inside Modus can come from different revisions.
Setting `FORMULA_BIN` alone leaves the guest compiler and standard library at the revisions in the Modus tree.
Likewise, `TRAME_SOURCE` selects the desktop demo's collections for `formulatool modus-modules` only.
Keep the pinned integration check and test the candidate in a separate copy.

On workhorse, Formula `2fc6eb36` passed 16 freestanding packages (255 procedures, 1,001,853 assertions) and 886 host suites.
All 200 modules built in debug and release. The `trame_demo` objects with Trame `7af07dc3` matched at one and 16 threads.
The boot, console and desktop scenarios passed with the original vendored dependencies.

For the candidate desktop run, copy Formula's `library` to `vendor/std` in the isolated Modus tree.
Copy Trame's `src` and `vendor` to `vendor/trame` and `vendor/trame_vendor`.
The headless desktop presented the first Trame frame and completed ten application commands.

For the compiler run, also copy Formula's `src` to `vendor/formula_compiler` and rebuild `modustool`.
Check each copied tree against the source before running `modustool machine formula`.
The guest reached the compiler fixed point and verified the signed image with 27 modules.
QEMU booted the 64 MiB FAT32 volume written by Modus and shut down cleanly.
The release `formula.module` SHA-256 was `fc41218498ae7b8c051eeead3f032059bad9d9107e8088a63e12a388add10516`.

## Refused forms

- **Retaining a C11 bootstrap compiler after Phase 2 cutover**: keeping `bootstrap/*.c` duplicates maintenance across two compilers and preserves a C toolchain dependency that the zero-C seed eliminates.
- **Opaque precompiled binary seeds**: every stage from `hex0.hex` onward builds deterministically from human-auditable text files in the repository.
