# The outputs

## Purpose

This file says what the compiler writes, and who writes each format.

## The outputs

| Output | Who writes it | User |
|---|---|---|
| A module of modus | The writer of modus, `modus:contract/module_file_writer`, translated to formula, run by the build program | The modules of modus |
| The debug object of a module | The writer of modus, `modus:contract/debug_object`, translated, run by the build program | The stop reports and the debugger of modus |
| A Linux ELF x86-64 executable | The compiler, in C | The tests of the compiler, the host tools, the build program itself on the host |
| The DWARF of a Linux executable | The compiler, in C | A debugger of the host. Later: lines first |

## One writer of the module format

The design of modus refuses a second writer of the module format: "Two writers drift apart" (`src/md/features/first_compiler.md` of modus). So the compiler of formula does not write the module format in C. It gives the build program the message `Output`: the segments with their bytes, the exports, the symbols, the relocations and the debug facts. The build program calls the writer of modus, the same source that the tool of modus and the module `assemble` use, translated to formula and run by the interpreter of the compiler.

- **The cost.** The main cost of the writer is the copy of the bytes of the segments, which the interpreter runs as a native copy. The rest is the tables of a module: thousands of records, not millions. Plan value: under 2% of the build of modus. The measure decides ([../features/metaprogramming.md](../features/metaprogramming.md), "Refused forms", native execution).
- **The description of the exports.** The tool of modus reads the Odin sources to describe the exports today. With formula, the build program reads the typed declarations of the message `Typechecked` and gives the writer each description. The code that maps a type to a `module.Type` is a package of modus, in formula.
- **What the compiler gives** is the form of `Module_Parts` of the writer: the build program makes no format, it copies fields.

## The Linux executable

- **A static executable with no library**: one segment of code, one of read-only data, one of data, the entry `_start`. It calls the system with `intrinsics.syscall`.
- **Written in C** by the compiler, because the build program needs a host executable before the interpreter can run a writer, and the tests of the compiler run it from the first layer.
- **No second writer of a format of modus.** ELF is not a format of modus.

## The first layer

The first layer of the compiler has no interpreter, so no build program. It writes a Linux executable only (`ROADMAP.md`). The first module of modus comes with the interpreter and the translated writer.

## Refused forms

- **A writer of the module format in the C of the compiler.** A second writer. A check that compares its bytes with the bytes of the writer of modus finds a drift, but the drift then exists. The writer of modus run by the build program cannot drift: it is the same source.
- **The text of the assembler of modus as the output**, assembled by the module `assemble`. That route keeps one writer, but each instruction is printed and parsed again, and the assembler knows a subset of the instructions (no AVX). It is the route of chibicc in modus, where the speed of the compile is not a goal.
- **An ELF object and the linker and converter of the tool of modus.** That is the build of today, with `lld` and the converter, and their cost. The compiler places the code itself.
