# What an executable says about its program

Status: **Decided on 2026-12-10, not implemented.** The owner asked what a build exposes of a program: its icon, its names, its version, the optional desktop entry.

## Purpose

- **A program shows itself to the system.** On Windows, Explorer, Task Manager, the Start menu and the taskbar read the icon, the product name, the description, the publisher, the copyright and the version from resources inside the executable. A manifest inside it decides how Windows runs it: DPI awareness, the code page of the A functions, long paths, the execution level.
- **A build of formula writes them**, with no outside tool: no `.rc`, no `rc.exe` or `llvm-rc`, no linker step for resources.

## Today

- `std:binary/pe` writes a Windows executable with its subsystem only. The compiler's own PE writer (`src/codegen/pe.fm`) writes a console program only. Neither writes a `.rsrc` section, so a formula program on Windows has no icon, no version information and no manifest.
- Trame works around it: `trame:toolbox` (`windows_resource.fm`) writes a `.rc` and a manifest from its `Project`, compiles them with `rc.exe` or `llvm-rc`, and gives the `.res` to the linker. This needs a Windows tool chain and the path through COFF objects.

## Decisions

- **One record describes the program**: `pe.Program_Identity`, in `std:binary/pe`.
  - Its names: `name` (the file), `title` (the product name, which Task Manager shows), `description`, `publisher`, `copyright`.
  - Its version: four numbers.
  - Its icon: images, each the bytes of a PNG at one size (16, 24, 32, 48, 64, 256), or the bytes of an `.ico` file, which the writer splits.
  - Its manifest: a record of the settings, not XML text: the DPI awareness (per monitor v2 by default), UTF-8 as the code page (on by default), long paths (on), the execution level (as the user who starts it), the supported systems (Windows 10 and 11), common controls version 6 (off). The writer writes the XML.
- **The writer writes the `.rsrc` section** of the standalone executable (`pe.write_windows`), and a COFF section `.rsrc$01`/`.rsrc$02` in an object (`pe.write_object`), which the linker merges as it merges the output of `cvtres`. The resource tree has `RT_ICON` and `RT_GROUP_ICON` (id 1), `RT_VERSION` (id 1, `VS_VERSIONINFO` with `StringFileInfo` in UTF-16 and `VarFileInfo`) and `RT_MANIFEST` (id 1).
- **A PNG goes into the icon as it is.** Windows reads PNG images in icons since Vista; the writer reads only the size from the PNG header. An image in BMP form in an `.ico` also goes as it is.
- **The compiler's own writer gets the same** when step 5 of [../infrastructure/backends.md](../infrastructure/backends.md) replaces it with `std:binary/pe`; `formula build` then takes the identity from the build program, and a build with no build program writes none.
- **Linux has no resource in an executable.** A desktop shows a program through a desktop entry and icons in the icon theme, installed beside it, not through the ELF file. That is installed state of a graphical program, which `trame:desktop` writes (`desktop_entry.fm`) when it installs a program; formula adds no second writer of desktop entries.
- **Trame moves to the writer** when it lands: `trame:toolbox` fills a `pe.Program_Identity` from its `Project` and drops its `.rc`, its manifest text and its call of `rc.exe`.
- Refused: **writing a `.rc` and calling a resource compiler.** It needs a Windows tool chain, and the program's build is then no longer a pure function of formula.
- Refused: **a manifest as text that the program writes.** A typo makes Windows refuse to start the program (error 14001, as Trame met); a record cannot hold a malformed manifest.

## Steps

1. `pe.Program_Identity`, the resource tree, the icons, the version and the manifest in `pe.write_windows`; tests that read the section back and compare each resource; a Windows check under Wine or on the CI that Explorer's properties read the version (`GetFileVersionInfo`) and `LoadImage` loads the icon.
2. The same resources as a COFF section in `pe.write_object`.
3. The compiler's writer, with step 5 of backends.md.
4. Trame moves to it (its roadmap).
