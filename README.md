<p align="center"><img src="docs/logo.svg" width="128" alt="formula"></p>

# formula

A compiler that turns low-level, data-oriented source into fast machine code, at a target of one million lines per second, with compile-time code that drives its own build.

```
module hello

square :: proc(a: int) -> int { return a * a }

main :: proc() -> int { return square(4) + 26 }
```

```
$ formula run hello.fm
42
```

## What it has

- **The language**: close to base Odin. Records, arrays, slices, strings, enumerations, unions, bit sets, procedure values, polymorphism with `where`, `f32` and `f64`, `defer`, `or_return` and the other `or_` forms.
- **The context**: the Jai form. `#add_context` adds a field, `push_context` changes it for a block. Only the procedures that read it pay for it.
- **Source modules**: a folder of `.fm` files is one source module. `import "path"` and `import "collection:path"` bring in its declarations.
- **Determinism**: the output is a function of the inputs, byte for byte. The compiler built by clang and the compiler built by chibicc give the same bytes.

## State

The compiler compiles and runs its test programs in memory on x86-64 Linux. Compile-time code (`#run`, `#insert`, the build program) and the module outputs come next: see [ROADMAP.md](ROADMAP.md) and [CHANGELOG.md](CHANGELOG.md).

Measured on one thread, in the debug mode, on a corpus of 1,000,000 lines: about 730,000 lines per second from the lexer to the machine code ([src/md/infrastructure/speed_budget.md](src/md/infrastructure/speed_budget.md)).

## Documentation

- [docs/README.md](docs/README.md): build the compiler, write a first program, and a tour of the language.
- [src/md/README.md](src/md/README.md): the design and its decisions.

## The technical facts

- The compiler is written in C that [chibicc](https://github.com/rui314/chibicc) compiles, so it can be a stage of the native bootstrap of the modus operating system.
- It targets x86-64 only. Its output is a module of modus; on Linux, an ELF wrapper runs the same module.
- Its first users are the sources of modus, which a translator converts from their Odin subset.

## Development

`nix develop` gives the development shell and installs the pre-commit hooks. `nix flake check` runs every check. The project tool runs from the root:

- `odin run tools/formula -- build` builds the compiler with clang and with chibicc.
- `odin run tools/formula -- test` runs the tests of both, and checks that they give the same bytes.
- `odin run tools/formula -- measure` measures each phase on a corpus of 1,000,000 lines.
