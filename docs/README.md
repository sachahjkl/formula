# Formula Guide

This guide explains how to build the self-hosted Formula compiler, run a first program, and use the core language features. Design decisions and refused alternatives live in [../src/md/README.md](../src/md/README.md).

## Build and run

1. Build the compiler with Nix: `nix build .#default`.
2. Check the compiler version: `./result/bin/formula --version`.
3. Run the compiler test suite: `./result/bin/formula test tests`.

Write `hello.fm`:

```formula
#module hello

main :: proc() -> int {
	return 42
}
```

Compile and run it with `formula run hello.fm`. To typecheck without emitting output, run `formula check hello.fm`. If you bootstrap from a cold start without an existing Formula binary, follow the zero-C bootstrap steps in [../bootstrap/README.md](../bootstrap/README.md).

## Commands

| Command | Action |
|---|---|
| `formula check <root>` | Parses and typechecks a source file or module directory without emitting output. |
| `formula run <file> [proc] [args...]` | Compiles and runs `proc` (`main` by default). |
| `formula build <root> [-o <path>]` | Compiles an executable or Modus `.module`, or runs a `build.fm` build program with top-level `#run`. |
| `formula test <file\|dir>` | Runs one `.fm` test file or every `.fm` test file in a directory. |
| `formula docs <target> [--private]` | Emits JSON API documentation for a module directory or `base:` package. |
| `formula tokens <file>` | Emits lexer token spans and syntax classes as JSON. |
| `formula ir <file> [proc]` | Prints SSA IR per procedure. |
| `formula measure [--trace <file.json>] <file>` | Prints compile time for each compiler phase. `--trace` also writes a Chrome trace, which Perfetto opens: the phases, and the code generation of each procedure on its worker thread. |
| `formula completion <shell>` | Prints the completion script of bash, zsh, fish or PowerShell. |
| `formula --version` | Prints the compiler version. |

Key flags (the flags of a command come after its name; `formula <command> --help` lists them):

- `-O` (or `--release`): enables release optimization passes.
- `--no-simd`: disables implicit SIMD and XMM instructions.
- `--target linux|windows|modus|wasm64p32`: selects the target OS.
- `--os-minimum <version>`: the oldest system that the program supports (`target.OS_MINIMUM`): Windows `10.0.<build>`, 10.0.17763 by default, or Linux `<major>.<minor>`, 4.18 by default.
- `--collection name=folder`: binds `#import "name:path"`.
- `--define NAME=value` (or `-D NAME=value`): defines a `#config(NAME, default)` constant.
- `-o <path>` (or `--out <path>`): sets the output file or build output directory.

## Language tour

### Procedures and values

```formula
add :: proc(a, b: int) -> int {
	return a + b
}

divide :: proc(a, b: int) -> (quotient: int, ok: bool) {
	if b == 0 do return 0, false
	return a / b, true
}
```

`::` declares a constant, procedure, or type. `:=` declares a variable with inferred type. `x: T` declares a zero-initialized variable of type `T`.

### Types

```formula
Vector :: struct { x, y: f32 }
Color  :: enum { Red, Green, Blue }
Colors :: bit_set[Color]
Shape  :: union { Circle, Square }

values := [4]int{1, 2, 3, 4}
part   := values[1:3]
names  := [Color]string{.Red = "red", .Green = "green", .Blue = "blue"}
```

Named `struct` declarations are nominal. Unnamed `struct { ... }` types share structural identity when their field names, types, order, and layout flags match.

### Control flow

```formula
for i in 0..<10 { ... }
for value, index in part { ... }
switch color {
case .Red: ...
case: ...
}
defer close(file)
value := parse(text) or_return
```

### Polymorphism

```formula
sum :: proc(values: []$T) -> T {
	total: T
	for v in values do total += v
	return total
}

Pair :: struct($T: typeid) { first, second: T }
small :: proc(a: $T) -> T where size_of(T) <= 4 { return a }

Has_XY :: struct { x, y: f32 }
Slice_Like :: struct($E: typeid) { data: [^]E, len: int }

norm2 :: proc(p: $T/interface Has_XY) -> f32 { return p.x * p.x + p.y * p.y }
first :: proc(s: $T/interface Slice_Like($E)) -> E { return s.data[0] }
```

Each distinct set of type arguments produces one monomorphic instance. `$T/interface S` checks at compile time that `T` is a `struct` providing every field in `S`, directly or through `using`.

### The implicit context

```formula
#add_context depth: int = 7

inner :: proc() -> int { return context.depth }

outer :: proc() -> int {
	push_context(depth = 5) {
		return inner() // 5
	}
	return 0
}
```

`context` is read-only inside procedures. Change it for a block with `push_context`. Procedures marked `"c"` or `"contextless"` receive no context.

### Typed compile-time notes (`@(...)`)

Attach any compile-time constant value to declarations, struct fields, enum variants, or procedure parameters with `@(...)`, and inspect them at compile time through `base:compiler`:

```formula
#import "base:compiler"

Json_Field :: struct { name: string, omit_empty: bool }
Json_Skip  :: struct {}

Editor_Prefs :: struct {
	@(Json_Field{name = "font_size", omit_empty = true})
	font_size: f32,

	@(Json_Skip)
	dirty_generation: u64,
}
```

Query notes at compile time with `compiler.type_note`, `compiler.type_field_note`, `compiler.type_field_has_note`, `compiler.enum_variant_note`, `compiler.type_source_span`, and `#insert #run`. Unread notes emit zero bytes into `.rodata`.

### Compile-time `Scope` and `#expand` macros

Mark a procedure `#expand` to expand it inline at each call site with hygienic locals. Accept a compile-time `Scope` parameter defaulted to `#scope_caller` to read or update caller bindings explicitly:

```formula
alpha :: proc(c1 := #scope_caller) #expand {
	value := 19
	beta(c1)
}

beta :: proc(c1: Scope, c2 := #scope_caller) #expand {
	c1.result = c1.value + c2.value
}
```

`c.name` searches upward through enclosing scopes. `c.#local.name` checks only scope `c` itself. `defer` inside `#expand` attaches to the caller's enclosing block.

### Data-driven calling conventions (`std:sys/abi`)

Specify calling conventions as compile-time `abi.Descriptor` constants with `proc #abi(Descriptor)`. Predefined descriptors include `abi.Win64`, `abi.SysV`, `abi.C`, `abi.Formula`, `abi.Contextless`, `abi.Preserve_All`, `abi.Interrupt`, `abi.Syscall`, and `abi.Naked`. Procedure types compare descriptors structurally, so `proc "win64" (u64) -> u64` and `proc #abi(abi.Win64) (u64) -> u64` are identical types.

### C FFI and object emission

Declare external C procedures with `lib :: #foreign "..."`, `#foreign lib { ... }`, and `proc "c"`. Use `#c_vararg args: ..any` or `...` for C variadic parameters. Build programs emit executables and relocatable objects directly with `elf.write`, `elf.write_dynamic`, `elf.write_object`, `pe.write`, `pe.write_windows`, and `pe.write_object` (Windows COFF `.obj`).

### Source modules

```formula
#module game

#import "geometry"
s :: #import "shapes:square"
#import "base:intrinsics"

area :: proc(v: geometry.Vector) -> f32 { return v.x * v.y }
```

All `.fm` files in one directory form one source module and start with the same `#module` header.

## Compiler tests

A compiler test is a `.fm` file in `tests/`. Its `@(test)` procedures check values with `std:testing`, and annotations state the errors that its check must give, on their lines:

```formula
#import "std:testing"

add :: proc(a, b: int) -> int { return a + b }

@(test)
test_add :: proc(t: ^testing.T) {
	testing.expect_value(t, add(1, 2), 3)
}
```

```formula
f :: proc() -> int {
	return nope // expected-error: `nope` is not declared
}
```

A file with annotations must fail to compile with exactly those errors. `src/md/infrastructure/tests_as_code.md` describes the forms.
