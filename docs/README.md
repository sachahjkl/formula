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
| `formula find <words...>` | Searches signatures, names and comments in the project and the standard library. |
| `formula migrate <paths...> [--check\|--apply]` | Previews, checks or applies syntax changes across files or directories. |
| `formula fmt <paths...> [--check\|-w]` | Checks formatting or writes formatted source files. |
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
- `--target linux|windows|modus|freestanding-wasm64p32`: selects the target. `linux-arm64` stops after register allocation verification.
- `--os-minimum <version>`: the oldest system that the program supports (`target.OS_MINIMUM`): Windows `10.0.<build>`, 10.0.17763 by default, or Linux `<major>.<minor>`, 4.18 by default.
- `--collection name=folder`: binds `#import "name:path"`.
- `--define NAME=value` (or `-D NAME=value`): defines a `#config(NAME, default)` constant.
- `-o <path>` (or `--out <path>`): sets the output file or build output directory.

## Migrate existing source

Preview changes with `formula migrate src tests`. To limit the preview, repeat `--rule` with `arrays`, `fields` or `variants`.

| Previous syntax | Current syntax |
|---|---|
| `[?]int{1, 2}` | `int.[1, 2]` |
| `#fields(T)` | `type_info(T).fields` |
| `#variants(T)` | `type_info(T).variants` |
| `compiler.type_field_count(T)` | `len(type_info(T).fields)` |
| `compiler.type_field_name(T, i)` | `type_info(T).fields[i].name` |
| `compiler.type_field_note(T, i, Label)` | `field_note(type_info(T).fields[i], Label)` |

The `fields` rule recognizes direct calls through an import of `base:compiler`, including an explicit alias.
It handles the field count, name, location, type, type name, note count and typed note.
Check that each index is in range. If a loop visits every field, iterate over `type_info(T).fields` directly.
For a presence test, bind `_, present := field_note(field, Label)` during compilation.
If you used the import only for field queries, remove it after migration.

Run `formula migrate --apply src tests`. Review the diff and resolve diagnostics. Check generator inputs, embedded source strings and examples separately.
Run `formula migrate --check src tests` to detect remaining edits without writing files. Then check the application and run its tests.

Replace manual registry lookups and `reflect.Type_Info` with `type_info(id)`. For changes to record values, use `reflect.migrate` instead.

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

values := int.[1, 2, 3, 4]
part   := values[1:3]
names  := [Color]string{.Red = "red", .Green = "green", .Blue = "blue"}
```

Named `struct` declarations are nominal. Unnamed `struct { ... }` types share structural identity when their field names, types, order, and layout flags match.

### Arrays, columns and updates

`T.[...]` infers the length from the highest index. In `int.[1, 3 = 7, 9]`, indices one and two hold zero.
With a known destination, omit the element type. A fixed destination requires the exact length.
Computed arrays need constant range bounds. The body can use runtime data.

```formula
#module motion

Row :: struct { position, velocity: int }

main :: proc() -> int {
	rows: [2]Row = [.{velocity = 2}, .{velocity = 3}]
	for rows[:].position, rows[:].velocity {
		it.0 += it.1 * (it_index + 1)
	}
	values := int.[for index in 0..<2 yield rows[index].position]
	first, ..tail := values
	tail[:] = tail[:] * first + values[1:]
	assert(tail[0] == 18 && values[1] == 6)
	match := find &row in rows where row.position == 6
	assert(match != nil)
	next match.position = match.velocity
	next match.velocity = match.position
	commit
	assert(rows[1].position == 3 && rows[1].velocity == 6)
	return 0
}
```

- `for rows` evaluates the collection once. `it` and `it_index` belong to the innermost implicit loop. A Boolean condition runs on each iteration.
- A zip stops at the shortest input. A column view keeps the row stride and aliases the original fields.
- Decomposition copies a fixed tail. A slice borrows storage. Bulk assignment requires equal lengths and permits exact aliases. Partial overlap traps before any write.
- `find &row` borrows the first match or returns `nil`. Keep its storage alive. For copies or aggregates, use `std:slice` (`first`, `last`, `count`, `argmin`, `argmax`).
- `next` assignments read one old state. Destinations must be disjoint. For shifted reads, use `commit using scratch[:]` with one element per row per slice destination.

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

### Reflection and specialization

Use the same `type_info(T)` query at runtime and in `#run`. Check for `nil` before inspecting an unknown `typeid`.
Read `id` for identity, `size` and `align` for target layout, and `element` and `count` for arrays.
Read `.variants` for enum names and values or union payload types. A compile-time query alone adds no runtime table.

```formula
#module scores

Player :: struct { name: string, score: int }

update :: proc() -> int {
	player := Player{"Jo", 40}
	#for field in type_info(Player).fields {
		#if field.type == int do player.(field) += 2
	}
	return player.score
}

#assert(!compiles(update(1)))
#assert(#run update() == 42)

main :: proc() -> int {
	assert(type_info(Player).fields[1].name == "score")
	assert(update() == 42)
	return 0
}
```

Use `for` to inspect descriptors. Use `#for` to specialize a body for each element of a constant array or slice.
For a subset, return `[]Field_Info` from a filter and use `#for field in #run saved_fields(Player)`.
The loop index follows the filtered order. `field.index` identifies the original declaration.

`#if` discards incompatible branches before checking them. `compiles(expr)` probes an expression without running it.
To generate a whole block, return `Code` from `#code { ... }` and use `#insert derive_decoder(T)` in the caller.
For a closed union, use an exhaustive switch expression. Include `case nil` when the type permits it.
See the [decoder example](../tests/generated_decoder.fm).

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

In `#run`, iterate over `type_info(T).fields` for struct fields or procedure parameters. Use `value, found := field_note(field, Note_Type)` to read a typed note. Pass `field.location` to `compiler.error` to report an error at the declaration. Runtime descriptors keep note type IDs in `field.notes` and omit source locations and note values.

Use `compiler.type_note` and `compiler.enum_variant_note` for types and enum variants. Use `compiler.type_source_span` to locate a type declaration.
For string tags, use `reflect.struct_tag_lookup(field.struct_tag, key)` from `std:reflect`.

### Ownership and work limits

- For [scoped cleanup](../tests/with_owner.fm), use `with handle := open(path) or_return { ... }`. A successful acquisition runs the unique owner's `@(release)` procedure on every exit. Keep borrowed views inside the block.
- For [state transitions](../tests/protocol_states.fm), mark a direct procedure `@(consume)`. Pass the unique local by value. Use the first result as the new state, even on failure. Do not consume an owner reserved for cleanup.
- For related tasks, call `threads.task_group_run` on a worker. Long tasks must check `threads.task_cancelled`. Failure requests cancellation. The group joins started threads and keeps statuses in submission order.
- Use `#no_alloc` after a signature to reject allocating calls and unproven callbacks. On amd64, `@(stack_bytes = 256, no_alloc, nonblocking)` also limits the longest live call chain. Build to check final stack frames.
- Add `#explain` after a signature to inspect bounds checks, copies, vector widths and tails. In an optimized build, `#assert_vectorized(amd64)` requires a transformed loop on amd64.

### Choose a library operation

| Need | Operation and boundary |
|---|---|
| Repeated lookups | Supply slots to `collections.index_by` for integer or string keys. Check both row positions on a duplicate. |
| Compare snapshots | `collections.diff_sorted` streams added, removed and changed rows. Keys must increase strictly. Keep both slices alive. |
| Reuse derived values | `collections.memo_refresh` checks a caller-owned dependency graph. Equal results stop invalidation. Check for cycles and inspect the first changed dependency. |
| Physical units | With `std:math`, write `12 * math.metre / math.second`. Addition and subtraction require equal dimensions. `.value` holds the `f64` magnitude. |
| Binary records | Use `wire.measure`, `wire.write` and `wire.read` from `std:encoding/wire`. Set `wire.Magic` and `wire.Order` on unsigned fields. On a bounded array, `wire.Count` names an earlier count. Check errors before using results. |
| Alternative formats | `io.cursor_choice` restores the cursor on soft failure. Call `io.cursor_cut` after a decisive prefix. The cursor keeps the furthest error. |
| Record conversion | `reflect.migrate(old, defaults)` keeps defaults for new fields. Mark destination fields with `reflect.Rename` or `reflect.Convert`. Mark discarded source fields with `reflect.Drop`. |
| Reproduce external events | Record clock, input and external results with `std:trace`. Keep borrowed payloads immutable. Replay checks source order. Call `trace.finish` to detect unread events. |
| Generated tests | `testing.expect_property(t, &example, predicate)` generates integer and Boolean fields up to 64 bits. Set a seed and case count. The domain predicate also applies during reduction. |

See the [wire round trip and property test](../tests/everyday_composition.fm) and [runnable examples](../site/SKILL.md).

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
