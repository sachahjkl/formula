# formula: rules for agents

formula is a compiler for a low-level, data-oriented language close to base Odin, with a Jai-style context and compile-time execution. Read [src/md/README.md](src/md/README.md) before any work.

## Commands

Bootstrap the compiler and pure-Formula project tool (`tools/formula_fm/`) from the root of the repository, in the dev shell (`nix develop`):

```sh
mkdir -p build/clang build/selfhost
clang -std=c11 -ffreestanding -fno-builtin -nostdinc -fno-stack-protector -fno-pic -fno-pie -Wall -Wextra -Werror -O2 -Ibootstrap -c -o build/clang/formula.o bootstrap/formula.c
as -o build/clang/system_linux.o bootstrap/system_linux.s
ld -static -nostdlib -e _start -o build/clang/formula build/clang/formula.o build/clang/system_linux.o
./build/clang/formula --out build/selfhost build src/build.fm
./build/selfhost/stage1 build src/driver -o build/selfhost/stage2
./build/selfhost/stage2 --release build src/driver -o build/selfhost/stage3_release
./build/selfhost/stage3_release --release build tools/formula_fm/main.fm -o build/formula_fm
```

Then run `./build/formula_fm <command>`:

- `check`: checks the format of `CHANGELOG.md`, the fragments in `changelog.d/`, and `ROADMAP.md`.
- `build [--release] [--clang|--chibicc]`: builds the frozen debug-only C11 bootstrap seed (`bootstrap/`) with clang into `build/clang/formula` and with chibicc into `build/chibicc/formula`, and on Linux verifies `stage1_clang == stage1_chibicc`.
- `selfhost_test`: builds the pure-Formula compiler (`src/`) from stage0 through verified debug (`stage2 == stage3`) and `--release` (`stage3_release == stage4_release`) fixed points, PE32+, Modus v9 `.module`, `--emit-obj`, `formula_fm_stage2`, and the full `tests/*.fm` suite.
- `test [--release]`: builds Stage 0 (`clang == chibicc` on `stage1`), bootstraps `stage3_release`, runs all `tests/*.fm` and `tests/language/*.fm` (debug + `--release`), checks `--threads 1 == 16` determinism, and runs CLI, examples, EFI, Windows PE32+, visualiser, `stdlib_os`, `image_gen`, `http_server`, self-hosting, `self_tool`, Raylib, Modus integration tests (when `MODUS_SOURCE` is available), `module_run`, ELF symbols, and docs/site checks exclusively on self-hosted `stage3_release`.
- `sanitize`: opt-in on Linux, in the dev shell (`nix develop`): builds the Stage 0 C11 bootstrap seed with `-DFORMULA_SANITIZE` (ASan + UBSan through `BENCHMARK_CC` and `bootstrap/system_sanitize_linux.c`) into `build/fm-sanitize/formula` and verifies `build src/build.fm` across default, 16-thread, and chunked schedules under sanitizers.
- `fuzz [--count N] [--seed S]`: runs the deterministic crash fuzzer and differential optimizer/backend fuzzer (`debug == release == #run`) on self-hosted `stage3_release`.
- `measure`: generates a 1,000,000-line corpus (`build/corpus.fm`) and times every phase of self-hosted `stage3_release`.
- `modus_stage`: stages the native Formula source of modus that `MODUS_SOURCE` names into `build/modus` (non-test view).
- `modus_tests`: runs 16 freestanding native Modus `@(test)` suites from `MODUS_SOURCE` on self-hosted `stage3_release` in debug and `--release` modes.
- `efi-run`: opt-in, in the dev shell `nix develop .#efi`: runs `examples/efi_hello` and the boot program of modus (`examples/modus_boot`) in QEMU with OVMF firmware, with no window. `test` does not run it.

## Language of the work

- Talk to the owner in French. Write files, code, comments and commits in English.
- The primary compiler in `src/` is pure Formula ([src/md/infrastructure/selfhost.md](src/md/infrastructure/selfhost.md)). The cold-start bootstrap seed in `bootstrap/` is C11 that chibicc compiles ([src/md/infrastructure/bootstrap.md](src/md/infrastructure/bootstrap.md), "The C of the compiler"). A construct in `bootstrap/` that chibicc refuses is a fault, even if clang accepts it.
- Platform code goes in files with a system suffix: `*_linux.c`, `*_modus.c`.
- Memory comes from arenas only: no allocator of a C library, no `free`. A result goes to the arena that the caller passes. Work memory comes from `scratch_begin(conflicts, count)` and goes back with `scratch_end`, in the form of the RAD Debugger.
- No call takes two arguments that each create something (an IR value, a constant, a type, data): C does not fix the order of the arguments, so clang and chibicc number them in two orders and the output differs. Give each one its own statement. `formula test` compares the two compilers and finds a fault of this kind.
- A procedure has one `return`, at its end: it builds `result`, then returns it.
- The output of the compiler is a function of its inputs, byte for byte. A change that makes the output depend on the thread count, the schedule, a memory address or the host is a fault ([src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Determinism").
- **Formula naming (no terse abbreviations):** in Formula-authored code (procedures, parameters, struct fields, locals), write complete, descriptive English words (`descriptor`, `buffer`, `timestamp`, `requested`, `remaining`, `memory`, `directory_create`, `monotonic_nanoseconds`, `process_identifier`, `timeout_milliseconds`), not cryptic abbreviations (`fd`, `buf`, `ts`, `req`, `rem`, `mem`, `dir_create`, `monotonic_ns`, `pid`, `nfds`). Exception ("when in Rome"): foreign ABI symbols keep their exact canonical ABI names inside their dedicated binding module (for example Linux syscall slot fields `lseek`, `mmap`, `ioctl`, `fcntl` and Linux constants `O_CLOEXEC`, `POLLIN` inside `std:sys/linux`).

## Changelog

- `CHANGELOG.md` uses the format of [Keep a Changelog 1.1.0](https://keepachangelog.com/en/1.1.0/) and semantic versioning.
- Do not edit `CHANGELOG.md` by hand. Write each change that a user can see as one fragment in `changelog.d/`, in the same commit as the change. The format is in [changelog.d/README.md](changelog.d/README.md).
- A change with no effect that a user can see (a document, a comment, a refactor) has no fragment.
- A release moves the fragments into a new section of `CHANGELOG.md` and deletes them. The project tool does it when it exists (`ROADMAP.md`).

## Roadmap

- `ROADMAP.md` holds the planned work of this project. It has the title `# Roadmap`, then the sections `## Now`, `## Next` and `## Later`, in this order, and an optional last section `## Maybe`. Each section is a list, with no dates.
- Each entry starts with a short bold summary, then one or two sentences on what it gives the user. If a design exists, link its intent file in `src/md`.
- An entry of `## Maybe` says the ways open and what each waits for.
- When a work is done, remove its entry in the same commit as its changelog fragment.

## Intent

This project follows <https://srcmd.org>, with the Markdown in `src/md`. Read [src/md/README.md](src/md/README.md) first.

- Change the intent first. Then derive the code and the tests from it. A change of design changes its intent file in the same commit.
- The file index of `src/md/README.md` lists every other file of the folder.
- A plan in progress goes in `tmp/`, which git ignores.

## Commits

- Commit under the git identity of the owner. Add no attribution trailer and no session link.
- Do not create or push a remote repository without the approval of the owner.
