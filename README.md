<p align="center"><img src="docs/wordmark.svg" width="400" alt="formula"></p>

A low-level, data-oriented programming language.

```
module hello

square :: proc(a: int) -> int { return a * a }

main :: proc() -> int { return square(4) + 26 }
```

```
$ formula run hello.fm
42
```

- Records, slices, unions, bit sets, polymorphism with `where`.
- A context that each call sees, changed with `push_context`.
- Code that runs at compile time with `#run`.
- The same output, byte for byte, for the same input.

## Download

Portable x86-64 archives bundle the compiler binary, the complete `library/` standard library, and `examples/` with zero external dependencies:

- **Linux x86-64**: [formula-linux-x64.tar.gz](https://github.com/sachahjkl/formula/releases/latest/download/formula-linux-x64.tar.gz)
- **Windows x86-64**: [formula-windows-x64.zip](https://github.com/sachahjkl/formula/releases/latest/download/formula-windows-x64.zip)
- **Nix**: `nix run github:sachahjkl/formula -- --version`
- **All releases & checksums**: [GitHub Releases](https://github.com/sachahjkl/formula/releases)

## Build

```
nix develop
odin run tools/formula -- build
odin run tools/formula -- test
```

## Documentation

- [Website & Reference](https://formula.modus.systems/)
- [Guide](docs/README.md)
- [Design](src/md/README.md)
- [Roadmap](ROADMAP.md)

## Credits

- [Odin](https://odin-lang.org), by Ginger Bill: the base of the language.
- Jai, by Jonathan Blow: the context, `#run` and the build program.
- [chibicc](https://github.com/rui314/chibicc), by Rui Ueyama: the C compiler of the bootstrap.
- [The RAD Debugger](https://github.com/EpicGamesExt/raddebugger): the arenas and scratch arenas.
- Braun et al., [Simple and Efficient Construction of SSA Form](https://doi.org/10.1007/978-3-642-37051-9_6): the IR.
- [Latin Modern](https://www.gust.org.pl/projects/e-foundry/latin-modern), by GUST: the typeface of the logo.
