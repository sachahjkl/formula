# The bootstrap of the compiler

## Purpose

Formula bootstraps from plain-text hexadecimal seeds to a self-hosted native compiler with zero C compiler, zero assembler, zero linker, and zero external libraries. This document records why the bootstrap moved from C11 to the zero-C Trusting-Trust seed chain and how Formula integrates with `modus`.

## History: C11 seed (Phase 1) to zero-C seed (Phase 2)

1. **Initial C11 stage**: On 2026-12-01, the compiler started in freestanding C11 (`bootstrap/*.c`), compiled identically by `clang` and `chibicc`. That kept the early compiler small while the language stabilized.
2. **Phase 1 freeze**: Once the pure-Formula compiler in `src/` reached 100% test parity and cryptographic debug and release fixed points, `bootstrap/*.c` was reduced to a debug-only Stage 0 seed whose sole job was compiling `src/` into `stage1`.
3. **Phase 2 cutover (current)**: `bootstrap/seed/` replaced the C11 compiler completely with a 7-stage zero-C Trusting-Trust seed chain (`hex0 -> hex2 -> m0 -> fm0 -> fm1 -> fm2 -> stage1`) on both Linux x86-64 (ELF64) and Windows x86-64 (PE32+). All `bootstrap/*.c`, `bootstrap/*.h`, `bootstrap/system_linux.s`, `bootstrap/formula.rc`, `bootstrap/formula.ico`, and `src/build.fm` files were deleted.

## Current zero-C bootstrap chain

```text
hex0.hex -> hex0 -> hex2 -> m0 -> fm0 -> fm1 -> fm2 -> stage1 -> stage2 == stage3 -> stage3_release == stage4_release
```

- **Linux**: `sh bootstrap/seed/linux/bootstrap.sh build/selfhost` requires only POSIX `sh`, `awk`, `printf`, `cat`, `chmod`, `cmp`, and `mkdir`. `formulaPackage` in `flake.nix` builds inside `pkgs.stdenvNoCC` with `nativeBuildInputs = []`.
- **Windows**: `bootstrap\seed\windows\bootstrap.ps1` (or `bootstrap\seed\windows\bootstrap.cmd`) requires zero installed build tools (only stock PowerShell or `cmd.exe` + `certutil`).
- **Fixed points**: `stage1 --threads 1 build src/driver -o stage2`, then `stage2 build src/driver -o stage3` verifies `stage2 == stage3` byte for byte. Then `stage2 build src/driver --release` -> `stage3_release` and `stage3_release build src/driver --release` -> `stage4_release` verify `stage3_release == stage4_release` byte for byte.
- **Diverse double compilation proof**: `stage2` built from the zero-C `hex0 -> ... -> fm2` seed reproduces the exact same SHA-256 hash (`d73eea97289ff4c2a152099eadb0ed5b8250aef4c17de62064118821542edfc7`) that the deleted C11 `clang`/`chibicc` seed previously produced, proving equivalence across independent bootstrap lineages.

Read [bootstrap_seed.md](bootstrap_seed.md) for stage-by-stage technical details and W^X binary invariants.

## The pin of modus

- **modus is pinned as modus pins its inputs**, not as a flake input: `catalog.github.source(repository = "sachahjkl/modus", branch = "master")` in `lexicon.lex`, and its commit, Nix archive hash, and tree in `pins.lex`, written by `modustool pins update`.
- **The reader of the pins is a copy of `tools/modustool/pins/pins_reader.nix` of modus**, in `nix/pins_reader.nix`. Nobody edits the copy by hand. A flake check refuses it when it differs byte for byte from the reader in the pinned modus tree.
- **Direct Modus compilation verification (`formulatool modus_tests`)**: compiles the pinned native Modus kernel (`build/modus/modulus`) directly with `stage3_release --no-simd` to Modus v9 `.module` (verifying debug and `--release` determinism across 1 and 4 threads) and ELF64 `.o` (verifying 0 forbidden SIMD/x87 instructions via `objdump -d`), compiles the UEFI bootloader (`build/modus/boot`) embedding the compiled kernel `.module` (`--target windows --no-simd --emit obj`, debug and `--release`, deterministic across thread counts), and executes 16 freestanding Modus `@(test)` suites (233 procedures, 919,880 assertions).
- **Refused: a second pin of modus or of its reader.** Two pins of one thing can disagree.

## Refused forms

- **Retaining a C11 bootstrap compiler after Phase 2 cutover**: keeping `bootstrap/*.c` duplicates maintenance across two compilers and preserves a C toolchain dependency that the zero-C seed eliminates.
- **Opaque precompiled binary seeds**: every stage from `hex0.hex` onward builds deterministically from human-auditable text files in the repository.
