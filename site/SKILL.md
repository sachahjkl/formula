---
name: formula
description: Write, migrate, build and test Formula programs. Covers array and column operations, type_info reflection, compile-time code, ownership, effect checks, standard library choices and the Formula CLI.
---

# Formula Programming Language

Formula is a low-level, data-oriented systems programming language with explicit memory, a read-only `context`, `#run` compile-time execution, typed `@(...)` notes, hygienic `#expand` macros with `Scope`, data-driven calling conventions (`std:sys/abi`), and programmable build workspaces. The primary compiler lives in `src/` in pure Formula and reaches cryptographic self-hosting fixed points (`debug-1 == debug-2` -> `build/formula-debug` and `release-1 == release-2` -> `build/formula`).

## Quick Start

Use an installed compiler. On Linux x86-64, you can run `nix build .#default` in the compiler repository and use `./result/bin/formula`.
On Apple Silicon, see the [Mac installation guide](https://github.com/sachahjkl/formula/blob/master/docs/darwin.md).

Save this program as `hello.fm`. Each complete example below runs as a separate file.

```formula
#module hello

main :: proc() {
	values := [10, 15, 17]
	total := 0
	for values do total += it
	assert(total == 42)
}
```

```bash
formula --version
formula check hello.fm
formula run hello.fm
formula find --scope std index_by
```

Before adding a helper, search the project and library with `formula find <words>`. Inspect signatures with `formula docs <target>`.
Run `formula test <file> --mode debug` while editing tests. Run `formula test <file>` to check both modes.

On Linux x86-64, build the project tool in the Nix development shell before running its checks:

```bash
nix develop
./build/formula build tools/formulatool/build.fm --out build
./build/formulatool test
```

## CLI Reference

### Self-Hosted Compiler (`formula`)

The global flags (`--color`, `--format`, `--threads`, `-q`, `-v`) come before or after the command. The flags of a command come after its name: `formula build app.fm --release`. `formula --help` lists the commands and `formula <command> --help` the flags of one.

| Option | Purpose |
|---|---|
| `-O`, `--release` | Enable release optimizations (inlining, SROA, GVN, LICM, SSE2/SLP vectorization, tail-call elimination, register allocation). |
| `--no-simd` | Disable implicit SIMD and XMM instructions (required for OS kernels). |
| `--target linux\|windows\|darwin\|modus\|linux-amd64\|linux-arm64\|windows-amd64\|darwin-arm64\|modus-amd64\|freestanding-wasm64p32` | Select a system or an explicit system and architecture. `darwin` selects arm64. Linux, Windows and Modus default to amd64. `linux-arm64` checks register allocation and exits with status 3. |
| `--os-minimum <version>` | Set `target.OS_MINIMUM`. The defaults are Windows `10.0.17763`, Linux `4.18` and macOS `13.0`. macOS accepts a patch number, for example `14.2.1`. Guard imports that require a newer Windows release. |
| `--cpu baseline\|x86-64-v3\|x86-64-v4\|native` | Select the instructions of the processor. |
| `-o <path>`, `--out <path>` | Set the output file or the build output directory; the default is the name of the root. |
| `--emit exe\|obj\|module\|ir` | Write an executable, a relocatable object, a Modus module or the IR. |
| `--collection name=folder` | Bind `#import "name:path"` to `folder`. Repeat for multiple collections. |
| `--define NAME=value`, `-D NAME=value` | Define a compile-time constant read by `#config(NAME, default)`. Bare `-D NAME` sets `true`. |
| `--cache auto\|always\|never\|verify` | Reuse an output built before; `auto` with `-o`. |
| `--icon <file>`, `--version <a.b.c.d>`, `--product`, `--description`, `--publisher`, `--copyright` | The identity of a Windows program: each flag replaces its field of the constant of the root module marked `@(identity)`, of the type `pe.Program_Identity`. `--icon` takes one PNG of one size or one `.ico` for each flag. |
| `--private` | Include private declarations in `formula docs` output. |
| `--` | Pass all remaining arguments directly to the executed program in `formula run`. |

Subcommands:

| Command | Action |
|---|---|
| `formula init <folder> [--template minimal\|ui\|trame]` | Create a minimal project or a native form offline. The Trame template pins a package. Use `--source <checkout>` with Trame to read the local Git commit. |
| `formula vendor add <name> <source>` | Add a dependency and record the source and tree hash. Run `formula vendor check` to validate the project. |
| `formula check <root>` | Parse and typecheck a `.fm` file or module directory without emitting output. |
| `formula run <file> [proc] [args...]` | Compile and execute `proc` (`main` by default). |
| `formula build <root> [-o <path>] [--target ...]` | Compile an executable or Modus `.module`, or run a `build.fm` build program with top-level `#run`. |
| `formula source <action> <input>` | Capture, inspect, edit or export [structured source](#structured-source). |
| `formula test <file\|dir> [--mode both\|debug\|release] [--write-ir]` | Run one `.fm` test file or every `.fm` test file in a directory, in debug and in release (`--mode` picks one): `@(test)` procedures, `// expected-error:` annotations, `// ir:` patterns (`--write-ir` writes the current IR into them). |
| `formula docs <target> [--private]` | Emit JSON API documentation for a module directory or `base:` package. |
| `formula ir <file> [proc]` | Print SSA IR per procedure. Use `--release --cost` for local operand paths, live values and loop dependencies instead. |
| `formula measure <file> [--trace <file.json>]` | Print compile time per compiler phase; `--trace` writes a Perfetto trace of the phases and of each procedure. |
| `formula fmt <path...> [--check] [-w]` | Format source files. |
| `formula find <words...> [--scope std\|project\|all]` | Search names, signatures and comments. |
| `formula migrate <paths...> [--check\|--apply]` | Preview, check or apply source edits. Use `--rule` to select rules or `--list-actions` to list actions for one file. |
| `formula upgrade` | Install a signed release. |
| `formula completion bash\|zsh\|fish\|powershell` | Print the completion script of a shell. |
| `formula report <root> [-o <path>]` | Reduce a program that gives an internal error of the compiler to a small case that gives the same error, and write it. |
| `formula --version` | Print the compiler version and build identity. |

The commands `tokens` (token spans as JSON), `code` (machine code in hexadecimal), `pins` and `lpf` (the language provider) serve the project tool, the site and the editors; the help does not list them.

### Structured source

Use the [guide](https://formula.modus.systems/guide/#structured-source) for the first capture.
The `.fms` extension covers three profiles. Choose the command for the source you have:

- `formula source import` creates a compact FMS snapshot for a subset of the language.
- `formula source freeze` captures an immutable FMPK graph.
- `formula source freeze --portable --database` creates an FMDB database with branches, named changes and drafts.

Use only trusted captures. Compile-time code can run during checking.
Keep the `blake3` value from `--format json` outside the file. Pass it as `--syntax-digest` to build, inspect or export.
For a direct build, match the captured target, minimum system version and build mode.
An explicit `--os-minimum` equal to the target default gives the same result as omitting it.
The compiler reads the graph without parsing the text again.

For `source edit`, obtain `--base` from the `snapshot` field of `source show --format json`.
After each append, save the new file pin. Refresh the snapshot before the next edit.
Build and export use the published program. Resume a draft only with `source open --in-place --resume-draft`.
Use `source export --check` to detect text drift without writing. See `docs/structured-source.md` for the hook and recovery procedure.

### Format source files

Preview with `formula fmt src`. Write the result with `formula fmt -w src`.
Run `formula fmt --check .` in CI. Use `formula --threads 4 fmt --check .` to limit parallel work.

Within an identifier, a backslash followed by one or more spaces can align a suffix on the same line.
`start\  _index` and `start_index` refer to the same name.
The formatter aligns matching suffixes in consecutive declarations.
Set `formula_align_identifier_suffixes = false` in `.editorconfig` to keep names contiguous.
The formatter preserves existing breaks and still aligns assignments and field types.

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

### Look up compiler errors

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
IDs use ASCII letters followed by at least four digits, with no numeric limit.
Formula reserves the exact prefixes `E` for mandatory errors and `A` for built-in analyzers.
Choose a project prefix such as `TRAME`, `MODUS` or `FRO`. The driver rejects duplicate IDs regardless of case.
EditorConfig and `-W` cannot disable mandatory errors.

### Configure analysis rules

Run `formula check --list-rules` to see the IDs, names and defaults.
With `--format json`, read one `rule` or `error_entry` event per catalog entry.
An invalid option gives a `command_error` event and exit code 2.
In a matching `.editorconfig` section, set `formula_diagnostic.<ID>.severity`:

| Value | Compiler and editor behavior |
|---|---|
| `none` | Skip the rule. |
| `silent` | Offer a fix in the editor without CLI output. |
| `suggestion` | Show a suggestion. The command succeeds. |
| `warning` | Show a warning. A strict build can fail. |
| `error` | Fail the check or build. |
| `unset` | Remove the inherited value and restore the rule default. |

Set `formula_diagnostic.all.severity = error` to enforce every analyzer, including new rules.
A setting for `style` overrides `all`. An individual ID overrides both.
For one exception, put `@(allow("A2006", reason = "callback signature"))` before the affected
parameter or declaration. Give one analyzer ID and a reason. The exception also
applies to editor fixes and explicit migrations.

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

Preview selected fixes with `formula migrate --rule A1004 --rule A1005 src`.
Use `--rule simplify` for all built-in simplifications, regardless of severity.
Use `--enabled` instead for fixes enabled by EditorConfig, including silent fixes.
Add `--check` to fail on pending changes or `--apply` to write the checked changes.

### Use native analysis packs and actions

Declare project packs with `lexicon { analyzers = ["./tools/lint"], }` in `lexicon.lex`.
Use `--analyzer ./tools/lint` to load a pack for one build, check or migration.
Use `--no-analyzer-packs` to skip project packs and retain built-in analysis.
For a raw build, run `formula build src --no-analyzers`. The same flag works with
`check`. It skips all optional rules and their EditorConfig settings. Mandatory
errors still apply. Use `--cache never` separately to disable cache reuse.
Native pack code runs with your permissions.

Import `formula:checker` and export `pack :: proc() -> checker.Pack`.
Return `rules: []checker.Rule` for batch diagnostics and `refactors: []checker.Refactor` for selection actions.
Set the syntax kinds in each owner's `trigger`. Give each owner a unique ID across both collections.
An analysis rule has a batch check and a severity. A selection refactoring has a `Refactor` action.
EditorConfig and `-W` control rules only.

Read source, syntax and type facts through the borrowed semantic view.
Use `checker.report` to attach a replacement or to select registered action IDs for a diagnostic.
The immediate replacement uses the reserved ID `replace`.
Use `available` to check applicability without generating edits.
Use `resolve` to return a document-grouped `Edit_Plan` from validated arguments.
Set parameter presence to `.Optional`, `.Required` or `.Default`. Only an omitted argument selects a declared default.
Declare `Occurrence` scope on each action. Add `Document` only for repeatable, parameterless quick fixes in the current document.
The destination defaults to `.Current`. Declare `.Workspace` to allow edits to other documents in one occurrence.
See [the analyzer example](https://github.com/sachahjkl/formula/blob/master/examples/analyzer/main.fm).

Run `formula migrate --list-actions sample.fm` to find action IDs and byte ranges.
Add `--offset BYTE` to list actions at a position. Add `--length BYTES` to select a range.
Preview a selected occurrence with `--action OWNER:ID --offset BYTE`.
For parameters, repeat `--argument ID=VALUE` and use choice IDs from the listing.
An explicit empty value is distinct from an omitted argument.
Use `--fix-all` instead of a selection for a parameterless quick fix with document scope.
The migration command accepts actions for one file. Add `--apply` to write the checked result.

### Integrate editor approval for native packs

The default LPF provider keeps built-in analysis available without executing project code.
It checks open documents and their imports without build programs, project compile-time execution or source `#load` reads.
Document execution stays disabled even when an approved provider runs native packs.

Inspect with `formula lpf --inspect-project ROOT` before asking for approval.
Inspection runs no project code. Its JSON lists `root`, `packs`, `inputs`, `compiler` and `fingerprint`.
Pass the canonical `root` as `--project-root ROOT` and the fingerprint as `--approval FINGERPRINT` with the LPF launch arguments.
The grant binds the project root, compiler, host and executable inputs. Changes to these inputs require new approval.

On revocation, discard outstanding requests and handles. Stop the whole approved provider process group or Windows Job Object.
Reopen the documents in the default provider. Obtain a new grant before starting another approved provider.
Negotiate `CAP_ACTIONS` for action requests. Only an approved provider can also negotiate `CAP_ACTION_WORKSPACE`.
Use workspace actions only if the editor can check every document revision and commit the edits together.

### Migrate source files

Start with a clean diff. Preview all owned roots together. The preview prints each path and its proposed source.
To stage one rule, add `--rule arrays` to the preview and apply commands.

```bash
formula migrate src tests
formula migrate --apply src tests
git diff -- src tests
formula migrate --check src tests
formula check src
formula test tests
```

`--check` writes nothing and fails on pending edits. Resolve diagnostics before treating the migration as complete.
Review generator inputs, embedded source strings and documentation separately. Regenerate outputs from their sources.

Once the module passes type checking, run `formula migrate --rule simplify src` separately.
The argument is a module folder or a single source file. Only loaded files under that root are eligible.
Use `--target windows` to check Windows branches on another host.
The rule skips generated files and leaves ambiguous cases for review.
It checks the proposed source in memory before writing it.
Add `--apply` to write the changes. Repeat with `--check` to verify that no edits remain.

| Old source | Current source |
|---|---|
| `[?]int{1, 2}` | `int.[1, 2]` |
| `#fields(T)` | `type_info(T).fields` |
| `#variants(T)` | `type_info(T).variants` |

The `fields` rule also rewrites direct field queries through `base:compiler`.
Check each index against `len(type_info(T).fields)`. Prefer iterating over fields.
For `type_field_has_note`, bind `_, present := field_note(field, Label)` at compile time.
Review ambiguous names and complex indices manually. Remove unused imports.

For manual reflection code, replace registry lookups and `reflect.Type_Info` with `type_info(id)`.
Use `reflect.migrate` only for converting record **values**.

### Project Tool (`./build/formulatool <command>`)

Compiled from `tools/formulatool/`. `--help` lists each command, `<command> --help` its flags, and `--root <folder>` names the repository (`.` by default):

- `duplicates src tools`: Compare procedure bodies across both folders. The report names both locations. Bodies shorter than 32 tokens are excluded.
- `check`: Validate `CHANGELOG.md`, `changelog.d/` fragments, `ROADMAP.md`, `library/` allocator and compiler import rules (`stdlib_check`), and repository hygiene (`repo_hygiene_check`).
- `duplicates <folders...>`: Report matching procedure bodies with both source locations.
- `build [--release]`: Bootstrap the zero-C seed and pure-Formula fixed points (`build/formula-debug` and `build/formula`).
- `test [--release]`: Run all `tests/*.fm` and `tests/language/*.fm` files, examples, self-hosting fixed points, `self_tool`, docs, and static site verification on self-hosted `build/formula`.
- `package`: Build the release binary, stage portable `.tar.gz`/`.zip` archives with `library/`, `src/` and `examples/`, and run an extracted smoke test.
- `selfhost-test`: Check both compiler fixed points, PE32+, Modus modules, object emission and the project tool.
- `modus-tests`: Run freestanding Modus `@(test)` suites.
- `measure`: Time a million-line corpus. Use `measure --scaling` to compare worker counts on `src/driver`.
- `measure --self-build`: Check release self-build throughput on an idle host. Each binary must match the one-thread build and the installed compiler.
- `fuzz [--count N] [--seed N]`: Run deterministic crash and differential fuzzing.
- `fuzz --programs-only`: Skip mutants and stop at the first difference.
- `qualification-report <directory> --first-seed N`: Check archived reports and log digests. Add `--programs-only` for records from runs without mutants.
- `site [folder]`: Build the static site (honors `FORMULA_BIN`).
- `bench [--runs N] [--cycles] [name...]`: Build and compare programs. Use `bench --cycles --publish` on a clean revision to refresh all results.
- `readme`: Update the generated module count and benchmark summary. `check` detects stale values.
- `efi-run`: Boot EFI examples headless in QEMU/OVMF (`nix develop .#efi`).

## Language Syntax and Core Constructs

### Modules and Imports

Every `.fm` file starts with a `#module` header. All `.fm` files in one directory belong to the same module.

```formula
#module demo

add :: proc(a, b: int) -> int { return a + b }

main :: proc() {
	assert(add(20, 22) == 42)
}
```

Imports bind directories or collections:

- `#import "sub"` — relative directory `sub` (bound as `sub`).
- `alias :: #import "sub"` — explicit local alias.
- `#import "base:intrinsics"` — built-in `base:` package.
- `#import "std:binary/elf"` — built-in `library/` collection `std:`.
- `#import "formula:checker"` — built-in `src/` collection `formula:`: the compiler as a library (`formula:checker`, `formula:ir`, `formula:backend`), with no promise of stability.
- `#collection name "relative/path"` — declare a collection for the build.

A module can declare `#module_parameters(STEP: int)(TRACE := false)` after its header.
Use `counter :: #import "counter" (STEP = 2)(TRACE = true)` to supply both lists.
The first list selects an instance with its own declarations and state. Equal argument values share an instance.
The second list sets program parameters. Explicit settings must agree across imports.

### Declarations and Types

- `X :: expr` declares a compile-time constant, type, or procedure.
- `x := expr` declares a mutable variable with inferred type.
- `x: T` declares a mutable variable of type `T` with its default value.
- You cannot reassign a procedure parameter, even in a list or when unpacking a tuple. You can write a record field or a slice element. An `#expand` call binds its arguments to local variables.
- Primitive types: `bool`, `u8`, `u16`, `u32`, `u64`, `u128`, `i8`, `i16`, `i32`, `i64`, `i128`, `int`, `uint`, `uintptr`, `f32`, `f64`, `string`, `cstring`, `rawptr`, `typeid`, `any`.
- SIMD vectors: `#simd[N]T` (16-byte SSE2 vectors such as `#simd[4]u32`, `#simd[4]f32`, `#simd[2]f64`).
- Arrays and slices: fixed `[N]T`, inferred length `int.[10, 20, 30]`, enumerated `[Enum]T`, slice `[]T`, slicing `a[lo:hi]`.
- Use `len(view) == 0` to check for an empty slice. An empty slice can keep a non-null address, even after `#run`.
- An `any` keeps the concrete type in `id` and an address in `data`. A copy shares that address. Check the type before dereferencing it.
- Pointers: single pointer `^T`, multi-pointer `[^]T` (supports `p[i]`), `^volatile T`, `[^]volatile T` (stripping `volatile` requires an explicit cast).
- Systems constructs: `Atomic(T)` prelude record, saturating (`+|`, `-|`, `*|`) and checked (`+?`, `-?`, `*?`, returning `(T, bool)`) operators, `bit_set` `.first`/`.last`, `#secure x = {}`, endian `read`/`write` (`u16le`..`i64be`), `for #simd` loops, and inline `#asm(...)` procedures.
- Structs, `using`, unions, enums, bit sets, distinct types:
  - Named `struct` declarations are nominal. Unnamed `struct { ... }` types share structural identity.
  - A field such as `count: int = 1` supplies an initial value when omitted. `#this` in a field type names its record.
  - `using field: Inner` promotes fields. `#as field: Inner` permits a value or pointer conversion. Combine them with `using #as`.
  - A value conversion copies the embedded field. A pointer conversion keeps its address. Two matching paths are ambiguous.
  - A record can declare constants, types and procedures. Pass the receiver explicitly. `#poke_name Entity sum` makes `Entity.sum` visible in this module.
  - Use `#specified` after the enum backing type to require an initializer for each member.
  - Keep enum members in the range of the backing type. Module constants and bit positions use the declared numbers. Storage keeps only the backing width.
  - Inspect `type_info(T).specified` for `#specified` and `type_info(T).fields[i].is_as` for `#as`.
  - Inspect `type_info(T).fields[i].is_placed` for `#place`. The view keeps its position in the field list.
  - `#packed`, `#align(N)`, and `#raw_union` control memory layout.
  - Use `#place field;` to put the next declaration at the offset of an earlier field. The two fields share storage.
  - An alignment is a positive power of two. Alignment, padded byte size and array length must each fit in `u32`.
  - Type constructors can nest to 256 levels. Aliases retain the depth of the type they name.
  - `enum` (optional backing integer: `enum u8 { ... }`), `bit_set[Enum]`, `union { A, B }`, `union #no_nil { ... }`, `distinct T`.

### Arrays, views and updates

Choose the result type first:

- Write `values := [10, 20]` for a `[2]int`. Choose `u8.[10, 20]` for bytes.
- A slice parameter borrows the array. Pass `values` for all elements or `values[1:]` for the tail.
- `Vector{.y, .x}` means `Vector{y = y, x = x}`. Each field takes the local value with the same name. The order does not matter. If a name also matches a positional enum member, write `x = x` for the field or `Axis.x` for the enum member.
- With a fixed destination, supply exactly its length. With a slice destination, check the backing storage lifetime.
- For sparse constants, `int.[1, 3 = 7, 9]` gives five elements. Gaps start at zero. The next implicit index is four.
- For a computed array, use a fixed array or a constant range. The `yield` expression can read runtime data.
  In a constant array, an element's `#run` executes once per element that reaches it. A named constant has one value for all elements.
- For a fixed array, `first, ..tail := values` copies the tail. For an alias, use `values[1:]`.

```formula
#module motion

Row :: struct { position, velocity: int }

advance :: proc() -> int #no_alloc {
	rows := Row.[{velocity = 2}, {velocity = 3}, {velocity = 4}]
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
	return tail[0] + tail[1]
}

#assert(compiles(advance()))
#assert(!compiles(advance(1)))
#assert(#run advance() == 54)

main :: proc() {
	assert(advance() == 54)
}
```

`for rows` evaluates the collection once. A nested implicit loop shadows `it` and `it_index`. Name the outer bindings if you need both.
A Boolean loop condition runs on each iteration. A zip stops at the shortest input.
A projected column retains the row stride. Writes update the original rows. Do not pass it as a contiguous slice.

Bulk assignment requires equal lengths. Exact aliases work. Partial overlap traps before the first write.
If multiple assignments need the same old values, group them:

```formula
#module updates

main :: proc() {
	left := [1, 2, 4, 8]
	right := [5, 6, 7, 8]
	next left[:] = right[:]
	next right[:] = left[:]
	commit
	scratch: [2]int
	next right[1:3] = right[:2] + right[2:]
	commit using scratch
	assert(left[0] == 5 && right[1] == 5 && right[2] == 10)
}
```

Use disjoint destinations. Numeric slices must share one element type and length.
For shifted reads, supply one scratch element per row per slice destination. `commit` stages assignments, not side effects in called procedures.

### Search, compare or cache

- **One writable match:** `match := find &p in players where p.id == id`. Check `match != nil`. Keep the array or slice storage alive.
- **A copy or aggregate:** use `std:slice` procedures `first`, `last`, `count`, `argmin` or `argmax`. Check the presence flag on copied results. Extrema keep the first tie.
- **Repeated lookups:** call `collections.index_by(rows, key_of, storage)` with `collections.Index_Entry(Key)` slots. Check both duplicate positions on failure. Rebuild after changing keys or row order.
- **Two snapshots:** use `collections.diff_sorted` on strictly increasing keys. Keep both slices alive while reading added, removed and changed rows. Duplicate or descending keys invalidate the input.
- **Derived results:** call `collections.memo_refresh` on caller-owned nodes. Keep values immutable. Check cycles and computation errors. Equal results stop invalidation. Inspect the first changed dependency to explain a refresh.

### Type descriptors and generated code

Use `type_info(id)` for a runtime `typeid`. Check for `nil` before reading an unknown ID.
Compare `info.id` for type identity. Use `kind`, `size`, `align`, `element` and `count` for target layout.
Read `.variants` for enum names and values or union payload types. A query only in `#run` adds no runtime table.

Use `for` for uniform metadata. Use `#for` for typed access, writes or addresses. It specializes a body per constant element.
A filter can return an array or slice of `Field_Info`. Its result order determines the iteration position. `field.index` retains the declaration position.
Use a field only with its declaring type. An identical layout on another record does not grant access.

```formula
#module scores

Player :: struct { identifier: int, name: string, score: int }

editable :: proc(id: typeid) -> []Field_Info {
	return type_info(id).fields[1:]
}

update :: proc() -> int {
	player := Player{7, "Jo", 40}
	#for field in #run editable(Player) {
		#if field.type == int do player.(field) += 2
	}
	assert(player.identifier == 7)
	return player.score
}

#assert(#run update() == 42)

main :: proc() {
	assert(type_info(Player).fields[2].name == "score")
	assert(update() == 42)
}
```

Use `#if` to discard incompatible arms before checking them. Use `compiles(expr)` to probe an expression without executing it.
The probe checks omitted arguments. It can reuse a saved `#run` result. If a record layout needs a new `#run`, the probe returns false.
For `compiles(TABLE[0])`, the probe can use the array type without evaluating any elements.
If the choice of a `#if` arm or the length needs a new `#run`, the probe returns false.
If the generator must choose a whole block, return `Code` from `#code`. Names in the block resolve at the insertion site.
For a closed union, use an exhaustive switch expression. Include `nil` if the union permits it.

```formula
#module messages

Packet :: struct { left, right: u8 }
Text :: struct { bytes: string }
Message :: union { Packet, Text }

derive_decoder :: proc(id: typeid) -> Code {
	for type_info(id).fields do assert(it.type == u8)
	return #code {
		#for type_info(T).fields do output.(it) = input[it.index]
	}
}

decode :: proc($T: typeid, input: []u8) -> T {
	assert(len(input) == len(type_info(T).fields))
	output: T
	#insert derive_decoder(T)
	return output
}

payload_size :: proc(message: Message) -> int {
	return switch item in message {
	case Packet: size_of(item)
	case Text: len(item.bytes)
	case nil: 0
	}
}

main :: proc() {
	packet := decode(Packet, [3, 5])
	assert(packet.right == 5 && payload_size(packet) == 2)
}
```

### Data boundaries

For external bytes, prefer `std:encoding/wire` to copying record memory. It omits host padding.
Use `wire.Magic` for a fixed unsigned value and `wire.Order` for byte order.
On a bounded array, `@(wire.Count{"count"})` refers to an earlier unsigned field.
Use `wire.measure` before reserving space. Check the error before consuming bytes. Inspect its field, element and offset on failure.

```formula
#module packets

#import "std:encoding/wire"
#import "std:reflect"

Packet :: struct {
	@(wire.Order{.Big})
	number: u16,
	value: u32,
}

Row :: struct {
	@(reflect.Rename{"number"})
	identifier: u16,
	value: u32,
	active: bool,
}

main :: proc() {
	buffer: [6]u8
	written, failure := wire.write(buffer, Packet{7, 42})
	assert(failure.kind == .None && written == len(buffer))
	decoded, consumed, issue := wire.read(Packet, buffer[:written])
	assert(issue.kind == .None && consumed == written)
	rows := Row.[reflect.migrate(decoded, Row{active = true})]
	match := find &row in rows where row.identifier == 7
	assert(match != nil && match.active && match.value == 42)
	match.active = false
	assert(!rows[0].active)
}
```

`reflect.migrate` keeps defaults for new fields. Mark discarded source fields with `@(reflect.Drop)`.
On the destination, use `@(reflect.Convert(i32, i64){widen})` for a typed conversion. Never consume a source field twice.

For alternative formats, use `io.cursor_choice`. A soft failure restores the cursor. After a decisive prefix, call `io.cursor_cut`.
For example, after `0x`, report a malformed hexadecimal number instead of retrying decimal. The cursor keeps the furthest failure.

For quantities, import `std:math`. Write `speed := 12 * math.metre / math.second`.
Multiplication and division combine dimensions. Addition and subtraction require equal dimensions. Extract the `f64` magnitude with `.value` at the boundary.

### Ownership, tasks and compiler checks

- **Release on scope exit:** use `with handle := open(path) or_return { ... }` for a unique owner with one `@(release)` procedure in its module. Success reserves cleanup on every exit. Keep borrowed pointers inside the block, including those received through a loop binding. The same rules apply to code generated by `#for` and `#insert`.
- **Transfer ownership:** use `@(consume)` on a direct transition. Pass the unique local by value. Bind the new state from the first result, even on failure. Never consume a value reserved for cleanup.
- **Run related jobs:** call `threads.task_group_run` on a worker. Supply one slot per task. Each submitted task uses one thread. Long tasks must check `threads.task_cancelled`. Failure requests cancellation. The group joins all started threads. Inspect statuses in submission order.
- **Forbid allocation:** use `proc() #no_alloc`. The check follows helpers and rejects calls to `#allocates` procedures and unproven indirect calls.
- **Bound a call chain:** on amd64, use `@(stack_bytes = 256, no_alloc, nonblocking)`. Build to check final frames. The budget covers the longest live path. Recursion or an unknown callee can prevent proof.
- **Verify optimization:** add `#explain` after a signature. Inspect bounds checks, copies, vector widths and tails. Use `#assert_vectorized(amd64)` in an optimized build to require a transformed loop. Handwritten SIMD does not count.

### Reproduce a failure

Use `testing.expect_property(t, &example, predicate)` with a record of integer and Boolean fields up to 64 bits.
Set the seed and case count for repeatable runs. The domain predicate also applies during reduction.
Save the reported record literal as a regression case. Reduction has a bounded attempt count.

If a failure depends on external observations, record `trace.read_clock`, `trace.read_input` and `trace.read_external` in caller storage.
Keep payloads immutable. Replay checks source names and order without calling live providers. Call `trace.finish` to detect unread events.

### Procedures, Overloads, and Polymorphism

```formula
#module poly_demo

Coordinates :: struct { x, y: i32 }
Point :: struct { using coordinates: Coordinates, z: i32 }

Pair :: struct($Element: typeid) { first, second: Element }

sum_xy :: proc(point: $T/interface Coordinates) -> i32 {
	return point.x + point.y
}

first :: proc(pair: $T/interface Pair($Element)) -> Element {
	return pair.first
}

double_i32 :: proc(value: i32) -> i32 { return value * 2 }
double_int :: proc(value: int) -> int { return value * 2 }
double :: proc{double_i32, double_int}

main :: proc() {
	point := Point{{3, 4}, 5}
	assert(double(sum_xy(point)) == 14)
	assert(double(first(Pair(int){3, 4})) == 6)
}
```

- Multiple return values and named returns: `divide :: proc(a, b: int) -> (q: int, ok: bool)`.
- Polymorphism: `$T` type parameters, `struct($T: typeid)`, `where` clauses, and `$T/interface S` structural matching (including fields reachable through `using` and polymorphic templates such as `$T/interface Pair($Element)`).
  Use `where` only on polymorphic procedures and on structs and unions with parameters. Procedure types cannot carry `where`.
  Write all conditions in one comma-separated list: `where value > 0, value < 3`.
- Procedure groups: `name :: proc{a, b}` dispatches by argument types, `where`, and `$T/interface` satisfaction.
  Exact and then assignable concrete signatures take priority. Next comes the first matching polymorphic member in list order.
  An array borrowed as a slice has the lowest priority. Equal concrete matches at the best priority are ambiguous.
- Directives and built-in attributes: `#force_inline`, `#force_no_inline`, `@(private)`, `@(test)`, `@(cold)`.

### Inference and specialization

- A parameter `p: ^Position` infers the full record instance. `p.E` and `T.N` read type and value arguments.
- `$T / Position` preserves the full type, including a record with a `using` path to `Position`.
- `$T / interface Position` checks visible fields and constraints. Use `Position($E)` to expose the inferred element type.
- `Buffer(N = 4, E = int)` uses named arguments. A default can use earlier parameters.
- `#bake_arguments Buffer(N = 4)` fixes `N`. A later call fills the remaining slots. A fixed slot cannot be reassigned.
- `#modify` can change arguments or reject a specialization. The final arguments determine identity, layout, signature and `where`.
- `add :: (a, b) => a + b` infers its arguments and result. Use `#this` for recursion and an explicit closure for runtime captures.
- In `id :: proc(x: $T) -> T { return x }`, use `#bake_constants id(T = int)` to fix the inferred type.
- `#bake_arguments add(a = 10)` fixes a declared argument. `#bake_arguments(add, a = 10)` has the same effect.
- In `proc($number: T, $T: typeid)`, the compiler binds `T` before checking `number`. The arguments can appear in either order when named.
- `$value` requires a constant. `$$value` specializes a constant and keeps a runtime argument otherwise.
- `is_constant(expr)` tests for a constant without evaluating the expression. Operand errors still produce diagnostics.

### Free operators

A module can declare `operator * :: (v: Vector2, factor: f32) -> Vector2 #symmetric { ... }`.
At least one operand must be a structure. A comparison returns `bool`.
Lookup checks the caller's module and the operand modules. The result type and `#as` do not select a candidate.
`#symmetric` permits either order. An exact match wins over a widening, even in reverse order.
For equal matches, prefer the written order. Operands run once, left to right.
A free operator can widen `f32` to `f64` or an integer to a wider type that holds every source value.
For example, `u32` can widen to `i64`. Two widenings in the same order are ambiguous.
Use `v * 2`, `2 * v`, `v * 2.0` or `2.0 * v`. Convert a typed integer explicitly with `f32(value)`.
Use `operator *(v, factor)` to call the operator by name. Use `operator -(v,)` for unary minus.
Use `~` for binary exclusive OR or unary complement. `^T` is a pointer type.

- `operator += :: (v: ^Vector2, other: Vector2) { ... }` updates a writable receiver and returns no result.
- If no mutation matches, `v += other` can use `v + other`. Its result must have the receiver type.
  An ambiguous mutation is an error. An explicit `operator +=` call requires a matching mutation.
- `operator []` takes a record and a key. `operator []=` takes a pointer to the record, a key and the value.
- `table[key] += value` saves the receiver and key once. It reads the element before evaluating `value`, then updates and stores it.
- `operator *[]` takes a record pointer and a key. It returns an element pointer.
  Use it for `&table[key]`, writes to nested fields and atomic updates.
- `#poke_name Math dot_product;` extends the group and its public aliases in this importer.
  `#poke_name Hash_Table operator==;` makes the visible equality operators available to that instance's generic procedures and expansions.

### Control Flow

- Conditions and `switch` guards require one boolean value. For integers, write `count != 0`. Both `bool(count)` and `cast(bool) count` give E4133.
- `disabled: bool = nil` initializes `disabled` to `false`. A condition gives `nil` no type. Both `if nil` and `true || nil` give E4017.
- `&&` and `||` check both operands. If the left operand decides the result, evaluation skips the right operand.
  In `#assert(true || (#run tick()))`, the compiler skips `tick`. In `assert(true || (#run tick()))`, the explicit `#run` precedes the runtime assertion.
- `if cond { ... } else { ... }`, single-statement `if cond do stmt`.
- Ternary expressions: `a if cond else b` and `cond ? a : b`.
- `for i in 0..<n`, `for i in 0..=n`, `for val, idx in slice`, `for cond { ... }`, `for { ... }`.
- `switch x { case A: ... case B, C: ... case: ... }` with no implicit fallthrough.
- `for &values` binds `it` by reference. `for (&values)` copies each element. `#reverse for` starts at the end.
- Define `for_expansion :: proc(source: Collection, body: Code, flags: For_Flags) #expand { ... }` for custom iteration.
  Bind `it` and `it_index` at `#insert body`. Handle `For_Flags.POINTER` and `For_Flags.REVERSE` or reject those modes.
  Select an expansion explicitly with `for :name item, index in source`.
- Enum switches check all cases by default. Use `#partial` for a subset and `fallthrough` to enter the next case.
- `defer stmt` runs on scope exit in reverse order.
- `v := fallible() or_return` (plus `or_else`, `or_break`, `or_continue`).
  If a parameter default uses `or_return`, omitting the argument requires a compatible failure result in the calling procedure.
- `#no_bounds_check` disables bounds checks for one statement or block.

### Typed services

- Declare each service as a module-level `interface`. Pass the provider pointer first in each implementation.
- Use `#provide {Clock = &state}` around a block. Each initializer runs once before the new bindings take effect.
- Omit the contract for inferred requirements. Use `#requires(Clock)` to expose a requirement and `#requires()` to require a closed scope.
- Keep borrowed state alive for the entire call. Use `formula inspect examples/service_clock --services` to inspect the checked calls.
- For HTTPS, bind `Resolver`, `Dialer` and `Tls_Client`. Select `OpenSSL_Client` or `Native_Client` explicitly.
- For application cryptography, check `crypto.load_aws_lc` before binding the provider. Close it after the last call.
- For [text settings](https://formula.modus.systems/guide/#service-settings), use `std:encoding/config`. Look up a dotted path with `config.find` in either syntax. Validate each value before selecting a provider.
- See the [service guide](https://formula.modus.systems/guide/#typed-services) and the [provider table](https://github.com/sachahjkl/formula/blob/master/docs/README.md#standard-services).

### Implicit Context and `#run`

- `#add_context field: T = default` extends `Context`.
- Put `#add_context` and `#context_default` in the initial source. In a workspace, supply them before `workspace_begin`.
  A late declaration gives E5112. A field whose layout depends on `size_of(Context)` creates a cycle (E6185).
- Fields of `context` are read-only. Change them for a block with `push_context(field = value) { ... }`.
- Assign a whole `Context` with `context = value` to install it until the block exits.
  An expression insertion that produces the whole target follows the same rule.
- The compiler passes `context` in `r15` only through call subgraphs that read it.
- `#run expr` evaluates Formula code at compile time.
- `build --impure` runs a build script's top-level `#run` statements as native host code. Use it with executable mode and a root module without `main`. `check --impure` checks the native script for the host without running it.
- If the root has both a top-level `#run` and a `main`, both commands reject `--impure`. This also applies if `#insert` adds `main`.
- `build --emit obj` and `build --emit ir` write their requested outputs when a top-level `#run` succeeds, even without `main`.
- In an object without `main`, `entry` is an ordinary procedure. The object and a Modus module need static data for every initializer.
  If the compiler reports `E7096`, move runtime computation to a procedure the host calls.
- WebAssembly keeps `main`, exports and `@(init)` procedures. Each instance runs initialization once. The host decides when to call `main`.
- A standalone `#run { ... }` executes during checking. The block cannot read a runtime local from its caller.
- Each `#run` initializes an ordinary global or `@(static)` local on its first read, write or address operation.
- At startup, ordinary globals start at zero. Dependencies initialize before importers. Context defaults and `@(init)` procedures follow the initializers.
- Reachable globals and `@(static)` locals initialize in declaration order within each module. Nested statics initialize first.
  Declare one static at a time. Its initializer cannot use the enclosing procedure's parameters or automatic variables.
- Mark a mutable module variable with `#no_reset` to keep its last successful compile-time value at startup.
- `#compile_time` identifies compile-time execution. `#procedure` gives the current name. `#filepath` gives the remapped source directory.
- `#procedure_of_call f(expr)` selects the concrete procedure without running it or its arguments. Supply only runtime arguments to that procedure.
  A setter with no result is valid here. An expansion has no procedure address.
- In an expansion, `call := #caller_code` supplies the original call. Read `len(call.arguments)` or `call.arguments[0].text`.
  Use a constant index. Arguments keep source order and exclude omitted defaults.
- `#insert` splices a compile-time `string` or `Code` (`#code { ... }`) value.
- Use `#insert(code)` within a larger expression. An `#expand` procedure can accept `code: Code` and splice it in scope.
- `#load("path")` embeds file bytes at compile time. The path can be a string constant set by `#config`.
  The default view is `[]u8`. A string or typed slice of the same normalized path shares those bytes.
  A typed slice counts complete elements. For zero-size elements, it keeps the byte count and every element has the same address.
  Different paths have different addresses, even if the files contain the same bytes or are empty.
  Each `#run` uses its own copy. Writes leave the file and later runs unchanged.
- `#if` and `#assert` require one boolean. A direct call must return that type. To read a mutable global in `#if`, use an explicit `#run`.
- `#config(NAME, default)` reads `--define NAME=value`.
- `#config(FORMULA_BUILD_VERSION, "unknown")` gives the version and commit shown by `formula --version`. A define cannot override this string. Older compilers without this built-in key use the default when no define is set.
- `#location()` is its own `Source_Place`; `#location(name)` or `#location(module.name)` is the place of a declaration (its file, the line and column of its name, the name of a procedure).

### Typed Compile-Time Notes (`@(...)`) and `base:compiler` Introspection

Attach any compile-time constant Formula value via `@(...)` to top-level declarations (`struct`, `enum`, `union`, `distinct`, `proc`, `const`, `var`), struct fields, enum variants, or procedure parameters. Zero-sized marker structs accept shorthand `@(Json_Skip)` instead of `@(Json_Skip{})`. Multiple notes stack on separate lines or in one comma-separated `@(Json_Skip, Ui_Hidden)`.

```formula
#module notes_demo

#import "base:compiler"

Doc        :: struct { summary: string }
Json_Field :: struct { name: string, omit_empty: bool }
Json_Skip  :: struct {}

@(Doc{"Editor preferences"})
Editor_Prefs :: struct {
	@(Json_Field{name = "font_size", omit_empty = true})
	font_size: f32,

	@(Json_Skip)
	dirty_generation: u64,
}

verify :: proc() {
	doc, ok := compiler.type_note(Editor_Prefs, Doc)
	assert(ok && doc.summary == "Editor preferences")
	fields := type_info(Editor_Prefs).fields
	note, found := field_note(fields[0], Json_Field)
	assert(found && note.name == "font_size" && note.omit_empty)
	_, skipped := field_note(fields[1], Json_Skip)
	assert(skipped)
	file, start, end := compiler.type_source_span(Editor_Prefs)
	assert(len(file) > 0 && end > start)
}

#run verify()

main :: proc() {}
```

Use `typeid_of(fn)` for the type of a procedure. `typeid_of(expression)` reads the static type without running the expression.

In a `#for` over field descriptors, use `field.type.kind` or `field.owner.kind` to read the kind of the type. A selector on an enum name, such as `Color.Red`, names an enum member.

- Type metadata: `compiler.type_name(T)`, `compiler.type_note_count(T)`, `compiler.type_has_note(T, Note_Type)`, `compiler.type_note(T, Note_Type) -> (Note_Type, bool)`, `compiler.type_source_span(T) -> (file, start, end)`.
- Struct fields and procedure parameters: `fields := type_info(T).fields`, `field := fields[i]`, `field.name`, `field.type`, `type_info(field.type).name`, `field.location`, `field.notes`, `value, found := field_note(field, Note_Type)`.
- Enum variants: `compiler.enum_variant_count(E)`, `compiler.enum_variant_name(E, i)`, `compiler.enum_variant_value(E, i)`, `compiler.enum_variant_note_count(E, i)`, `compiler.enum_variant_has_note(E, i, Note_Type)`, `compiler.enum_variant_note(E, i, Note_Type) -> (Note_Type, bool)`.
- Workspace declarations: use `compiler.declaration_note_count(declaration)` for the note count and `declaration.span` for the file and byte range.

Runtime field descriptors keep note type IDs. Only the interpreter fills `field.location` and `field.note_values`.
Pass `field.location` to `compiler.error` to report an invalid annotation at its declaration.
For a string tag, call `reflect.struct_tag_lookup(field.struct_tag, key)` from `std:reflect`.

### Compile-Time `Scope`, `#scope_caller`, and `#expand` Macros

Each expansion gets its own omitted defaults. A `#run` in a default runs once for that expansion.
Neither `type_of` nor `compiles` starts the run. A default uses the bindings of its signature.
In a default, `or_return` propagates failure to the calling procedure. In the body, it ends the expanded call.
On Windows, a `windows.available` guard at the call site also covers the expanded body and its omitted defaults.

Procedures marked `#expand` (postfix `proc(...) #expand` or prefix `#expand proc(...)`) expand inline at the call site with full hygiene by default. Macro locals never shadow or mutate caller variables.
An expansion needs a caller body. A computed array at file scope cannot use an expansion's result type to check its elements, even at length zero or inside `#run`.
To access caller bindings, take a compile-time `Scope` parameter defaulted to `#scope_caller`:

```formula
#module scope_demo

combine :: proc(caller := #scope_caller) #expand {
	value := 19
	add_values(caller)
}

add_values :: proc(outer: Scope, inner := #scope_caller) #expand {
	outer.result = outer.value + inner.#local.value
}

main :: proc() {
	value := 23
	result := 0
	combine()
	assert(result == 42 && value == 23)
}
```

Rules:

- `Scope` is compile-time-only; storing it in a runtime struct or returning it from a runtime procedure is a compile error.
- `c.name` resolves upward from scope `c` through enclosing blocks and module declarations.
- `c.#local.name` checks only scope `c` itself and errors if `name` is absent from that exact block.
- `defer` inside `#expand` attaches to the caller's enclosing block (LIFO order relative to caller `defer` statements).
- `#expand` supports polymorphic `$T` parameters, value-returning `return` statements, and multi-level scope forwarding (`outer: Scope` passed to nested `#expand` calls).

### Data-Driven Calling Conventions (`std:sys/abi`, `proc #abi(Descriptor)`)

Calling conventions are compile-time `abi.Descriptor` constants in `std:sys/abi`:

- Predefined descriptors: `abi.Formula`, `abi.Contextless`, `abi.C`, `abi.SysV`, `abi.Win64`, `abi.Preserve_All`, `abi.Naked`, `abi.Interrupt`, `abi.Syscall`; for arm64, `abi.Aapcs64`, `abi.Darwin_Aapcs64` and `abi.Formula_Aapcs64`. On Apple Silicon, `abi.C` passes unnamed arguments on the stack.
- Procedure bodies and calls must use a convention for the target architecture. A procedure type or an unused foreign declaration can name a convention for another architecture.
  `typeid_of` and `#procedure_of_call` can inspect a foreign signature. Use `compiles(call)` to check whether the target accepts the call.
- Darwin arm64 calls and procedure bodies require a supported AAPCS64 layout. A custom register list can use a prefix of each standard bank if the signature fits. A register-free `abi.Naked` foreign declaration can exist without a call.
- Structural procedure type identity: two procedure types with equal canonical `abi.Descriptor` fields have the same `typeid`. `proc "win64" (u64) -> u64` and `proc #abi(abi.Win64) (u64) -> u64` are identical types.
- Custom conventions define a compile-time `abi.Descriptor` constant specifying `architecture`, `integer_arguments`, `float_arguments`, `slot_pairing` (`.Independent` or `.Shared`), `integer_returns`, `float_returns`, `preserved_registers` (`abi.Register_Set`), `shadow_space`, `stack_alignment`, `aggregate_rule`, `indirect_return_mode`, `indirect_return_register`, `indirect_return_in_return_register`, `context_mode`, `variadic_arguments_rule`, and `return_kind` (`.Return`, `.Interrupt_Return`, `.Syscall_Return`, `.Naked`).

```formula
#module conventions

#import "std:sys/abi"

cold_path :: #force_no_inline proc #abi(abi.Preserve_All) (x: u64, y: u64) -> u64 {
	return x + y
}

#assert(typeid_of(proc "win64" (u64) -> u64) == typeid_of(proc #abi(abi.Win64) (u64) -> u64))

main :: proc() -> int {
	assert(cold_path(20, 22) == 42)
	return 0
}
```

### Declaration contracts

- Initialize named results in the signature, as in `-> (count: int = 0, ok: bool = false)`.
  A partial return replaces the leading results. A bare return keeps the current values.
- Use `#must` after the signature to require all results. `@(require_results)` permits an explicit discard with `_`.
- `#deprecated "use newer"` warns at the call (`A0005`). `#no_context` selects `proc "contextless"`.
- Mark a scoped builder with `@(scoped)`. Use its call as the entire condition of an `if` block.
  Nest that block inside other conditions. Use `#expand` and `defer` for the cleanup.
- Mark an owning struct with `@(unique)`. Borrow a local by address. Mark the cleanup procedure with
  `@(release)` and register `defer destroy(&value)` immediately. To transfer a local to the caller, return it without registering cleanup.
- Mark an initializer that writes an owner through a pointer with `@(acquire)`. Pass the local address in any argument position.
  If the initializer returns a boolean, check it before registering cleanup. A failed initialization needs no release.
  A `defer { ... }` block must release the owner on every path.
- Mark a record that keeps text with `@(retained)`. Clone a `@(temporary)` result such as `format.temp` into the owner's allocator before storing it.
  These local checks do not track pointer aliases or infer temporary results through unmarked wrappers.
- Mark blocking operations with `@(blocking)`. A `@(nonblocking)` procedure cannot call them through helpers.
  The standard library marks `os.stat` and `os.lstat`. Other operations need explicit contracts.
- Mark file operations with `@(filesystem)`. Mark an entry that forbids file access with `@(no_filesystem)`.
  The checker rejects calls to file operations and calls whose effects it cannot verify.
  An unresolved callback or a bounds failure handler can prevent verification. Blocking is independent of file access.
  The checker verifies a synchronous callback at each direct call. If `relay` calls its parameter,
  `relay(cached)` can pass while `relay(read_file)` fails. These calls do not prove a contract on `relay` itself.
- Mark a state provider with `@(active)` and its users with `@(requires_active)`. The provider must establish the actual state.
  The compiler checks the call chain. At runtime, it checks the selected Formula callback on entry.

### C FFI and `#c_vararg`

On Linux, name the library and calling convention once. Use `...` for extra C arguments:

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

- A `#foreign` alias applies to its file. An active top-level `#if` can supply the alias or a library path before or after the block.
  If the alias is missing, expect E6060. A path must name a string constant (E6057).
- For Linux amd64 executables, use a SONAME without a directory. Formula checks libc, libm, libdl and libpthread against glibc 2.28.
  `target.GLIBC_MINIMUM` is independent of the kernel version in `target.OS_MINIMUM`.
  If the program uses `std:threads` with system imports, pass `--define THREADS_PTHREAD=true`.
- All `#c_vararg` parameter forms (`#c_vararg args: ..any`, `args: ..#c_vararg any`, `args: #c_vararg ..any`, and `...` shorthand) produce the same canonical procedure type.
- The backend automatically promotes `f32` to `f64` in C variadic calls, sets `al = xmm_count` on SysV AMD64, and mirrors XMM arguments into paired integer registers on Win64.
- Pass a typed `i128` or `u128` to match C's `__int128` or `unsigned __int128`. Untyped integers must fit in `int`.
  SysV AMD64, Darwin arm64 and Win64 preserve all 128 bits. On Win64, use a C compiler that supports `__int128`.
  If the calling convention does not support a 128-bit variadic argument, the checker reports E4006.

## Build Programs (`build.fm`) and Output Formats

Formula builds executables, objects, and OS modules through Formula programs run with `formula build build.fm`:

1. Create a workspace with `w := compiler.workspace_create()`. Pass `{system = .Freestanding, mode = .Modify, collections = {{name = "x", folder = "y"}}}` to set its options.
2. Use `result := compiler.workspace_compile(w, "program.fm")` to compile the source. In `.Add` mode, `formula build` checks exports but can skip unused procedure bodies in dependencies. Use `workspace_check` to check all concrete bodies without emitting code. Read `result.ok` and `result.diagnostics` to check the outcome.
3. To receive messages, call `compiler.workspace_begin(w, "program.fm")`. If it returns `true`, call `compiler.message_next(w)` until `message.kind == .Complete`. Read `message.declaration` on `.Parsed` and `.Typechecked`. Read `message.phase` on `.Phase`. On `.Complete`, check `message.result.ok` and read `message.result.diagnostics`.

   Use `compiler.code_add(w, source)` to add source to the root module. Check its return value.
   Before `workspace_begin`, the source joins the initial input. During checking, additions wait until `.Typechecked_All`.
   From `.Generated_All` onward, `code_add` returns `false`.

4. After a successful compile, emit the target binary with no external assembler or linker:
   - **Linux static ELF64**: `elf.write(w, "main", "out")` (`std:binary/elf`).
   - **Linux dynamic ELF64**: `elf.write_dynamic(w, "main", "out", libs, interpreter, rpath)` (`std:binary/elf`, `procedures = nil` auto-discovers referenced foreign symbols).
   - **Linux relocatable ELF64 object (`.o`)**: `elf.write_object(w, "out.o", "main")` (omit `entry` or pass `""` for library mode).
   - **Windows PE32+ executable (`.exe`)**: `pe.write_windows(w, "main", pe.SUBSYSTEM_WINDOWS_CUI, nil, "app.exe")` (`std:binary/pe`, from a build run with `--target windows`). Each import comes from the DLL of its `#foreign` block. Use one kind per DLL export: procedure or variable. A variable must be available at the Windows minimum. A last argument `pe.Program_Identity{name = "app", title = "App", version = {1, 0, 0, 0}, icon = images[:]}` writes the icon (PNG images or an `.ico` file), the version strings and the manifest; `pe.resources_layout(identity)` gives the error of a bad icon.
   - **Windows relocatable COFF object (`.obj`)**: `pe.write_object(w, "app.obj", "main")` (or `pe.file_object(w, entry)`; omit `entry` for library mode, linkable with `lld-link` or MSVC `link.exe`; a last argument `identity` adds `.rsrc$01` and `.rsrc$02`). Use one kind per imported linker symbol.
   - **UEFI PE32+ application (`.efi`)**: `pe.write(w, "efi_main", bindings, "out.efi")` (`std:binary/pe`). Create the workspace with `{system = .Freestanding}`. EFI images cannot import variables.
   - **Modus `.module` image**: `module_image.write(w, "entry", "Description.")` (`std:binary/module_image`) and optional host Linux wrapper `wrapper.write(w, file, "out")` (`std:binary/elf/wrapper`).

A result exposes `declarations`, `inputs`, `modifications`, `procedures`, `foreign_imports`, and `output`. Diagnostics include related notes. Use `compiler.has_attribute(declaration, name)` to test an attribute. Use `compiler.fields(declaration.type)` to inspect fields of a checked type.

In `.Modify` mode, edit the current declaration before the next `message_next` call.
On `.Parsed`, use `compiler.declaration_remove` or `compiler.declaration_replace`.
On `.Parsed` or `.Typechecked`, use `compiler.body_replace` to change a procedure body.
If an edit fails, read `compiler.modification_refusal(w)`.

## Rules and Common Pitfalls

- **Integer constants**: two untyped constants compute on signed 128-bit words. `~3` gives `-4`. Use `~u8(3)` for an eight-bit mask.
- **Ordering**: for `min`, `max`, `clamp` and `abs`, an implicit destination checks every argument. An explicit conversion uses the result. `u8(min(256, 1))` gives `1`.
- **Numeric inference**: a later operand can give an untyped number its type, including at file scope. With `scale: f32`, `2.0 * scale` has type `f32`.
- **Floating-point range**: an untyped integer must fit before rounding. The largest `u128` fits in `f64` and exceeds the range of `f32`.
- **Rotations**: `<<<` and `>>>` rotate left and right at shift precedence. The unsigned count wraps at the operand width. `u8(0x81) <<< 9` gives `3`.
- **Division**: `half: f32 = 1 / 2` gives `0.5`. In `f32(1 / 2)`, integer division gives zero before conversion. Use `f32(1.0 / 2)` for `0.5`.
- **Explicit conversions**: use `int(x)`, `u32(x)` or `f64(x)` to change a type in an ordinary call or assignment. Use `transmute(T)x` to preserve the bits.
- **Initialization**: `x: T` applies field defaults. Other fields start at zero. If you use `x: T = ---`, write the value before reading it.
- **Read-only `context`**: never assign `context.field = v`; open a `push_context(field = v) { ... }` block.
- **Explicit errors**: mark the error enum with `@(error)` and give success a named zero. For `(int, Count_Error)`, use `return count` for success and `return 0, .Invalid` for failure. A call that supplies both results forwards its error. Use `or_return` to propagate a failure. For `(value, ok)`, always supply the Boolean. Use `_` to discard an error explicitly.
- **Memory**: use stack buffers or explicit allocation calls. Copying a slice keeps shared storage. Keep that storage live, including across calls and until concurrent users finish.
- **Bounds checks**: a direct constant index into a fixed array can be rejected at compile time. An out-of-range runtime array or slice index traps unless bounds checks are disabled. The check does not validate the backing address.
- **Memory reference**: see the guide for [storage and lifetimes](https://formula.modus.systems/guide/#storage-and-lifetimes), [aliasing](https://formula.modus.systems/guide/#aliasing), [shared memory](https://formula.modus.systems/guide/#concurrency), and [failure kinds](https://formula.modus.systems/guide/#failure-kinds).
- **Naming**: use complete English words in Formula procedures, parameters, fields, and locals (`descriptor`, `buffer`, `timestamp`, `memory`) instead of terse abbreviations (`fd`, `buf`, `ts`, `mem`); keep foreign ABI names only in platform binding modules.
- **Compiler test files (`formula test`)**, tests as code:
  - `@(test) test_add :: proc(t: ^testing.T) { testing.expect_value(t, add(1, 2), 3) }` (`#import "std:testing"`; each mode runs it)
  - `testing.expect_trap(t, proc() { _ = divide(0) }, "division by zero", testing.place_below(#location(divide), 1))`: the body runs in a child process and must call the handler of the context with that message from the first line of the body of `divide`
  - ``x := nope // expected-error: `nope` is not declared`` on the line of the error, with a line `// ^` (or `// ^~~~` for the span) below it for the column, or `, column: N`; then `// expected-note: help: did you mean \`count\`?` lines for the notes that the error must have; each error needs its annotation and each annotation its error
  - `// expected-warning: the code after \`return\` never runs` on the line of a warning, with the same attributes: each warning needs its annotation, and a file with warnings and no error still runs its tests
  - `@(test, fault = "why")`: a known fault of a test, which must still fail; in a negative test `, fault: why` marks an error of today that must go and `, missing: why` an error that must exist and is missing today: the errors must be the plain and `fault` annotations exactly, and once they are the plain and `missing` ones the runner says to remove the marks
  - `, line: +1` names the line below the annotation, for an error at the end of the file
  - `// ir release: = Trap "division by zero"` above a procedure (`ir`, `ir debug`, `ir release`, with ` not` for a negative pattern, `{{.*}}` for any text); `formula test --write-ir` writes the current IR into the patterns
  - `#+build linux` keeps a file to Linux

## Reference Index

Compiler-generated documentation for all 5 `base:` packages and `std:` modules lives at `https://formula.modus.systems/ref/`:

- Guide: [https://formula.modus.systems/guide/](https://formula.modus.systems/guide/)
- Reference index: [https://formula.modus.systems/ref/](https://formula.modus.systems/ref/)
- Engineering notes: [https://formula.modus.systems/notes/](https://formula.modus.systems/notes/)
- Sources & Credits: [https://formula.modus.systems/sources/](https://formula.modus.systems/sources/)

Built-in packages (`base:`):

- `base:builtin`: [https://formula.modus.systems/ref/base/builtin/](https://formula.modus.systems/ref/base/builtin/)
- `base:compiler`: [https://formula.modus.systems/ref/base/compiler/](https://formula.modus.systems/ref/base/compiler/)
- `base:intrinsics`: [https://formula.modus.systems/ref/base/intrinsics/](https://formula.modus.systems/ref/base/intrinsics/)
- `base:runtime`: [https://formula.modus.systems/ref/base/runtime/](https://formula.modus.systems/ref/base/runtime/)
- `base:target`: [https://formula.modus.systems/ref/base/target/](https://formula.modus.systems/ref/base/target/)

Standard library packages (`std:` / `library/`):

Freestanding core (no OS imports — pure `#run`, Linux, Windows, UEFI, Modus):

- `std:archive/sevenz`: [https://formula.modus.systems/ref/std/archive/sevenz/](https://formula.modus.systems/ref/std/archive/sevenz/)
- `std:archive/tar`: [https://formula.modus.systems/ref/std/archive/tar/](https://formula.modus.systems/ref/std/archive/tar/)
- `std:archive/zip`: [https://formula.modus.systems/ref/std/archive/zip/](https://formula.modus.systems/ref/std/archive/zip/)
- `std:bytes`: [https://formula.modus.systems/ref/std/bytes/](https://formula.modus.systems/ref/std/bytes/)
- `std:collections`: [https://formula.modus.systems/ref/std/collections/](https://formula.modus.systems/ref/std/collections/)
- `std:command_line`: [https://formula.modus.systems/ref/std/command_line/](https://formula.modus.systems/ref/std/command_line/)
- `std:compress`: [https://formula.modus.systems/ref/std/compress/](https://formula.modus.systems/ref/std/compress/)
- `std:compress/bzip2`: [https://formula.modus.systems/ref/std/compress/bzip2/](https://formula.modus.systems/ref/std/compress/bzip2/)
- `std:compress/deflate`: [https://formula.modus.systems/ref/std/compress/deflate/](https://formula.modus.systems/ref/std/compress/deflate/)
- `std:compress/gzip`: [https://formula.modus.systems/ref/std/compress/gzip/](https://formula.modus.systems/ref/std/compress/gzip/)
- `std:compress/lz4`: [https://formula.modus.systems/ref/std/compress/lz4/](https://formula.modus.systems/ref/std/compress/lz4/)
- `std:compress/lzma`: [https://formula.modus.systems/ref/std/compress/lzma/](https://formula.modus.systems/ref/std/compress/lzma/)
- `std:compress/ppmd`: [https://formula.modus.systems/ref/std/compress/ppmd/](https://formula.modus.systems/ref/std/compress/ppmd/)
- `std:compress/xz`: [https://formula.modus.systems/ref/std/compress/xz/](https://formula.modus.systems/ref/std/compress/xz/)
- `std:compress/zlib`: [https://formula.modus.systems/ref/std/compress/zlib/](https://formula.modus.systems/ref/std/compress/zlib/)
- `std:crypto`: [https://formula.modus.systems/ref/std/crypto/](https://formula.modus.systems/ref/std/crypto/)
- `std:crypto/aes`: [https://formula.modus.systems/ref/std/crypto/aes/](https://formula.modus.systems/ref/std/crypto/aes/)
- `std:crypto/chacha20poly1305`: [https://formula.modus.systems/ref/std/crypto/chacha20poly1305/](https://formula.modus.systems/ref/std/crypto/chacha20poly1305/)
- `std:crypto/ed25519`: [https://formula.modus.systems/ref/std/crypto/ed25519/](https://formula.modus.systems/ref/std/crypto/ed25519/)
- `std:crypto/hkdf`: [https://formula.modus.systems/ref/std/crypto/hkdf/](https://formula.modus.systems/ref/std/crypto/hkdf/)
- `std:crypto/hmac`: [https://formula.modus.systems/ref/std/crypto/hmac/](https://formula.modus.systems/ref/std/crypto/hmac/)
- `std:crypto/legacy/md5`: [https://formula.modus.systems/ref/std/crypto/legacy/md5/](https://formula.modus.systems/ref/std/crypto/legacy/md5/)
- `std:crypto/legacy/sha1`: [https://formula.modus.systems/ref/std/crypto/legacy/sha1/](https://formula.modus.systems/ref/std/crypto/legacy/sha1/)
- `std:crypto/minisign2`: [https://formula.modus.systems/ref/std/crypto/minisign2/](https://formula.modus.systems/ref/std/crypto/minisign2/)
- `std:crypto/sha256`: [https://formula.modus.systems/ref/std/crypto/sha256/](https://formula.modus.systems/ref/std/crypto/sha256/)
- `std:crypto/sha512`: [https://formula.modus.systems/ref/std/crypto/sha512/](https://formula.modus.systems/ref/std/crypto/sha512/)
- `std:crypto/slh_dsa`: [https://formula.modus.systems/ref/std/crypto/slh_dsa/](https://formula.modus.systems/ref/std/crypto/slh_dsa/)
- `std:crypto/x25519`: [https://formula.modus.systems/ref/std/crypto/x25519/](https://formula.modus.systems/ref/std/crypto/x25519/)
- `std:encoding/base`: [https://formula.modus.systems/ref/std/encoding/base/](https://formula.modus.systems/ref/std/encoding/base/)
- `std:encoding/config`: [https://formula.modus.systems/ref/std/encoding/config/](https://formula.modus.systems/ref/std/encoding/config/)
- `std:encoding/json`: [https://formula.modus.systems/ref/std/encoding/json/](https://formula.modus.systems/ref/std/encoding/json/)
- `std:encoding/wire`: [https://formula.modus.systems/ref/std/encoding/wire/](https://formula.modus.systems/ref/std/encoding/wire/)
- `std:format`: [https://formula.modus.systems/ref/std/format/](https://formula.modus.systems/ref/std/format/)
- `std:geometry`: [https://formula.modus.systems/ref/std/geometry/](https://formula.modus.systems/ref/std/geometry/)
- `std:handles`: [https://formula.modus.systems/ref/std/handles/](https://formula.modus.systems/ref/std/handles/)
- `std:hash`: [https://formula.modus.systems/ref/std/hash/](https://formula.modus.systems/ref/std/hash/)
- `std:hash/blake3`: [https://formula.modus.systems/ref/std/hash/blake3/](https://formula.modus.systems/ref/std/hash/blake3/)
- `std:io`: [https://formula.modus.systems/ref/std/io/](https://formula.modus.systems/ref/std/io/)
- `std:lang/lexer`: [https://formula.modus.systems/ref/std/lang/lexer/](https://formula.modus.systems/ref/std/lang/lexer/)
- `std:lang/parser`: [https://formula.modus.systems/ref/std/lang/parser/](https://formula.modus.systems/ref/std/lang/parser/)
- `std:log`: [https://formula.modus.systems/ref/std/log/](https://formula.modus.systems/ref/std/log/)
- `std:math`: [https://formula.modus.systems/ref/std/math/](https://formula.modus.systems/ref/std/math/)
- `std:media/audio`: [https://formula.modus.systems/ref/std/media/audio/](https://formula.modus.systems/ref/std/media/audio/)
- `std:media/canvas`: [https://formula.modus.systems/ref/std/media/canvas/](https://formula.modus.systems/ref/std/media/canvas/)
- `std:media/color`: [https://formula.modus.systems/ref/std/media/color/](https://formula.modus.systems/ref/std/media/color/)
- `std:media/font`: [https://formula.modus.systems/ref/std/media/font/](https://formula.modus.systems/ref/std/media/font/)
- `std:media/image`: [https://formula.modus.systems/ref/std/media/image/](https://formula.modus.systems/ref/std/media/image/)
- `std:media/image/bmp`: [https://formula.modus.systems/ref/std/media/image/bmp/](https://formula.modus.systems/ref/std/media/image/bmp/)
- `std:media/image/jpeg`: [https://formula.modus.systems/ref/std/media/image/jpeg/](https://formula.modus.systems/ref/std/media/image/jpeg/)
- `std:media/image/png`: [https://formula.modus.systems/ref/std/media/image/png/](https://formula.modus.systems/ref/std/media/image/png/)
- `std:media/image/ppm`: [https://formula.modus.systems/ref/std/media/image/ppm/](https://formula.modus.systems/ref/std/media/image/ppm/)
- `std:media/image/qoi`: [https://formula.modus.systems/ref/std/media/image/qoi/](https://formula.modus.systems/ref/std/media/image/qoi/)
- `std:memory`: [https://formula.modus.systems/ref/std/memory/](https://formula.modus.systems/ref/std/memory/)
- `std:net/address`: [https://formula.modus.systems/ref/std/net/address/](https://formula.modus.systems/ref/std/net/address/)
- `std:net/websocket`: [https://formula.modus.systems/ref/std/net/websocket/](https://formula.modus.systems/ref/std/net/websocket/)
- `std:path`: [https://formula.modus.systems/ref/std/path/](https://formula.modus.systems/ref/std/path/)
- `std:random`: [https://formula.modus.systems/ref/std/random/](https://formula.modus.systems/ref/std/random/)
- `std:reflect`: [https://formula.modus.systems/ref/std/reflect/](https://formula.modus.systems/ref/std/reflect/)
- `std:simd`: [https://formula.modus.systems/ref/std/simd/](https://formula.modus.systems/ref/std/simd/)
- `std:slice`: [https://formula.modus.systems/ref/std/slice/](https://formula.modus.systems/ref/std/slice/)
- `std:sort`: [https://formula.modus.systems/ref/std/sort/](https://formula.modus.systems/ref/std/sort/)
- `std:strings`: [https://formula.modus.systems/ref/std/strings/](https://formula.modus.systems/ref/std/strings/)
- `std:sync`: [https://formula.modus.systems/ref/std/sync/](https://formula.modus.systems/ref/std/sync/)
- `std:sys/abi`: [https://formula.modus.systems/ref/std/sys/abi/](https://formula.modus.systems/ref/std/sys/abi/)
- `std:sys/c`: [https://formula.modus.systems/ref/std/sys/c/](https://formula.modus.systems/ref/std/sys/c/)
- `std:temporal`: [https://formula.modus.systems/ref/std/temporal/](https://formula.modus.systems/ref/std/temporal/)
- `std:testing`: [https://formula.modus.systems/ref/std/testing/](https://formula.modus.systems/ref/std/testing/)
- `std:text/glob`: [https://formula.modus.systems/ref/std/text/glob/](https://formula.modus.systems/ref/std/text/glob/)
- `std:text/output`: [https://formula.modus.systems/ref/std/text/output/](https://formula.modus.systems/ref/std/text/output/)
- `std:text/strconv`: [https://formula.modus.systems/ref/std/text/strconv/](https://formula.modus.systems/ref/std/text/strconv/)
- `std:text/unicode`: [https://formula.modus.systems/ref/std/text/unicode/](https://formula.modus.systems/ref/std/text/unicode/)
- `std:text/utf8`: [https://formula.modus.systems/ref/std/text/utf8/](https://formula.modus.systems/ref/std/text/utf8/)

Executable and system formats:

- `std:binary/elf`: [https://formula.modus.systems/ref/std/binary/elf/](https://formula.modus.systems/ref/std/binary/elf/)
- `std:binary/elf/wrapper`: [https://formula.modus.systems/ref/std/binary/elf/wrapper/](https://formula.modus.systems/ref/std/binary/elf/wrapper/)
- `std:binary/module_image`: [https://formula.modus.systems/ref/std/binary/module_image/](https://formula.modus.systems/ref/std/binary/module_image/)
- `std:binary/pe`: [https://formula.modus.systems/ref/std/binary/pe/](https://formula.modus.systems/ref/std/binary/pe/)

Host OS:

- `std:net/http`: [https://formula.modus.systems/ref/std/net/http/](https://formula.modus.systems/ref/std/net/http/)
- `std:net/socket`: [https://formula.modus.systems/ref/std/net/socket/](https://formula.modus.systems/ref/std/net/socket/)
- `std:net/tls`: [https://formula.modus.systems/ref/std/net/tls/](https://formula.modus.systems/ref/std/net/tls/)
- `std:net/tls/openssl`: [https://formula.modus.systems/ref/std/net/tls/openssl/](https://formula.modus.systems/ref/std/net/tls/openssl/)
- `std:os`: [https://formula.modus.systems/ref/std/os/](https://formula.modus.systems/ref/std/os/)
- `std:services/clock`: [https://formula.modus.systems/ref/std/services/clock/](https://formula.modus.systems/ref/std/services/clock/)
- `std:services/crypto`: [https://formula.modus.systems/ref/std/services/crypto/](https://formula.modus.systems/ref/std/services/crypto/)
- `std:services/environment`: [https://formula.modus.systems/ref/std/services/environment/](https://formula.modus.systems/ref/std/services/environment/)
- `std:services/filesystem`: [https://formula.modus.systems/ref/std/services/filesystem/](https://formula.modus.systems/ref/std/services/filesystem/)
- `std:services/io`: [https://formula.modus.systems/ref/std/services/io/](https://formula.modus.systems/ref/std/services/io/)
- `std:services/logging`: [https://formula.modus.systems/ref/std/services/logging/](https://formula.modus.systems/ref/std/services/logging/)
- `std:services/network`: [https://formula.modus.systems/ref/std/services/network/](https://formula.modus.systems/ref/std/services/network/)
- `std:services/process`: [https://formula.modus.systems/ref/std/services/process/](https://formula.modus.systems/ref/std/services/process/)
- `std:services/random`: [https://formula.modus.systems/ref/std/services/random/](https://formula.modus.systems/ref/std/services/random/)
- `std:services/scheduler`: [https://formula.modus.systems/ref/std/services/scheduler/](https://formula.modus.systems/ref/std/services/scheduler/)
- `std:testing/faults`: [https://formula.modus.systems/ref/std/testing/faults/](https://formula.modus.systems/ref/std/testing/faults/)
- `std:testing/simulation/allocation`: [https://formula.modus.systems/ref/std/testing/simulation/allocation/](https://formula.modus.systems/ref/std/testing/simulation/allocation/)
- `std:testing/simulation/clock`: [https://formula.modus.systems/ref/std/testing/simulation/clock/](https://formula.modus.systems/ref/std/testing/simulation/clock/)
- `std:testing/simulation/environment`: [https://formula.modus.systems/ref/std/testing/simulation/environment/](https://formula.modus.systems/ref/std/testing/simulation/environment/)
- `std:testing/simulation/filesystem`: [https://formula.modus.systems/ref/std/testing/simulation/filesystem/](https://formula.modus.systems/ref/std/testing/simulation/filesystem/)
- `std:testing/simulation/logging`: [https://formula.modus.systems/ref/std/testing/simulation/logging/](https://formula.modus.systems/ref/std/testing/simulation/logging/)
- `std:testing/simulation/network`: [https://formula.modus.systems/ref/std/testing/simulation/network/](https://formula.modus.systems/ref/std/testing/simulation/network/)
- `std:testing/simulation/process`: [https://formula.modus.systems/ref/std/testing/simulation/process/](https://formula.modus.systems/ref/std/testing/simulation/process/)
- `std:testing/simulation/random`: [https://formula.modus.systems/ref/std/testing/simulation/random/](https://formula.modus.systems/ref/std/testing/simulation/random/)
- `std:testing/simulation/scheduler`: [https://formula.modus.systems/ref/std/testing/simulation/scheduler/](https://formula.modus.systems/ref/std/testing/simulation/scheduler/)
- `std:sys/dynlib`: [https://formula.modus.systems/ref/std/sys/dynlib/](https://formula.modus.systems/ref/std/sys/dynlib/)
- `std:sys/linux`: [https://formula.modus.systems/ref/std/sys/linux/](https://formula.modus.systems/ref/std/sys/linux/)
- `std:sys/modus`: [https://formula.modus.systems/ref/std/sys/modus/](https://formula.modus.systems/ref/std/sys/modus/)
- `std:sys/posix`: [https://formula.modus.systems/ref/std/sys/posix/](https://formula.modus.systems/ref/std/sys/posix/)
- `std:sys/windows`: [https://formula.modus.systems/ref/std/sys/windows/](https://formula.modus.systems/ref/std/sys/windows/)
- `std:threads`: [https://formula.modus.systems/ref/std/threads/](https://formula.modus.systems/ref/std/threads/)
- `std:trace`: [https://formula.modus.systems/ref/std/trace/](https://formula.modus.systems/ref/std/trace/)
