<p align="center"><img src="docs/wordmark.svg" width="400" alt="formula"></p>

<p align="center">
  <strong>A low-level, data-oriented programming language with explicit memory, compile-time execution, and direct deterministic code generation.</strong>
</p>

<p align="center">
  <a href="https://formula.modus.systems/">Website &amp; Reference</a> &middot;
  <a href="https://formula.modus.systems/guide/">Guide</a> &middot;
  <a href="https://formula.modus.systems/ref/">Standard Library (84 modules)</a> &middot;
  <a href="https://formula.modus.systems/SKILL.md">SKILL.md</a> &middot;
  <a href="https://github.com/sachahjkl/formula/releases">Releases</a>
</p>

---

```formula
#module geometry

#add_context scale: int = 1

Has_XY :: struct { x, y: int }
Point  :: struct { using xy: Has_XY, z: int }

manhattan :: proc(point: $T/interface Has_XY) -> int {
	return (point.x + point.y) * context.scale
}

ORIGIN_DISTANCE :: #run manhattan(Point{Has_XY{3, 4}, 5})

main :: proc() -> int {
	push_context(scale = 2) {
		return manhattan(Point{Has_XY{3, 4}, 5}) + ORIGIN_DISTANCE
	}
}
```

```sh
$ formula run geometry.fm
21
```

## Language Tour

Formula combines Odin-style data-oriented syntax with a Jai-style implicit context, compile-time execution, and direct native code generation.

- **Data layout and explicit memory**: structs, slices, fixed and enumerated arrays, tagged unions (`union`, `union #no_nil`, `Maybe(T)`), structural value equality (`==`/`!=`), bit sets, distinct types, `#soa`, `#packed`, `#raw_union`, `#align`, and explicit `Allocator` (`Allocator = context.allocator`) and arena APIs (`Growing_Arena`, `Arena`) with zero hidden heap allocations or runtime startup.
- **Implicit context**: every procedure receives `context` (extended with `#add_context` and scoped with `push_context`); `proc "contextless"` and `proc "c"` pass no context and check the call graph at compile time.
- **Compile-time execution, notes, macros, and programmable builds**: `#run`, `#assert`, `#insert`, and `#code` run pure Formula at compile time. Typed `@(...)` notes attach checked metadata queried through `base:compiler`. Hygienic `#expand` macros receive explicit compile-time `Scope` parameters (`#scope_caller`, `c.#local.name`). Build scripts (`build.fm`) drive the compiler through `base:compiler` workspaces to emit executables, objects, and modules directly.
- **Polymorphism and overloading**: parametric types and procedures (`$T`, `$T/interface S`, `where`), procedure groups (`proc{a, b}`), default arguments, named arguments, and multi-return values with `or_return`, `or_else`, `or_break`, and `or_continue`.
- **Systems control and calling conventions**: `^volatile T`, `Atomic(T)`, `i128`/`u128`, saturating (`+|`, `-|`, `*|`) and checked (`+?`, `-?`, `*?`) integer operators, `#secure` secret wiping, `#simd` vectors, `--no-simd`, inline `#asm(...)` procedures, C variadic `#c_vararg` / `...`, and data-driven `proc #abi(Descriptor)` calling conventions (`std:sys/abi`).
- **Direct native x86-64 compiler (no LLVM, no external linker)**: emits static and dynamic Linux ELF64, relocatable `ET_REL` `.o`, Windows PE32+ (`.exe`), relocatable Windows COFF (`.obj`), UEFI applications (`.efi`), and Modus v9 `.module` binaries directly from Formula code.
- **Self-hosted and deterministic**: [`src/`](src/) is the complete Formula compiler written in pure Formula. It passes all `tests/*.fm` suites in debug and `--release` and reaches cryptographic byte-for-byte fixed points (`stage2 == stage3` in debug and `stage3_release == stage4_release` in `--release`).

## Compiler Architecture

- **[`src/`](src/) — Primary Compiler (Pure Formula)**:
  - `library/lang/lexer/` (`std:lang/lexer`) — Freestanding UTF-8 tokenizer and literal parser, shared with the standard library
  - `library/lang/parser/` (`std:lang/parser`) — Freestanding flat-arena AST parser, shared with the standard library
  - `src/checker/` — Type checker, polymorphic instantiator, `#run` / `#insert` interpreter, and `base:compiler` workspace runtime
  - `src/ir/` — SSA IR: the lowering of the typed AST, the release optimizer (`--release`) and the x86-64 register allocator
  - `src/codegen/` — x86-64 instruction selection of the IR (one code generator for debug and `--release`), inline `#asm(...)` assembler, and ELF64 / PE32+ / COFF / Modus v9 `.module` / WebAssembly emitters
  - `src/driver/` — CLI (`build`, `check`, `code`, `run`, `test`, `docs`, `tokens`, `measure`, `ir`, `version`)
  - `src/md/` — Design intent and architectural decisions ([src/md/README.md](src/md/README.md))
- **[`bootstrap/seed/`](bootstrap/seed/) — Zero-C Trusting-Trust Bootstrap Seed**:
  - 7-stage plain-text seed chain (`hex0 -> hex2 -> m0 -> fm0 -> fm1 -> fm2 -> stage1`) for Linux x86-64 (ELF64) and Windows x86-64 (PE32+) with zero C compiler, assembler, or linker dependencies.

## Measured Performance

| Benchmark | Result | Notes |
|---|---:|---|
| 1,000,000-line corpus (`16T` debug) | **7.02M LOC/s** | 142.5 ms (`lex` to `generate`, 5.08M tokens) |
| 1,000,000-line corpus (`16T` `--release`) | **6.69M LOC/s** | 149.4 ms with full SSA release optimizer |
| 1,000,000-line corpus (`1T` debug / `--release`) | **2.84M / 2.42M LOC/s** | 351.8 ms / 412.9 ms single-threaded |
| 15 four-language release benchmarks | **0.92x–1.14x** of `clang -O2` | [Full benchmark data](https://formula.modus.systems/notes/benchmarks/) |
| 12 adversarial gauntlet benchmarks | **0.54x–1.12x** of `clang -O3` | GVN, LICM, SROA, SSE2/AVX2 auto-vectorization |
| Modus OS full build (`--formula-all`) | **187/187 modules + kernel + UEFI boot** | 90.8 ms kernel compile (`--release --no-simd`, 0 vector insns) |

## Download

Self-contained x86-64 archives bundle the standalone compiler binary, the complete `library/` standard library, and `examples/` with zero external dependencies. The compiler locates `library/` beside its executable automatically.

- **Linux x86-64**: [formula-linux-x64.tar.gz](https://github.com/sachahjkl/formula/releases/latest/download/formula-linux-x64.tar.gz)
- **Windows x86-64**: [formula-windows-x64.zip](https://github.com/sachahjkl/formula/releases/latest/download/formula-windows-x64.zip)
- **Nix**: `nix run github:sachahjkl/formula -- --version`
- **All releases and SHA-256 checksums**: [GitHub Releases](https://github.com/sachahjkl/formula/releases)

## Command-Line Interface

```sh
formula --help                            # list the commands and the global flags
formula build --help                      # list the flags of a command
formula check path/to/file.fm             # parse and typecheck
formula test tests                        # run the @(test) procedures, error annotations and IR patterns
formula run examples/hello/hello.fm       # compile and execute
formula build examples/hello/build.fm     # run a Formula build program
formula build app/build.fm --release      # enable the release optimizer
formula build app.fm --target windows     # emit a Windows PE32+ executable
formula build kernel/build.fm --no-simd   # forbid implicit XMM/SIMD instructions
formula docs library/sys/abi              # emit JSON API documentation
source <(formula completion bash)         # complete commands, flags and values in bash
```

## Standard Library (84 Modules)

The standard library is split into three layers with no hidden global state:

- **Layer 1 — Freestanding Core (70 modules, zero OS imports — runs in `#run`, Linux, Windows, UEFI, and Modus)**:
  `abi` (data-driven calling convention descriptors for `proc #abi(Descriptor)`), `c`, `memory`, `strings`, `bytes`, `utf8`, `format`, `io`, `collections`, `sort` (66 procedures: `hodgepodge_sort`, `pdq_sort`, `power_sort`, `tim_sort`, `drift_sort`, `smooth_sort`, radix, selection, and binary search), `handles`, `hash` (FNV-1a, CRC-32, Adler-32, XXHash32, XXHash64, XXH3, `blake3`), `math`, `geometry`, `color`, `canvas`, `simd`, `random`, `temporal`, `encoding/base`, `json` (including `@(json.Field)` and `@(json.Skip)` notes), `lexer` (Formula tokenizer and literal parser), `parser` (Formula flat-arena AST parser), `command_line`, `glob`, `unicode`, `strconv`, `log`, `testing`, `sync`, `output`, `path`, `crypto` and submodules (`sha256`, `sha512`, `hmac`, `hkdf`, `chacha20poly1305`, `aes`, `x25519`, `ed25519`, `slh_dsa`, `minisign2`, `legacy/sha1`, `legacy/md5`), `compress` and single-codec submodules (`deflate`, `zlib`, `gzip`, `lz4`, `bzip2`, `lzma`, `ppmd`, `xz`), `sevenz` (7z archive codec), `image` core and codecs (`png`, `qoi`, `ppm`, `bmp`, `jpeg`), `audio` (WAV PCM/float, waveforms, DSP, resampling), `font` (TrueType/OpenType SFNT parser and anti-aliased rasterizer), `tar`, `zip` (Store, Deflate, Bzip2, LZMA, PPMd), `net/address` (IPv4/IPv6, CIDR, URL, DNS), and `websocket` (RFC 6455).
- **Layer 2 — Binary Output Formats (4 modules, freestanding)**:
  `elf` (static ELF64, dynamic ELF64, relocatable `ET_REL` `.o`), `elf_wrapper`, `pe` (Windows PE32+ `.exe`, relocatable COFF `.obj`, and UEFI `.efi`), and `module_image` (Modus v9 `.module`).
- **Layer 3 — Platform & Host Services (10 modules)**:
  `os`, `threads`, `socket` (Linux syscalls and Windows `ws2_32.dll`), `http` (HTTP/1.1 + HTTPS TLS 1.3 client, WHATWG SSE, UDP DNS, chunked encoding, ETag, Range), `tls` (RFC 8446 TLS 1.3 + DER/X.509), `dynlib`, `linux`, `posix`, `windows`, and `modus`.

Large platform or third-party C libraries stay out of `library/` as `vendor/` bindings using `proc "c"` and zero-linker dynamic ELF/PE output (see [`vendor/raylib/`](vendor/raylib/) and [`examples/raylib/`](examples/raylib/)).

## Building from Source

Build the self-hosted compiler directly with Nix:

```sh
nix build .#default
./result/bin/formula version
./result/bin/formula test tests
```

To cold-start from the zero-C Trusting-Trust seed (`bootstrap/seed/`), bootstrap the pure-Formula compiler (`src/`) to verified debug and release fixed points, and run the full `formulatool` test suite:

### Linux (Zero Installed Compilers Required)

```sh
mkdir -p build/selfhost
# 1. Zero-C seed chain (hex0 -> hex2 -> m0 -> fm0 -> fm1 -> fm2 -> stage1)
sh bootstrap/seed/linux/bootstrap.sh build/selfhost

# 2. Bootstrap the pure-Formula compiler (`src/`) to debug and release fixed points
./build/selfhost/stage1 --threads 1 build src/driver -o build/selfhost/stage2
./build/selfhost/stage2 build src/driver -o build/selfhost/stage3
cmp build/selfhost/stage2 build/selfhost/stage3
./build/selfhost/stage2 build src/driver -o build/selfhost/stage3_release --release
./build/selfhost/stage3_release build src/driver -o build/selfhost/stage4_release --release
cmp build/selfhost/stage3_release build/selfhost/stage4_release

# 3. Build the project tool and run the complete verification suite
./build/selfhost/stage3_release build tools/formulatool/build.fm --release --out build
./build/formulatool test
```

### Windows (Stock PowerShell — Zero Installed Build Tools)

```powershell
New-Item -ItemType Directory -Force -Path build\selfhost | Out-Null
powershell -ExecutionPolicy Bypass -File bootstrap\seed\windows\bootstrap.ps1 build\selfhost
.\build\selfhost\stage1.exe --threads 1 build src\driver -o build\selfhost\stage2.exe
.\build\selfhost\stage2.exe build src\driver -o build\selfhost\stage3_release.exe --release
.\build\selfhost\stage3_release.exe build tools\formulatool\build.fm --release --out build
.\build\formulatool.exe test
```

## Ecosystem

Formula compiles systems and desktop software:

- **Modus OS**: a capability-based operating system whose 187 modules, kernel, and UEFI boot application compile through Formula (`--formula-all`).
- **Lex**: a structured configuration and manifest language (`lexicon.lex`, `pins.lex`) for pinned builds and reproducible dependency graphs.
- **Native GUI applications**: freestanding libraries (`canvas`, `font`, `image`, `audio`, `http`, `tls`) paired with direct Linux/Windows bindings and `vendor/` C FFI.

## Examples

- [`examples/hello/`](examples/hello/) — Minimal ELF64 executable
- [`examples/http_server/`](examples/http_server/) — Live HTTP/1.1, WebSocket, and UDP loopback server
- [`examples/image_gen/`](examples/image_gen/) — Procedural PNG, QOI, BMP, and PPM generation
- [`examples/term_demo/`](examples/term_demo/) — The showcase of `std:term`: styles, borders, a table, a tree, a diff, and a live region of several jobs
- [`examples/media_kit/`](examples/media_kit/) — WAV synthesis, TTF glyph rasterization, PNG encoding, and tar/zip archiving
- [`examples/raylib/`](examples/raylib/) — Native Raylib 5.5 C FFI demo (Linux dynamic ELF64 and Windows PE32+)
- [`examples/visualiser/`](examples/visualiser/) — Interactive graphical canvas demo (`--impure`)
- [`examples/efi_hello/`](examples/efi_hello/) & [`examples/modus_boot/`](examples/modus_boot/) — Freestanding UEFI PE32+ boot applications
- [`examples/windows_system/`](examples/windows_system/) & [`examples/linux_system/`](examples/linux_system/) — Direct OS API and syscall programs

## Documentation & AI Agents

- **Website & API Reference**: [formula.modus.systems](https://formula.modus.systems/)
- **Language Guide**: [docs/README.md](docs/README.md)
- **Design & Architecture Intent**: [src/md/README.md](src/md/README.md)
- **Roadmap & Changelog**: [ROADMAP.md](ROADMAP.md) & [CHANGELOG.md](CHANGELOG.md)
- **For AI Agents**: Point coding agents at [formula.modus.systems/SKILL.md](https://formula.modus.systems/SKILL.md) (compiler-verified examples and CLI rules).

## Credits

- [Odin](https://odin-lang.org), by Ginger Bill: base syntax and data-oriented design.
- Jai, by Jonathan Blow: implicit context, `#run`, and programmable build workspaces.
- [chibicc](https://github.com/rui314/chibicc), by Rui Ueyama: C11 bootstrap compiler and diverse double-compilation partner.
- [The RAD Debugger](https://github.com/EpicGamesExt/raddebugger): arena and scratch-arena memory architecture.
- Braun et al., [Simple and Efficient Construction of SSA Form](https://doi.org/10.1007/978-3-642-37051-9_6): SSA construction.
- [Latin Modern](https://www.gust.org.pl/projects/e-foundry/latin-modern), by GUST: typeface of the wordmark.

## License

MIT — see [LICENSE](LICENSE).
