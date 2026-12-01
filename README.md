<p align="center"><img src="docs/logo.svg" width="128" alt="formula"></p>

# formula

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

## Build

```
nix develop
odin run tools/formula -- build
odin run tools/formula -- test
```

## Documentation

- [Guide](docs/README.md)
- [Design](src/md/README.md)
- [Roadmap](ROADMAP.md)
