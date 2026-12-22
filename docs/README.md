# Formula Guide

This guide explains how to build the self-hosted Formula compiler, run a first program, and use the core language features. Design decisions and refused alternatives live in [../src/md/README.md](../src/md/README.md).

## Build and run

1. Build the compiler with Nix: `nix build .#default`.
2. Check the compiler version: `./result/bin/formula --version`.
3. Add `./result/bin` to your `PATH` for the commands below.

Write `hello.fm`:

```formula
#module hello

main :: proc() -> int {
	return 42
}
```

Run `formula check hello.fm`. Then run `formula run hello.fm`. The program exits with status 42.
Save each standalone example in a separate file. For a build without an existing compiler, follow the [bootstrap instructions](../bootstrap/README.md).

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
| `formula measure [--trace <file.json>] <file>` | Times each compiler phase. Open the optional Chrome trace in Perfetto to inspect code generation by procedure and worker. |
| `formula completion <shell>` | Prints the completion script of bash, zsh, fish or PowerShell. |
| `formula --version` | Prints the compiler version. |

Put flags after the command name. Run `formula <command> --help` for the full list.

- `-O` (or `--release`): enables release optimization passes.
- `--no-simd`: disables implicit SIMD and XMM instructions.
- `--target linux|windows|modus|freestanding-wasm64p32`: selects the target. `linux-arm64` stops after register allocation verification.
- `--os-minimum <version>`: the oldest system that the program supports (`target.OS_MINIMUM`): Windows `10.0.<build>`, 10.0.17763 by default, or Linux `<major>.<minor>`, 4.18 by default.
- `--collection name=folder`: binds `#import "name:path"`.
- `--define NAME=value` (or `-D NAME=value`): defines a `#config(NAME, default)` constant.
- `-o <path>` (or `--out <path>`): sets the output file or build output directory.

## Inspect SSA costs

Run `formula ir tests/arithmetic.fm divide --release --cost` to replace the dump with a report before register allocation.
Omit the procedure to inspect all procedures. Add `--root-only` to restrict the report to the root module.

- `work` counts static computation, memory, call and check operations in each reachable block. It excludes inputs, storage declarations, lifetime markers and control transfers.
- `depth` counts operations on the longest explicit operand path inside the block. The path starts at the consumer. Parameters and phi results are inputs.
- `peak` gives separate maxima of live integer and floating-point/vector values at instruction boundaries. The exit set includes phi inputs on outgoing edges.
- A recurrence links a back-edge input to its own header phi through explicit operands. A missing link does not prove independence.

The report compares the integer peak of the entire block for two orders of independent adjacent operations.
Only the boundary between the operations changes. If another boundary reaches the same peak, the report keeps the original order.
If no pair qualifies or analysis reaches a limit, the report gives the reason.
The comparison never changes the program. These counts do not predict execution time or spills.

## Format source files

Preview with `formula fmt src`. Write the result with `formula fmt -w src`.
Run `formula fmt --check .` in CI. Use `formula --threads 4 fmt --check .` to limit parallel work.

Put `// fmt:skip` on its own line to preserve the next line.
For a region, put `// fmt:off` before it and `// fmt:on` after it.
Use a separate line for each directive. An unmatched directive stops the formatter from writing that file.

Set the style per file in `.editorconfig`. For example:

```ini
root = true

[*.fm]
indent_style = space
indent_size = 2
end_of_line = lf

[tests/**.fm]
formula_diagnostic.A0001.severity = none
formula_diagnostic.A1001.severity = warning
```

The formatter reads `indent_style` (tab or space), `indent_size` (a positive number or tab),
`tab_width`, `end_of_line` (lf or crlf), `trim_trailing_whitespace` and `insert_final_newline`.
Defaults are tabs, four columns, LF, trimmed line ends and a final newline.
Protected lines and multiline literals keep their original bytes.
A nearer file or later matching section overrides individual properties. Use `unset` to restore a default.

## Look up compiler errors

A diagnostic starts with its severity and ID, for example `error[E6008]:` or `warning[A0001]:`.
The ID identifies the check even when its message or severity changes. With `-Werror`, the same warning becomes `error[A0001]:`.
Use the [error catalogue](https://formula.modus.systems/errors/#E6008) or the installed compiler:

```sh
formula check --list-errors
formula check --explain E6008
```

For example, `E6008` means the name is not declared. Check the spelling and the scope of the declaration.
For `E8001`, compare the reported type with the expected type.

JSON reports the ID in `rule_id`. LPF reports it in `code`.
EditorConfig and `-W` cannot disable mandatory errors.

## Configure analysis rules

Run `formula check --list-rules` to see the IDs, names and defaults.
In a matching `.editorconfig` section, set `formula_diagnostic.<ID>.severity`:

| Value | Compiler and editor behavior |
|---|---|
| `none` | Skip the rule. |
| `silent` | Offer a fix in the editor without CLI output. |
| `suggestion` | Show a suggestion. The command succeeds. |
| `warning` | Show a warning. A strict build can fail. |
| `error` | Fail the check or build. |
| `unset` | Remove the inherited value and restore the rule default. |

Syntax and type errors always fail. Use these switches after `build` or `check`:

```sh
formula build src -Wall -Wextra -Werror -Wno-error=A2006
formula check src -Wsimplify -Wno-A1001
formula check src -Werror=unused-import
formula check src -Weverything
```

`-Wall` enables the default warnings. `-Wextra` enables the quality checks.
`-Wsimplify` enables typed simplifications. `-Weverything` enables all rules, including project rules.
Use `-Wstyle` for suggestions. Preview the changes with `formula migrate --rule style src`.
Use `-W<ID>` to enable a rule and `-Wno-<ID>` to disable it. A unique name also works.
Groups override EditorConfig. Individual switches override groups. The last choice at the same level wins.

`-Werror` promotes warnings to errors before code generation. `-Werror=<ID>` enables and promotes one rule.
`-Wno-error=<ID>` exempts a rule without enabling it. `--warnings error` changes only the exit status.

| ID | Rule | Default |
|---|---|---|
| A0001 | Variable never read | warning |
| A0002 | Value overwritten before a read | warning |
| A0003 | Unused import | warning |
| A0004 | Unreachable statement | warning |
| A1001 | Use `.x` for `x = x` in a record | none |
| A1002 | Use `typeid_of(x)` for `typeid_of(type_of(x))` | none |
| A1003 | Infer an array literal from its elements or destination | none |
| A1004 | Borrow an array without a full slice | none |
| A1005 | Replace an array construction loop with `yield` | none |
| A1006 | Iterate over elements directly in `yield` | none |
| A1007 | Return a boolean condition directly | none |
| A1008 | Remove a comparison to `true` | none |
| A1009 | Negate instead of comparing to `false` | none |
| A1010 | Remove a double negation | none |
| A1011 | Remove a redundant type conversion | none |
| A1012 | Omit an explicit zero initializer | none |
| A1013 | Use a compound assignment | none |
| A1014 | Remove `else` after an unconditional return | none |
| A1015 | Remove a neutral boolean operand | none |
| A1016 | Omit a final success member of an `@(error)` enum | none |
| A2001 | Self-assignment | none |
| A2002 | Identical branches | none |
| A2003 | Repeated condition | none |
| A2004 | Constant condition | none |
| A2005 | Local declaration hides an outer binding | none |
| A2006 | Unused parameter | none |
| A2007 | Unused private procedure | none |
| A2008 | Copy of a slice onto itself | none |
| A2009 | Early exit that skips cleanup | none |
| A2010 | Public procedure name outside snake case | none |
| A2011 | Unused analyzer exception | none |
| A2012 | Use of arena storage after a reset | none |
| A3001 | `prefer-or-return` | none |
| A3002 | `prefer-or-else` | none |
| A3003 | `prefer-or-break` | none |
| A3004 | `prefer-or-continue` | none |
| A3005 | `prefer-if-expression` | none |
| A3006 | `prefer-direct-return` | none |
| A3007 | `prefer-min-max` | none |
| A3008 | `prefer-implicit-enum` | none |
| A3009 | `prefer-inferred-type` | none |
| A3010 | `prefer-do` | none |
| A3011 | `prefer-range-loop` | none |
| A3012 | `prefer-element-loop` | none |
| A3013 | `prefer-conditional-initializer` | none |
| A3014 | `prefer-block-initializer` | none |

`formula check` reports suggestions without editing files.
For tools, `formula --format json check src` includes `rule_id`, byte `offset`, `place.length` and, for fixes, `help[].replace`.

Preview selected fixes with `formula migrate --rule A1004 --rule A1005 src`.
Use `--rule simplify` for all built-in simplifications, regardless of severity.
Use `--enabled` instead for fixes enabled by EditorConfig, including silent fixes.
Add `--check` to fail on pending changes or `--apply` to write the checked changes.

### Add a project rule

From a Formula checkout, try [the example pack](../examples/analyzer/main.fm) on a file that contains `1000000`:

```sh
./build/formula check --analyzer examples/analyzer sample.fm
./build/formula migrate --analyzer examples/analyzer --list-actions sample.fm
./build/formula migrate --analyzer examples/analyzer --action TEAM0001:replace --fix-all sample.fm
```

The last command previews `1_000_000` for each occurrence. Add `--apply` to write the result.
For a different notation, use the offset from `--list-actions`. For example, if the number starts at byte 41, run:

```sh
./build/formula migrate --analyzer examples/analyzer --action TEAM0001:notation --offset 41 --argument base=hex sample.fm
```

To load packs for a project, add `analyzers` to the nearest `lexicon.lex`:

```lex
lexicon {
  analyzers = ["./tools/lint", "vendor/name/path"],
}
```

`build`, `check` and `migrate` resolve these paths relative to the manifest, even for one source file.
Vendor copies must match `pins.lex`. Each `--analyzer` adds a path relative to the working directory.
Formula loads each pack once, in order. Native packs run with your permissions.
To skip project packs and keep the built-in rules, use `--no-analyzers`.
For the default editor provider, only built-in rules run. LPF actions require capability negotiation and apply to one document.
The provider skips build programs, `#run`, `#modify` and `#load`. Generated declarations can be unavailable.

Export `rules :: proc() -> []checker.Rule` from the pack. Keep the returned storage alive for the command.
Formula builds a host driver and forwards the original target. No `build.fm` is required.
Give each rule an ID, a name and a `default_severity`. Set `kinds` and `check` for a rule that reports findings.
Use `formula_diagnostic.TEAM0001.severity = error` in `.editorconfig` to enforce the example rule.
IDs use ASCII letters followed by at least four digits, with no numeric limit.
Formula reserves the exact prefixes `E` for mandatory errors and `A` for built-in analyzers.
Choose a project prefix such as `TRAME`, `MODUS` or `FRO`. The driver rejects duplicate IDs regardless of case.

Add `checker.Action` entries to `rule.actions`. Use a unique action ID within the rule. Formula reserves `replace` for inline edits.
Use `.Quick_Fix` for a finding. Set `fix_all = true` only for repeatable fixes without parameters.
For a `.Refactor` that needs no finding, set its syntax `kinds`. Otherwise, it attaches to a finding.
Use `available` to filter occurrences. In `resolve`, return edits relative to the original document. Never write files from a callback.
Declare `Text`, `Identifier`, `Choice` or `Boolean` parameters with `std:devenv/actions`. Read validated arguments and defaults with `actions.value`.
Selections use UTF-8 byte offsets and lengths. Formula rejects conflicting edits and checks the resulting source before it writes a file.


Read `batch.nodes` as indices into `batch.ast.nodes`, `batch.types` and `batch.symbols`.
Treat the tables as read-only. Use `batch.scratch` for temporary data.
Call `checker.report(batch, start, length, message)` with a UTF-8 byte range.
Pass a fifth argument to replace the range. An empty replacement deletes it.
LPF clients read the edit with `wire.diagnostic_replacement(pool, record)`.
Check the document ID, revision and UTF-8 boundaries before applying it.
See the [data flow diagram](../src/md/features/analyzers.md#data-flow).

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

Once the module passes type checking, run `formula migrate --rule simplify src` separately.
The argument is a module folder or a single source file. Only loaded files under that root are eligible.
Use `--target windows` to check Windows branches on another host.
The rule skips generated files and leaves ambiguous cases for review.
It checks the proposed source in memory before writing it.

```sh
formula migrate --rule simplify --apply src
formula migrate --rule simplify --check src
```

Replace manual registry lookups and `reflect.Type_Info` with `type_info(id)`. For changes to record values, use `reflect.migrate` instead.

## Language tour

### Procedures and values

```formula
#module arithmetic
add :: proc(a, b: int) -> int {
	return a + b
}

divide :: proc(a, b: int) -> (quotient: int, ok: bool) {
	if b == 0 do return 0, false
	return a / b, true
}

main :: proc() {
	quotient, ok := divide(add(8, 4), 3)
	assert(ok && quotient == 4)
	_, valid := divide(8, 0)
	assert(!valid)
}
```

`::` declares a constant, procedure or type. `:=` infers the types of new variables from the results. Use `_` to discard a result. A declaration such as `total: int` starts at zero.

A module constant cannot read itself, directly or through other constants. This rule also applies to constants of procedure type. The compiler reports each constant in the cycle once, at its declaration.

An assignment with `=` or a compound operator cannot write to a type name. A mutable variable of type `typeid` can receive a new value.

A multiple assignment evaluates the right-hand values once, from left to right. It then evaluates and writes each target from left to right. Each value must be assignable to its target's type, including a `bit_field` member.

### Types

```formula
#module shapes
Vector :: struct { x, y: f32 }
Color  :: enum { Red, Green, Blue }
Colors :: bit_set[Color]
Circle :: struct { radius: f32 }
Square :: struct { side: f32 }
Shape  :: union { Circle, Square }

main :: proc() {
	x, y := f32(2), f32(5)
	point := Vector{.y, .x}
	assert(point.x == 2 && point.y == 5)
	assert(typeid_of(point) == typeid_of(Vector))

	values := [1, 2, 3, 4]
	part := values[1:3]
	names := [Color]string{.Red = "red", .Green = "green", .Blue = "blue"}
	assert(len(part) == 2 && part[0] == 2)
	assert(names[.Green] == "green")
}
```

`Vector{.y, .x}` means `Vector{y = y, x = x}`. Each field takes the local value with the same name. The order does not matter.
If a name also matches a positional enum member, write `x = x` for the field or `Axis.x` for the enum member.

Named `struct` declarations are nominal. Unnamed `struct { ... }` types share structural identity when their field names, types, order, and layout flags match.

### Arrays, columns and updates

Write `values := [1, 2, 3]` for a `[3]int`. Choose `u8.[1, 2, 3]` for bytes.
A fixed destination supplies the element type and requires the exact length.
Use an explicit element type for an empty array. In `[u8(1), 2]`, both elements are bytes. `[u8(1), 256]` fails because `256` does not fit.
In `int.[1, 3 = 7, 9]`, indices one and two hold zero.
A computed array takes its length from a fixed array or a constant range. The body can use runtime data.

```formula
#module motion

Row :: struct { position, velocity: int }

main :: proc() {
	rows := Row.[{velocity = 2}, {velocity = 3}]
	for rows[:].position, rows[:].velocity {
		it.0 += it.1 * (it_index + 1)
	}
	values := int.[for row in rows yield row.position]
	squares := int.[for row in rows yield {
		distance := row.position - 1
		distance * distance
	}]
	assert(squares[1] == 25)
	first, ..tail := values
	tail[:] = tail[:] * first + values[1:]
	assert(tail[0] == 18 && values[1] == 6)
	match := find &row in rows where row.position == 6
	assert(match != nil)
	next match.position = match.velocity
	next match.velocity = match.position
	commit
	assert(rows[1].position == 3 && rows[1].velocity == 6)
}
```

- `for rows` evaluates the collection once. `it` and `it_index` belong to the innermost implicit loop. A Boolean condition runs on each iteration.
- A zip stops at the shortest input. A column view keeps the row stride and aliases the original fields.
- Decomposition copies a fixed tail. A slice borrows storage. Bulk assignment requires equal lengths and permits exact aliases. Partial overlap traps before any write.
- `find &row` borrows the first match or returns `nil`. Keep its storage alive. For copies or aggregates, use `std:slice` (`first`, `last`, `count`, `argmin`, `argmax`).
- `next` assignments read one old state. Destinations must be disjoint. For shifted reads, use `commit using scratch` with one element per row per slice destination.

### Control flow

```formula
#module ranges
check :: proc(values: []int) {
	for value, index in values {
		switch index {
		case 0: assert(value == 1)
		case: assert(value > values[index - 1])
		}
	}
}

main :: proc() {
	values: [3]int
	defer check(values)
	for index in 0..<len(values) do values[index] = index + 1
}
```

`0..<len(values)` excludes the upper bound. In a collection loop, the value comes first and the index second. Each `switch` case ends without falling through. The empty `case:` handles all other indices.

`defer` runs the check when `main` exits, after the loop fills the array. Multiple deferred statements run in reverse order. If a call ends in a Boolean or error result, `or_return` propagates failure to the caller. For example, `value := parse(text) or_return` binds `value` only on success.

### Polymorphism

```formula
#module sums
sum :: proc(values: []$T) -> T {
	total: T
	for values do total += it
	return total
}

Pair       :: struct($T: typeid) { first, second: T }
small      :: proc(a: $T) -> T where size_of(T) <= 4 { return a }

Has_XY     :: struct { x, y: f32 }
Slice_Like :: struct($E: typeid) { data: [^]E, len: int }
norm2      :: proc(p: $T/interface Has_XY) -> f32 { return p.x * p.x + p.y * p.y }
first      :: proc(s: $T/interface Slice_Like($E)) -> E { return s.data[0] }

main :: proc() {
	values := i32.[1, 2, 3]
	assert(sum(values) == 6)
}
```

`sum(values)` infers `T` as `i32` from the array elements. A `[]T` parameter borrows the whole array without copying its elements. Writes through the slice change the array. Use `sum(values[1:])` to skip the first element. If an overload takes the exact array type, it wins. Use `sum(values[:])` to select the slice overload.
The implicit view requires a writable fixed array with the same element type. It does not extend the lifetime of the array.

The compiler generates one instance per distinct set of type arguments. `where` restricts the allowed types. `$T/interface S` requires a struct with every field of `S`, directly or through `using`.

### The implicit context

```formula
#module depths
#add_context depth: int = 7

inner :: proc() -> int { return context.depth }

main :: proc() {
	push_context(depth = 5) {
		assert(inner() == 5)
	}
	assert(inner() == 7)
}
```

`push_context` changes what `inner` reads during the block. The previous value applies again on exit. Procedures can read `context` but cannot assign to it. Procedures marked `"c"` or `"contextless"` receive no context.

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

#assert(!compiles(Player{}.rank))
#assert(#run update() == 42)

main :: proc() {
	assert(type_info(Player).fields[1].name == "score")
	assert(update() == 42)
}
```

Use `for` to inspect descriptors. Use `#for` to specialize a body for each element of a constant array or slice.
The checker needs a known length that fits in `u32`. The copies of the body and two extra nodes must fit in 2^31 syntax nodes.
If the copies need too much memory, use an ordinary `for` loop when all elements use the same code.

For a subset, return `[]Field_Info` from a filter and use `#for field in #run saved_fields(Player)`.
The loop index follows the filtered order. `field.index` identifies the original declaration.

`#if` discards incompatible branches before checking them. `compiles(expr)` probes an expression without running it.
To generate a whole block, return `Code` from `#code { ... }` and use `#insert derive_decoder(T)` in the caller.
For a closed union, use an exhaustive switch expression. Include `case nil` when the type permits it.
See the [decoder example](../tests/generated_decoder.fm).

### Typed compile-time notes (`@(...)`)

Use `@(...)` to attach a constant to a declaration, struct field, enum variant or procedure parameter. Read a field note with `field_note` during compilation.

```formula
#module preferences
Json_Field :: struct { name: string, omit_empty: bool }
Json_Skip  :: struct {}

Editor_Prefs :: struct {
	@(Json_Field{name = "font_size", omit_empty = true})
	font_size: f32,

	@(Json_Skip)
	dirty_generation: u64,
}

key :: proc() -> string {
	fields := type_info(Editor_Prefs).fields
	label, found := field_note(fields[0], Json_Field)
	_, skipped := field_note(fields[1], Json_Skip)
	assert(found && label.omit_empty && skipped)
	return label.name
}

#assert(#run key() == "font_size")
```

`field_note` returns the value and a presence flag. For a marker such as `Json_Skip`, keep only the flag. Runtime descriptors list note types in `field.notes` but omit note values and source locations.

Import `base:compiler` for declaration queries and diagnostics. Use `compiler.type_note` for types and `compiler.enum_variant_note` for enum variants. Use `compiler.type_source_span` to locate a type. Pass `field.location` to `compiler.error` to report an error at the field.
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

`#expand` inserts the body at each call site. Local names stay separate: `caller.value` reads 23 from `main`, while `local_scope.value` reads 19 from `add_bias`. Pass `#scope_caller` to access a caller’s bindings.

```formula
#module scopes
add_bias :: proc(caller := #scope_caller) #expand {
	value := 19
	combine(caller)
}

combine :: proc(caller: Scope, local_scope := #scope_caller) #expand {
	caller.result = caller.value + local_scope.value
}

main :: proc() {
	value := 23
	result := 0
	add_bias()
	assert(result == 42)
}
```

`caller.name` searches enclosing scopes. `caller.#local.name` searches only the given block. A deferred statement in a macro runs when the caller leaves the block.

### Data-driven calling conventions (`std:sys/abi`)

Use `proc #abi(Descriptor)` to select a calling convention at compile time. The compiler compares `abi.Descriptor` fields. For example, `proc "win64" (u64) -> u64` and `proc #abi(abi.Win64) (u64) -> u64` are identical types.

### C FFI and object emission

On Linux, declare a library and the calling convention for its procedures in one block:

```formula
#module ffi_demo

#foreign "libc.so.6" "c" {
	puts   :: proc(text: cstring) -> i32
	printf :: proc(fmt: cstring, ...) -> i32
}

main :: proc() {
	_ = puts("Hello")
	_ = printf("Answer: %d\n", i32(42))
}
```

Use `...` for extra C arguments. An explicit convention on a procedure overrides the block convention.
If several blocks share a library, declare `libc :: #foreign "libc.so.6"` once. Then write `#foreign libc "c" { ... }`.

Build programs emit executables and relocatable objects directly with `elf.write`, `elf.write_dynamic`, `elf.write_object`, `pe.write`, `pe.write_windows`, and `pe.write_object` (Windows COFF `.obj`).

### Source modules

```formula
#module game
#import "geometry"

area :: proc(size: geometry.Vector) -> f32 {
	return size.x * size.y
}
```

Put `Vector :: struct { x, y: f32 }` after `#module geometry` in `geometry/vector.fm`. Save the example in `game.fm` next to the `geometry` directory. Run `formula check game.fm`.

All `.fm` files in a module directory share the same `#module` header. The default import name is the module name. To choose another name, write `square :: #import "shapes:square"`. For compiler intrinsics, use `#import "base:intrinsics"`.

## Compiler tests

Save the following examples in separate files. Run `formula test <file>` for each one. To run the repository tests in `tests/`, use `formula test tests`.

Use `@(test)` to check a result:

```formula
#module arithmetic_tests
#import "std:testing"

add :: proc(a, b: int) -> int { return a + b }

@(test)
test_add :: proc(t: ^testing.T) {
	testing.expect_value(t, add(1, 2), 3)
}
```

To check a diagnostic, put `// expected-error:` on the line that must fail:

```formula
#module missing_name
f :: proc() -> int {
	return nope // expected-error: `nope` is not declared
}
```

Missing or unexpected errors fail the test. See [test annotations](../src/md/infrastructure/tests_as_code.md).
