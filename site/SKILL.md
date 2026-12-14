---
name: formula
description: Write, check, compile, test, and build programs in the Formula programming language (data-oriented types, read-only context, #run metaprogramming, @(...) typed notes, #expand macros with Scope, proc #abi(Descriptor), and direct ELF64/PE32+/COFF/Modus emission).
---

# Formula Programming Language

Formula is a low-level, data-oriented systems programming language with explicit memory, a read-only `context`, `#run` compile-time execution, typed `@(...)` notes, hygienic `#expand` macros with `Scope`, data-driven calling conventions (`std:sys/abi`), and programmable build workspaces. The primary compiler lives in `src/` in pure Formula and reaches cryptographic self-hosting fixed points (`debug-1 == debug-2` -> `build/formula-debug` and `release-1 == release-2` -> `build/formula`).

## Quick Start

Build the self-hosted `formula` compiler with Nix or use an installed release binary:

```bash
nix build .#default
./result/bin/formula --version
./result/bin/formula check hello.fm
./result/bin/formula run hello.fm
./result/bin/formula test tests
```

For repository development inside `nix develop`, build and run the pure-Formula project tool (`./build/formulatool`):

```bash
nix develop
./build/formulatool test
./build/formulatool test --release
```

## CLI Reference

### Self-Hosted Compiler (`formula`)

The global flags (`--color`, `--format`, `--threads`, `-q`, `-v`) come before or after the command. The flags of a command come after its name: `formula build app.fm --release`. `formula --help` lists the commands and `formula <command> --help` the flags of one.

| Option | Purpose |
|---|---|
| `-O`, `--release` | Enable release optimizations (inlining, SROA, GVN, LICM, SSE2/SLP vectorization, tail-call elimination, register allocation). |
| `--no-simd` | Disable implicit SIMD and XMM instructions (required for OS kernels). |
| `--target linux\|windows\|modus\|linux-amd64\|linux-arm64\|windows-amd64\|modus-amd64\|freestanding-wasm64p32` | Select the system, or the system and the architecture (`--target=...` also accepted). A system alone takes the architecture of the host. A build for `linux-arm64` runs each stage up to the allocation of the registers and its verifier, then stops with the exit code 3: arm64 has no instruction selection yet. |
| `--os-minimum <version>` | The oldest system that the program supports, read as `target.OS_MINIMUM`: Windows `10.0.<build>`, 10.0.17763 by default, or Linux `<major>.<minor>`, 4.18 by default. A use of a procedure that only a newer Windows exports needs a guard. |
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
| `formula test <file\|dir> [--mode both\|debug\|release] [--write-ir]` | Run one `.fm` test file or every `.fm` test file in a directory, in debug and in release (`--mode` picks one): `@(test)` procedures, `// expected-error:` annotations, `// ir:` patterns (`--write-ir` writes the current IR into them). |
| `formula docs <target> [--private]` | Emit JSON API documentation for a module directory or `base:` package. |
| `formula ir <file> [proc]` | Print SSA IR per procedure (debug or `--release`). |
| `formula measure <file> [--trace <file.json>]` | Print compile time per compiler phase; `--trace` writes a Perfetto trace of the phases and of each procedure. |
| `formula fmt <path...> [--check] [-w]` | Format source files. |
| `formula upgrade` | Install a signed release. |
| `formula completion bash\|zsh\|fish\|powershell` | Print the completion script of a shell. |
| `formula report <root> [-o <path>]` | Reduce a program that gives an internal error of the compiler to a small case that gives the same error, and write it. |
| `formula --version` | Print the compiler version and build identity. |

The commands `tokens` (token spans as JSON), `code` (machine code in hexadecimal), `pins` and `lpf` (the language provider) serve the project tool, the site and the editors; the help does not list them.

### Project Tool (`./build/formulatool <command>`)

Compiled from `tools/formulatool/`. `--help` lists each command, `<command> --help` its flags, and `--root <folder>` names the repository (`.` by default):

- `check`: Validate `CHANGELOG.md`, `changelog.d/` fragments, `ROADMAP.md`, `library/` `Allocator` API rules (`stdlib_api_check`), and repository hygiene (`repo_hygiene_check`).
- `build [--release]`: Bootstrap the zero-C seed and pure-Formula fixed points (`build/formula-debug` and `build/formula`).
- `test [--release]`: Run all `tests/*.fm` and `tests/language/*.fm` files, examples, self-hosting fixed points, `self_tool`, docs, and static site verification on self-hosted `build/formula`.
- `package`: Build the release binary, stage portable `.tar.gz`/`.zip` archives with `library/`, `src/` and `examples/`, and run an extracted smoke test.
- `selfhost-test`: Check both compiler fixed points, PE32+, Modus modules, object emission and the project tool.
- `modus-tests`: Run freestanding Modus `@(test)` suites.
- `measure`: Time a million-line corpus. Use `measure --scaling` to compare worker counts on `src/driver`.
- `fuzz [--count N] [--seed N]`: Run deterministic crash and differential fuzzing.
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

main :: proc() -> int {
	assert(add(20, 22) == 42)
	return 0
}
```

Imports bind directories or collections:

- `#import "sub"` — relative directory `sub` (bound as `sub`).
- `alias :: #import "sub"` — explicit local alias.
- `#import "base:intrinsics"` — built-in `base:` package.
- `#import "std:binary/elf"` — built-in `library/` collection `std:`.
- `#import "formula:checker"` — built-in `src/` collection `formula:`: the compiler as a library (`formula:checker`, `formula:ir`, `formula:backend`), with no promise of stability.
- `#collection name "relative/path"` — declare a collection for the build.

### Declarations and Types

- `X :: expr` declares a compile-time constant, type, or procedure.
- `x := expr` declares a mutable variable with inferred type.
- `x: T` declares a zero-initialized mutable variable of type `T`.
- Primitive types: `bool`, `u8`, `u16`, `u32`, `u64`, `u128`, `i8`, `i16`, `i32`, `i64`, `i128`, `int`, `uint`, `uintptr`, `f32`, `f64`, `string`, `cstring`, `rawptr`, `typeid`, `any`.
- SIMD vectors: `#simd[N]T` (16-byte SSE2 vectors such as `#simd[4]u32`, `#simd[4]f32`, `#simd[2]f64`).
- Arrays and slices: fixed `[N]T`, inferred length `int.[10, 20, 30]`, enumerated `[Enum]T`, slice `[]T`, slicing `a[lo:hi]`.
- In `for values { ... }`, use `it` for the element and `it_index` for the index. Use explicit names for nested loops.
- Use `points: [2]Point = [.{x = 1}, .{x = 2}]` with a known destination. Use `squares := int.[for i in 0..<16 yield i*i]` for constant bounds. Split a fixed array with `first, ..rest := squares`.
- In `for positions, velocities { it.0 += it.1 * dt }`, the shortest input determines the length. A field projection such as `players[:].health` aliases its rows and retains their stride.
- Use `dst[:] = a[:] * scale + b[:]` for equal lengths. Exact aliases work. Partial overlap traps before the first write.
- Use `#assert(!compiles(expr))` to check a rejected expression without running it. Use `proc() #no_alloc` to reject calls that reach `#allocates` or unknown indirect targets.
- A generator can return a `Code` value from `#code { ... }`. Use `#insert derive_decoder(Packet)` to check the selected block in the caller's scope.
- With `#import "std:math"`, use `speed := 12 * math.metre / math.second`. Addition and subtraction require equal dimensions.
- Use `type_info(T).fields` and `type_info(T).variants` at runtime or in `#run`. Use `#for field in type_info(T).fields` for typed access with `value.(field)`.
- Use `match := find &p in players where p.id == id` to borrow the first match. Check for `nil` before writing. Keep the backing storage alive.
- Group `next left = right` and `next right = left` on separate lines. End with `commit`. For cross-row reads, use `commit using scratch[:]`. Destinations must be disjoint.
- Use `with handle := open(path) or_return { ... }` for a unique owner with one visible `@(release)` procedure. Do not consume the owner inside the block.
- Mark direct transitions with `@(consume)`. Pass the unique local by value. Bind the new state from the first result before continuing.
- On amd64, use `@(stack_bytes = 256, no_alloc, nonblocking)` to check a procedure and its callees. Build the program to check the final stack frames.
- Add `#explain` after a procedure signature to inspect IR bounds checks, copies and loop vectorization. Use `#assert_vectorized(amd64)` on a release build to require a transformed loop.
- Use `collections.diff_sorted` for strictly ordered snapshots and `collections.index_by` for repeated lookup. Supply the index slots. Check duplicate positions before lookup.
- With `std:encoding/wire`, annotate integer fields with `wire.Magic` or `wire.Order`. Use `@(wire.Count{"count"})` on a fixed array after its count field. Check the error from `wire.read` or `wire.write`.
- Use `io.cursor_choice` for alternatives. Call `io.cursor_cut` after an unambiguous prefix. Use `reflect.migrate(old, defaults)` with explicit Rename, Drop and Convert notes for record changes.
- Use `threads.task_group_run` on a worker. It joins all started threads. Check each task status in submission order. A long task must check `threads.task_cancelled`.
- Use `collections.memo_refresh` to update a dependency graph. Supply immutable values and inspect the first changed dependency. Use `trace.finish` to detect unread events after replay.
- Use `testing.expect_property` for integer and boolean records. Set the seed and case count for reproduction. The domain predicate also applies during reduction.
- Preview syntax changes with `formula migrate src`. Apply them with `formula migrate --apply src`. Verify with `formula migrate --check src`.
- Pointers: single pointer `^T`, multi-pointer `[^]T` (supports `p[i]`), `^volatile T`, `[^]volatile T` (stripping `volatile` requires an explicit cast).
- Systems constructs: `Atomic(T)` prelude record, saturating (`+|`, `-|`, `*|`) and checked (`+?`, `-?`, `*?`, returning `(T, bool)`) operators, `bit_set` `.first`/`.last`, `#secure x = {}`, endian `read`/`write` (`u16le`..`i64be`), `for #simd` loops, and inline `#asm(...)` procedures.
- Structs, `using`, unions, enums, bit sets, distinct types:
  - Named `struct` declarations are nominal. Unnamed `struct { ... }` types share structural identity.
  - `using field: Inner` promotes fields of `Inner` into the outer struct.
  - `#packed`, `#align(N)`, and `#raw_union` control memory layout.
  - `enum` (optional backing integer: `enum u8 { ... }`), `bit_set[Enum]`, `union { A, B }`, `union #no_nil { ... }`, `distinct T`.

### Procedures, Overloads, and Polymorphism

```formula
#module poly_demo

Has_XY :: struct {
	x: i32,
	y: i32,
}

Point3 :: struct {
	using xy: Has_XY,
	z:        i32,
}

Slice_Like :: struct($E: typeid) {
	data: [^]E,
	len:  int,
}

sum_xy :: proc(p: $T/interface Has_XY) -> i32 {
	return p.x + p.y
}

first_elem :: proc(s: $T/interface Slice_Like($E)) -> E {
	return s.data[0]
}

double_i32 :: proc(x: i32) -> i32 { return x * 2 }
double_int :: proc(x: int) -> int { return x * 2 }
double :: proc{double_i32, double_int}

main :: proc() -> int {
	p := Point3{Has_XY{3, 4}, 5}
	assert(sum_xy(p) == 7 && double(i32(4)) == 8)
	return 0
}
```

- Multiple return values and named returns: `divide :: proc(a, b: int) -> (q: int, ok: bool)`.
- Polymorphism: `$T` type parameters, `struct($T: typeid)`, `where` clauses, and `$T/interface S` structural matching (including fields reachable through `using` and polymorphic templates such as `$T/interface Slice_Like($E)`).
- Procedure groups: `name :: proc{a, b}` dispatches by argument types, `where`, and `$T/interface` satisfaction.
- Directives and built-in attributes: `#force_inline`, `#force_no_inline`, `@(private)`, `@(test)`, `@(cold)`.

### Control Flow

- `if cond { ... } else { ... }`, single-statement `if cond do stmt`.
- Ternary expressions: `a if cond else b` and `cond ? a : b`.
- `for i in 0..<n`, `for i in 0..=n`, `for val, idx in slice`, `for cond { ... }`, `for { ... }`.
- `switch x { case A: ... case B, C: ... case: ... }` with no implicit fallthrough.
- `defer stmt` runs on scope exit in reverse order.
- `v := fallible() or_return` (plus `or_else`, `or_break`, `or_continue`).
- `#no_bounds_check` disables bounds checks for one statement or block.

### Implicit Context and `#run`

- `#add_context field: T = default` extends `Context`.
- `context` is read-only inside procedures. Change it for a lexical block with `push_context(field = value) { ... }`.
- The compiler passes `context` in `r15` only through call subgraphs that read it.
- `#run expr` evaluates pure Formula code at compile time.
- `#insert` splices a compile-time `string` or `Code` (`#code { ... }`) value.
- `#load("path")` embeds file bytes at compile time.
- `#assert(cond)` checks a compile-time invariant.
- `#config(NAME, default)` reads `--define NAME=value`.
- `#location()` is its own `Source_Place`; `#location(name)` or `#location(module.name)` is the place of a declaration (its file, the line and column of its name, the name of a procedure).

### Typed Compile-Time Notes (`@(...)`) and `base:compiler` Introspection

Attach any compile-time constant Formula value via `@(...)` to top-level declarations (`struct`, `enum`, `union`, `distinct`, `proc`, `const`, `var`), struct fields, enum variants, or procedure parameters. Zero-sized marker structs accept shorthand `@(Json_Skip)` instead of `@(Json_Skip{})`. Multiple notes stack on separate lines or in one comma-separated `@(Json_Skip, Ui_Hidden)`.

```formula
#module notes_demo

#import "base:compiler"

Doc        :: struct { summary: string }
Json_Field :: struct { name: string, omit_empty: bool }
Json_Skip  :: struct {}

@(Doc{summary = "Editor preferences"})
Editor_Prefs :: struct {
	@(Json_Field{name = "font_size", omit_empty = true})
	font_size: f32,

	@(Json_Skip)
	dirty_generation: u64,
}

verify :: proc() -> int {
	doc, ok := compiler.type_note(Editor_Prefs, Doc)
	assert(ok && doc.summary == "Editor preferences")
	f, fok := compiler.type_field_note(Editor_Prefs, 0, Json_Field)
	assert(fok && f.name == "font_size" && f.omit_empty)
	assert(compiler.type_field_has_note(Editor_Prefs, 1, Json_Skip))
	file, start, end := compiler.type_source_span(Editor_Prefs)
	assert(len(file) > 0 && end > start)
	return 1
}

#assert(#run verify() == 1)

main :: proc() -> int { return 0 }
```

Key `base:compiler` introspection calls (usable with concrete types, `$T: typeid`, or `typeid_of(type_of(fn))` for procedure parameters):

- Type metadata: `compiler.type_name(T)`, `compiler.type_note_count(T)`, `compiler.type_has_note(T, Note_Type)`, `compiler.type_note(T, Note_Type) -> (Note_Type, bool)`, `compiler.type_source_span(T) -> (file, start, end)`.
- Struct fields / proc params: `compiler.type_field_count(T)`, `compiler.type_field_name(T, i)`, `compiler.type_field_type(T, i)`, `compiler.type_field_type_name(T, i)`, `compiler.type_field_note_count(T, i)`, `compiler.type_field_has_note(T, i, Note_Type)`, `compiler.type_field_note(T, i, Note_Type) -> (Note_Type, bool)`.
- Enum variants: `compiler.enum_variant_count(E)`, `compiler.enum_variant_name(E, i)`, `compiler.enum_variant_value(E, i)`, `compiler.enum_variant_note_count(E, i)`, `compiler.enum_variant_has_note(E, i, Note_Type)`, `compiler.enum_variant_note(E, i, Note_Type) -> (Note_Type, bool)`.
- Workspace declarations: `compiler.declaration_note_count(w, i)`, `compiler.declaration_source_span(w, i) -> (file, start, end)`.

Notes use their `typeid` as namespace and emit zero bytes into `.rodata` unless explicitly materialized into runtime data.

### Compile-Time `Scope`, `#scope_caller`, and `#expand` Macros

Procedures marked `#expand` (postfix `proc(...) #expand` or prefix `#expand proc(...)`) expand inline at the call site with full hygiene by default. Macro locals never shadow or mutate caller variables. To access caller bindings, take a compile-time `Scope` parameter defaulted to `#scope_caller`:

```formula
#module scope_demo

MODULE_BIAS :: 100

alpha :: proc(c1 := #scope_caller) #expand {
	value := 19
	beta(c1)
}

beta :: proc(c1: Scope, c2 := #scope_caller) #expand {
	c1.result = c1.value + c2.value
}

read_scopes :: proc(c := #scope_caller) -> int #expand {
	p := &c.#local.inner_val
	p^ += 1
	return c.outer_val + c.#local.inner_val + c.MODULE_BIAS
}

scoped_bump :: proc(c := #scope_caller) #expand {
	tag := 9
	c.log = c.log * 10 + 1
	defer { c.log = c.log * 10 + tag }
}

main :: proc() -> int {
	value := 23
	result := 0
	alpha()
	assert(result == 42)
	return 0
}
```

Rules:

- `Scope` is compile-time-only; storing it in a runtime struct or returning it from a runtime procedure is a compile error.
- `c.name` resolves upward from scope `c` through enclosing blocks and module declarations.
- `c.#local.name` checks only scope `c` itself and errors if `name` is absent from that exact block.
- `defer` inside `#expand` attaches to the caller's enclosing block (LIFO order relative to caller `defer` statements).
- `#expand` supports polymorphic `$T` parameters, value-returning `return` statements, and multi-level scope forwarding (`c1: Scope` passed to nested `#expand` calls).

### Data-Driven Calling Conventions (`std:sys/abi`, `proc #abi(Descriptor)`)

Calling conventions are compile-time `abi.Descriptor` constants in `std:sys/abi`:

- Predefined descriptors: `abi.Formula`, `abi.Contextless`, `abi.C`, `abi.SysV`, `abi.Win64`, `abi.Preserve_All`, `abi.Naked`, `abi.Interrupt`, `abi.Syscall`; for arm64, `abi.Aapcs64` and `abi.Formula_Aapcs64`. A procedure with a body takes a convention of the architecture of its build.
- Structural procedure type identity: two procedure types with equal canonical `abi.Descriptor` fields have the same `typeid`. `proc "win64" (u64) -> u64` and `proc #abi(abi.Win64) (u64) -> u64` are identical types.
- Custom conventions define a compile-time `abi.Descriptor` constant specifying `architecture`, `integer_arguments`, `float_arguments`, `slot_pairing` (`.Independent` or `.Shared`), `integer_returns`, `float_returns`, `preserved_registers` (`abi.Register_Set`), `shadow_space`, `stack_alignment`, `aggregate_rule`, `indirect_return_mode`, `indirect_return_register`, `indirect_return_in_return_register`, `context_mode`, `variadic_arguments_rule`, and `return_kind` (`.Return`, `.Interrupt_Return`, `.Syscall_Return`, `.Naked`).

```formula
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
- Mark a state provider with `@(active)` and its users with `@(requires_active)`. The provider must establish the actual state.
  The compiler checks the call chain. At runtime, it checks the selected Formula callback on entry.

### C FFI and `#c_vararg`

Declare external symbols in `#foreign _ { ... }` or `#foreign lib_alias { ... }` (with `lib_alias :: #foreign "libname.so"`):

```formula
libc :: #foreign "libc.so.6"

#foreign libc {
	printf :: proc "c" (fmt: cstring, #c_vararg args: ..any) -> i32 ---
}

main :: proc() -> int { return 0 }
```

- All `#c_vararg` parameter forms (`#c_vararg args: ..any`, `args: ..#c_vararg any`, `args: #c_vararg ..any`, and `...` shorthand) produce the same canonical procedure type.
- The backend automatically promotes `f32` to `f64` in C variadic calls, sets `al = xmm_count` on SysV AMD64, and mirrors XMM arguments into paired integer registers on Win64.

## Build Programs (`build.fm`) and Output Formats

Formula builds executables, objects, and OS modules through Formula programs run with `formula build build.fm`:

1. Create a workspace: `w := compiler.workspace_create()`.
2. Compile directly with `compiler.workspace_compile(w, "program.fm")`, or run an interactive message loop with `compiler.workspace_begin(w, "program.fm")`, `compiler.message_next(w)` (`.Typechecked`, `.Phase`, `.Complete`), and `compiler.code_add(w, text)`.
3. Emit the target binary with no external assembler or linker:
   - **Linux static ELF64**: `elf.write(w, "main", "out")` (`std:binary/elf`).
   - **Linux dynamic ELF64**: `elf.write_dynamic(w, "main", "out", libs[:], interpreter, rpath)` (`std:binary/elf`, `procedures = nil` auto-discovers referenced foreign symbols).
   - **Linux relocatable ELF64 object (`.o`)**: `elf.write_object(w, "out.o", "main")` (omit `entry` or pass `""` for library mode).
   - **Windows PE32+ executable (`.exe`)**: `pe.write_windows(w, "main", pe.SUBSYSTEM_WINDOWS_CUI, nil, "app.exe")` (`std:binary/pe`, from a build run with `--target windows`): each foreign procedure comes from the DLL that its `#foreign` block names. A last argument `pe.Program_Identity{name = "app", title = "App", version = {1, 0, 0, 0}, icon = images[:]}` writes the icon (PNG images or an `.ico` file), the version strings and the manifest; `pe.resources_layout(identity)` gives the error of a bad icon.
   - **Windows relocatable COFF object (`.obj`)**: `pe.write_object(w, "app.obj", "main")` (or `pe.file_object(w, entry)`; omit `entry` for library mode, linkable with `lld-link` or MSVC `link.exe`; a last argument `identity` adds `.rsrc$01` and `.rsrc$02`).
   - **UEFI PE32+ application (`.efi`)**: `pe.write(w, "efi_main", bindings[:], "out.efi")` (`std:binary/pe`).
   - **Modus `.module` image**: `module_image.write(w, "entry", "Description.")` (`std:binary/module_image`) and optional host Linux wrapper `elf_wrapper.write(w, file, "out")` (`std:binary/elf_wrapper`).

## Rules and Common Pitfalls

- **Bitwise NOT on untyped constants**: `~3` is rejected because untyped constants have no width. Write `~int(3)` or `~u32(3)`.
- **Explicit conversions**: no implicit narrowing or mixed-sign conversions. Use `int(x)`, `u32(x)`, `f64(x)`, or `transmute(T)x`.
- **Zero-initialization**: uninitialized variables `x: T` start at all-zero bytes.
- **Read-only `context`**: never assign `context.field = v`; open a `push_context(field = v) { ... }` block.
- **Explicit errors**: procedures return `(value, ok)` or `(value, err)` and propagate with `or_return`. There are no exceptions.
- **Memory**: no hidden GC or implicit heap allocations. Use stack buffers, slices, `Allocator = context.allocator`, or explicit arenas (`std:memory` `Growing_Arena` and fixed `Arena`).
- **Bounds checks**: array and slice indexing traps on out-of-bounds access unless wrapped in `#no_bounds_check`.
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
- `std:binary/elf_wrapper`: [https://formula.modus.systems/ref/std/binary/elf_wrapper/](https://formula.modus.systems/ref/std/binary/elf_wrapper/)
- `std:binary/module_image`: [https://formula.modus.systems/ref/std/binary/module_image/](https://formula.modus.systems/ref/std/binary/module_image/)
- `std:binary/pe`: [https://formula.modus.systems/ref/std/binary/pe/](https://formula.modus.systems/ref/std/binary/pe/)

Host OS:

- `std:net/http`: [https://formula.modus.systems/ref/std/net/http/](https://formula.modus.systems/ref/std/net/http/)
- `std:net/socket`: [https://formula.modus.systems/ref/std/net/socket/](https://formula.modus.systems/ref/std/net/socket/)
- `std:net/tls`: [https://formula.modus.systems/ref/std/net/tls/](https://formula.modus.systems/ref/std/net/tls/)
- `std:os`: [https://formula.modus.systems/ref/std/os/](https://formula.modus.systems/ref/std/os/)
- `std:sys/dynlib`: [https://formula.modus.systems/ref/std/sys/dynlib/](https://formula.modus.systems/ref/std/sys/dynlib/)
- `std:sys/linux`: [https://formula.modus.systems/ref/std/sys/linux/](https://formula.modus.systems/ref/std/sys/linux/)
- `std:sys/modus`: [https://formula.modus.systems/ref/std/sys/modus/](https://formula.modus.systems/ref/std/sys/modus/)
- `std:sys/posix`: [https://formula.modus.systems/ref/std/sys/posix/](https://formula.modus.systems/ref/std/sys/posix/)
- `std:sys/windows`: [https://formula.modus.systems/ref/std/sys/windows/](https://formula.modus.systems/ref/std/sys/windows/)
- `std:threads`: [https://formula.modus.systems/ref/std/threads/](https://formula.modus.systems/ref/std/threads/)
