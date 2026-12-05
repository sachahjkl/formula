# Trusting-Trust Bootstrap Seed (`bootstrap/seed/`)

## Purpose

The primary Formula compiler in `src/` is self-hosted in Formula, and `bootstrap/` holds a freestanding C11 cold-start seed compiled by `clang` and `chibicc` ([bootstrap.md](bootstrap.md), [selfhost.md](selfhost.md)). `bootstrap/seed/` provides a direct, zero-tool, human-auditable Trusting-Trust seed chain for both x86-64 Linux (ELF64) and x86-64 Windows (PE32+). An auditor inspects plain-text hexadecimal and assembly sources and builds executable compilers without any pre-existing C compiler, assembler, linker, or external library.

## Architecture of the Seed Chain

```text
Plain text    Stage 0       Stage 1       Stage 2       Stage 3           Planned Stage 4      Stage 5
hex0.hex  ──► hex0      ──► hex2      ──► m0        ──► fm0           ──► fm1 (in Formula-0) ─► stage1 (src/)
(POSIX sh /   (397 B Lin /  (1176 B Lin / (4096 B Lin / (16384 B Lin /     compiles full        self-hosted
 certutil)    1536 B Win)   2560 B Win)   2560 B Win)   9216 B Win)       src/ subset          fixed point
```

### Stage 0: `hex0`

- **Sources**: `linux/hex0.hex0` + `linux/hex0.hex`, `windows/hex0.hex0` + `windows/hex0.hex`.
- **CLI**: `hex0 <input> <output>` on both platforms.
- **Semantics**: strips `#` and `;` line comments, ignores non-hex whitespace, pairs hex nibbles high-then-low, and writes raw bytes. On Linux, `open` creates `<output>` with mode `0755` (`0x1ED`). On Windows, `GetCommandLineA` parses quoted and unquoted arguments, and `CreateFileA` opens and creates files in binary mode to avoid shell pipe encoding issues.
- **Two text forms**: `hex0.hex0` holds byte-by-byte comments for human audit. `hex0.hex` holds pure hex pairs because Windows `certutil -decodehex` rejects `#` comments. Self-reproduction verifies `hex0(hex0.hex0) == decode(hex0.hex)`.
- **POSIX decoding**: `linux/bootstrap.sh` runs `LC_ALL=C awk` emitting octal escapes into POSIX `printf` instead of `awk printf "%c"` (which emits UTF-8 multi-byte sequences for bytes >= `0x80` under UTF-8 locales) and instead of non-POSIX `xxd`.

### Stage 1: `hex2`

- **Sources**: `linux/hex2.hex0` (1,176-byte ELF64), `windows/hex2.hex0` (2,560-byte PE32+).
- **Directives**:
  - `#` / `;`: line comments.
  - `XX`: hex byte pairs (strict superset of `hex0`).
  - `"..."`: raw ASCII string bytes.
  - `:label`: record `label = vaddr` in Pass 1.
  - `%label`: 32-bit LE PC-relative offset `i32(target - (vaddr + 4))`.
  - `!label`: 8-bit signed PC-relative offset `i8(target - (vaddr + 1))`.
  - `&label`: 32-bit LE `u32(target)` (PE32+ RVA or low-4 GiB address).
  - `@label`: 64-bit LE `u64(target)` (ELF64 VA or PE32+ 64-bit ILT/IAT entry).
  - `=HEX`: set current `vaddr` without advancing output file offset `pos`.
  - `^HEX`: zero-pad `pos` and `vaddr` up to a power-of-2 alignment boundary.
- **Why `=HEX` and `^HEX` exist**: PE32+ separates file offsets (`0x200`, `0x400`, `0x800`) from virtual RVAs (`0x1000`, `0x2000`, `0x3000`). Tracking `pos` and `vaddr` separately allows one identical linker core to emit both ELF64 and multi-section W^X PE32+ binaries cleanly, including cross-section RIP-relative IAT calls (`FF 15 %iat_ExitProcess`).
- **Fixed point**: because `hex2` is a strict superset of `hex0`, `hex2(hex2.hex0) == hex2` byte for byte on both platforms. Undefined symbols exit with status `2`.
- **Shared core**: `linux/hex2` and `windows/hex2` execute the exact same two-pass x86-64 core with a 32,768-slot open-addressed symbol table in a 16 MiB RW arena (`mmap` on Linux, `VirtualAlloc` on Windows).

### Stage 2: `m0`

- **Sources**: `linux/m0.hex2` (4,096-byte ELF64), `windows/m0.hex2` (2,560-byte PE32+).
- **CLI**: `m0 <defs> <input> <output>`.
- **Role**: single-pass symbolic macro expander written directly in `hex2` using labels and relocations. Records `DEFINE NAME BODY` lines into a 32,768-slot hash table and expands matching tokens into `hex2` output while passing strings, hex bytes, and `hex2` directives through untouched.
- **Shared instruction set**: `common/x86_64.def` defines human-readable x86-64 macros used by `fm0.m0`.

### Stage 3: `fm0`

- **Sources**: `linux/fm0.m0` (16,384-byte ELF64), `windows/fm0.m0` (9,216-byte PE32+).
- **CLI**: `fm0 <input.fm> <output.hex2>`.
- **Design decision — emit `hex2` text instead of raw ELF/PE bytes**: `fm0` writes symbolic `hex2` text (`:fn_name`, `%fn_name`, `:L<n>`, `%L<n>`, `:S<n>`) and delegates linking, forward-call resolution, branch patching, and padding to Stage 1 `hex2`. This eliminates duplicate relocation logic inside `fm0`, makes `fm0`'s output directly auditable as plain text, and lets Linux `fm0` and Windows `fm0.exe` share the exact same compiler core byte for byte.
- **Language surface supported today (Formula-0)**:
  - `#module <name>`, `//` and `/* ... */` comments.
  - Top-level integer constants (`NAME :: 123`, hex `0x...`, char literals `'A'`, negative constants).
  - Top-level procedures (`name :: proc(a: T, b: T) -> T { ... }`, up to 6 SysV AMD64 parameters, recursive and forward calls).
  - Local declarations (`x := expr`, `x: T = expr`), assignments (`x = expr`), up to 256 locals per procedure.
  - Control flow: `if` / `else if` / `else`, `for cond { ... }`, `for { ... }`, `break`, `continue`, `return [expr]`.
  - Full expression precedence: unary `- ! ~`, multiplicative `* / %`, additive `+ -`, shifts `<< >>`, relational `< <= > >=`, equality `== !=`, bitwise `& ^ |`, short-circuit logical `&& ||`, string literals with escapes (`\n`, `\r`, `\t`, `\0`, `\\`, `\"`), `true`/`false`/`nil`.
  - Low-level systems intrinsics: `load8(addr)`, `store8(addr, val)`, `load64(addr)`, `store64(addr, val)`, and `syscall(num, a1..a6)` (1 to 7 arguments, omitted args zero-padded). `_start` passes `(argc, argv)` in `(rdi, rsi)` to `main`.
- **Closed-loop proof**: `tests/hex0_fm0.fm` implements a complete `hex0` binary in Formula-0. Compiling it with `fm0` + `hex2` and running it on `linux/hex0.hex0` reproduces Stage 0 `hex0` byte for byte (397 bytes).

## Security & W^X Binary Invariants

### Linux ELF64
- Base virtual address `0x00400000`, static `ET_EXEC`, zero libc, zero dynamic linker.
- Two program headers only: `PT_LOAD` (`PF_R | PF_X = 5`) and `PT_GNU_STACK` (`PF_R | PF_W = 6`).
- Zero RWX segments. All mutable buffers come from `mmap(PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS)`.

### Windows PE32+ (Defender-Clean Layout)
- Standard `ImageBase = 0x140000000`, `SectionAlignment = 0x1000`, `FileAlignment = 0x200`, `SizeOfHeaders = 0x200`, `Subsystem = 3` (Windows CUI), `DllCharacteristics = 0x0120` (`HIGH_ENTROPY_VA | NX_COMPAT`).
- Two sections only:
  - `.text` (`0x60000020`: `CNT_CODE | MEM_EXECUTE | MEM_READ`)
  - `.rdata` (`0x40000040`: `CNT_INITIALIZED_DATA | MEM_READ`, containing IDT, ILT, IAT, Hint/Name entries, and `"kernel32.dll"`). Data Directory 1 points to the IDT and Data Directory 12 points to the IAT so the Windows loader resolves imports and keeps the IAT read-only afterward.
- Zero RWX sections. All code uses RIP-relative calls (`FF 15 <disp32>`) to IAT slots and preserves Win64 16-byte stack alignment plus 32-byte shadow space.
- Minimum mathematical size for a 2-section PE32+ with `FileAlignment = 0x200` is 3 sectors (`0x200` headers + `0x200` `.text` + `0x200` `.rdata` = 1,536 bytes).

## Remaining Bridge: `fm1 -> stage1`

`fm0` compiles standalone systems programs written in Formula-0 today, but `src/` plus its imported `library/` modules (`library/lang/lexer`, `library/lang/parser`, `library/memory`, `library/hash`, `library/strings`, `library/binary/elf`, `library/binary/pe`) totals 27 files and 56,580 lines of full Formula.

Measured construct usage across those 27 files (including parser/checker self-references):
- Multi-file `#import` resolution and `#collection` / `std:*` / `base:*` modules
- Aggregate types: `struct` (181), `enum` (82), `union` (47), `bit_set` (83), `distinct` (8), slices `[]T`, fixed arrays `[N]T`, `string` fat pointers (`ptr + len`), and `transmute` (254)
- Control flow and helpers: `switch` (35), `defer` (26), `#if` (95), `using` (55), `or_return` / `or_else` / `or_break` (22), multiple return values, procedure overloading `proc{...}` (12)
- Metaprogramming and build script execution: `#run` (135) and `base:compiler` (`src/build.fm`)
- Platform targets: `fm0` currently emits Linux ELF64 `.hex2` preamble; adding a `--pe` / Windows PE32+ preamble to `fm0` (emitting Win64 entry + `kernel32.dll` IAT + `win64` call wrapper) enables native `.exe` output from Formula-0 on Windows as well.

The clean next stage is **`fm1`**, written directly in Formula-0 (compiled by `fm0`):
1. Add a Windows PE32+ emitter mode to `fm0` so `fm1` builds natively on both Linux and Windows.
2. Implement `fm1` in Formula-0 (~4,000–6,000 lines of straightforward arena-backed Formula-0 with zero optimization passes): multi-file loader, `struct`/`enum`/`union`/`bit_set`/`slice`/`string` layout, `switch`/`defer`/`#if`/multi-return, minimal `#run` AST evaluator for `src/build.fm`, and unoptimized x86-64 codegen targeting `hex2` (or direct ELF64/PE32+).
3. Compile `src/` with `fm1` -> `stage1`, then compile `src/` with `stage1` -> `stage2` -> `stage3`, verifying `SHA256(stage2) == SHA256(stage3)` against the existing C11-bootstrapped `stage2` (diverse double compilation!).

## Refused Forms

- **Single RWX segment/section**: triggers W^X violations on Linux and Windows Defender heuristics on PE32+.
- **Putting `#` comments inside `windows/hex0.hex`**: `certutil -decodehex` rejects comments; keeping commented `hex0.hex0` alongside comment-stripped `hex0.hex` (verified equal by `hex0`) satisfies both `certutil` and human auditing.
- **Emitting raw binary ELF/PE directly from `fm0`**: duplicates `hex2`'s label and relocation engine inside hand-written assembly and breaks text-level auditability.
- **Using a C compiler in the Windows zero-tool seed**: defeats the zero-installed-tools requirement on stock Windows.
