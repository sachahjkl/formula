<p align="center"><img src="docs/wordmark.svg" width="400" alt="formula"></p>

<p align="center">
  <strong>A low-level, data-oriented programming language with explicit memory, compile-time execution, and direct deterministic code generation.</strong>
</p>

<p align="center">
  <a href="https://formula.modus.systems/">Website &amp; Reference</a> &middot;
  <a href="https://formula.modus.systems/guide/">Guide</a> &middot;
  <a href="https://formula.modus.systems/ref/">Standard Library (47 modules)</a> &middot;
  <a href="https://formula.modus.systems/SKILL.md">SKILL.md</a> &middot;
  <a href="https://github.com/sachahjkl/formula/releases">Releases</a>
</p>

---

```odin
module geometry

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

## Highlights

- **Explicit memory and data layout**: structs, slices, fixed arrays, tagged unions, bit sets, distinct types, `#soa`, explicit alignment, and arena allocators with zero hidden allocations or runtime startup.
- **Implicit context**: every procedure receives `context` (customizable via `#add_context` and `push_context`); mark hot or freestanding procedures `proc "contextless"` to pass nothing.
- **Compile-time execution and programmable builds**: run pure Formula at compile time with `#run`, `#assert`, `#insert`, and `#code`, or write your entire build pipeline in Formula via `build.fm` and `base:compiler` workspaces.
- **Polymorphism and procedure groups**: parametric types and procedures (`$T`, `$T/interface S`, `where`), overloading via `proc{a, b}`, default parameters, and named arguments.
- **Systems control**: `^volatile T`, `Atomic(T)`, saturating (`+|`, `-|`, `*|`) and checked (`+?`, `-?`, `*?`) integer operators, `#secure` secret wiping, `#simd` vectors, and first-class typed inline `asm(...)` procedures.
- **Direct native x86-64 compiler (no LLVM, no external linker)**: compiles to Linux ELF64 (static, dynamic, and `ET_REL` `.o`), Windows PE32+ (`.exe`), UEFI applications (`.efi`), and Modus `.module` images directly from Formula's standard library.
- **Strict determinism**: byte-identical outputs across `clang`, `chibicc`, and 1 to 16 shuffled worker threads.
- **Self-hosting**: [`selfhost/`](selfhost/) compiles itself in pure Formula to byte-for-byte fixed points in both debug (`stage2 == stage3`) and `--release` (`stage3_release == stage4_release`), and emits Linux ELF64, Windows PE32+, and Modus v9 `.module` binaries.

## Measured Performance

| Benchmark | Result | Notes |
|---|---:|---|
| 1,000,000-line corpus (`16T` debug) | **7.02M LOC/s** | 142.5 ms (`lex` to `generate`, 5.08M tokens) |
| 1,000,000-line corpus (`16T` `--release`) | **6.69M LOC/s** | 149.4 ms with full SSA release optimizer |
| 1,000,000-line corpus (`1T` debug / `--release`) | **2.84M / 2.42M LOC/s** | 351.8 ms / 412.9 ms single-threaded |
| 15 four-language release benchmarks | **0.92x–1.17x** of `clang -O2` | [Full benchmark data](https://formula.modus.systems/notes/benchmarks/) |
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
formula --version                         # print compiler version
formula check path/to/file.fm             # parse and typecheck
formula test tests                        # run all // run: and @(test) checks
formula run examples/hello/hello.fm       # compile and execute
formula build examples/hello/build.fm     # run a Formula build program
formula --release build app/build.fm      # enable the SSA release optimizer
formula --no-simd build kernel/build.fm   # forbid implicit XMM/SIMD instructions
formula docs library/http                 # emit JSON API documentation
```

## Standard Library (47 Modules)

The standard library is split into three strict layers with zero hidden global state:

- **Layer 1 — Freestanding Core (37 modules, zero OS imports — runs in `#run`, Linux, Windows, UEFI, and Modus)**:
  `memory`, `strings`, `bytes`, `utf8`, `format`, `io`, `collections`, `sort`, `handles`, `hash`, `math`, `geometry`, `color`, `canvas`, `simd`, `random`, `temporal`, `encoding`, `json`, `command_line`, `glob`, `log`, `testing`, `sync`, `output`, `path`, `crypto` (SHA-256, SHA-512, HMAC, HKDF, BLAKE3, ChaCha20-Poly1305, AES-128-GCM, X25519, Ed25519), `compress` (LZ4, XXHash32, Deflate/Inflate, Zlib, Gzip, CRC-32, Adler-32), `image` (PNG, QOI, PPM, BMP), `audio` (WAV PCM/float, waveforms, DSP, resampling), `font` (TrueType/OpenType SFNT parser and anti-aliased rasterizer), `tar`, `zip`, `net` (IPv4/IPv6, CIDR, URL, DNS), `http` (full IANA HTTP/1.1, chunked, SSE, ETag, Range), `websocket` (RFC 6455), and `tls` (RFC 8446 TLS 1.3 + DER/X.509).
- **Layer 2 — Binary Output Formats (4 modules, freestanding)**:
  `elf` (static ELF64, dynamic ELF64, relocatable `ET_REL` `.o`), `elf_wrapper`, `pe` (Windows PE32+ and UEFI `.efi`), and `module_image` (Modus `.module`).
- **Layer 3 — Platform & Host Services (6 modules)**:
  `os`, `threads`, `socket` (Linux syscalls and Windows `ws2_32.dll`), `linux`, `windows`, and `modus`.

Large platform or third-party C libraries stay out of `library/` as clean `vendor/` bindings using `proc "c"` and zero-linker dynamic ELF/PE output (see [`vendor/raylib/`](vendor/raylib/) and [`examples/raylib/`](examples/raylib/)).

## Building from Source

Formula bootstraps directly from its C11 seed (`src/formula.c`) and builds its own pure-Formula project tool (`tools/formula_fm/`) with zero Odin dependency.

### Linux (Nix)

```sh
nix develop
mkdir -p build/clang
clang -std=c11 -ffreestanding -fno-builtin -nostdinc -fno-stack-protector \
  -fno-pic -fno-pie -Wall -Wextra -Werror -O2 -Isrc -c -o build/clang/formula.o src/formula.c
as -o build/clang/system_linux.o src/system_linux.s
ld -static -nostdlib -e _start -o build/clang/formula build/clang/formula.o build/clang/system_linux.o
./build/clang/formula --out build build tools/formula_fm/build.fm
./build/formula_fm test
```

### Windows (MSVC Developer Shell + Clang)

```powershell
New-Item -ItemType Directory -Force -Path build\clang\obj | Out-Null
rc /nologo /fo build\clang\obj\formula.res src\formula.rc
clang -std=c11 -fno-builtin -Wall -Wextra -Werror -Isrc -O2 src\formula.c build\clang\obj\formula.res -o build\clang\formula.exe "-Wl,/STACK:16777216" -lkernel32 -lsynchronization
.\build\clang\formula.exe --define TARGET_OS=Windows --out build build tools\formula_fm\build.fm
.\build\formula_fm.exe test
```

## Examples

- [`examples/hello/`](examples/hello/) — Minimal ELF64 executable
- [`examples/http_server/`](examples/http_server/) — Live HTTP/1.1, WebSocket, and UDP loopback server
- [`examples/image_gen/`](examples/image_gen/) — Procedural PNG, QOI, BMP, and PPM generation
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
