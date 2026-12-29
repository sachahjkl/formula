# Formula Trusting-Trust Bootstrap

This directory holds a minimal, human-auditable bootstrap chain for x86-64 Linux (ELF64) and x86-64 Windows (PE32+). The chain starts from plain-text hexadecimal files and uses zero installed compilers, assemblers, linkers, or external libraries.

## Chain

| Step | Input | Linux binary | Windows binary | Role |
|---|---|---|---|---|
| `hex0` | `hex0.hex` / `hex0.hex0` | `seed/hex0` (397 bytes) | `seed/hex0.exe` (1,536 bytes) | Decodes hex pairs and ignores `#` / `;` comments |
| `hex2` | `hex2.hex0` | `seed/hex2` (1,176 bytes) | `seed/hex2.exe` (2,560 bytes) | Two-pass linker: `:label`, `%rel32`, `!rel8`, `&abs32`, `@abs64`, `=vaddr`, `^align`, `"str"` |
| `m0` | `m0.hex2` | `seed/m0` (4,096 bytes) | `seed/m0.exe` (2,560 bytes) | Symbolic macro expander (`DEFINE NAME BODY`) emitting `hex2` |
| `proto` | `common/x86_64.def` + `proto.m0` | `seed/proto` (16,384 bytes) | `seed/proto.exe` (9,216 bytes) | Minimal single-file compiler emitting ELF64 or PE32+ (`--pe`) `hex2` |
| `bridge` | `bridge/os_*.fm` + `bridge/core.fm` | `seed/bridge` (262,144 bytes) | `seed/bridge.exe` | Multi-file subset compiler written in `proto`, emitting ELF64 or PE32+ `hex2` |
| `seed` | `seed/os_*.fm` + 11 `seed/*.fm` files | `seed/seed` | `seed/seed.exe` | Native Formula seed compiler compiling `src/bootstrap` directly to ELF64 or PE32+ |
| `bootstrap` | `src/bootstrap` + `library/` | `stages/bootstrap` | `stages/bootstrap.exe` | First full Formula compiler, which builds `build/formula-debug` and `build/formula` |

Every binary in this chain enforces strict W^X memory permissions:
- **Linux ELF64**: `PT_LOAD` (`PF_R | PF_X`) plus `PT_GNU_STACK` (`PF_R | PF_W`), with RW work buffers allocated at runtime via `mmap`. Zero RWX segments.
- **Windows PE32+**: standard `0x1000` section alignment and `0x200` file alignment, `.text` (`0x60000020`, R+X) and `.rdata` (`0x40000040`, R, holding IDT, ILT, and IAT for `kernel32.dll`), with RW work buffers allocated at runtime via `VirtualAlloc`. Zero RWX sections.

## Run on Linux / POSIX

Run the pure POSIX shell script (requires only `sh`, `awk`, `printf`, `chmod`, and `cmp`; no `xxd`):

```sh
sh bootstrap/linux/bootstrap.sh
```

Pass `--test` to also run the positive and negative seed tests (silent unless one fails), or pass a custom output folder (defaults to `build/bootstrap`).

## Run on Windows (Zero Installed Tools)

With PowerShell (decodes directly from commented `hex0.hex0` and cross-checks against `certutil`):

```powershell
powershell -ExecutionPolicy Bypass -File bootstrap\windows\bootstrap.ps1
```

Pass `-Test` to run the seed tests. A `cmd.exe` wrapper is also provided at `bootstrap\windows\bootstrap.cmd`.

## Verification Checks

The bootstrap chain checks five invariants:
1. **`hex0` self-reproduction**: `hex0 hex0.hex0 hex0_check` equals `hex0` byte for byte on Linux and Windows.
2. **`hex2` fixed point**: `hex2 hex2.hex0 hex2_check` equals `hex2` byte for byte on Linux and Windows.
3. **Closed-loop execution (`--test`)**: `proto` compiles `tests/hello.fm`, `tests/fib.fm`, and `tests/hex0_proto.fm` (a full `hex0` implementation). Running `hex0_proto` on `linux/hex0.hex0` reproduces `hex0` byte for byte (397 bytes).
4. **Seed checks (`--test`)**: `seed` builds and runs the language tests. It must exit with status 1 for every case in `tests/seed_constants_refused/` and [the refusal list](tests/seed_refusals.txt). Each line lists the test name and the expected diagnostic prefix.
5. **Full self-hosted fixed points**: `formulatool build` verifies `debug-1 == debug-2` (`build/formula-debug`) and `release-1 == release-2` (`build/formula`) byte for byte with zero C compilers.

## Design Intent

Read [src/md/infrastructure/bootstrap_seed.md](../src/md/infrastructure/bootstrap_seed.md) for the full design rationale and PE32+/ELF64 invariants.
