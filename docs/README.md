# formula: the guide

This guide gives the steps to build the compiler, run a first program, and read the main forms of the language. The design and its reasons are in [../src/md/README.md](../src/md/README.md).

## Build the compiler

1. Enter the development shell: `nix develop`.
2. Bootstrap the C11 seed (`bootstrap/`) and pure-Formula project tool (`build/formula_fm`), then build the pure-Formula compiler (`src/`):
   ```sh
   mkdir -p build/clang
   clang -std=c11 -ffreestanding -fno-builtin -nostdinc -fno-stack-protector -fno-pic -fno-pie -Wall -Wextra -Werror -O2 -Ibootstrap -c -o build/clang/formula.o bootstrap/formula.c
   as -o build/clang/system_linux.o bootstrap/system_linux.s
   ld -static -nostdlib -e _start -o build/clang/formula build/clang/formula.o build/clang/system_linux.o
   ./build/clang/formula --out build build tools/formula_fm/build.fm
   ```
3. Build and verify the full self-hosting chain (`stage0 -> stage1 -> stage2 == stage3` and `stage3_release == stage4_release`): `./build/formula_fm selfhost_test`.
4. Run the full verification suite: `./build/formula_fm test`.

## Run a first program

Write `hello.fm`:

```
module hello

main :: proc() -> int { return 42 }
```

Then run it: `build/clang/formula run hello.fm`. The compiler compiles the file, runs `main` in memory, and writes its result.

## The commands

| Command | What it does |
|---|---|
| `formula run <file> [procedure] [integers]` | Compiles, then calls the procedure (`main` by default) with up to 6 integer arguments, and writes its result |
| `formula code <file>` | Writes the machine code of each procedure in hexadecimal |
| `formula ir <file> [procedure]` | Writes the SSA IR of each procedure |
| `formula measure <file>` | Writes the time of each phase |
| `formula test <folder>` | Runs the test files of the folder |

The option `--collection name=folder`, before the command, gives a collection for `import "name:path"`.

## A tour of the language

### Procedures and values

```
add :: proc(a, b: int) -> int { return a + b }

divide :: proc(a, b: int) -> (quotient: int, ok: bool) {
	if b == 0 do return 0, false
	return a / b, true
}
```

`::` declares a constant: a procedure, a type or a value. `:=` declares a variable with the type of its value. `x: T` declares a variable of the type `T`, set to zero.

### Types

```
Vector :: struct { x, y: f32 }
Color :: enum { Red, Green, Blue }
Colors :: bit_set[Color]
Shape :: union { Circle, Square }

values := [4]int{1, 2, 3, 4}
part := values[1:3]          // a slice
names := [Color]string{.Red = "red", .Green = "green", .Blue = "blue"}
```

### Control flow

```
for i in 0..<10 { ... }
for value, index in part { ... }
switch color {
case .Red: ...
case: ...
}
defer close(file)            // runs at the end of the scope
value := parse(text) or_return
```

### Polymorphism

```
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

Each set of type arguments makes one instance. The compiler deduces `$T` from the arguments.

`$T/interface S` checks at compile time that `T` is a `struct` providing every field declared in `S` with a matching type, in any order, directly or through `using`. `S` can be a named `struct`, an unnamed `struct`, or a polymorphic `struct` template whose parameters are deduced from `T`. `interface` is a contextual keyword after `/` on `$T` or `typeid`, so it stays a valid identifier everywhere else.

Unnamed `struct { ... }` types have structural identity: two unnamed records with the same field names, field types, order, and record flags (`#packed`, `#align(N)`, `#raw_union`, `using`) are the same type. Named declarations (`A :: struct { ... }`, `B :: struct { ... }`) remain nominal and distinct.

### The context

```
#add_context depth: int = 7

inner :: proc() -> int { return context.depth }

outer :: proc() -> int {
	push_context(depth = 5) {
		return inner() // 5
	}
	return 0
}
```

`context` is read-only. A change is a `push_context` and holds for its block. A procedure of the form `"c"` or `"contextless"` has no context at its entry.

### Source modules

```
module game

import "geometry"              // a folder next to this source module
import s "shapes:square"       // a collection, with a name of its own
import "base:intrinsics"

area :: proc(v: geometry.Vector) -> f32 { return v.x * v.y }
```

All the `.fm` files of a folder are one source module, and each starts with the same `module` name.

## Tests of the compiler

A test is a `.fm` file in `tests/`. Comments at the start of a line say what to expect:

```
// run: add(1, 2) == 3
// code: add: 48 8d 04 37 c3
// error: 4:12: this name is not declared
```

A file with an `error` line must not compile. A file with no `error` line must compile.
