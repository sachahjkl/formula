# Formula Guide

This guide explains how to build the self-hosted Formula compiler, run a first program, and use the core language features. Design decisions and refused alternatives live in [../src/md/README.md](../src/md/README.md).

## Build and run

On Linux x86-64, run `nix build .#default` and add `./result/bin` to your `PATH`.
On Apple Silicon, follow the [Mac installation guide](darwin.md) and add the archive's compiler directory to your `PATH`.
Run `formula --version` to check the installation.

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
- `--target linux|windows|darwin|modus|freestanding-wasm64p32`: selects the target. `darwin` and `darwin-arm64` select Apple Silicon. `linux-arm64` stops after register allocation verification.
- `--os-minimum <version>`: sets `target.OS_MINIMUM`. The defaults are Windows `10.0.17763`, Linux `4.18` and macOS `13.0`. On macOS, use `<major>.<minor>` or `<major>.<minor>.<patch>`.
- `--collection name=folder`: binds `#import "name:path"`.
- `--define NAME=value` (or `-D NAME=value`): defines a `#config(NAME, default)` constant.
- `-o <path>` (or `--out <path>`): sets the output file or build output directory.

### Build a library or a WebAssembly module

Use `formula build src --emit obj` to produce an object for an external linker.
For Apple Silicon, add `--target darwin` to write a Mach-O object. See [the Mac test steps](darwin.md).
Without `main`, the object includes the concrete procedures and globals of the root module.
Calling a procedure named `entry` has no special effect on initialization.

An object without `main` and a Modus module have no startup procedure.
Their globals and `@(static)` locals need values the compiler can store in the image.
For example, `len(Color)` uses the number of declared enum members, even when their values have gaps.
If an initializer needs execution, the compiler reports `E7096`. Move the computation to a procedure the host calls.

For WebAssembly, use `--target freestanding-wasm64p32`.
The compiler keeps `main`, exported procedures, `@(init)` procedures and the code they use.
Each instance runs initialization once. The host decides when to call `main`.
The module can import foreign procedures. If the module needs the address of a foreign variable, the compiler reports `E7102`.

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

Within an identifier, a backslash followed by one or more spaces can align a suffix on the same line.
`start\  _index` and `start_index` refer to the same name.
The formatter aligns matching suffixes in consecutive declarations. A blank line ends the group.
Set `formula_align_identifier_suffixes = false` in `.editorconfig` to keep names contiguous.
The formatter preserves existing breaks and still aligns assignments and field types.
Keep keywords in one piece. A tab or line break cannot split a name.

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

If Formula cannot read `.editorconfig` or finish matching a pattern, `fmt -w` leaves the affected file unchanged.
For diagnostic settings, the compiler reports `E3223` and refuses to reuse a cached executable.
Check the `.editorconfig` files from the source directory up to the nearest `root = true`.
Keep each pattern within 4,096 bytes. If matching requires more than 4,096 brace expansions, split the pattern into sections.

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
| A0005 | Call to a deprecated procedure | warning |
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

The A0002 note identifies an assignment that replaces the warned value, including a secure erase.
A0002 can omit the replacement note when a deferred statement can write to the same local.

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

#### Set initial values and check results

Formula evaluates explicit arguments in written order, then omitted defaults in parameter order.
This order also applies to independent constant arguments that a call or a type inquiry needs for specialization.
Parameter names select slots. A type inquiry leaves ordinary arguments unevaluated.
Group members can declare the same named arguments in different orders.
At the same priority, candidates must agree on the next required run and its destination.
If two candidates with satisfied constraints require different destinations for one argument, the call is ambiguous before any pending run executes.
If a constraint can still exclude a candidate, the compiler first evaluates earlier common keys in written order.
A default runs at the call site. Names in the default refer to the scope of its signature.
For an indirect call, the callback signature supplies the defaults. Two callbacks for the same procedure can use different defaults.

A field initializer supplies the value when a literal omits that field.
Names in a field initializer refer to the scope of the structure declaration.
An untyped numeric default must fit the declared field type, including a distinct numeric type.
This rule applies to numeric literals, untyped named constants, and arithmetic on these values.
For example, `timeout: temporal.Duration = 3` sets a default of three nanoseconds.
A local structure can use an enclosing constant, including a constant parameter. It cannot read a runtime variable.
A named result starts at its declared initial value. A partial return sets the first results in order.
In `(first, second: int = 44)`, the initializer applies to both names.
A bare return saves the current results before deferred statements run.
If a later return operand stops the return, a closure from an earlier operand does not escape.
If one branch of a deferred statement has a type error, the compiler still checks the other branches for escaping captures (E5051).

```formula
#module result_defaults

Status :: enum u8 #specified { Missing = 1, Ready = 2 }
Item :: struct { quantity: int = 1, price: int = 21 }

quote :: proc(available: bool) -> (total: int = 0, status: Status = .Missing) #no_context #must {
	if !available do return
	item := Item {quantity = 2}
	return item.quantity * item.price, .Ready
}

main :: proc() {
	total, status := quote(false)
	assert(total == 0 && status == .Missing)
	total, status = quote(true)
	assert(total == 42 && status == .Ready)
	assert(type_info(Status).specified)
}
```

- `#must` requires every result. Even `_` is an error. With `@(require_results)`, an explicit discard is valid.
- `#no_context` selects `proc "contextless"`. Do not combine it with a conflicting convention.
- `#specified` requires a value for every enum member. `type_info(Status).specified` reports the marker.
- Add `#deprecated "use newer"` after a procedure signature to issue `A0005` at a call. The reason is optional.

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

Use `#packed` to remove padding. Use `#place field` to put the next declaration at an existing field's offset.
For a set of flags, declare an enum of bit positions and use `bit_set[Enum]`.
To choose storage explicitly, use `bit_set[Enum; u32]`. Use an integer type with enough bits for every position in the set's domain.
A range in a bit set literal uses constant bounds. Only included members must lie in the set's domain.
An empty or reversed range contributes no members, even at the limits of `int`.
Use two sets of the same type for set operations and comparisons. To add member `1` to `s`, write `s + {1}`.
In a comparison with a set, `nil` denotes the empty set on either side.
When you convert a `bit_set` to a number, its mask is unsigned. A `bit_field` uses the sign of its storage type.
Each member of a `bit_field` uses its own declared type.

Named `struct` declarations are nominal. Unnamed `struct { ... }` types share structural identity when their field names, types, order, and layout flags match.
Give each direct field a different name. Use `_` for padding.
Use `#align(N)` to increase the alignment. Choose a positive power of two that fits in `u32`.
For static storage, a Linux amd64 executable supports alignments up to 1 GiB.
If a region needs more than one page of alignment, the image and its padding must fit in a signed 32-bit span.
Windows amd64 supports alignments up to 64 KiB in executable static storage and 8192 bytes in COFF sections.
A `typeid` constant cannot set an alignment, a `bit_field` member width, or an enum member value.
This also applies to distinct types based on `typeid`.
The size of a type includes its final padding and any union tag. It cannot exceed 4,294,967,295 bytes.
A value cannot contain itself. Use a pointer for recursive links, as in `Node :: struct { next: ^Node }`.
An enum member can use the size of its backing type. The index range of the enum requires all its members.
Module constants and the next implicit member use the declared number.
A stored value uses the width and sign of the backing type.
For example, in `Tag :: enum u8 { Low = 256, Next }`, the declared numbers are `256` and `257`.
The stored values are `0` and `1`. A `bit_set[Tag]` uses the declared positions and rejects this range.
`enum_valid(value)` compares the stored value with each member, including both words of a 128-bit enum.
It evaluates the argument once. At run time, an argument of any other type gives `false`.

Type constructors can nest to 256 levels. An alias keeps the nesting depth of the type it names.
A procedure type adds one level around its parameters and results. A named record starts a separate type.

#### Choose a numeric type

An integer literal can have up to 128 bits of magnitude.
Two untyped integer constants use signed 128-bit arithmetic.
An integer destination checks their result. For example, `value: u128 = 1 % (-1)` stores zero.
An implicit conversion checks the full value before it narrows or rounds.
For example, the largest `u128` exceeds the finite range of `f32`.
To convert a 128-bit integer to `f64`, Formula converts each word of its magnitude to `f64`.
It multiplies the high word by 2^64, adds the low word and restores the sign.
An `f32` destination rounds that result to `f32`.
A floating-point variable or parameter gives `1 / 2` a floating-point context.
An explicit conversion first evaluates its operand. Thus `f32(1 / 2)` converts the integer zero.
For a fraction, write `f32(1.0 / 2)`.

At file scope and in a procedure, a later operand can supply the type of an untyped number.
If `scale` has type `f32`, `product := 2.0 * scale` gives `product` type `f32`.
The same rule applies to `min`, `max`, `clamp` and conditional expressions.
For `min`, `max`, `clamp` and `abs`, an implicit destination checks every argument, including a value the call discards.
For example, `x: u8 = min(256, 1)` fails. The explicit conversion `u8(min(256, 1))` gives `1`.
Without a concrete type, `min`, `max` and `clamp` compare signed 128-bit words. `abs` uses the mathematical sign.
For `#if`, only the selected branch supplies the type.

Use a type such as `u16be` or `i32be` to store the most significant byte first.
The same byte order applies to fields and array elements in constants.
Convert the element to its native-order type, such as `u16` or `i32`, to use its numeric value.

```formula
#module numeric_bounds

Maximum :: 340282366920938463463374607431768211455
single :: proc(value: f32) -> f32 { return value }

main :: proc() {
	high: u128 = Maximum
	low: i128 = -170141183460469231731687303715884105728
	assert(high == u128(-1))
	assert(low == min(i128))
	assert(~3 == -4)
	assert(~u8(3) == 252)
	#assert(!compiles(single(Maximum)))
	#assert(!compiles(single(int(2))))
	assert(single(2) == 2.0)
	half: f32 = 1 / 2
	assert(half == 0.5 && single(1 / 2) == 0.5)
	assert(f32(1 / 2) == 0.0 && f32(1.0 / 2) == 0.5)
}
```

Unary `~` complements every bit. For a mask of a specific width, give the operand that type.
Binary `~` computes exclusive OR. Use `^T` for a pointer to `T`.

Use `<<` to shift left and `>>` to shift right. The count keeps its full width.
Two untyped constants can use any nonnegative count up to 128 bits.
If the left operand has a type, an untyped count must fit in `uint`.
If the count reaches or exceeds the width of the left operand, the result is zero.
For a signed right shift, the result repeats the sign bit instead.

#### Rotate an integer

Use `<<<` to rotate left and `>>>` to rotate right. Both have the precedence of shifts.
Bits that leave one end enter the other end, including the sign bit.
The count wraps at the width of the left operand. A full turn preserves every bit.
If the left operand is untyped and has no integer context, the rotation uses the width of `int`.
Use an unsigned count or a nonnegative untyped integer constant.

```formula
#module rotations

Wheel :: struct { bits: u8 }

operator <<< :: (wheel: Wheel, count: uint) -> Wheel {
	return Wheel {wheel.bits <<< count}
}

main :: proc() {
	value := u8(0x81)
	assert(value <<< 1 == 3)
	assert(value >>> 1 == 0xC0)
	assert(value <<< 8 == value)
	assert(i8(-128) >>> 1 == 64)
	assert((Wheel {value} <<< 9).bits == 3)
}
```

### Arrays, columns and updates

An array length must fit in `u32`, even for zero-sized elements.
A `typeid` constant cannot set an array length, a `#simd` lane count, or a `bit_set` range bound.
This also applies to distinct types based on `typeid`. An enum type can still index a fixed array.
Write `values := [1, 2, 3]` for a `[3]int`. Choose `u8.[1, 2, 3]` for bytes.
A fixed destination supplies the element type and requires the exact length.
Use an explicit element type for an empty array. In `[u8(1), 2]`, both elements are bytes. `[u8(1), 256]` fails because `256` does not fit.
In `int.[1, 3 = 7, 9]`, indices one and two hold zero.
A computed array takes its length from a fixed array or a constant range. The body can use runtime data.
In a constant array, a `#run` in the element expression executes once for each element that reaches it.
If the element type is a union, a typed numeric conversion keeps its target type when it selects a variant.
For example, `Value.[for i in 0..<2 yield i8(i)]` uses the `i8` variant if `Value` contains it.
This also applies to a named constant and to the value from a conditional arm.
An operand of `size_of`, `align_of` or a fixed-length `len` can refer to the iteration bindings.
These queries do not evaluate the operand value.
An ordinary procedure call reached while computing an element needs `#run`. If it has no `#run`, the compiler reports the call before evaluating later operand values.
A `#run` needed to determine a type or select a compile-time branch can still execute before the element value.
For an empty array, the compiler still checks the expression. A named constant keeps its own value across all elements.
The compiler checks both arms of a ternary even when no element takes one of them.
A pending call can supply an inactive assignment if one possible result is assignable to its destination.
An operator, projection or type query needs one concrete result type. These checks do not run the pending predicate or modifier.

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

- `for rows` evaluates the collection once. `it` and `it_index` belong to the innermost implicit loop. A boolean condition runs on each iteration.
- `for [3]` visits one element. In `for; [3];`, the middle expression must be a boolean. The inferred array gives E4017.
- `for &rows do it.count += 1` updates each row in place. `for (&rows)` passes a pointer to the array and copies each row.
- A zip stops at the shortest input. A column view keeps the row stride and aliases the original fields.
- Decomposition copies a fixed tail. A slice borrows storage. Bulk assignment requires equal lengths and permits exact aliases. Partial overlap traps before any write.
- `find &row` borrows the first match or returns `nil`. Keep its storage alive. For copies or aggregates, use `std:slice` (`first`, `last`, `count`, `argmin`, `argmax`).
- `next` assignments read one old state. Destinations must be disjoint. For shifted reads, use `commit using scratch` with one element per row per slice destination.

### Control flow

A condition or a `switch` guard requires one boolean value. To test an integer, write `if count != 0`.
Both `bool(count)` and `cast(bool) count` give E4133 for an integer, including in `#if` and `#assert`.

The expressions `if nil`, `!nil` and `true || nil` give E4017.
In `disabled: bool = nil`, the declaration gives `nil` its type and initializes `disabled` to `false`.
You can then use `if disabled`.

The compiler checks both operands of `&&` and `||`. In `true || missing`, it still reports an undeclared name.
If the left operand decides the result, evaluation skips the right operand.
In `#assert(true || (#run tick()))`, this skips `tick` during compilation.
If a nested `#if` in the skipped operand needs a new `#run` to choose a branch, the compiler checks the condition's type.
It leaves both branches unchecked. If it can choose without running code, it checks the selected branch.
In `assert(true || (#run tick()))`, the explicit `#run` runs during compilation, before the runtime assertion.

When a comparison needs the right operand's type, the compiler first resolves the required `#if` conditions and specialization keys.
A direct type assignment in `#modify` can supply the result type before the modifier runs.
The same applies when both arms of `if #run` make the same direct type assignments.
The compiler then evaluates the left operand before the right operand's modifier and value.
If the right operand reveals an incompatible width after the left calculation, give the calculation an explicit type (E4066).
An inapplicable overload does not change this order.

A comparison does not fill a fixed array or SIMD vector from a scalar, even when the scalar comes from `#run`.

In primitive floating-point arithmetic, an overload with an incompatible result does not remove the destination's numeric context.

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

`defer` runs the check when `main` exits, after the loop fills the array. Multiple deferred statements run in reverse order.
If a call ends in a Boolean or error result, `or_return` propagates failure to the caller.
For example, `value := parse(text) or_return` binds `value` only on success.

A parameter default can also use `or_return`. If a call omits that argument, the calling procedure must accept the failure result.
Supplying the argument skips the default.

A switch on an enum checks all cases unless you specify `#partial` or provide a default.
In `switch item in value`, `value` must be a union or a pointer to a union, including a `distinct` type.
For a single variant, `item` is a copy of that variant. Use `switch &item in value` to modify it.
For a record, use `switch value` and match its fields in each case.
Use `fallthrough` to continue into the following case.
Use `#reverse for` for a reverse traversal. Use `for &item in values` to write the original elements.
`for &values` binds `it` by reference. In `for (&values)`, the loop receives a pointer and copies each element.

#### Define an iterator

The compiler first looks for `for_expansion` in the caller's module.
For a record, it also checks the module that declares the record.
To choose an expansion explicitly, write `for :name element, index in source` or qualify the name with an import alias.

```formula
#module filtered_digits

Digits :: struct { values: [6]int }
for_expansion :: proc(digits: Digits, body: Code, flags: For_Flags) #expand {
	#assert(flags == For_Flags.NONE)
	for it, it_index in digits.values {
		if it == 5 do continue
		#insert body
	}
}

main :: proc() {
	digits := Digits {{5, 1, 5, 2, 5, 3}}
	number, indices := 0, 0
	for digit, index in digits {
		number = number * 10 + digit
		indices = indices * 10 + index
	}
	assert(number == 123 && indices == 135)
}
```

The caller evaluates the collection once. At `#insert`, the expansion supplies `it` and `it_index`.
Here the iterator skips each 5 and keeps the original indices 1, 3 and 5.
The assertion rejects references and reverse iteration. To support them, handle the `POINTER` and `REVERSE` bits of `For_Flags`.
Use the loop post statement for updates that must run after `continue`.

The initializer, bounds, iterable and condition run before the loop becomes a jump target.
In these expressions, `break` and `continue` can only reach enclosing active targets.
If labels share a name, a named jump uses the nearest active label.
A `continue` in the post goes to the next condition.

In the caller's loop body, `return` and `or_return` leave the caller and use its results.
In the iterator itself, a `return` ends the expansion.
At `#insert`, the nearest loop in the iterator handles `break` and `continue` for the caller's loop.
The caller can also name an enclosing loop. Labels inside the iterator stay private.
Each exit runs the deferred actions of the scopes it leaves.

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
The same priority applies to `#expand` members and to variadic arguments passed as a slice.

For a procedure group, the compiler first looks for an exact concrete match, then an assignable concrete match.
If two concrete members tie at the best priority, the call is ambiguous.
Next, the compiler takes the first polymorphic member whose constraints and final signature match the call.
Members that borrow an array as a slice come last. For a procedure value, concrete signatures also take priority.
Only the selected member can change a retained global or write a file during selection.
An explicit `false` in a constraint lets the compiler try the next member. An error during evaluation stops selection.
A constraint can read an existing workspace. It can change only a workspace that it created.
If a constraint requires a new `#run`, `compiles` and `is_constant` return `false` without executing it.

The compiler generates one instance per distinct set of type arguments. `where` restricts the allowed specializations.
Use it only on a polymorphic procedure or a struct or union with parameters. Procedure types cannot carry a `where` clause.
If a procedure returns a procedure type, a trailing `where` constrains the enclosing procedure.
Write `where` once. Separate conditions with commas, as in `where value > 0, value < 3`. All conditions must hold.
If a type inquiry accepts a `where` clause at a direct call, evaluating the same call with the same specialization reuses that decision.
`$T/interface S` requires a struct with every field of `S`, directly or through `using`.

#### Infer an instance, keep its owner or check its fields

```formula
#module table_views

Hash_Table :: struct (K: typeid, V: typeid) { key: K, value: V }
Cache :: struct { hits: int, using table: Hash_Table(int, string) }
Match :: struct { value: string, key: int }

lookup :: proc(t: Hash_Table, key: t.K) -> t.V {
	assert(t.key == key)
	return t.value
}

reset :: proc(t: ^Hash_Table) { t.value = {} }
owner :: proc(t: $T / Hash_Table) -> T { return t }
view :: proc(t: $T / interface Hash_Table($K, $V), key: K) -> V {
	assert(t.key == key)
	return t.value
}

main :: proc() {
	entry := Cache {3, {42, "ok"}}
	assert(lookup(entry.table, 42) == "ok")
	assert(owner(entry).hits == 3)
	assert(view(Match {"ok", 42}, 42) == "ok")
	#assert(!compiles(owner(Match {})))
	#assert(!compiles(lookup(entry.table, "42")))
	reset(&entry.table)
	assert(entry.value == "")
}
```

| Parameter | What the procedure receives |
| --- | --- |
| `t: Hash_Table` | An instance. `t.K` and `t.V` give its argument types. |
| `t: ^Hash_Table` | A pointer to an instance. A write through the pointer changes the table. |
| `t: $T / Hash_Table` | The complete type `T`. An embedded table reached through `using` qualifies. |
| `t: $T / interface Hash_Table($K, $V)` | The complete type `T` with matching visible fields. The field order can differ. |

Each bare template occurrence infers its own instance. Repeat a binding to require the same type.
`$T / interface Hash_Table` infers the argument types privately. Write `($K, $V)` to expose both names.
An interface checks the constraints of the resulting instance. Missing or conflicting arguments fail the match.

`using` promotes names. Use `#as` to allow a conversion to an embedded field.
For example, `using #as point: Position(int)` also lets `^Position` receive the address of `point`.
A value conversion copies the field. A pointer conversion keeps its address, including a nonzero offset.
A null pointer stays null. Two matching paths make the conversion ambiguous.
`type_info(T).fields[i].is_as` reports the marker.
`type_info(T).fields[i].is_placed` reports a `#place` view. The view keeps its position in the field list.

#### Fix some arguments of a record

```formula
#module buffers

Buffer :: struct (E: typeid, N: int = 4) #modify {
	if N < 4 do N = 4
	return true
} where N <= 32 {
	data: [N]E,
	full :: proc(count: int) -> bool { return count == N },
	next: ^#this,
}

Small :: #bake_arguments Buffer(N = 2)
Row :: Small(E = i32)
#assert(Row == Buffer(N = 4, E = i32))
#assert(Row == Buffer(i32))
#assert(!compiles(Small(i32, N = 5)))
#assert(!compiles(Buffer(i32, 33)))

main :: proc() {
	row: Row
	row.data[0] = 42
	assert(row.N == 4 && Row.full(len(row.data)))
	assert(row.data[0] == 42 && row.next == nil)
}
```

`#bake_arguments(Buffer, N = 2)` and `#bake_arguments Buffer(N = 2)` fix the same parameter.
Positional arguments fill the remaining slots. A fixed slot cannot receive a second argument.
A default can use earlier parameters. The final arguments after `#modify` determine the instance, its fields and its `where` check.
A `#modify` block or predicate can return a boolean or a boolean with a reason.

`Row.E` and `row.N` read the instance arguments. Constants, nested types and procedures in a record use no field storage.
For an instance argument, constant, nested type or member procedure, the compiler checks the qualifier's type without evaluating it.
For example, `Count :: make_row().N` and `[make_row().N]int` use the instance argument without calling `make_row`.
A static selection such as `Count :: current_row.N` does not read the global `current_row`. The field access `make_row().data` calls `make_row`.
A file import qualifies types in declarations and typed literals, even when a record or value has the same name.
Without that import, a record type or instance can qualify a nested type.
`size_of`, `align_of` and `offset_of` also accept values, such as a local record's field.
In a specialized record, `size_of`, `align_of` and `typeid_of` use the type bound to a type parameter.
For a value of type `typeid`, these queries use the value's static type.
A member procedure takes its receiver explicitly. In a field type, `#this` denotes the enclosing instance.
Use `#poke_name Entity sum` to make `Entity.sum` available in the requesting module.
The original declaration keeps its access rules.

#### Specialize a procedure or lambda

```formula
#module specialization

add :: (a, b) => a + b
add_ten :: #bake_arguments add(a = 10)
identity :: proc(x: $T) -> T { return x }
copy_int :: #bake_constants identity(T = int)
value_of :: proc($number: T, $T: typeid) -> T { return number }

calculate :: proc($$value: int) -> int {
	#if is_constant(value) {
		return add_ten(value)
	} else {
		return value * 2
	}
}

main :: proc() {
	number := 21
	assert(calculate(32) == 42)
	assert(calculate(number) == 42)
	assert(copy_int(number) == 21)
	#assert(!compiles(copy_int("21")))
	assert(value_of(0x80 <<< 1, u8) == 1)
	#assert(!compiles(value_of(256, u8)))
}
```

The compiler binds type arguments before checking dependent constants. In `value_of(0x80 <<< 1, u8)`, the second argument sets the rotation width to eight bits.

- `#bake_arguments` binds declared arguments such as `a`. A later call supplies the remaining arguments.
  An explicit `#run` can supply all or part of a baked argument. A type query evaluates the required key, including any nested runs it reads.
  A procedure group keeps the effects of these runs only when it accepts the candidate.
  Fixed constants determine the types of dependent arguments. When the specialization is complete, `#modify` runs before `where` checks the resulting bindings.
  If `#modify` changes the key, check dependent arguments against the resulting parameter types.
  A baked procedure uses the operators injected from the bake site. If a parameter omits its type, the compiler infers it from its default.
- `#bake_constants` binds inferred names such as `T` in `x: $T`. In `$T: typeid`, `T` is a declared argument.
- `$value` requires a constant. `$$value` specializes a constant and keeps a dynamic argument in the runtime signature.
- `is_constant(expr)` checks without executing the expression. Unlike `compiles`, it reports errors in the expression.
  A new `#run` gives false, even when its operand is a literal.

A lambda infers its parameter types from a call or an expected procedure type.
For `callback: proc(T) -> T, source: $T`, the source supplies `T` in a direct call or a procedure group.
In `callback: proc(value: $T) -> T, source: T`, pass a typed callback. The source checks the type that the callback supplies.
An expression supplies its result. A block can return multiple values.
For recursion, use `#this`. Without an expected signature, establish the result type before the recursive call.
Use an explicit closure to capture a runtime local.
A local constant can hold a `proc []` closure. If the closure captures a runtime local, declare a variable with `:=`.

If `#modify` widens the type of `..$T` or `..T`, the call converts each separate argument to the final element type.
A spread or named slice must already have the final element type.
If a positional tuple supplies several parameters, all of its results must fit before the variadic parameter.
To pass a slice result to a variadic parameter, bind the result to a local first. Then pass it with `..` or by name.
Use `..` only on a positional argument for a typed variadic parameter. A named argument for that parameter takes the slice without `..`.

#### Declare a free operator

```formula
#module vectors

Vector2 :: struct { x, y: f32 }

operator * :: (v: Vector2, factor: f32) -> Vector2 #symmetric {
	return Vector2 {v.x * factor, v.y * factor}
}

main :: proc() {
	v := Vector2 {20, 1}
	assert(v * 2.0 == 2.0 * v)
	assert(v * 2 == 2 * v)
	assert(operator *(2, v) == Vector2 {40, 2})
	scale := 2
	#assert(!compiles(v * scale))
	#assert(!compiles(scale * v))
	assert((f32(scale) * v).x == 40)
}
```

At least one operand must be a structure. Declare the operator at module scope, with or without `proc` after `::`.
A value operator returns one result. A comparison returns `bool`.
Candidates come from the caller's module and the modules of the operands. The result type cannot resolve an ambiguity.
A `#as` conversion cannot introduce an operator.

`#symmetric` permits either order. The compiler prefers an exact match, even in reverse order.
For equal matches, it prefers the written order. Each operand runs once, from left to right.
The compiler can first need a specialization argument, a `#modify` result or a `#if` condition to select the operator.
If the compiler knows the `#if` condition, only the selected arm supplies a type for operator selection.
For example, if the right operand determines the type of a rotation on the left, the compiler resolves that type before evaluating the rotation.
If `#run` already evaluated the operand, the compiler must prove that the operator's type preserves the calculation.
If it cannot prove this, give the calculation an explicit type. For example, use `#run(f32(1) / 2)` to keep the fraction.
To call a free operator in a module or local constant initializer, enclose the complete operation in `#run(...)`.
A `#run` on an operand does not permit the surrounding operator call.
Use `operator -(a, b)` for a binary call. Use `-a` or `operator -(a,)` for unary minus.
A typed integer needs a conversion to a floating-point parameter. The integer literal `2` can take that parameter type.

A free operator can widen an integer when its parameter can hold every value of the source type.
For example, `i64` accepts `i8` and `u32`. It cannot hold every `u64`.
An operator can also widen `f32` to `f64`. Two matching widenings in the same order are ambiguous.
Ordinary calls and assignments require an explicit conversion for these changes of type.

```formula
#module distances

Distance :: struct { steps: i64 }

operator + :: (start: Distance, count: i64) -> Distance #symmetric {
	return Distance {start.steps + count}
}

main :: proc() {
	start := Distance {40}
	step := u32(2)
	assert((start + step).steps == 42)
	assert((i8(-2) + start).steps == 38)
	#assert(!compiles(start + u64(2)))
}
```

#### Update an indexed value

```formula
#module item_updates

Quantity :: struct { count: int }
Shelf :: struct { items: [2]Quantity }

operator + :: (item: Quantity, amount: int) -> Quantity {
	return Quantity {item.count + amount}
}

operator [] :: (shelf: Shelf, slot: int) -> Quantity {
	return shelf.items[slot]
}

operator []= :: (shelf: ^Shelf, slot: int, item: Quantity) {
	shelf.items[slot] = item
}

operator *[] :: (shelf: ^Shelf, slot: int) -> ^Quantity {
	return &shelf.items[slot]
}

operator *= :: (shelf: ^Shelf, factor: int) {
	for &item in shelf.items do item.count *= factor
}

main :: proc() {
	shelf: Shelf
	store :: #procedure_of_call operator []=(&shelf, 0, Quantity {1})
	assert(shelf[0].count == 0)
	store(&shelf, 0, Quantity {12})
	shelf[0] += 2
	item := &shelf[0]
	shelf *= 3
	assert(item == &shelf.items[0] && item.count == 42)
}
```

- `[]` reads an element. `[]=` takes a pointer to the container and stores an element.
- `*[]` returns an address. Use it for `&shelf[0]`, a write to `shelf[0].count` or an atomic update.
- `*=` takes a pointer to the receiver and returns no result. Call it explicitly with `operator *=(&shelf, 3)`.
- If no `+=` matches, `shelf[0] += 2` uses `+`. Its result must have the element type.
  An ambiguous `+=` is an error. An explicit `operator +=` call requires a declaration of `+=`.

The compiler evaluates the container and index once. It reads the element before it evaluates the right operand.
Then it applies the operation and stores the result through `[]=`.
A read followed by a store cannot guarantee an atomic update. An atomic element needs `*[]` for that operation.

#### Extend a module in one importer

Use `#poke_name Math dot_product;` to add a procedure to the named group in an imported instance of `Math`.
A public alias such as `Math.dot` sees the same overloads.
Use `#poke_name Hash_Table operator==;` to expose the visible equality operators to that instance of `Hash_Table`.
Its generic procedures and expansions can then compare keys with the imported equality.
Other importers keep their own overloads. File-private operators retain their visibility.

[See the complete example](../examples/jai_operators/main.fm) for both injections, a generic square and complex arithmetic.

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

Declare fields with `#add_context` and separate defaults with `#context_default` in the initial source.
In a workspace, add this source before `workspace_begin`.
A branch selected during declaration preparation can contain either declaration. Inactive branches have no effect.
Each field type must be known during preparation. A default value can refer to a constant supplied later.
The compiler fixes the offsets and the list of defaults before `#run` can read them.
A condition that reads the layout of `Context` waits for that layout, even through an alias or an enclosing record.
Such a condition can select ordinary declarations. It cannot add fields or defaults.
If a field's type depends on the size or a member of `Context`, the compiler reports a circular layout dependency (E6185).
A pointer to `Context` has a known size during preparation.
A declaration introduced by `#if #run`, `#insert` or a later workspace round causes E5112.

### Typed services

Declare a service at module scope. Give each operation a name and a procedure type.
The [clock example](../examples/service_clock/main.fm) uses two instances of one provider type.

```formula
#module service_clock

Clock :: interface {
    now :: proc() -> int
}

Fixed_Clock :: struct { tick: int }

now :: proc(state: ^Fixed_Clock) -> int {
    return state.tick
}

elapsed :: proc(start: int) -> int #requires(Clock) {
    return clock.now() - start
}

main :: proc() #requires() {
    fixed := Fixed_Clock {tick = 12}
    #provide {Clock = &fixed} {
        assert(elapsed(7) == 5)
    }
}
```

Declare the implementation in the provider type's module. Its first parameter receives the provider pointer.
The remaining parameters and results must match the interface. An interface cannot hold a runtime value.
Supply every argument. Use the interface parameter names for named arguments.
The provider's own defaults do not apply. Interface arguments and results cannot declare defaults.
Use `Clock.now()` or `clock.now()`. A local variable or import with that name takes precedence over the shorthand.

The compiler infers service requirements through calls. A trailing `#requires(Clock)` exposes a requirement to callers.
Use `#requires()` when the caller must supply no providers. The example satisfies its need locally.
Each initializer runs once, in source order, before any binding in that list takes effect.
A nested block can replace a binding. Deferred calls retain their lexical bindings.

Direct calls pass the provider pointer through intermediate procedures.
An omitted argument of an ordinary procedure can call a service operation or a service-dependent procedure directly.
The default uses the caller's providers. Names in the default resolve at its declaration.
Nested omitted arguments use the same provider scope. An explicit argument skips the default.
For example, `sample :: proc(value: int = clock.now()) -> int { return value }` reads the caller's clock when you call `sample()`.
Two providers of the same type share the same code, even when their states differ.
If a calendar provider calls `Clock.now()`, bind a clock too.
A calendar that returns a stored date can run without a clock.
Run `formula ir examples/service_clock elapsed` to see the concrete procedure and its provider parameter.
Run `formula inspect examples/service_clock --services` for JSON with the checked procedures, provider types and static calls.
Read the qualified type of each receiver in `provider_type`. Changing `--threads` leaves the report unchanged.
Use procedure and service identifiers only within one report.
For a frozen `.fms` or FMDB file, run `formula inspect app.fms --services --syntax-digest <digest>` with the trusted digest from the capture.
Use the target and mode of the capture. If you froze the file with `--release`, pass `--release` to inspection too.
Inspection checks the recorded syntax with project execution disabled.
Unsupported specializations, including variadic procedures, report `E6453`.
Global initializers cannot borrow providers from a block in `main`.
Compile-time execution rejects service calls and provider blocks.
Keep the provider alive throughout the block. The selected operation borrows the provider pointer.
It can read or update fields and pass a borrow to a checked synchronous helper.
It can return copies of arrays, records, unions and tuples made entirely of scalar values.
A helper can return a view to the operation. Copy its contents into caller storage
before returning from the operation. The compiler tracks each result separately.
Returning a borrowed pointer, storing it globally or passing it to an unknown callback reports `E6456`.
The caller remains responsible for pointers stored in the provider before binding.

### Standard services

Choose a provider at the entry point. The [history example](../examples/service_history/main.fm)
reads a database, verifies its generations against a trusted digest and reports the elapsed time.
The [integration test](../tests/standard_services.fm) calls the same procedure with a file in memory,
a manual clock and captured output.

| Module | Interface | Host provider | Test provider |
|---|---|---|---|
| `std:services/io` | `IO` | `System_IO` | `Buffer_IO` |
| `std:services/filesystem` | `Filesystem` | `System_Filesystem` | `Memory_File` |
| `std:services/clock` | `Clock` | `System_Clock` | `std:testing/simulation/clock` · `Manual_Clock` |
| `std:services/environment` | `Environment` | `System_Environment` | `environment.Simulation` |
| `std:services/process` | `Process` | `System_Process` | `process.Simulation` |
| `std:services/random` | `Random` | `Splitmix64` | `random.Source` |
| `std:services/random` | `Secure_Random` | `System_Secure_Random` | `random.Source` |
| `std:services/logging` | `Logger` | `System_Logger` | `logging.Collector` |
| `std:services/scheduler` | `Scheduler` | `System_Scheduler` | `scheduler.Timer` |
| `std:services/network` | `Resolver` | `System_Network` | `network.Script` |
| `std:services/network` | `Dialer` | `System_Network` | `network.Script` |
| `std:services/network` | `Listener` | `System_Network` | `network.Script` |

Import the qualified test providers from `std:testing/simulation/<module>`.
For record and replay, bind `environment.Simulation` as `IO` and `filesystem.Filesystem`
as `Filesystem`. The [transfer test](../tests/standard_simulation.fm) uses one trace
for both providers. Replay starts with fresh state.

The [source benchmark](../tools/formulatool/src/bench_source_runner/main.fm) reads arguments
and captures child output. The [terminal example](../examples/term_demo/main.fm) delays
worker steps and logs results. Cancellation takes effect after a running delay.
The [HTTP example](../examples/http_server/src/main.fm) binds a listener on loopback.
Use `network.http_get` for plain HTTP. It closes the stream after the request.

Use `Random` for repeatable samples. For secrets, bind `System_Secure_Random` and check
`secure_fill`. If it fails, discard the entire buffer. Never use a recorded source for real secrets.

Use `IO.read`, `IO.write` and `IO.write_error` for standard streams.
For a complete buffer, use the module procedures `write_all` and `write_all_error`.
Keep explicit readers and writers for other streams.
Use `buffer_io` to supply input and capture output and errors in separate buffers.
Use `memory_file` for one file with caller-owned storage and one open handle at a time.
The file has a fixed name and capacity. It does not support locking, durable writes, renaming or deletion.
Open, use and close a file under the same binding. Use `read_entire_file` for regular files of known size.
For elapsed time, subtract two monotonic readings. A negative reading indicates failure.
Clock resolution gives the unit of a reading. Hardware precision can differ.
Direct calls to `std:os` still use the host.

In PowerShell, run these commands from the repository root:

```powershell
$digest = formula source freeze examples/service_clock --portable --database -o build/clock.fms
if ($LASTEXITCODE -eq 0) { formula run examples/service_history main build/clock.fms $digest }
```

### Service settings

The [configuration example](../examples/config/) reads the same settings from two text formats.
Run these commands from the repository root or the extracted archive:

```sh
formula run examples/config/src main examples/config/services.conf network.tls.provider
formula run examples/config/src main examples/config/services.variables -- --flat
```

The first command prints `openssl`. The second prints all six settings as dotted keys.
The application must validate each name and value before it loads a provider or binds a service.
Use `-- --variables` to write absolute groups. Use `-- --prefs` to export Trame preferences.
The [tests](../tests/config_example.fm) run the example with a file in memory and captured output.

### TLS and application cryptography

Select each implementation at the application entry point. The compiler reports a missing provider
when it checks that entry point. A failed operation never selects a different implementation.

| Module | Service | Hosted provider | Formula provider |
|---|---|---|---|
| `std:services/network` | `Tls_Client` | `OpenSSL_Client` | `Native_Client` |
| `std:services/network` | `Tls_Server` | `OpenSSL_Server` | `Native_Server` |
| `std:services/crypto` | `Crypto` | `Aws_Lc_Provider` | `Formula_Provider` |

Use OpenSSL for HTTPS and secure WebSockets on Linux, Windows and macOS.
Bind `Resolver`, `Dialer` and `Tls_Client` before calling `network.https_get` or `network.https_request`.
Both check the certificate chain and the host in the URL. Pass a trust store to select the roots.
With a nil store, OpenSSL uses its default CA locations on Linux and macOS and the Windows root store on Windows.
An empty store trusts no peer.
OpenSSL excludes roots with a local distrust date. Use the Formula client to apply the date to each leaf.
Release the response with `http.response_destroy`.
For a failed handshake, bind `std:testing/simulation/network`'s `Script` to either TLS service.
It counts attempts and returns the configured error without sending data.

On Linux, the dynamic loader must find `libssl.so.3` or `libssl.so.1.1`.
The development shell supplies the OpenSSL directory to a locally built compiler.
The packaged Nix compiler has a fixed library path. It does not include OpenSSL.
Add the OpenSSL library directory to the application's runtime search path.
For a local test, use `LD_LIBRARY_PATH=/absolute/path/to/openssl/lib ./app`.

On Apple Silicon, OpenSSL loads `/opt/homebrew/opt/openssl@3/lib/libssl.3.dylib` by default.
For another installation, build with `--define FORMULA_DARWIN_OPENSSL_LIBRARY=/absolute/path/to/libssl.3.dylib`.
An application bundle can use `@executable_path/../Frameworks/libssl.3.dylib`.
Ship its matching `libcrypto` dependency. OpenSSL does not read the macOS Keychain.

For the Formula client, also bind `clock.Clock` and `random.Secure_Random`.
On Linux, Windows and macOS, use `clock.System_Clock` and `random.System_Secure_Random`.
On macOS, pass explicit roots to the Formula client.
On Modus, the system clock reports uptime. Supply a trusted wall clock, explicit roots and a dialer
that returns an `io.Read_Writer`. The Formula client and server exchange TLS records over this stream.
The [in-memory test](../tests/standard_tls_transport.fm) checks both directions with short reads and writes.
Keep the stream state alive until close. Set its deadlines in the transport.

For secure WebSockets, bind `random.Secure_Random` for the nonce and for each frame mask.
Open the connection with `network.wss_connect`. Use `network.wss_read` and `network.wss_write` for frames.
Keep the connection allocator alive until close. Large outgoing frames use it for temporary storage.
Keep a secure source bound for automatic replies and `network.wss_close`.
If a mask is incomplete, the client stops sending frames. Always call `network.wss_close` to release the connection.

The low-level `std:net/http` client requires `tls_backend = openssl.backend()` or
`tls_backend = http.Native_Tls{}` for HTTPS and WSS. Plain HTTP and WS need no TLS provider.
The native transport accepts ALPN names of up to 64 bytes. OpenSSL accepts up to 255 bytes.

For a server, load the PEM chain and unencrypted PEM key with `openssl.server_context_init`.
Check the result. Create `config := network.server_tls(network.OpenSSL_Server, &server_context)`.
Set `http.Server_Options.tls` to `&config`. Keep both values alive until `http.server_serve` returns.
Then call `openssl.server_context_destroy`. The [loopback test](../tests/standard_tls_loopback.fm)
also shows how to use `network.Native_Server` with a DER certificate and its Ed25519 seed.
On Linux, build programs that use both dynamic libraries and `std:threads` with `--define THREADS_PTHREAD=true`.

On Linux, Windows and macOS, pass a trusted path to the AWS-LC shared library to `crypto.load_aws_lc`.
On macOS, use the `libcrypto.dylib` from AWS-LC. The OpenSSL library with the same name cannot replace it.
The loader supports standard exports and exports with the `AWS_LC_` prefix.
If the platform cannot confirm that AWS-LC supplies every required symbol, loading returns `.Unavailable`.
Check the result before binding `crypto.Crypto` to the loaded provider.
Keep the provider at its original address. Call `crypto.close_aws_lc` after the last operation.
Use `crypto.encrypt` and `crypto.decrypt` for AES-256-GCM. Keep the nonce and tag with the ciphertext.
With random nonces, limit each key to 2³² encryptions across all senders.
Use `crypto.Crypto.sign` and `crypto.Crypto.verify` for Ed25519.
To call the loaded provider directly, use `crypto.aws_lc_sign(&provider, seed, message)`.
The [provider](../library/services/crypto/aws_lc.fm) resolves the C functions once.
The `#provide` block selects the provider for service calls without loading another library.
The [provider tests](../tests/standard_crypto.fm) use `FORMULA_AWS_LC_LIBRARY` for the library path.
With that path set, the [loopback test](../tests/standard_tls_loopback.fm) also sends ciphertext from AWS-LC over HTTPS with OpenSSL.

For encryption and direct Formula server handshakes, bind `random.Secure_Random` to `random.System_Secure_Random`.
The HTTP server binds the system source in each connection fiber when you select `network.Native_Server`.
Recorded bytes are for tests only. `formula upgrade` verifies Minisign 2 signatures independently.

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

`#if` and `#assert` require one boolean. The compiler checks a direct call's return type before it runs the call.
A mutable variable alone cannot select a `#if` branch. Use a constant or an explicit `#run` expression.

`#if` discards unselected branches before checking them. An unconditional declaration is in scope regardless of source order.
A declaration inside a branch enters scope when the compiler selects that branch.
A declaration condition can use an alias of a name in scope, even through an intermediate constant.
Blocks and statements can nest up to 256 levels (E3311). Each declaration `#if`, `else #if` and `#foreign` block adds one level.
Ordinary `else if` clauses in a statement share one level.

`compiles(expr)` checks an expression without running it. It checks all required operands and omitted arguments.
It can use the signature alone for a type query, a procedure value or a call to a named concrete procedure.
A direct call to a procedure literal created inside the probe checks its body, just as a call that creates a specialization does.
If that body returns a closure that captures its locals, the probe returns `false` (E5051).
The probe can also use a typed constant alias declared later.
For example, `compiles(TABLE[0])` can check the element type of a computed array without evaluating its elements.

A probe can reuse the result of a completed `#run`. If it needs a new `#run`, it returns `false`.
This includes choosing a `#if` branch, determining an array type or supplying a value to a generic record.
`compiles(#run expression)` checks the run input without needing its result. An enclosing type inquiry does not change this check.

An explicit operand of `compiles`, `is_constant` or `typeid_of` can use a pattern binding without evaluating its value.
A check that the compiler discards while resolving an operand does not use the caller's pattern bindings or pending writes.

For a circular constant dependency, the compiler reports `E7016` once per declaration in the cycle.
A reader outside the cycle gets no cycle error.

To generate a whole block, return `Code` from `#code { ... }` and use `#insert derive_decoder(T)` in the caller.
For a closed union, use an exhaustive switch expression. Include `case nil` when the type permits it.
See the [decoder example](../tests/generated_decoder.fm).

#### Inspect a call

```formula
#module inspect_calls

next :: proc(counter: ^int) -> int {
	counter^ += 1
	return counter^
}

identity :: proc(value: $T) -> T { return value }

spelling :: proc(value: int, call := #caller_code) -> string #expand {
	#assert(len(call.arguments) == 1)
	return call.arguments[0].text
}

main :: proc() {
	count := 0
	selected :: #procedure_of_call identity(next(&count))
	assert(count == 0 && selected(42) == 42)
	assert(spelling(next(&count)) == "next(&count)")
	assert(count == 1)
}
```

`#procedure_of_call` selects the concrete procedure without executing the call or its runtime arguments.
Both `#procedure_of_call` and `typeid_of` evaluate a required `#run` value argument in the parameter's type.
It can select a procedure with no result, such as a setter.
Pass only the remaining runtime arguments to that procedure. An expansion has no procedure address.
`#procedure` gives the name of the current procedure.
If a module parameter default reads a specialized procedure name, only the module parameters bound so far can contribute to that name.
The compiler keeps this string after it binds the remaining parameters. The linker uses the complete module arguments to distinguish the instances.

In an expansion, a parameter with the default `#caller_code` receives the original call as `Code`.
`len(call.arguments)` counts supplied arguments. A constant index selects an expression in source order.
`.text` gives the source text of the expression without its argument label. An omitted default has no entry.

#### Run code during checking

```formula
#module compile_time_state

#no_reset prepared := 0
scratch := 1
early: int = later
later := 42

factorial :: proc(n: int) -> int {
	if n <= 1 do return 1
	return n * #this(n - 1)
}

#run {
	assert(#compile_time)
	assert(early == 42)
	prepared = 7 * factorial(3)
	scratch = 0
}

main :: proc() {
	assert(!#compile_time)
	assert(early == 0 && later == 42)
	assert(prepared == 42 && scratch == 1)
	assert(len(#filepath) > 0)
}
```

A standalone `#run` block executes during checking, even inside a procedure that the program never calls.
The block can use constants and its own locals. It cannot read a runtime local from the enclosing procedure.

An ordinary `if` inside a `#run` executes only the selected branch. The compiler checks both branches before execution.
Checking either branch can require a nested `#run` or a procedure specialization. To exclude a branch from checking, use `#if`.
If a type inquiry needs the run and its condition is known, an ordinary reference in the inactive branch does not evaluate a deferred local constant.
If checking that branch requires the constant's value, for example as an array length, the compiler still evaluates it.

Separate `#run` expressions in primitive arithmetic have no guaranteed relative order across checking and constant folding.
If their effects must occur in sequence, put the calls in successive statements of one `#run` block.

Inside `#modify`, `#run` sees the incoming specialization arguments. Ordinary expressions see assignments made earlier in the block.
Rechecking a call with the same specialization does not repeat its `#modify` effects. Different calls and specializations have their own effects.
For a `$$` parameter, only a constant argument supplies a name in `#modify`.
If the block assigns a previously unbound result type, `#run` cannot read that result type.
The result of `#run` follows the assignment rules of its destination. For a typed integer, use an explicit conversion to obtain a float.
A parameter can supply the type for `#run(.Member)` or `#run(.{...})` after overload selection or type inference.
A shorthand literal at the end of a value block or in a conditional arm can take that type too.
For example, a group that selects a concrete `u8` parameter evaluates `#run(1 >>> 1)` as `128`.
A fixed array length can depend on `#run`, as in `len([N]u8 {})`. When the compiler first needs `N`, it obtains the value and keeps any changes to `#no_reset` globals.

A type inquiry can read a local procedure's signature from a value block. It does not evaluate parameter defaults or the body.
A required input can call a procedure literal directly or use a local alias to reach it.
A call that computes a required input, such as a specialization key, can evaluate an omitted default.
If a required run has a constant conditional expression, the inquiry reads the condition before the selected operand's value.
It can check the inactive operand's type without evaluating its deferred local constants.
An ordinary concrete procedure outside the inquiry evaluates `#run` in its parameter defaults even when it has no callers.

`#compile_time` distinguishes compile-time execution. `#filepath` gives the directory of `#file` after path remapping.

Each `#run` initializes an ordinary global or `@(static)` local on the first read, write or address operation.
A skipped branch cannot trigger its initializer. In the example, reading `early` also initializes `later`.

A slice returned by `#run` keeps its address even when its length is zero.
For example, `items[1:1]` points at the second element of a two-element array. A `nil` slice has no address.
The array must outlive the call. A slice into a local array cannot escape the call, even if the slice is empty.

An `any` stores an address in `data` and a type identifier in `id`.
For `ANSWER: any: i32(42)`, `ANSWER.id` is `typeid_of(i32)`. A copy keeps the same address.
When converting a procedure value to `any`, the compiler uses the identifier that `typeid_of` returns for that value.
A typed null pointer keeps its pointer type. A bare `nil` gives an empty `any`.

At program startup, ordinary globals start at zero. Imported modules initialize before their importers.
Within a module, initializers run in declaration order.
The initializer of `early` reads `later` before its assignment. The program therefore sees zero in `early`.
After the global initializers, startup applies context defaults and calls the `@(init)` procedures.

A native object without startup can store context defaults in writable data. A C caller can read them with `context_default()`.
The linker resolves pointers to imported variables in those defaults when the object format supports it.
For a compiled workspace, `compiler.output_layout(workspace).context_default_place` gives the writable record's image offset.
An offset of -1 means the record is absent. `compiler.output_context_place(workspace)` gives the separate read-only zero record.

A local declared with `@(static)` keeps its value across calls. Declare one variable at a time.
At startup, reachable statics initialize in declaration order, before the first call.
A nested static initializes before the static that contains it. A read before initialization sees zero.
Its initializer can use constants, globals, other static locals, and variables declared inside the initializer.
The initializer cannot use the enclosing procedure's parameters or automatic variables. A jump cannot leave the initializer.

Prefix a mutable module variable with `#no_reset` to use its final published compile-time value at startup.
Each `#run` is an independent evaluation. The first use of an allocation reads its latest published value.
Pointers and slices into the same allocation share one private copy, including after a suspension.
A publication does not refresh an allocation already in use. A later first use of another allocation can see a newer publication.
A nested `#run` cannot see the parent's unpublished writes.

A successful evaluation publishes the bytes it explicitly wrote. Other bytes keep their latest published values.
A write counts even if it stores the same value or precedes a nested `#run`. A read does not count as a write.
A failed evaluation publishes no writes of its own. A refused compile-time decision publishes nothing from that decision.

### Typed compile-time notes (`@(...)`)

The prelude provides `type_info` and `field_note` as procedures. A module constant can alias either procedure. To compute a constant with a call, use `#run`:

```formula
#module layout
QUERY :: type_info
SIZE :: #run QUERY(int).size
#assert(SIZE == size_of(int))
```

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
| Text settings | Use `config.parse` from `std:encoding/config`. Look up a dotted path with `config.find`. Write the ordered entries with `config.emit`. See [service settings](#service-settings). |
| Binary records | Use `wire.measure`, `wire.write` and `wire.read` from `std:encoding/wire`. Set `wire.Magic` and `wire.Order` on unsigned fields. On a bounded array, `wire.Count` names an earlier count. Check errors before using results. |
| Alternative formats | `io.cursor_choice` restores the cursor on soft failure. Call `io.cursor_cut` after a decisive prefix. The cursor keeps the furthest error. |
| Record conversion | `reflect.migrate(old, defaults)` keeps defaults for new fields. Mark destination fields with `reflect.Rename` or `reflect.Convert`. Mark discarded source fields with `reflect.Drop`. |
| Reproduce external events | Record clock, input and external results with `std:trace`. Keep borrowed payloads immutable. Replay checks source order. Call `trace.finish` to detect unread events. |
| Generated tests | `testing.expect_property(t, &example, predicate)` generates integer and Boolean fields up to 64 bits. Set a seed and case count. The domain predicate also applies during reduction. |

See the [wire round trip and property test](../tests/everyday_composition.fm) and [runnable examples](../site/SKILL.md).

### Compile-time `Scope` and `#expand` macros

`#expand` inserts the body at each call site. Local names stay separate: `caller.value` reads 23 from `main`, while `local_scope.value` reads 19 from `add_bias`. Pass `#scope_caller` to access a caller’s bindings.

An expansion evaluates explicit runtime arguments in the order written, including named arguments.
Then it evaluates omitted runtime defaults in parameter order, before it runs the body.
`Code` and `Scope` arguments bind at compile time.
Each expansion has its own omitted defaults. A `#run` in one of these defaults runs once for that expansion.
An explicit argument skips the default. Neither `type_of` nor `compiles` starts the run.
In a default, `or_return` propagates failure to the calling procedure. Inside the expanded body, it ends the expanded call.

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
The alias applies only to its file. An active top-level `#if` branch can declare it before or after any block that uses it.
The branch can also declare a string constant that supplies a path in a library list.

For a Linux amd64 executable, use a SONAME without a directory, such as `libm.so.6` for `cos`.
The linker checks system imports against the glibc 2.28 exports of `libc.so.6`, `libm.so.6`, `libdl.so.2` and `libpthread.so.0`.
Use `target.GLIBC_MINIMUM` to read this version. The `--os-minimum` option sets the kernel version independently.
If you use `std:threads` with these imports, pass `--define THREADS_PTHREAD=true` to give each thread a glibc context.

For other libraries, `FORMULA_LINUX_LIBRARY_PATH` lists directories separated by colons.
The linker uses this list during the build and writes it to `DT_RUNPATH` for the loader.
`FORMULA_LINUX_INTERPRETER` selects the absolute path of the glibc loader. The path must exist on the build and destination systems.
On NixOS, the default loader can be in `/nix/store`. Check the destination paths before distributing the executable.
If the compiler package sets either value, that value takes precedence over the environment variable.
Standalone executables need neither the loader nor these libraries.

`string(value)` converts a `cstring` into a view of the same bytes. It reads the length up to the first zero byte.
For example, `len(string(cstring("a\x00b")))` is 1. A nil `cstring` gives an empty string.
Both `string(value)` and `cast(string) value` apply this rule, including with distinct types.

An executable conversion reads the length when it runs. A constant declaration computes the length once.
A `cstring` of a constant `#load` suffix borrows the file's terminator. An earlier subrange uses an independent terminated copy.
For a `cstring` literal `c`, converting `string(c)` back to `cstring` keeps its address, even when its first byte is zero.
`cstring(string(nil))` is nil. The literal `cstring("")` points to a zero byte.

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

#### Pass arguments to a module

Put `#module_parameters(SKIP: int)` after `#module vectors`.
The first argument list selects an instance. Equal argument values share declarations and global state.
Defaults can use earlier parameters. Different arguments give each instance its own types and variables.

The [vector example](../examples/jai_vector/main.fm) imports the [same module](../examples/jai_vector/vectors/vector.fm) twice:

- `digits :: #import "vectors" (SKIP = 5)` keeps 4 and 2.
- `other :: #import "vectors" (SKIP = 2)` keeps 5, 4 and 5.

Run `formula run examples/jai_vector/main.fm`. The program checks both sequences and exits with status 42.
The example also checks that a partial specialization and a direct application produce the same type after `#modify`.

An optional second list sets program parameters, as in `#module_parameters(STEP: int)(TRACE := false)`.
Write `counter :: #import "counter" (STEP = 2)(TRACE = true)` to supply both lists.
All explicit values for one program parameter must agree across imports.

## Compiler tests

Save the following examples in separate files. Run `formula test <file>` for each one. To run the repository tests in `tests/`, use `formula test tests`.

Use `formula test tests --shard 1/4` to run the first of four shards of a test directory.
Use decimal digits for `I` and `N` in `--shard I/N`, with `1 <= I <= N` and at least `N` test files.
The runner sorts the file names by bytes and assigns them to shards in turn.
Run all `N` shards against the same directory contents to test each file once in every requested mode.
The option requires a directory and is incompatible with `--write-ir`.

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
