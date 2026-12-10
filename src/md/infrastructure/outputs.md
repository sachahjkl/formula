# The outputs

## Purpose

This file says what the compiler gives, what the build program writes, and how a module runs on a Linux host.

## The rule: the compiler writes no format

The compiler in C gives facts: the bytes of the segments, the exports, the symbols, the relocations, the line rows, the types and the variables. It writes no file format. The build program writes each format, in formula.

| Output | Who writes it | User |
|---|---|---|
| A module | The writer of modus, `modus:contract/module_file_writer`, translated to formula, run by the build program | modus, and a Linux host through the ELF wrapper |
| The debug object of a module | The writer of modus, `modus:contract/debug_object`, translated, run by the build program | The stop reports and the debugger of modus |
| The ELF wrapper of a module | A source module of formula, run by the build program | A Linux host: the tests of the compiler, the host tools |
| An EFI application (PE32+) | `library/binary/pe` (`std:binary/pe`), run by the build program | The firmware: the boot program of modus |
| A Windows executable (PE32+ `.exe`) | `library/binary/pe` (`std:binary/pe`) with `library/sys/windows` (`std:sys/windows`), run by the build program | Native Windows x86-64 programs (`SUBSYSTEM_WINDOWS_CUI` / `SUBSYSTEM_WINDOWS_GUI`), cross-compiled with no external linker |
| A dynamic Linux executable (ELF64) | `library/binary/elf` (`elf.file_dynamic`, `elf.write_dynamic`), run by the build program | Linux x86-64 programs dynamically linking C `.so` shared libraries (`PT_INTERP`, `PT_DYNAMIC`, `.dynsym`, `.dynstr`, `.hash`, `.rela.dyn`, `.got`) with no external linker |

## One writer of the module format

The design of modus refuses a second writer of the module format: "Two writers drift apart" (`src/md/features/first_compiler.md` of modus). The owner decided this form on 2026-12-01: the build program calls the writer of modus, the same source that the tool of modus and the module `assemble` use, translated to formula and run by the interpreter of the compiler.

- **The cost.** The main cost of the writer is the copy of the bytes of the segments, which the interpreter runs as a native copy. The rest is the tables of a module: thousands of records, not millions. Plan value: under 2% of the build of modus. The measure decides ([../features/metaprogramming.md](../features/metaprogramming.md), "Refused forms", native execution).
- **The description of the exports.** The tool of modus reads the Odin sources to describe the exports today. With formula, the build program reads the typed declarations of the message `Typechecked` and gives the writer each description. The code that maps a type to a `module.Type` is a source module of modus, in formula.
- **What the compiler gives** is the form of `Module_Parts` of the writer: the build program makes no format, it copies fields.

## A module on a Linux host: the ELF wrapper

A Linux program in formula is a module in an ELF wrapper. So the code that a test runs on the host is the same bytes that run on modus, and the cache holds modules only.

- **The wrapper maps the module in place.** The wrapper is one page of ELF headers and stub, then the module file unchanged. Each segment of a module file starts on a page, so one program header of ELF maps each segment from the file, with no copy. One more program header maps the whole file read-only, for the stub. The executable is position-independent (`ET_DYN`): Linux chooses the load address.
- **A stub applies the rebases, binds import slots, then calls the entry.** The rebases of a module use the RELR form, the form of ELF too. The stub is written once in `library/binary/elf_wrapper`: it reads the rebase words from the mapped file and adds the load address of the module, binds each `Import_Slot` of a supported system import to the runtime address of its Linux syscall shim in page 0, makes each `Read_Only_After_Load` segment read-only with `mprotect`, sets `r15` to the default context when provided, calls the export `entry`, and exits with its result. The build patches displacements and counts into the stub. Machine bytes and not formula: a stub in formula needs a second workspace and a call form for its arguments, for a small fixed routine that does not change.
- **The tail of a page.** The program header of a segment maps whole pages, so the bytes of the file after `file_size` fill the rest of its last page. Linux sets them to zero in a writable segment only. The build refuses a module where these bytes are not zero in a segment that is not writable; the writer of modus pads the segments with zeros.
- **Linux host imports (`std:sys/linux`).** A module that computes only runs on both systems with no change: the tests of the compiler, `assemble`. A Modus module imports `modus:system` directly (Modus rejects POSIX, `ioctl`, `fcntl`, and negative `errno`). A Linux-hosted Formula program (host tools, compilation visualisers, X11/Wayland programs) imports `std:sys/linux` (`library/sys/linux`), whose global `linux_slots` table holds `"c"` procedure pointers for Linux x86-64 syscalls: files, memory (`mmap`/`munmap`/`mprotect`), monotonic time and sleep, pipes, sockets, polling, `ioctl`/`fcntl`, and process control. `library/binary/module_image` detects `compiler.global_place(w, "linux_slots")` and writes `.Imports` (`linux.IMPORT_HASH`) and `.Import_Slots` records into the module file. `library/binary/elf_wrapper` validates the import hash and fills the slots in its startup stub with position-independent x86-64 Linux syscall shims embedded in page 0.
- **A table of symbols.** `base:compiler` exposes `procedure_count`, `procedure_name`, `procedure_start`, `procedure_size`, and `global_place`. Both `library/binary/elf_wrapper` and `library/binary/elf` append non-loaded ELF64 `.symtab`, `.strtab`, `.shstrtab`, and section headers after the image/module bytes (keeping the module file at offset `0x1000` byte-for-byte unchanged), so `gdb`, `perf`, `nm`, and `readelf -s` resolve `_start`, every Formula procedure, and the syscall shims. DWARF lines come later.
- **No second reader for modus.** The wrapper reads the module format only in the stub, at the start, for the rebases and the import slots; the modus loader is the reader that `validate` defines. The test of the wrapper runs `module.validate` on each module that it wraps.

## The in-memory runner of the tests

The tests of the backend run its code with no file. The test harness of the compiler takes the message `Output`, copies the segments into executable memory of the test process, resolves the relocations, and calls the procedure.

- **It is not a writer of a format.** Nothing is written, and nothing leaves the test process.
- **It makes native code testable from the first layer**, before the interpreter, the translator and the writer of modus exist (`ROADMAP.md`).
- **It stays.** It is the fastest way to test the backend: no file, no process.
- **It is Linux code of the tests only**: `runner_linux.c`.

## The first executable

- **A build program writes it.** `library/binary/elf/elf.fm` is formula code: it takes the image of a workspace from `base:compiler`, applies its rebases at the fixed address `0x401000`, and writes a static executable of Linux with three segments (code, constant data, data) and a stub. The stub aligns the stack, puts the address of the default context in `r15`, calls the entry and exits with its result. Trailing zero bytes in `.data` (beyond the last non-zero byte and last `.data` rebase) are omitted from the file and mapped as `.bss` (`p_memsz > p_filesz` in static/dynamic ELF and `elf_wrapper`, `VirtualSize > SizeOfRawData` in PE32+, `SHT_NOBITS` `.bss` for zero-only `.data` in `ET_REL`, and trimmed segment payloads in Modus `.module`). `examples/hello` is the test: the compilers built by clang and by chibicc write the same bytes, and the program prints its line.
- **It is not the ELF wrapper of a module.** It writes the image itself, with no module file. The system calls come through `intrinsics.syscall`.

## The first module

`examples/first_module` is the first module of modus that formula writes. Its build program compiles the module `src`, whose procedure `entry` returns 42, then:

1. **`library/binary/module_image` makes the parts and calls the writer of modus.** The parts are three segments from the image (code with Execute; constant data with Write and Read_Only_After_Load, which the writer removes when no rebase is there; data with Write), the rebases of the image, and one export `entry` (`module_file_writer.ENTRY_EXPORT_NAME`) with the result `Integer`, a signed integer of 64 bits in a register. A part of the image with no byte gives no segment. The file is `answer.module`.
2. **The build program checks the file** with `module.validate`.
3. **`library/binary/elf_wrapper` writes the ELF wrapper** `answer`: the module file in place and the stub ("A module on a Linux host", above). At the build it reads the module with the readers of `modus:contract/module` (`validate`, `header`, `record`, `table`, `export_address`): no second reader of the format. It refuses a module with imports, an own-hash place or record streams: the stub does not write them.

`formula test` builds it with the compilers of clang and chibicc, compares `answer` and `answer.module` byte for byte, and runs `answer`: its exit code is 42. It also compiles the pure-Formula host runner `tools/module_run/build.fm` with both clang and chibicc (asserting byte-identical ELF64 output with zero `MODUS_SOURCE` dependency) and runs `build/module_run` on Modus v9 `.module` files (including `answer.module`). `module_run` validates the Modus v9 header, table directory, segments, imports, RELR rebases, own-hash place, record stream places, and entry export, maps `memory_size` via `std:sys/linux`, copies segments, applies RELR rebases, writes the BLAKE3 hash into the own-hash place via `std:crypto` when present, writes record stream indexes, applies W^X segment protections, calls `entry` as `proc "c" () -> i64`, prints `entry gave 42` and exits with 42. The test checks that `answer` holds `answer.module` byte for byte after its first page: the two runs use one file. The translated tree comes from `formula translate`, which converts the source of modus that the pin of `flake.nix` names (`MODUS_SOURCE` of the dev shell) into `build/modus`; the build file names it with `#collection modus "../../build/modus/library/sys/modus"`.

Measure (2026-12-01): the build program takes 0.09 s with the compiler built by clang `-O2`, 0.15 s with `-O0`, and 0.60 s with the compiler built by chibicc. The module file has 8,401 bytes. The writer needed no change of the compiler.

The open points of this first layer:

- **The entry takes no context.** It is `proc "contextless"`. The default context of formula is in the data of the image, and nothing on modus puts its address in `r15`: an entry that uses the context needs a start that does it, in the module or in the stub. modus starts the entry of a process as `proc "c" (ctx: ^system.Context) -> !`, so the entry of a real process of modus waits for that decision too.
- **The floor is a value of the first layer**: the pages of the module and 16 pages of stack, one process and one thread. The category is `Test`.
- **The host loader runs it on Linux, not modus**: `tools/module_run` implements the Modus v9 loader contract in pure Formula in a Linux process. A running modus machine has not loaded it: the call through the remote service of a running machine is the next step (`ROADMAP.md`).
- **The imports on Linux**: the stub binds no import slot. A module that uses the system needs the procedures of Linux system calls in its import slots, and `module_run` needs the modules that it imports.

## An EFI application

The boot program of modus is an EFI application: a PE32+ file that the firmware loads, not a module. `library/binary/pe` writes it from the image of a workspace, in formula, as `library/binary/elf` writes a Linux executable.

- **The layout.** The headers fill the first 0x400 bytes: the DOS header (`MZ`, the place 0x40 of the PE signature), the COFF header (x86-64, no time stamp, so the same inputs give the same bytes, an executable image with addresses past 2 GiB), the optional header of PE32+ (the base 0x140000000, sections on 0x1000 in memory and on 0x200 in the file, the subsystem EFI_APPLICATION, 10, a dynamic base, NX compatible) and the table of the sections. Then one section for each part of the image, in its order: `.text` (code: run, read), `.rdata` (constant data: read), `.data` (data: read, write); `.bound` (run, read) for the bound code; `.reloc`. The image starts at 0x1000 from the base, and each part of it starts on a page, so the sections follow each other with no gap, as PE asks. A part with no byte has no section.
- **The rebases are base relocations.** Each rebase of the image is an entry DIR64 (type 10) of `.reloc`, in one block for each page of 4 KiB; a block of an odd count ends with an entry ABSOLUTE (type 0). The words of the file hold the addresses at the preferred base; the firmware adds the difference when it loads the file elsewhere. The data directory 5 names `.reloc`. The compiler gives the rebases in increasing order, so the blocks follow the pages.
- **The entry is a procedure of `"win64"`**, `efi_main` of the boot program: the firmware calls it with the image handle and the system table in `rcx` and `rdx`. No stub: the procedure is the entry.
- **The bound code.** A declaration with no body (`boot_jump` of the boot program) is bound by its name to machine bytes that the build program gives (`pe.Binding`): the bytes go to `.bound`, on 16 bytes, and the place of the declaration in `.text` gets a `jmp rel32` to them. The code must hold no rebase.
- **Tests.** `examples/efi_hello` prints a line on the console of the firmware through the table of the system, calls a declaration with no body bound to `mov eax, 42; ret`, then turns the machine off with the runtime services. `formula test` builds it, and `examples/modus_boot` (the boot program of modus, [translator.md](translator.md), "The boot program"), with the compilers of clang and chibicc, compares the files byte for byte and reads their headers back: the signatures, x86-64, PE32+, EFI_APPLICATION, the sections in their places, the entry in a section that runs, and each base relocation on a word that holds an address of the image. No firmware runs in `test`. The opt-in command `efi-run`, in the dev shell `nix develop .#efi` (QEMU and the OVMF firmware of Nixpkgs), runs each file in QEMU with no window, the console on the serial port: `hello.efi` prints "hello from formula" and turns the machine off; `boot.efi` starts and stops at the check of its placeholder key.
- **Measure (2026-12-01).** `hello.efi` has 14,336 bytes; `efi-run` takes 36 s, most of it the 30 s bound of the run of `boot.efi`, which waits on its boot display.

## A Windows executable

`library/binary/pe` also writes standalone native Windows x86-64 executables (`.exe`) directly from a Formula build program, with no `lld-link`, MSVC, or MinGW.

- **Subsystems and versions.** `pe.file_windows` and `pe.write_windows` accept `SUBSYSTEM_WINDOWS_CUI` (3) or `SUBSYSTEM_WINDOWS_GUI` (2) and set `MajorOperatingSystemVersion` and `MajorSubsystemVersion` to 6.0 (leaving EFI output unchanged).
- **DLL imports (`.idata`).** A module declares Win64 DLL procedures with no body (`#foreign _ { WriteFile :: proc "win64" (...) -> i32 --- }`), as in `library/sys/windows` (`std:sys/windows`). `pe.write_windows` emits a writable `.idata` section containing the Import Address Table (Data Directory 12), the Import Directory Table (Data Directory 1), the Import Lookup Table, DLL name strings, and 2-byte aligned Hint/Name entries. Each imported declaration in `.text` is patched in place with a 6-byte `jmp qword ptr [rip + iat_slot]` (`FF 25 rel32`).
- **`formula build --target windows` imports from kernel32.dll only, and only what it exports** (`src/codegen/pe.fm`, decided on 2026-12-10). The writer of the compiler binds each foreign procedure of the program to `kernel32.dll`, so it refuses, with an error at the declaration, a procedure that `windows.KERNEL32_EXPORTS` does not name. Reason: the loader of Windows refuses at its start a program that imports a name that its DLL does not export (0xC0000139, `STATUS_ENTRYPOINT_NOT_FOUND`), while Wine gives the name a stub that traps only when it is called; so on 2026-12-10 `tests/win64_parameter_homes.fm` passed under Wine and stopped on the Windows job of CI, as the fiber reactor imported `WSAPoll` of `ws2_32.dll` from `kernel32.dll`. The reactor now finds `WSAPoll` at run time (`LoadLibraryW`, `GetProcAddress`), as `std:threads` finds `SetThreadDescription`. A program that needs other DLLs is written by a build program with `std:binary/pe`, which imports from each library that it names. `KERNEL32_EXPORTS` (`library/sys/windows/kernel32_exports.txt`) holds the 1,662 names of the import library of mingw-w64 14.0.0, which follows the exports of the releases of Windows; `tests/windows_kernel32_procedures.fm` checks that each name of `windows.KERNEL32_PROCEDURES` is one of them, and `tests/windows_imports_from_kernel32.fm` that the writer refuses `WSAPoll` and builds a program with fibers.
- **Entry stub.** A 32-byte position-independent entry stub in `.bound` aligns `rsp` on 16 bytes with 32 bytes of Win64 shadow space, loads the default Formula context into `r15` via RIP-relative `lea`, calls the Formula entry procedure, moves its exit code into `ecx`, and calls `ExitProcess` through the IAT (`kernel32.dll` / `ExitProcess` is added automatically if not already imported).
- **Windows bindings (`std:sys/windows`).** `library/sys/windows` provides canonical Win32 `kernel32.dll` declarations and constants alongside Formula wrappers with full English names for console I/O, files, virtual memory, monotonic time, sleep, process identity, and exit.
- **Verification.** `formula test` builds `examples/windows_system` with both clang and chibicc (asserting byte-for-byte identity across debug and release) and structurally validates the PE32+ headers, subsystem, version fields, Data Directories 1, 5, and 12, `.idata` descriptors, ILT/IAT Hint/Name tables, and base relocations.

## Refused forms

- **A writer of the module format in the C of the compiler.** A second writer. A check that compares its bytes with the bytes of the writer of modus finds a drift, but the drift then exists. The writer of modus run by the build program cannot drift: it is the same source.
- **A Linux ELF executable written by the compiler in C.** A second output format beside the module, a second kind of entry in the cache, and code on the host that is not the code on modus.
- **A PE file through `lld-link`**, the build of the boot program today. An object file of COFF, a linker and its version in the chain, for one file whose layout the image already fixes.
- **The text of the assembler of modus as the output**, assembled by the module `assemble`. That route keeps one writer, but each instruction is printed and parsed again, and the assembler knows a subset of the instructions (no AVX). It is the route of chibicc in modus, where the speed of the compile is not a goal.
- **An ELF object and the linker and converter of the tool of modus.** That is the build of today, with `lld` and the converter, and their cost. The compiler places the code itself.
