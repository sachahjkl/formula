# formula: rules for agents

formula is a compiler for a low-level, data-oriented language close to base Odin, with a Jai-style context and compile-time execution. Read [src/md/README.md](src/md/README.md) before any work.

## Commands

Bootstrap the compiler and pure-Formula project tool (`tools/formulatool/`) from the root of the repository with zero C compilers:

```sh
sh bootstrap/linux/bootstrap.sh
./build/bootstrap/stages/bootstrap --threads 1 build src/driver -o build/formula-debug
./build/formula-debug build src/driver -o build/formula --release
./build/formula build tools/formulatool/build.fm --release --out build
```

Then run `./build/formulatool <command>`. `./build/formulatool --help` lists the commands and `<command> --help` the flags of one; the global flag `--root <folder>` names the repository (`.` by default):

- **Before writing any helper** (encoding, endianness, hashing, UTF-8/UTF-16, paths, sorting, JSON, formatting), run `./build/formula find <query...>` (or `formula find`) to search `std:` and the current project first and reuse existing procedures.
- `check`: checks `CHANGELOG.md`, `changelog.d/` fragments, `ROADMAP.md`, `library/` allocator and compiler import rules (`stdlib_check`), repository hygiene (`repo_hygiene_check`), that no shared stage of `src/` names an x86 fact (`backend_boundary_check`), and that each message of the compiler names its subject (`message_subject_check`).
- `duplicates <folder...>`: compare `.fm` procedure bodies across folders without repository name rules. Paths are relative to the working directory or absolute. The scan skips build, temporary, vendored and generated trees. It reports both locations in source order and exits nonzero for duplicates or read errors.
- `build [--release]`: runs the zero-C Trusting-Trust bootstrap chain (`bootstrap/` -> `build/bootstrap/stages/bootstrap`) and verifies the debug (`debug-1 == debug-2` -> `build/formula-debug`) and release (`release-1 == release-2` -> `build/formula`) fixed points.
- `selfhost-test`: builds the pure-Formula compiler (`src/`) from `bootstrap/` through verified debug (`build/formula-debug`) and `--release` (`build/formula`) fixed points, PE32+, Modus v9 `.module`, `--emit obj`, `formulatool`, and the full `tests/*.fm` suite.
- `test [--release]`: bootstraps from `bootstrap/` through verified fixed points, then runs each step as a child process (`test-step <name>`), the independent steps at the same time, prints their outputs in a fixed order and the time of each step; the steps run all `tests/*.fm` and `tests/language/*.fm` (debug + `--release`), checks `--threads 1 == 16` determinism, the retry of procedures on the main thread (`--worker-code-bytes`) and the same bytes with every walk in its list form (`--list-walks`), and runs CLI, examples, EFI, Windows PE32+, visualiser, `stdlib_os`, `image_gen`, `http_server`, self-hosting, `self_tool`, Raylib, Modus integration tests and the build of each module of modus (when `MODUS_SOURCE` is available), `module_run`, ELF symbols, the warnings of each folder of `library/`, the compiler, the tool, the examples and the benchmarks (`warnings`), `formula ir` of each file of `tests/` and `tests/language/` in debug and `--release` (`ir_dump`), the build of `src/driver` and of each file of `tests/` for `linux-arm64` up to the verifier of the register allocation (`arm64_reach`), and docs/site checks exclusively on self-hosted `build/formula`.
- `docs-verify`: the docs step of `test` alone, on self-hosted `build/formula`: the references of doc comments to symbols, the examples of `library/`, `README.md` and `site/SKILL.md`, and the site. Run it before the full suite when a branch changes a doc comment.
- `test-step c_abi`: compare each C ABI witness object at one and sixteen threads. Link and run each witness in both modes.
  On Darwin, compare the objects with the Linux cross-builds in the [development archive](docs/darwin.md). Verify the signature of each executable before it runs.
- `test-step apple_abi`: compare the Darwin arm64 cross-builds at one and sixteen threads. Save the reference objects for both modes in `build/darwin/c-abi`.
- `test-step apple_compiler`: compare both compiler modes at one and sixteen threads. The [Darwin workflow](.github/workflows/darwin.yml) prepares the revision and the two compiler copies. Each native compiler replaces itself and must match its Linux cross-build.
- `test-step upgrade`: verify the signed update on the host with `build/formula` and the running tool. The test uses an isolated installation and needs no network.
- `qualification-report <directory> --first-seed N [--programs-only]`: check the archived ranges and log digests. Audit full campaigns and valid programs separately.
- `fuzz --programs-only [--count N] [--seed S]`: skip mutants and stop at the first difference. Count a seed once across all configurations.
- `measure --self-build`: on an idle host, verify a release fixed point and measure 80 builds after 120 warmups. The [median must exceed one million lines per second](src/md/infrastructure/speed_budget.md).
- `readme`: refresh the module count and benchmark summary in `README.md`. `check` rejects stale text.
- `fuzz [--count N] [--seed S] [--seconds N]`: on self-hosted `build/formula`, generates from each seed a valid program with no trap that prints a checksum, and checks that each build gives the same checksum or the same bytes (debug, `--release`, `--threads 1`, `--list-walks`, `#run`, x86-64-v3 and v4 when the processor runs them, Windows under Wine when `wine` is on the path); it builds a mutant of the program or of a file of `tests/`, which may be refused but must not crash, hang or give an internal error. It reduces each finding with `std:lang/reduce` and writes it with its seed under `build/fuzz/findings/` ([src/md/infrastructure/fuzzing.md](src/md/infrastructure/fuzzing.md)).
- `fuzz-stdlib [--count N] [--seed S] [--only <target>] [--list] [--release]`: builds an isolated child runner (`tools/formulatool/src/fuzz_stdlib_runner` -> `build/fuzz_stdlib/runner`) and runs deterministic SplitMix64 fuzz testing across the untrusted-input boundaries listed by `fuzz-stdlib --list` in `library/` (`std:encoding/*`, `std:compress/*`, `std:archive/*`, `std:media/*`, `std:binary/*`, `std:net/*`, `std:text/*`, `std:lang/*`, `std:crypto/minisign2`, `std:devenv/lpf/wire`) inside a bounded 512 KiB per-case arena; on any crash, trap, or round-trip failure, bisects the exact failing seed and dumps the input bytes to `build/fuzz_stdlib/findings/<target>-<seed>.bin`.
- `measure`: generates a million-line corpus (`build/corpus.fm`) and times each compiler phase. Use `measure --many-files` for the same procedures in 2,048 files of different sizes across 32 modules (`build/corpus-many/`). Use `measure --scaling` to compare worker counts on `src/driver`. Add `--many-files` to measure worker counts on the multifile corpus instead.
- `bench-utf`: opt-in, measures UTF-8 validation and both conversion directions between UTF-8 and UTF-16. Build the tool in release mode. See [benchmarks/README.md](benchmarks/README.md).
- `bench-source`: opt-in, builds a headless release worker. Measures 80 deletions and a compiler rename in memory and on disk. Compares builds of both graphs and exported text. See [worker measurements](src/md/features/structured_source.md#worker-measurements).
- `shaders "$(nix build .#shokado --no-link --print-out-paths)"`: rebuilds the six GPU shaders from `library/render/shaders/quad.bento`. Run `nix build .#checks.x86_64-linux.shaders --no-link` to check reproducibility and validate DXIL and SPIR-V. See [shader generation](src/md/features/render.md#shader-generation-and-validation).
- `bench [--runs N] [--cycles] [name...]`: opt-in, in the dev shell `nix develop .#bench` (clang 18, rustc, odin, perf): builds each program of `benchmarks/` in C, Rust, Odin and formula, checks that they give the same result, and prints the least cost of N runs (5 by default) with the ratio of formula to C; `--cycles` counts user cycles and instructions with `perf stat` on one processor. It writes `build/bench/results.md` and `build/bench/results.tsv`; `bench --compare <old.tsv> <new.tsv>` prints the change of formula between two results files. Run `bench --cycles --publish` on a clean revision to update `benchmarks/results.tsv` and the README. The site reads the same file. `test` does not run it ([benchmarks/README.md](benchmarks/README.md)).
- `modus-stage`: stages the native Formula source of modus that `MODUS_SOURCE` names into `build/modus` (non-test view).
- `modus-tests`: runs the freestanding native Modus `@(test)` suites from `MODUS_SOURCE` on self-hosted `build/formula` in debug and `--release` modes.
- `modus-modules`: builds every eligible module of `MODUS_SOURCE` in debug and release. Set `TRAME_SOURCE` to the root of a compatible Trame checkout to include the desktop demo. Each build must pass ([src/md/infrastructure/bootstrap.md](src/md/infrastructure/bootstrap.md)).
- `unicode-width <folder>`: writes `library/term/style/unicode_width.txt`, the display widths of `std:term/style`, from a folder of the Unicode Character Database (the `share/unicode` folder of the Nixpkgs package `unicode-character-database`).
- `glibc-exports <folder>`: regenerate the Linux amd64 glibc 2.28 export tables from the four shared objects in `lib/x86_64-linux-gnu` of Debian's `libc6_2.28-10+deb10u1_amd64.deb` (SHA-256 `0ee0f0bfcd7b59ffda1dbc76ef58fa79512913204f2a336206467bfbf45bc69f`). A procedure row contains its name and version. A variable row adds `object` after the version. See [Linux imports](src/md/infrastructure/outputs.md#linux-amd64-compatibility-target).
- `windows-exports <mingw lib folder> --references <folder>`: writes the export lists of `std:sys/windows`, `library/sys/windows/exports/<dll>.txt`, which the writer of `formula build --target windows` reads to check each import against its DLL (`windows.dll_exports`). Each line is a name, then the first Windows that exports it when the floor does not (`SetProcessDefaultCpuSetMasks 10.0.20348`; [src/md/features/windows_availability.md](src/md/features/windows_availability.md)). The names are those of the import libraries of mingw-w64 14.0.0 (`lib/` of the Nixpkgs package `pkgsCross.mingwW64.windows.mingw_w64`) that the newest reference exports. Each folder of `--references` is a reference named by its version, which holds its DLLs `<dll>.dll` or its lists `<dll>.txt`: `10.0.17763` and `10.0.20348` from the Server Core images (below), and `10.0.26100`, the lists of the runner of CI. The DLLs of a Server Core image come from its two layers, base first, with GNU tar on the stream, into `build/`: for each layer digest of `mcr.microsoft.com/v2/windows/servercore/manifests/<ltsc2019|ltsc2022>` (the manifest of `amd64`), `curl -sSL https://mcr.microsoft.com/v2/windows/servercore/blobs/<digest> | tar -xz --ignore-case --wildcards 'Files/Windows/System32/<dll>.dll'...` for the 17 DLLs, then the DLLs of `Files/Windows/System32` in lower case into `<references>/10.0.<build>/`. `windows-exports <file|folder>` writes lists with no versions from one DLL or import library, or from each `<folder>/<dll>.dll` or `<folder>/lib<dll>.a`. `windows-exports --check <file|folder>` names each listed procedure that its DLL does not export and fails on one. The Windows job of CI runs it on `C:\Windows\System32`, and on a failure uploads the lists of its DLLs as the artifact `windows-exports-of-the-runner`: the reference `10.0.26100`.
- `linux-syscalls <folder>`: writes `library/sys/linux/syscalls.txt`, the first release of Linux of each x86-64 syscall, which `tests/linux_syscalls.fm` reads ([src/md/features/windows_availability.md](src/md/features/windows_availability.md), "Linux: the oldest kernel"). Each file `<folder>/<major>.<minor>.tbl` is the table `syscall_64.tbl` of one tag of Linux, from 3.3, from the git web of the kernel: the tags are the lines `refs/tags/v<major>.<minor>` of `git ls-remote --tags --refs https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git 'v*'`, and each table is `curl -sSf --compressed "https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git/plain/<path>?h=v<tag>" -o <folder>/<tag>.tbl`, where `<path>` is `arch/x86/syscalls/syscall_64.tbl` until 4.1 and `arch/x86/entry/syscalls/syscall_64.tbl` from 4.2 (82 files, 1.2 MB, 31 s on 2026-12-10).
- `record-demo [--check]`: opt-in, in the dev shell `nix develop .#recording`: records `site/demo.cast`, the session of the home page, from the real compiler in one tmux pane (asciinema, nvim), builds the site and compares its player with the emulator of asciinema; `--check` compares only. `test` does not run it.
- `loc-chart [--out <file>] [--ref <git-ref>]`: writes a two-panel SVG (or PNG via `rsvg-convert`) chart of repository LOC evolution across first-parent git history using exact Git blob line counts (`build/loc-evolution.svg` by default).
- `efi-run`: opt-in, in the dev shell `nix develop .#efi`: runs `examples/efi_hello` and the boot program of modus (`examples/modus_boot`) in QEMU with OVMF firmware, with no window. `test` does not run it.
- `land [commit] [-m text] [--worktree folder] [--dry-run] [--no-push]`: verifies a commit (`HEAD` by default) in an isolated worktree against a cached zero-C `origin/master` compiler, merges `origin/master`, checks the release fixed point, compares `src/driver` outputs and optional `perf stat` user instructions, runs `check` and the full `test` suite, and fast-forwards and pushes `master`.

The tests whose result depends on the scheduler of the machine are opt-in, in `tests/stress/`: run them with `./build/formula test tests/stress`. The tests that drive a real window are opt-in, in `tests/windows_gui/`: the Windows job of CI runs them with `build\formula.exe test tests\windows_gui`; under Wine they need a display, as `xvfb-run`.

On native Windows, use an NTFS temporary folder and put LLVM on the path. Unset `FORMULA_TEST_FILTER` and `FORMULA_TEST_TRAP`.
Set `LLDB_USE_NATIVE_PDB_READER=1`. For both debugger transcripts, set `FORMULA_NATIVE_LOGS` to a separate empty folder for each run.
Run `build\formula.exe test tests\windows_native --cache never`.

## Language of the work

- Freeze syntax and semantics during 1.0 qualification. For an exception, name a real consumer, show its failing case and explain why existing constructs cannot express it.
- For each compiler fix, keep a regression that fails before the fix. Record the affected guarantee in the reference and intent when the rule needs clarification.
- Talk to the owner in French. Write files, code, comments and commits in English.
- The primary compiler in `src/` is pure Formula ([src/md/infrastructure/selfhost.md](src/md/infrastructure/selfhost.md)). The cold-start bootstrap chain in `bootstrap/` builds `build/bootstrap/stages/bootstrap[.exe]` directly from plain-text hexadecimal (`hex0 -> hex2 -> m0 -> proto -> bridge -> seed -> bootstrap`) with zero C compiler ([src/md/infrastructure/bootstrap_seed.md](src/md/infrastructure/bootstrap_seed.md)).
- Platform code goes in files with a system suffix: `*_linux.fm`, `*_windows.fm`, `*_modus.fm`.
- Memory comes from the arena or the allocator that the caller passes. In the compiler, a result goes to the arena that the caller passes, and the work memory of one procedure comes from an arena that is reset after it (`ssa_arena`). A library procedure takes an `Allocator`, not a fixed `^memory.Arena` (`stdlib_check`).
- A walk over a chain that real or generated code makes long (arithmetic, bitwise and logical operators, parentheses, unary operators, compound literals, the types of the parser, the join blocks of a chain of `else if`) keeps its pending work in an explicit stack from the arena past a fixed depth (it recurses while it is shallow); a chain of `else if` is a list of clauses in the AST. Every other nest stops with a clear error at a fixed limit that keeps the recursion of each walk under a quarter of the stack (`STATEMENT_NEST_LIMIT`, `EXPRESSION_NEST_LIMIT`, `TYPE_NEST_LIMIT`, `COMPTIME_MAX_DEPTH`). Do not raise the size of a stack ([src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "The job system").
- The output of the compiler is a function of its inputs, byte for byte. A change that makes the output depend on the thread count, the schedule, a memory address or the host is a fault ([src/md/infrastructure/compiler_architecture.md](src/md/infrastructure/compiler_architecture.md), "Determinism").
- **Formula naming (no terse abbreviations):** in Formula-authored code (procedures, parameters, struct fields, locals), write complete, descriptive English words (`descriptor`, `buffer`, `timestamp`, `requested`, `remaining`, `memory`, `directory_create`, `monotonic_nanoseconds`, `process_identifier`, `timeout_milliseconds`), not cryptic abbreviations (`fd`, `buf`, `ts`, `req`, `rem`, `mem`, `dir_create`, `monotonic_ns`, `pid`, `nfds`). Exception ("when in Rome"): foreign ABI symbols keep their exact canonical ABI names inside their dedicated binding module (for example Linux syscall slot fields `lseek`, `mmap`, `ioctl`, `fcntl` and Linux constants `O_CLOEXEC`, `POLLIN` inside `std:sys/linux`).

## Module layout and ownership

- When sibling modules repeat a domain prefix, make that domain their parent directory. Name each child for its role.
  Use `std:binary/git/pack` and `std:binary/git/tree`, with `#module pack` and `#module tree`.
  Group build tools under `std:devenv/build/{profile,report,view}`. Use `std:binary/elf/wrapper` for the ELF wrapper.
  Use `std:lang/source/{codec,edit,merge,query,workspace}` for reusable source operations.
- Keep an indivisible concept such as `command_line` together. A shared spelling alone does not establish a domain.
  Do not split files that must share module-private state. Preserve platform suffixes and foreign names.
- Move the module, imports, qualified uses, build inputs, tests, examples, documentation and tooling together.
  Check for local name collisions. Use explicit import aliases where needed. Leave no forwarding module or duplicate reader.
  Preserve historical changelog entries. Change the source of generated references and regenerate them.
- Put reusable primitives in `library/`. Put Formula syntax in `std:lang` and reusable development tools in `std:devenv`.
  Keep compiler policy, semantic validation and application coordination in `src/`. Require a real consumer and independent tests.
  Do not introduce a dependency from the standard library on compiler internals. Remove existing dependencies during extraction.
  Keep storage independent of Formula syntax. Keep the persistent model independent of storage, the checker and the UI.
  Use caller allocators. Keep disk access and work proportional to the project size off the UI thread.
- Follow [the source architecture](src/md/features/source_architecture.md) for boundaries, existing exceptions and acceptance tests.

## Changelog

- `CHANGELOG.md` uses the format of [Keep a Changelog 1.1.0](https://keepachangelog.com/en/1.1.0/) and semantic versioning.
- Do not edit `CHANGELOG.md` by hand. Write each change that a user can see as one fragment in `changelog.d/`, in the same commit as the change. The format is in [changelog.d/README.md](changelog.d/README.md).
- A change with no effect that a user can see (a document, a comment, a refactor) has no fragment.
- `CHANGELOG.md` has the form of `trame:changelog`: no `## [Unreleased]` section, and the link of each version at the end. `./build/formulatool release-changelog <version> <date>` moves the fragments into a new section of `CHANGELOG.md`, writes the link of the version and deletes the fragments. `./build/formulatool release-notes <version>` prints the section of a version, which the GitHub release publishes.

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
