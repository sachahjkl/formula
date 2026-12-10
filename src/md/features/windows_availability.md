# The oldest Windows of a program

Status: **Decided on 2026-12-10 (the owner approved the model in a session on the imports of Windows). Steps 1, 2 and 3 implemented.** It changes the export lists of [../infrastructure/outputs.md](../infrastructure/outputs.md) ("A Windows executable") and the PE header of [program_identity.md](program_identity.md).

## Purpose

A Windows program starts only on a Windows whose DLLs export each procedure that it imports. The program states the oldest Windows that it supports, the compiler checks each import against it, and the program can call a newer procedure where the system has it. No fact of the platform is hidden: the oldest Windows is a constant that the code and the build program read and branch on, so a library writes a fallback for an older Windows as plain code.

## Before step 1

- `library/sys/windows/exports/<dll>.txt` tells whether a DLL of the CI runner (Windows Server 2025, build 26100) exports a name. It gives no version. A program that imports a procedure of a later Windows than the one that runs it builds, and the loader refuses it at its start (0xC0000139).
- `std:threads` finds `SetThreadDescription` with `GetProcAddress` by hand.
- The PE header asks for Windows 6.0, a fixed value.

## How other toolchains do it

- **MSVC and the Windows SDK**: the headers declare a function only when `_WIN32_WINNT` / `NTDDI_VERSION` names a Windows that has it; the linker resolves each import against the import library of the SDK; a program calls a newer function through delay-load (`/DELAYLOAD`) or `GetProcAddress`.
- **Win32 metadata** (`microsoft/win32metadata`): for each function, its DLL, its signature and `SupportedOSPlatform`. `windows-rs` and `zigwin32` generate their bindings from it.
- **Apple**: a deployment target, a weak import for each newer symbol, and `if #available(...)`, which the compiler checks. Clang checks `__builtin_available` lexically (`-Wunguarded-availability`).
- **Zig**: a range of OS versions is part of the target. **Go**: one fixed minimum for each release, every import lazy.

## Decisions

### The oldest Windows is part of the target

- **`--os-minimum <version>`**, group Target, value `10.0.<build>`. The default for Windows, and its lowest value, is the floor: **10.0.17763** (Windows 10 1809, LTSC 2019, Server 2019), the oldest Windows 10 in support of Microsoft on 2026-12-10, after the end of LTSB 2016 (1607) on 2026-10-13. Windows Server 2016 shares 1607 and ends on 2027-01-12; formula supports Windows 10 and 11 ([program_identity.md](program_identity.md)). A lower value is an error that names the floor.
- **A workspace of a build program inherits it**, as it inherits `TARGET_OS`.
- **The code reads it: `target.OS_MINIMUM`**, a constant of `base:target` of type `target.Os_Version :: distinct u64` (major << 48 | minor << 32 | build), so `#if` compares it with `<` and `>=`. `std:sys/windows` names the releases (`WINDOWS_10_1809` to `WINDOWS_11_24H2`): `#if target.OS_MINIMUM >= windows.WINDOWS_11_21H2`. On Linux it is the oldest kernel (below); on a system with no minimum yet it is 0.
- **As built in step 2.** `Program.os_minimum` holds the value of the flag, 0 when it is absent; `checker.program_os_minimum` gives the floor for a program of Windows (from `--target windows` or from `-D TARGET_OS=Windows` of a build program) and 0 for the others. The synthetic `base:target` writes `Os_Version` and `OS_MINIMUM` from it, a workspace copies `os_minimum` from its parent, the cache of outputs keys on the flag, and `formula report` repeats it.
- **The names of the releases are untyped constants** (`WINDOWS_10_1809 :: 10 << 48 | 17763`), with `WINDOWS_SERVER_2022` for the reference 10.0.20348 and `WINDOWS_FLOOR` for the floor; `windows.release_name` names a version in a message. Reason: `src/codegen/pe.fm` imports `std:sys/windows`, so `fm2` of the seed and the compiler of the last release compile it, and their `base:target` has no `Os_Version`. An untyped constant compares with `target.OS_MINIMUM` as well.
- **`--os-minimum` for a program that is not for Windows is an error** until the step of Linux gives the flag a meaning there: a flag that changes nothing hides a fact. On Linux, `target.OS_MINIMUM` is 0.
- Refused: **a version in the value of `--target`** (Zig's `windows.win10_rs5`): step 6 of [../infrastructure/backends.md](../infrastructure/backends.md) names targets `<os>-<arch>`, and versions there multiply the values that the help lists. **Names of releases as values** (`1809`, `22H2`): Microsoft names releases in two schemes, and the sources of versions give build numbers.

### Each procedure has the first Windows that exports it

- **The DLLs of reference releases are the authority.** A reference is a Windows whose DLLs a tool reads: the floor (Server Core `ltsc2019`, 10.0.17763), Server 2022 (10.0.20348), and the CI runner (Server 2025, 10.0.26100). The version of a name is the first reference from which each later reference exports it. A name that the floor exports has no version on its line: it is available on every Windows that formula supports.
- Reason for "each later reference" rather than "the first reference that exports it": a name that a reference exports and a later one lacks is not on the later one, so a version below the later one would let a program import it there. The generator names such a gap. On 2026-12-10 there is none.
- **The references come from container images.** The floor and Server 2022 are the Server Core images of Microsoft (`mcr.microsoft.com/windows/servercore`, `ltsc2019` at 10.0.17763.9623 and `ltsc2022` at 10.0.20348.6016 on 2026-12-10). Each has a base layer (1.70 GB and 1.45 GB, compressed) and an update layer (0.69 GB and 0.75 GB). GNU tar extracts the DLLs of `Files/Windows/System32` from the stream of each layer, so no layer stays on disk; the update layer comes second and replaces the files of the base ([AGENTS.md](../../../AGENTS.md) gives the commands). The runner is the third reference: the lists of its DLLs, as the artifact of CI gives them.
- Server Core holds each of the 17 DLLs of the lists. The update layer of `ltsc2019` lacks `psapi` and `version`, and the update layer of `ltsc2022` lacks `psapi`, `version` and `winmm`: their base layers give them. Server Core can lack an export that the client of the same build has: such a name takes the next reference, which is the safe way (below).
- **Measured on 2026-12-10**, with these references: of the 8,845 names of the lists, 8,671 come from the floor, 130 from 10.0.20348 and 44 from 10.0.26100.
- **An error goes only one way.** Between two references, a name takes the later one: the compiler then asks for a guard that a real Windows does not need, and never imports a name that a supported Windows lacks. A finer version comes from one more reference, not from a guess.
- **The lines**: `SetProcessDefaultCpuSetMasks 10.0.20348`. The lists stay the intersection of mingw-w64 and the runner ([../infrastructure/outputs.md](../infrastructure/outputs.md)). `formulatool windows-exports <mingw folder> --references <folder>` writes them. Each folder of `--references` is a reference, named by its version, that holds DLLs or lists; the newest is the runner, and a list keeps the names of mingw-w64 that it exports. Refused: a separate `--present <runner folder>`, as the design said first. The runner is a reference, and the generator needs its version, so `--present` named the same folder a second time.
- Refused: **the headers or `.lib` files of the Windows SDK**, which need the SDK and give the version as `#if` around C. **The pages of Microsoft Learn**: no tool reads them. **Win32 metadata** (the field `Platform`, read through `marlersoft/win32json`), as the source or to refine a version inside the band of two references (removed on 2026-12-10, the day it came in): `Platform` is null for 192 of the 568 functions of `UI.WindowsAndMessaging`, among them functions of Windows 11 (`SetProcessDefaultCpuSetMasks`, `GetMachineTypeAttributes`), so null does not mean old; it names a DLL that does not export the name (`vertdll.dll` for `WaitOnAddress`); and with the pin of 2026-12-10 it gave a `Platform` to none of the 174 names above the floor, so it refined no version. A reference gives a version that a real Windows proves.

### Eager and weak imports

- **An eager import**: a procedure at most as new as `target.OS_MINIMUM`. The writer puts it in the import table, as today.
- **A weak import**: a procedure newer than `target.OS_MINIMUM`. The writer does not put it in the import table. Before `main`, the entry stub resolves each weak import with `LoadLibraryExW(dll, nil, LOAD_LIBRARY_SEARCH_SYSTEM32)` and `GetProcAddress` into its slot; a missing DLL or name leaves the slot zero. `windows.available(procedure)` is true when its slot is not zero. Cost: one lookup for each weak import at the start, none at a call.
- Reason, against delay-load: delay-load resolves at the first call and raises an exception when the name is missing, so a test of availability needs a second mechanism. A resolution at the start gives one answer for the whole run, as the loader of Apple binds a weak symbol at load. Reason for the system folder only: the default search of `LoadLibrary` lets a DLL beside the program replace a DLL of the system.
- **As built in step 3.** The checker decides once, where it registers a foreign block of a program of Windows, that a procedure is a weak import (`Symbol_Info.weak_import`, from `windows.import_check`). The image gives each weak import 8 zero bytes in `.data`: its slot, the `global_offset` of its symbol, which a foreign procedure does not use otherwise. Its foreign stub is `jmp qword ptr [rip + slot]`, as an eager one jumps through its slot of the import table. Each weak import gets a slot, also one that no call reaches, since a guard may name it.
- **The start code is a small module, `std:sys/windows/start`**, which the loader adds to each program of Windows: `start.startup` and its own eight bindings (`RtlGetVersion` of ntdll; `LoadLibraryExW`, `GetProcAddress`, `GetModuleFileNameW`, `WideCharToMultiByte`, `GetStdHandle`, `WriteFile` and `ExitProcess` of kernel32). Reason, measured on 2026-12-10: with `std:sys/windows` itself, a program with no import loaded 18 files, and held the `@(init)` procedures of that module and their globals; with `start`, it loads 4 files and checks 10 procedures. `start.fm` holds the table and the stub, which a writer needs on any system; `start_windows.fm` holds the procedure.
- **The start module belongs to the platform, not to the program.** The loader marks it `Module_Info.implicit`, and a workspace reports none of its symbols: not in its declarations, its `Typechecked` messages, its procedures, its foreign procedures or `procedure_place` (`workspace_module_reported`, `workspace_output_reported`). The image still holds its code. A module of the program that imports it makes it the program's again, as any module that the program imports. Found by the Windows job of CI (run 48600821788): on a Windows host a workspace builds for Windows by default, and four tests that count what a workspace reports (`c_ffi_elf_and_imports`, `messages`, `messages_wait`, `language/notes`) saw the eight bindings, `startup` and the declarations of the start. Refused: a test that expects these names, since a build program that lists `compiler.foreign_name` must see only what its program declares. `tests/workspace_platform_start.fm` checks a build program with `--target windows` on each system.
- **The stub stays small because the work is a procedure of the program.** The writer places a table in `.idata`: the minimum, the form of the message (standard error, or a message box), and for each weak import the places of its slot, of its DLL (UTF-16) and of its name, each as a distance from the table, so the table needs no base relocation. The entry stub (44 bytes, `start.STUB`) passes the table in rcx to `start.startup`, a procedure `"win64"` with no context, then loads the context and calls the entry procedure. The writer of `formula build` and, in step 5, `pe.file_windows` write the same table with `start.table_write` and the same stub.
- **Cost, measured on 2026-12-10.** Code, in release: `start.startup` is 544 bytes, `refuse` 1,472, `append_text` 224 and `append_version` 346. A program whose `main` only returns has 2,683 bytes of `.text` with its `main` and its 10 foreign stubs (2,762 in debug). Most of `refuse` is the code of its eight calls of `"win64"` procedures and a copy loop that release unrolls 4 times. Two changes cut the start from 5,610 bytes of `.text` to this:
  - **`append_text` and `append_version` are `#force_no_inline`.** Inlined, `refuse` held two copies of each, with their loops unrolled (2,336 bytes), and the two procedures stayed with no call (576 bytes).
  - **The reachability walk keeps no report that the lowering does not write**: no `bounds_failed` for an index under `#no_bounds_check`, and no `trap_failed` for a check in a procedure with no context, where the lowering writes a bare `Trap`, also after inlining. Before, the start brought the four reports of the prelude (`trap_failed`, `bounds_failed`, `bounds_text`, `bounds_number`: 2,058 bytes) into each program. The Linux output of `src/driver` keeps its bytes.
- Time: one start of a program with two weak imports of kernel32.dll (one `RtlGetVersion`, one `LoadLibraryExW`, two `GetProcAddress`) takes 0.40 to 0.54 µs under Wine 11 on the machine of the measure, `RtlGetVersion` alone 4 to 7 ns. The Windows job of CI is the real check.
- **Every program of Windows has an import table**, since the start imports from kernel32.dll and ntdll.dll, so the writer with no import (`write_pe32plus_file`) is gone.
- **The writer puts in the file only the bytes that `.text` and `.rdata` use**, rounded to 0x200, as it puts only the bytes of `.data` up to the last one that is not zero (`Workspace_Compile_Output.code_size` and `rodata_size`). The loader fills the rest of each page with zeros. Sizes measured on 2026-12-10:

  | Program | Before step 3 | Step 3, whole pages | Step 3, used bytes |
  |---|---|---|---|
  | `main` returns 7, debug and release | 2,560 | 10,240 | 5,632 |
  | `formula.exe`, debug | 6,281,216 | 6,305,792 | 6,300,672 |
  | `formula.exe`, release | 7,501,824 | 7,514,112 | 7,507,968 |

  "Whole pages" is the same file with `.text` and `.rdata` rounded to 0x1000. Before step 3 a program with no import had no start code, and the writer with no import wrote it; with the start of 5,610 bytes and whole pages it took 14,336 bytes. The first `formula.exe` is built from the sources before step 3, so it does not hold the code of step 3.

### The checker requires the guard

- **A call to a procedure newer than `target.OS_MINIMUM` is legal only under a guard that proves it**: the `then` block of `if windows.available(procedure)` (also as the left operand of `&&`), or a branch of `#if target.OS_MINIMUM >= <version>` at or above the version of the procedure. The rule is lexical, as `-Wunguarded-availability`: no analysis of flow.
- The error is at the call: ``SetProcessDefaultCpuSetMasks needs Windows 10.0.20348 (Windows Server 2022), and this program supports Windows 10.0.17763 and later``, with `help: test windows.available(SetProcessDefaultCpuSetMasks) before the call, or raise --os-minimum to 10.0.20348`.
- **As built in step 3**, the guard and each use, a value or a call, follow one rule:
  - **A use of the procedure as a value**, its address in a variable or an argument, follows the same rule as a call; its help says `before this use`. A use in the value of a global or of a constant is an error, since no guard can hold there.
  - **The condition proves the procedure when `windows.available(procedure)` is one operand of its chain of `&&`**, on either side, and the right operand of `&&` is guarded by its left operand: `ok := windows.available(f) && f(...) != 0`. Each operand is true in the `then` block, so each side is as sound as the left one. The `else` and the code after an `if !windows.available(f) do return` are not guarded: the rule reads no flow.
  - **A procedure literal keeps the guards around it.** `start.startup` resolves each weak import once, so a guard that held stays true for the whole run, also when the literal runs later.
  - **A branch of `#if` needs no code of its own.** A branch that the checker checks under `target.OS_MINIMUM >= <version>` makes each procedure of that version or older an eager import, and a branch that it skips holds no use.
  - **The check is a pass after pass 4, `check_import_guards`**, over the procedures whose bodies name a weak import: the checker marks a procedure where a name resolves to one (`Symbol_Info.weak_import` of a procedure with a body). It walks each from its top-level declaration, so a literal sees the guards of the body around it, and reports in the order of the source. A program with no weak import pays one test; on 2026-12-10, with the whole of step 3, the check of `src/driver` costs +0.047% of instructions (one thread), and the builds −0.041% (debug) and −0.009% (release).
- **Step 2 gave this error at the declaration**, with `help: raise --os-minimum to 10.0.20348` alone; step 3 moved it to the use. `windows.import_check(dll, name, minimum)` decides each import (`Eager`, `Missing`, `Newer`), and the DLL of a block is `windows.library_dll`, so the checker, the writer of `formula build` and, in step 5, `pe.file_windows` decide the same way.
- **`windows.available` is the intrinsic `intrinsics.import_available`**, which the lowering turns into one load of the slot (`Global_Address` of the foreign symbol, whose `global_offset` is the slot) and a test against zero. For an eager import it is a constant true. Refused: decoding the `jmp [rip + slot]` of the foreign stub at run time, which takes two loads and an addition at each test, and ties `available` to the bytes of the stub. An object file (`--emit obj`) has no slots: the linker imports each procedure eagerly, so `available` is true there too.
- **In `#run`, `windows.available` of an eager import is the same constant true; of a weak import it is an error at the call.** `#run` runs in the compiler, not on a Windows of the program, and only the running Windows knows whether it exports a weak import: ``#run` cannot answer `windows.available(SetProcessDefaultCpuSetMasks)`: `SetProcessDefaultCpuSetMasks` needs Windows 10.0.20348 (Windows Server 2022), and only the Windows that runs the program knows whether it exports it``, with `help: test it in the code of the program, or raise --os-minimum to 10.0.20348, where it is true`. Refused: false, or the answer of the Windows of the compiler, which a constant would make the fact of each Windows where the program runs.
- **`windows.available` is in `available_windows.fm`**, a file that only a program of Windows loads: the compiler of the last release checks each constant of a module, and `src/codegen/pe.fm` imports `std:sys/windows`, so a constant that names an intrinsic it does not know stops its build of the compiler on Linux. `fm2` of the seed registers constants lazily, and builds `stage1.exe` with the file.
- **A fallback is plain code**, in the library or in the program:

```formula
// std:os, on Windows (step 4): keeps the process on the processors of the set.
pin_process :: proc(processors: Processor_Set) -> bool {
	// One GROUP_AFFINITY for each processor group that holds a processor of the set.
	masks: [PROCESSOR_GROUP_MOST]windows.GROUP_AFFINITY
	count := processor_set_group_masks(processors, masks[:])
	if count == 0 do return false
	process := windows.GetCurrentProcess()
	#if target.OS_MINIMUM >= windows.WINDOWS_SERVER_2022 {
		return windows.SetProcessDefaultCpuSetMasks(process, raw_data(masks[:]), u16(count)) != 0
	} else {
		if windows.available(windows.SetProcessDefaultCpuSetMasks) {
			return windows.SetProcessDefaultCpuSetMasks(process, raw_data(masks[:]), u16(count)) != 0
		}
		// The affinity mask of a process covers one group: the first group of the set.
		return windows.SetProcessAffinityMask(process, uint(masks[0].Mask)) != 0
	}
}
```

- The guard is the version of the list (`SetProcessDefaultCpuSetMasks 10.0.20348`), so `WINDOWS_SERVER_2022`, not the first release of Windows 11 that the documentation of Microsoft names.

- **A build program branches on the same facts**: it reads `target.OS_MINIMUM`, sets the minimum of the program that it builds, and chooses its files or its options from it.

### A build program names no DLL

- **Today a build program lists the procedures of each DLL by hand** (`pe.Import_Library{library_name = "user32.dll", procedures = user32_names[:]}`, from the lists `KERNEL32_PROCEDURES`, `USER32_PROCEDURES`, ... of `std:sys/windows`), because the image of a workspace gives the name and the place of each foreign procedure (`compiler.foreign_name`, `compiler.foreign_place`) and not its library. The compiler knows the library: `formula build --target windows` reads it from the `#foreign` block (`Symbol_Info.foreign_module`).
- **`compiler.foreign_library(workspace, index)`** gives the library of the block of a foreign procedure, `""` for `#foreign _`. `pe.file_windows` then groups the imports by DLL as `formula build` does, checks each name against the list of its DLL, and decides eager or weak from `target.OS_MINIMUM`, with the same code. Its parameter `imports` and the hand lists go: the foreign blocks are the one statement of which DLL exports a procedure, and the test that kept the hand lists equal to the blocks (`tests/windows_dll_exports.fm`) checks a list that no longer exists.
- A DLL that the program ships (`raylib.dll`) is named by its block too, and has no export list: it is imported as written, as in `formula build`.
### Linux: the oldest kernel

- **`target.OS_MINIMUM` on Linux is the oldest kernel that the program supports**, in the same `Os_Version` (major << 48 | minor << 32 | patch), set by the same `--os-minimum`, so `#if target.OS_MINIMUM >= linux.KERNEL_5_9` reads as on Windows. Zig keeps a range of Linux versions in its target, and its standard library chooses a syscall with `isAtLeast`; Go and Rust state one minimum kernel for each release and fall back on `ENOSYS`.
- **Today the minimum exists and is hidden.** On 2026-12-10 the library calls syscalls of many kernels with one test of `ENOSYS` in all of `library/`: `renameat2` (3.15), `memfd_create` and `getrandom` (3.17), `execveat` (3.19), `statx` (4.11), `clone3` and `pidfd_open` (5.3), `close_range` (5.9), `futex_waitv` (5.16), and the flag `PIDFD_THREAD` (6.9). On an older kernel such a call fails at run time with `ENOSYS` or `EINVAL`.
- **A missing syscall does not stop the program at its start**, as a missing import does on Windows: it fails at the call. So the guard is the answer of the call, and the minimum decides which fallbacks exist: under `#if target.OS_MINIMUM >= <kernel>` the library calls the syscall alone; below it, the library handles `ENOSYS` with its fallback.
- **The first kernel of each syscall** comes from a source that a tool reads: the first tag of Linux whose `arch/x86/entry/syscalls/syscall_64.tbl` holds its line. A flag (`PIDFD_THREAD`) has no such table: its version is written by hand beside the constant, with the commit of Linux that added it.
- **The floor** is decided in its step from two facts: the oldest kernel line that kernel.org maintains on that day, and the newest syscall that the library calls with no fallback. The step lists each syscall of the library with its first kernel.
- It is a step after the steps of Windows (step 6 below).
### The PE header

- `MajorOperatingSystemVersion` and `MinorOperatingSystemVersion` take the major and the minor of the minimum (10.0).
- **The subsystem version stays 6.0**, as MSVC writes it for x64 (decided by the owner on 2026-12-10). The header holds only major.minor: Windows 10 and Windows 11 are both 10.0, and their manifest has the same `supportedOS` identifier. So neither the header nor the manifest can say "Windows 11" or "build 20348". A subsystem version of 10.0 would only refuse Windows 8.1 and older.

### The entry stub checks the build at the start

- **Before it resolves the weak imports, the entry stub reads the real version** with `RtlGetVersion` of ntdll (`shell_com.fm` already declares it). The manifest does not change its answer, as it changes the answer of `GetVersionEx`. When the running Windows is older than `target.OS_MINIMUM`, the stub writes a message and exits: `photon-win11.exe needs Windows 10.0.20348 or later, and this Windows is 10.0.17763`. A console program writes it to the standard error. A GUI program shows it in a message box of user32, which the stub loads then.
- Reason: a program built for a higher minimum that imports no newer procedure would otherwise start on an older Windows. It would run code compiled with no fallback, and fail later or behave wrongly.
- Cost: one call at the start.
- It belongs to step 3, with the other work on the entry stub.
- **As built in step 3.** The message is `<program>.exe needs Windows <minimum> or later, and this Windows is <running>`, then the process ends with ERROR_OLD_WIN_VERSION (1150, "The specified program requires a newer version of Windows"); Wine passes the low byte, 126, to Linux. A program of `formula build` is a console program; `pe.file_windows` gives the flag of the message box in step 5, which tests it. Under Wine 11 on 2026-12-10, which reports 10.0.19045 by default and 10.0.22000 after `winecfg /v win11`, a program built for 10.0.26100 stops with the message, and one built for 10.0.22000 runs on the second.

## Steps

1. **The versions in the lists.** The references in `formulatool windows-exports`; `windows.dll_exports` gives the version of a name; tests of the lists (sorted, each version in its band, each name that the library declares classified). No output changes.
2. **The minimum.** `--os-minimum`, `target.OS_MINIMUM`, `target.Os_Version`, the names of the releases, the inheritance by workspaces, the OS version of the PE header. The writer refuses at the declaration an import newer than the minimum (step 3 moves the error to the call). `std:threads` imports `SetThreadDescription` (10.0.14393, under the floor). Changelog: Added.
3. **Weak imports.** The check of the build at the start (`RtlGetVersion`), the slots and their resolution before `main`, `windows.available`, the guard of the checker and its error at the call. `pe.file_windows` of build programs does the same in step 5, with `compiler.foreign_library`. Changelog: Added.
4. **The library uses it** where a newer procedure helps, each with its fallback and a test of both branches. The first two users are in `std:os` (decided by the owner on 2026-12-10):
   - **`os.performance_processors() -> os.Processor_Set`**: the processors of the fastest class; on a processor with one class, every processor. Windows: the `EfficiencyClass` of `GetSystemCpuSetInformation`, which has no version in the lists on 2026-12-10 (the floor exports it), so it needs no fallback. Linux: the processors of `cpu_core` in `/sys/devices/cpu_core/cpus` (Intel hybrid); else the processors with the highest `acpi_cppc/highest_perf` of `/sys/devices/system/cpu/cpuN`; else every processor.
   - **`os.pin_process(processors: os.Processor_Set) -> bool`**: keeps the process on those processors. Windows: `SetProcessDefaultCpuSetMasks` behind `#if target.OS_MINIMUM` and `windows.available`, with `SetProcessAffinityMask` on the first group as its fallback (the example above). Linux: `sched_setaffinity` for each thread of the process.
   - **`os.Processor_Set` is portable**: a set of processor indexes. On Windows the index of a processor is 64 times its group plus its number in the group (a group holds at most 64 processors), so a set covers every processor group.
   - Each of the two procedures is tested on both systems, and each branch of the fallback is tested.
5. **A build program names no DLL.** It follows step 3 at once.
   - `compiler.foreign_library`; `pe.file_windows` groups, checks and decides each import as `formula build` does.
   - **The executable of a build program fills its weak slots.** `pe.file_windows` writes the weak imports, the table of `start.startup` and the stub of `start.STUB`. Until then its entry calls the entry procedure directly, so each weak slot stays zero and `windows.available` of a weak import is false there; on 2026-12-10 no procedure of the library is a weak import (`NEWER_THAN_THE_FLOOR` is empty).
   - **The message box gets its test.** The subsystem windows sets `start.MESSAGE_BOX`. A test builds a program of that subsystem with a minimum above the running Windows, runs it, closes the box by its caption, and reads the exit code 1150. It drives a real window, so it is opt-in, and the Windows job of CI runs it.
   - `pe.file_windows` writes only the bytes that `.text` and `.rdata` use, as `formula build`.
   - **The parameter `imports` of `pe.file_windows` and `pe.write_windows` goes**, with the hand lists of `std:sys/windows`; the build programs of `examples/` and `tools/formulatool` and the tests follow.
   - Changelog: Removed and Changed.
6. **Linux.** The first kernel of each syscall of the library, the floor, `target.OS_MINIMUM` on Linux and the names of the kernels in `std:sys/linux`; each syscall newer than the floor gets its fallback on `ENOSYS` under `#if`. Changelog: Added.

## The test that breaks the design on its first day

A program calls `SetProcessDefaultCpuSetMasks` (Windows 11) with the default minimum. With no guard the build stops at the call; with a guard it builds, starts on the CI runner with `available` true, and on Windows 10 (a reference) takes the fallback; with `--os-minimum 10.0.22000` it imports the procedure eagerly and needs no guard.
