# Formula Trusting-Trust Bootstrap Seed

This directory holds a minimal, human-auditable bootstrap seed chain for x86-64 Linux (ELF64) and x86-64 Windows (PE32+). The chain starts from plain-text hexadecimal files and uses zero installed compilers, assemblers, linkers, or external libraries.

## Stages

| Stage | Input | Linux binary | Windows binary | Role |
|---|---|---|---|---|
| 0 | `hex0.hex` / `hex0.hex0` | `hex0` (397 bytes) | `hex0.exe` (1,536 bytes) | Decodes hex pairs and ignores `#` / `;` comments |
| 1 | `hex2.hex0` | `hex2` (1,176 bytes) | `hex2.exe` (2,560 bytes) | Two-pass linker: `:label`, `%rel32`, `!rel8`, `&abs32`, `@abs64`, `=vaddr`, `^align`, `"str"` |
| 2 | `m0.hex2` | `m0` (4,096 bytes) | `m0.exe` (2,560 bytes) | Symbolic macro expander (`DEFINE NAME BODY`) emitting `hex2` |
| 3 | `common/x86_64.def` + `fm0.m0` | `fm0` (16,384 bytes) | `fm0.exe` (9,216 bytes) | Native Formula-0 compiler emitting ELF64 or PE32+ (`--pe`) `hex2` |
| 4 | `fm1/fm1_os_*.fm` + `fm1/fm1_core.fm` | `fm1` (262,144 bytes) | `fm1.exe` | Formula-1 compiler written in Formula-0, emitting ELF64 or PE32+ (`--target windows`) `hex2` |
| 5 | `fm2/os_*.fm` + 11 `fm2/*.fm` files | `fm2` (1,048,576 bytes) | `fm2.exe` | Formula-2 compiler written in Formula-1, compiling full `src/driver` directly to ELF64 or PE32+ |
| 6 | `src/driver` + `library/` | `stage1` (3,964,928 bytes) | `stage1.exe` | First full Formula compiler, which then builds self-hosted fixed points `stage2 == stage3` and `stage3_release == stage4_release` |

Every binary in this chain enforces strict W^X memory permissions:
- **Linux ELF64**: `PT_LOAD` (`PF_R | PF_X`) plus `PT_GNU_STACK` (`PF_R | PF_W`), with RW work buffers allocated at runtime via `mmap`. Zero RWX segments.
- **Windows PE32+**: standard `0x1000` section alignment and `0x200` file alignment, `.text` (`0x60000020`, R+X) and `.rdata` (`0x40000040`, R, holding IDT, ILT, and IAT for `kernel32.dll`), with RW work buffers allocated at runtime via `VirtualAlloc`. Zero RWX sections.

## Run on Linux / POSIX

Run the pure POSIX shell script (requires only `sh`, `awk`, `printf`, `chmod`, and `cmp`; no `xxd`):

```sh
sh bootstrap/seed/linux/bootstrap.sh /tmp/formula-seed
```

To decode `hex0` manually with one POSIX command:

```sh
LC_ALL=C awk 'BEGIN{for(i=0;i<10;i++)h[i""]=i;h["a"]=h["A"]=10;h["b"]=h["B"]=11;h["c"]=h["C"]=12;h["d"]=h["D"]=13;h["e"]=h["E"]=14;h["f"]=h["F"]=15}{sub(/[#;].*/,"");for(i=1;i<=length($0);i++){c=substr($0,i,1);if(c in h){if(v){printf"\\%03o",hi*16+h[c];v=0}else{hi=h[c];v=1}}}}' bootstrap/seed/linux/hex0.hex | while IFS= read -r l || [ -n "$l" ]; do printf "$l"; done > /tmp/hex0 && chmod +x /tmp/hex0
```

## Run on Windows (Zero Installed Tools)

With `cmd.exe` and built-in `certutil`:

```cmd
bootstrap\seed\windows\bootstrap.cmd C:\Temp\formula-seed
```

With PowerShell (3-line decoder directly from commented `hex0.hex0`, cross-checked against `certutil`):

```powershell
powershell -ExecutionPolicy Bypass -File bootstrap\seed\windows\bootstrap.ps1 C:\Temp\formula-seed
```

To decode `hex0.exe` manually in `cmd.exe`:

```cmd
certutil -f -decodehex bootstrap\seed\windows\hex0.hex hex0.exe
hex0.exe bootstrap\seed\windows\hex0.hex0 hex0_check.exe
fc /b hex0.exe hex0_check.exe
```

## Verification Checks

The seed chain checks five invariants:
1. **Stage 0 self-reproduction**: `hex0 hex0.hex0 hex0_gen2` equals the decoded `hex0` byte for byte on both Linux and Windows.
2. **Stage 1 fixed point**: `hex2 hex2.hex0 hex2_gen2` equals `hex2` byte for byte on both Linux and Windows.
3. **Cross-platform equivalence**: Linux `hex2`, `m0`, and `fm0` produce byte-for-byte identical outputs to Windows `hex2.exe`, `m0.exe`, and `fm0.exe`.
4. **Closed-loop execution**: `fm0` compiles `tests/hello.fm`, `tests/fib.fm`, and `tests/hex0_fm0.fm` (a full `hex0` implementation written in Formula-0). Running the compiled `hex0_fm0` on `linux/hex0.hex0` reproduces Stage 0 `hex0` byte for byte (397 bytes).
5. **Full self-hosted fixed point**: `fm2` compiles `src/driver` into `stage1[.exe]`. Running `stage1 --threads 1 build src/driver -o stage2` and `stage2 build src/driver -o stage3` reaches a byte-for-byte debug fixed point (`stage2 == stage3`) and release fixed point (`stage3_release == stage4_release`) with zero C compilers.

## Design Intent

Read [src/md/infrastructure/bootstrap_seed.md](../../src/md/infrastructure/bootstrap_seed.md) for the full design rationale, PE32+/ELF64 invariants, and the complete 7-stage zero-C chain.
