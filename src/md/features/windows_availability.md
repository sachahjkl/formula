# The oldest Windows of a program

Status: **Decided on 2026-12-10 (the owner approved the model in a session on the imports of Windows). Not implemented.** It changes the export lists of [../infrastructure/outputs.md](../infrastructure/outputs.md) ("A Windows executable") and the PE header of [program_identity.md](program_identity.md).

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
- Refused: **a version in the value of `--target`** (Zig's `windows.win10_rs5`): step 6 of [../infrastructure/backends.md](../infrastructure/backends.md) names targets `<os>-<arch>`, and versions there multiply the values that the help lists. **Names of releases as values** (`1809`, `22H2`): Microsoft names releases in two schemes, and the sources of versions give build numbers.

### Each procedure has the first Windows that exports it

- **The DLLs of reference releases are the authority.** A reference is a Windows whose DLLs a tool reads: the floor (Server Core `ltsc2019`, 10.0.17763), Server 2022 (10.0.20348), and the CI runner (Server 2025, 10.0.26100). The version of a name is the first reference whose DLL exports it. A name that the floor exports has no version on its line: it is available on every Windows that formula supports.
- **Win32 metadata refines a version inside its band.** For a name that the floor lacks, the field `Platform` of the metadata (read through its JSON form `marlersoft/win32json`, pinned at 071df4995290, metadata 31.0.4-preview) gives an earlier version when it lies between the last reference that lacks the name and the first that has it. A `Platform` outside that band is a fault of the metadata: the reference wins, and the generator names the case.
- Reason, measured on 2026-12-10: `Platform` is null for 192 of the 568 functions of `UI.WindowsAndMessaging`, among them functions of Windows 11 (`SetProcessDefaultCpuSetMasks`, `GetMachineTypeAttributes`). Null does not mean old, so the metadata alone cannot say what the floor has. It also names a DLL that is not the one that exports the name (`vertdll.dll` for `WaitOnAddress`), so the lists of the DLLs stay the authority on which DLL exports a name.
- **An error goes only one way.** Between two references, a name takes the later one when the metadata gives nothing: the compiler then asks for a guard that a real Windows does not need, and never imports a name that a supported Windows lacks.
- **The lines**: `SetProcessDefaultCpuSetMasks 10.0.22000`. The lists stay the intersection of mingw-w64 and the runner ([../infrastructure/outputs.md](../infrastructure/outputs.md)). `formulatool windows_exports <mingw folder> --present <runner folder> --references <folder> --versions <win32json folder>` writes them; each reference is a folder of DLLs or of lists, named by its version.
- Refused: **the headers or `.lib` files of the Windows SDK**, which need the SDK and give the version as `#if` around C. **The pages of Microsoft Learn**: no tool reads them. **The metadata alone**: its holes (above).

### Eager and weak imports

- **An eager import**: a procedure at most as new as `target.OS_MINIMUM`. The writer puts it in the import table, as today.
- **A weak import**: a procedure newer than `target.OS_MINIMUM`. The writer does not put it in the import table. Before `main`, the entry stub resolves each weak import with `LoadLibraryExW(dll, nil, LOAD_LIBRARY_SEARCH_SYSTEM32)` and `GetProcAddress` into its slot; a missing DLL or name leaves the slot zero. `windows.available(procedure)` is true when its slot is not zero. Cost: one lookup for each weak import at the start, none at a call.
- Reason, against delay-load: delay-load resolves at the first call and raises an exception when the name is missing, so a test of availability needs a second mechanism. A resolution at the start gives one answer for the whole run, as the loader of Apple binds a weak symbol at load. Reason for the system folder only: the default search of `LoadLibrary` lets a DLL beside the program replace a DLL of the system.

### The checker requires the guard

- **A call to a procedure newer than `target.OS_MINIMUM` is legal only under a guard that proves it**: the `then` block of `if windows.available(procedure)` (also as the left operand of `&&`), or a branch of `#if target.OS_MINIMUM >= <version>` at or above the version of the procedure. The rule is lexical, as `-Wunguarded-availability`: no analysis of flow.
- The error is at the call: ``SetProcessDefaultCpuSetMasks needs Windows 10.0.22000 (Windows 11 21H2), and this program supports Windows 10.0.17763 and later``, with `help: test windows.available(SetProcessDefaultCpuSetMasks) before the call, or raise --os-minimum to 10.0.22000`.
- **A fallback is plain code**, in the library or in the program:

```formula
set_cpu_sets :: proc(process: windows.Handle, masks: []windows.GROUP_AFFINITY) -> bool {
	#if target.OS_MINIMUM >= windows.WINDOWS_11_21H2 {
		return windows.SetProcessDefaultCpuSetMasks(process, raw_data(masks), u16(len(masks))) != 0
	} else {
		if windows.available(windows.SetProcessDefaultCpuSetMasks) {
			return windows.SetProcessDefaultCpuSetMasks(process, raw_data(masks), u16(len(masks))) != 0
		}
		return windows.SetProcessAffinityMask(process, uint(masks[0].Mask)) != 0
	}
}
```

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

- `MajorOperatingSystemVersion` and `MinorOperatingSystemVersion` take the major and the minor of the minimum (10.0). The subsystem version stays as it is (see Open).

## Steps

1. **The versions in the lists.** The references and the metadata in `formulatool windows_exports`; `windows.dll_exports` gives the version of a name; tests of the lists (sorted, each version in its band, each name that the library declares classified). No output changes.
2. **The minimum.** `--os-minimum`, `target.OS_MINIMUM`, `target.Os_Version`, the names of the releases, the inheritance by workspaces, the OS version of the PE header. The writer refuses at the declaration an import newer than the minimum (step 3 moves the error to the call). `std:threads` imports `SetThreadDescription` (10.0.14393, under the floor). Changelog: Added.
3. **Weak imports.** The slots and their resolution before `main`, `windows.available`, the guard of the checker and its error at the call; `pe.file_windows` of build programs does the same. Changelog: Added.
4. **The library uses it** where a newer procedure helps, each with its fallback and a test of both branches.
5. **A build program names no DLL.** `compiler.foreign_library`; `pe.file_windows` groups, checks and decides each import as `formula build` does; the parameter `imports` of `pe.file_windows` and `pe.write_windows`, and the hand lists of `std:sys/windows`, go; the build programs of `examples/` and `tools/formulatool` and the tests follow. Changelog: Removed and Changed.
6. **Linux.** The first kernel of each syscall of the library, the floor, `target.OS_MINIMUM` on Linux and the names of the kernels in `std:sys/linux`; each syscall newer than the floor gets its fallback on `ENOSYS` under `#if`. Changelog: Added.

## Open

- **The subsystem version.** The loader refuses an image whose subsystem version is above its own Windows. Raising it from 6.0 to 10.0 states the floor at load; MSVC keeps 6.0 for x64. It waits for a test on a real Windows of what else it changes.
- **The reference images.** The floor and Server 2022 come from the Server Core container images of Microsoft (`mcr.microsoft.com/windows/servercore:ltsc2019`, `ltsc2022`), whose layers a tool reads on Linux without running them. Step 1 measures their size and writes the commands; if a reference cannot be read, the floor of the lists is the oldest reference read, and this file says so.

## The test that breaks the design on its first day

A program calls `SetProcessDefaultCpuSetMasks` (Windows 11) with the default minimum. With no guard the build stops at the call; with a guard it builds, starts on the CI runner with `available` true, and on Windows 10 (a reference) takes the fallback; with `--os-minimum 10.0.22000` it imports the procedure eagerly and needs no guard.
