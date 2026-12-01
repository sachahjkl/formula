# formula

A compiler that turns low-level, data-oriented source into fast machine code, at a target of one million lines per second, with compile-time code that drives its own build.

## State

Design only. No compiler code exists yet. The design is in [src/md/README.md](src/md/README.md), and the planned work is in [ROADMAP.md](ROADMAP.md).

## The technical facts

- The compiler is written in C that [chibicc](https://github.com/rui314/chibicc) compiles, so it can be a stage of the native bootstrap of the modus operating system.
- It targets x86-64 only. Its output is a module of modus; on Linux, an ELF wrapper runs the same module.
- Its first users are the sources of modus, which a translator converts from their Odin subset.

## Development

`nix develop` gives the development shell and installs the pre-commit hooks. `nix flake check` runs every check.
