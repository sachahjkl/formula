---
name: formula
description: Write, compile, test, and build programs in the Formula programming language (low-level, data-oriented, Jai-style context, #run compile-time execution, and structural $T/interface polymorphism).
---

# Formula Programming Language

Formula is a low-level, data-oriented systems programming language close to base Odin with a Jai-style read-only `context`, `#run` compile-time execution, and programmable build workspaces. The compiler emits identical output bytes across its clang and chibicc builds, thread counts, and job schedules.

## Quick Start

Enter the Nix development shell on Linux (or an MSVC + `clang` shell on Windows), bootstrap the compiler and `formula_fm` project tool, and run a file in memory:

```bash
nix develop
mkdir -p build/clang
clang -std=c11 -ffreestanding -fno-builtin -nostdinc -fno-stack-protector -fno-pic -fno-pie -Wall -Wextra -Werror -O2 -Ibootstrap -c -o build/clang/formula.o bootstrap/formula.c
as -o build/clang/system_linux.o bootstrap/system_linux.s
ld -static -nostdlib -e _start -o build/clang/formula build/clang/formula.o build/clang/system_linux.o
./build/clang/formula --out build build tools/formula_fm/build.fm
./build/formula_fm build
./build/clang/formula run hello.fm
```

Run the full test suite (clang and chibicc byte equality, all `tests/*.fm`, modus translation, examples, self-hosting, docs, and site):

```bash
./build/formula_fm test
./build/formula_fm test --release
```

## CLI Reference

Global options go **before** the subcommand:

| Option | Purpose |
|---|---|
| `--release` | Enable optimising passes (inlining, SROA, GVN, LICM, SSE2/SLP vectorisation, tail-call elimination, `r11`/`rdx` register allocation). |
| `--collection name=folder` | Bind `import "name:path"` to `folder`. Repeat for multiple collections. |
| `--define NAME=value` | Define a compile-time constant read by `#config(NAME, default)`. |
| `--out folder` | Output directory for `formula build`. |
| `--impure` | Opt-in native W^X x86-64 execution for `#run` (allows host OS syscalls, foreign DLL imports, and live GUI tooling; pure builds forbid host I/O by default). |
| `--threads N` | Worker thread count (`0` uses all processors). |
| `--schedule-seed N` | Deterministically shuffle worker claims (for determinism verification). |
| `--chunk-tokens N` | Token threshold for parallel file chunking. |

Subcommands:

| Command | Action |
|---|---|
| `formula run <file> [proc] [int args...]` | Compile and execute `proc` (`main` by default) in memory with up to 6 integer arguments. |
| `formula build [--impure] <file\|folder>` | Execute a build program (`build.fm` or a module folder) that uses `base:compiler` inside `#run`. Pass `--impure` for live host tooling such as `examples/visualiser`. |
| `formula test <folder\|file>` | Run all `.fm` test files in `<folder>` or a single `.fm` file (checks `// run:`, `// code:`, `// release code:`, `// error:`). |
| `formula code <file>` | Print generated x86-64 machine code per procedure in hexadecimal. |
| `formula ir <file> [proc]` | Print SSA IR per procedure (debug or `--release`). |
| `formula measure <file>` | Print per-phase compiler timings. |
| `formula docs [--private] <path\|base:...>` | Emit compiler-backed JSON documentation facts for a module or built-in package. |
| `formula tokens <file>` | Emit lexer token spans and syntax classes as JSON. |
| `formula version` / `--version` | Print compiler version (`formula 0.4.1`). |

Project automation tool (`./build/formula_fm <command>`, compiled from `tools/formula_fm/`):

- `check`: Validate `CHANGELOG.md`, `changelog.d/` fragments, and `ROADMAP.md`.
- `build [--release] [--clang|--chibicc]`: Build `build/clang/formula` and `build/chibicc/formula`.
- `test [--release]`: Run both compilers' tests, check byte equality, translate modus (when available), build examples, verify the three-stage + release + Modus v9 self-hosting bootstrap (`stage2 == stage3`), verify docs, and build the site.
- `package`: Build the optimised release binary, stage a portable archive (`formula-<ver>-<os>-x64.tar.gz` / `.zip` + `.sha256`) bundling `library/` and `examples/`, and run a standalone extracted smoke test with `FORMULA_ROOT` unset.
- `selfhost_test`: Run the three-stage + release + Modus v9 self-hosting bootstrap (`stage0 -> stage1 -> stage2 == stage3`) and verification test battery.
- `modus_tests`: Translate freestanding Modus `*_test.odin` suites with `formula:testing` and execute 16 core Modus test packages across `clang`, `chibicc`, and `--release`.
- `measure`: Generate the 1,000,000-line corpus and time every compiler phase.
- `fuzz [--count N] [--seed S] [--sanitize]`: Run deterministic crash and differential fuzzing.
- `site`: Build the static site into `build/site`.
- `bench [--runs N] [name...]`: Benchmark release code in Formula.
- `efi-run`: Run EFI examples in headless QEMU/OVMF (`nix develop .#efi`).

## Language Syntax and Core Constructs

### Modules and Imports

Every `.fm` file starts with a `module` header. All `.fm` files in one directory belong to the same module.

```formula
module demo

add :: proc(a, b: int) -> int { return a + b }

main :: proc() -> int {
	assert(add(20, 22) == 42)
	return 0
}
```

Imports bind directories or collections:

- `import "sub"` — relative directory `sub` (bound as `sub`).
- `import alias "sub"` — explicit local alias.
- `import "base:intrinsics"` — built-in collection `base:`.
- `import "formula:elf"` — built-in `library/` collection `formula:`.
- `#collection name "relative/path"` — declare a collection for the whole build.

### Declarations and Types

- `X :: expr` declares a compile-time constant, type, or procedure.
- `x := expr` declares a mutable variable with inferred type.
- `x: T` declares a zero-initialized mutable variable of type `T`.
- Primitive types: `bool`, `u8`, `u16`, `u32`, `u64`, `u128`, `i8`, `i16`, `i32`, `i64`, `i128`, `int`, `uint`, `uintptr`, `f32`, `f64`, `string`, `rawptr`, `typeid`.
- SIMD vectors: `#simd[N]T` (16-byte SSE2 vectors such as `#simd[4]u32`, `#simd[4]f32`, `#simd[2]f64`).
- Arrays and slices: fixed `[N]T`, length-inferred `[?]T{...}`, enumerated `[Enum]T`, slice `[]T`, slicing `a[lo:hi]`.
- Pointers: single pointer `^T`, multi-pointer `[^]T` (supports indexing `p[i]`), `^volatile T`, and `[^]volatile T` (volatile accesses survive `--release`; stripping `volatile` requires an explicit `cast`).
- Constructs over intrinsics: `Atomic(T)` prelude record (`.load`, `.store`, `.add`, `.sub`, `.and`, `.or`, `.xor`, `.exchange`, `.compare_exchange`, and atomic `=`/`+=`/`-=`/`&=`/`|=`/`~=`, `.Seq_Cst` by default), saturating (`+|`, `-|`, `*|`) and checked (`+?`, `-?`, `*?`, returning `(T, bool)` for `or_return`/`or_else`), `bit_set` `.first`/`.last`, `#secure x = {}` non-elidable zero store, bounds-checked endian `read(bytes, T)`/`write(bytes, value)` with `u16le`..`i64be`, vector comparisons/`select`/`reduce`/`min`/`max`/`bits`, and `for #simd` contract loops (`#reduce`, `#no_vectorize`).
- Structs, `using`, unions, enums, bit sets, distinct types:
  - Named `struct` declarations have nominal identity; unnamed `struct { ... }` types share canonical structural identity.
  - `using field: Inner` promotes fields of `Inner` into the outer struct.
  - `#packed` removes struct padding.
  - `enum` (optional backing integer: `enum u8 { ... }`), `bit_set[Enum]`, `union { A, B }`, `distinct T`.

### Procedures, Overloads, and Polymorphism

```formula
module poly_demo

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

My_Buf :: struct {
	data: [^]int,
	len:  int,
	cap:  int,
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
	assert(sum_xy(p) == 7)
	nums := [3]int{10, 20, 30}
	buf := My_Buf{&nums[0], 3, 3}
	assert(first_elem(buf) == 10)
	assert(double(i32(6)) == 12)
	assert(double(int(21)) == 42)
	return 0
}
```

- Multiple return values and named returns: `divide :: proc(a, b: int) -> (q: int, ok: bool)`.
- Calling conventions: default `"formula"`, `"c"`, `"contextless"`, `"win64"`.
- Attributes: `@(force_inline)`, `@(force_no_inline)`, `@(private)`, or custom `@(tag)` queried by build programs via `compiler.declaration_attribute`.
- Polymorphism: `$T` type parameters, `struct($T: typeid)`, `where` constraints, and `$T/interface S` structural interface matching (including fields reachable through `using` and polymorphic interface templates like `$T/interface Slice_Like($E)`).
- Procedure overload sets: `name :: proc{a, b}` dispatches by argument types, `where`, and `$T/interface` satisfaction.

### Control Flow

- `if cond { ... } else { ... }`, single-statement `if cond do stmt`.
- Ternary expressions: `a if cond else b` and `cond ? a : b`.
- `for i in 0..<n`, `for i in 0..=n`, `for val, idx in slice`, `for cond { ... }`, `for { ... }`.
- `switch x { case A: ... case B, C: ... case: ... }` — no implicit fallthrough.
- `defer stmt` runs on scope exit in reverse order.
- `v := fallible() or_return` returns early when the trailing `bool` or error result indicates failure.
- `#no_bounds_check` disables slice/array bounds checks for one statement or block.

### Implicit Context and Compile-Time Execution

```formula
module ctx_run_demo

#add_context scale: int = 1

scaled :: proc(x: int) -> int { return x * context.scale }

compute_sum :: proc(n: int) -> int {
	total := 0
	for i in 0..<n do total += i * i
	return total
}

SUM4 :: #run compute_sum(4)
#assert(SUM4 == 14)

main :: proc() -> int {
	a := scaled(5)
	b := 0
	push_context(scale = 4) {
		b = scaled(5)
	}
	assert(a == 5 && b == 20 && SUM4 == 14)
	return 0
}
```

- `context` is read-only inside procedures and passed in `r15` only through call graphs that read it.
- `#run expr` evaluates Formula code at compile time.
- `#insert` splices generated code or `#code` blocks at compile time.
- `#load("path")` embeds file bytes at compile time.
- `#assert(cond)` checks a compile-time invariant.
- `#config(NAME, default)` reads `--define NAME=value`.

## Build Programs (`build.fm`)

Formula builds executables and images through ordinary Formula programs run with `formula build build.fm`:

1. Create a workspace: `w := compiler.workspace_create()`.
2. Either compile directly with `compiler.workspace_compile(w, "program.fm")`, or drive compilation interactively with `compiler.workspace_begin(w, "program.fm")` and a `compiler.message_next(w)` loop (inspecting `.Typechecked`, `.Phase`, `.Complete`, and injecting code with `compiler.code_add(w, text)`).
3. Emit a target artifact:
   - **Linux ELF executable**: `elf.write(w, "main", "out")` (`formula:elf`).
   - **Windows PE32+ executable / UEFI application**: `pe.write_windows(w, "entry", pe.SUBSYSTEM_WINDOWS_CUI, imports[:], nil, "app.exe")` (with `formula:windows` Win32 `.idata` DLL imports and zero external linker) or `pe.write(w, "efi_main", bindings[:], "out.efi")` (`formula:pe`).
   - **Modus `.module` image**: `module_image.write(w, "entry", "Description.")` (`formula:module_image`) and optional host Linux ELF wrapper via `elf_wrapper.write(w, file, "out")` (`formula:elf_wrapper`, which binds `formula:linux` Linux syscall imports and emits ELF `.symtab`/`.strtab` symbols).

## Rules and Common Pitfalls

- **Bitwise NOT on untyped constants**: `~3` is rejected because untyped constants have no width. Write `~int(3)` or `~u32(3)`.
- **No implicit narrowing or mixed-sign conversions**: use explicit casts (`int(x)`, `u32(x)`, `f64(x)`) or `transmute(T)x` for same-size reinterpretation.
- **Zero-initialization**: uninitialized variables `x: T` start at all-zero bytes.
- **Read-only `context`**: never assign `context.field = v`; open a `push_context(field = v) { ... }` block.
- **Explicit errors**: procedures return `(value, ok)` or `(value, err)` and propagate with `or_return`. There are no exceptions.
- **Memory**: no hidden runtime GC or implicit heap allocations. Use stack buffers, slices, or explicit arenas.
- **Bounds checks**: array and slice indexing traps on out-of-bounds access unless wrapped in `#no_bounds_check`.
- **Naming**: use complete, descriptive English words in Formula-authored procedures, parameters, fields, and locals (`descriptor`, `buffer`, `timestamp`, `memory`, `monotonic_nanoseconds`) instead of terse abbreviations (`fd`, `buf`, `ts`, `mem`, `ns`); keep canonical foreign ABI names only inside dedicated binding modules such as `formula:linux`.
- **Compiler test files (`formula test`)**: place assertions in top-level comments:
  - `// run: proc_name(1, 2) == 3` (decimal integer arguments, checked in both debug and `--release`)
  - `// code: proc_name: <hex bytes>` or `// release code: proc_name: <hex bytes>`
  - `// error: <line>:<col>: <message>`

## Reference Index

Compiler-generated documentation for all built-in and library modules lives at `https://formula.modus.systems/ref/`:

- Guide: [https://formula.modus.systems/guide/](https://formula.modus.systems/guide/)
- Reference index: [https://formula.modus.systems/ref/](https://formula.modus.systems/ref/)
- Engineering notes: [https://formula.modus.systems/notes/](https://formula.modus.systems/notes/)
- Sources & Credits: [https://formula.modus.systems/sources/](https://formula.modus.systems/sources/)

Built-in packages (`base:`):

- `base:builtin`: [https://formula.modus.systems/ref/base-builtin/](https://formula.modus.systems/ref/base-builtin/)
- `base:compiler`: [https://formula.modus.systems/ref/base-compiler/](https://formula.modus.systems/ref/base-compiler/)
- `base:intrinsics`: [https://formula.modus.systems/ref/base-intrinsics/](https://formula.modus.systems/ref/base-intrinsics/)
- `base:runtime`: [https://formula.modus.systems/ref/base-runtime/](https://formula.modus.systems/ref/base-runtime/)
- `base:target`: [https://formula.modus.systems/ref/base-target/](https://formula.modus.systems/ref/base-target/)

Standard library packages (`formula:` / `library/`):

Freestanding core (zero OS imports — pure `#run`, Linux, Windows, UEFI, Modus):

- `formula:audio`: [https://formula.modus.systems/ref/audio/](https://formula.modus.systems/ref/audio/)
- `formula:bytes`: [https://formula.modus.systems/ref/bytes/](https://formula.modus.systems/ref/bytes/)
- `formula:canvas`: [https://formula.modus.systems/ref/canvas/](https://formula.modus.systems/ref/canvas/)
- `formula:collections`: [https://formula.modus.systems/ref/collections/](https://formula.modus.systems/ref/collections/)
- `formula:color`: [https://formula.modus.systems/ref/color/](https://formula.modus.systems/ref/color/)
- `formula:command_line`: [https://formula.modus.systems/ref/command_line/](https://formula.modus.systems/ref/command_line/)
- `formula:compress`: [https://formula.modus.systems/ref/compress/](https://formula.modus.systems/ref/compress/)
- `formula:crypto`: [https://formula.modus.systems/ref/crypto/](https://formula.modus.systems/ref/crypto/)
- `formula:encoding`: [https://formula.modus.systems/ref/encoding/](https://formula.modus.systems/ref/encoding/)
- `formula:font`: [https://formula.modus.systems/ref/font/](https://formula.modus.systems/ref/font/)
- `formula:format`: [https://formula.modus.systems/ref/format/](https://formula.modus.systems/ref/format/)
- `formula:geometry`: [https://formula.modus.systems/ref/geometry/](https://formula.modus.systems/ref/geometry/)
- `formula:glob`: [https://formula.modus.systems/ref/glob/](https://formula.modus.systems/ref/glob/)
- `formula:handles`: [https://formula.modus.systems/ref/handles/](https://formula.modus.systems/ref/handles/)
- `formula:hash`: [https://formula.modus.systems/ref/hash/](https://formula.modus.systems/ref/hash/)
- `formula:http`: [https://formula.modus.systems/ref/http/](https://formula.modus.systems/ref/http/)
- `formula:image`: [https://formula.modus.systems/ref/image/](https://formula.modus.systems/ref/image/)
- `formula:io`: [https://formula.modus.systems/ref/io/](https://formula.modus.systems/ref/io/)
- `formula:json`: [https://formula.modus.systems/ref/json/](https://formula.modus.systems/ref/json/)
- `formula:log`: [https://formula.modus.systems/ref/log/](https://formula.modus.systems/ref/log/)
- `formula:math`: [https://formula.modus.systems/ref/math/](https://formula.modus.systems/ref/math/)
- `formula:memory`: [https://formula.modus.systems/ref/memory/](https://formula.modus.systems/ref/memory/)
- `formula:net`: [https://formula.modus.systems/ref/net/](https://formula.modus.systems/ref/net/)
- `formula:output`: [https://formula.modus.systems/ref/output/](https://formula.modus.systems/ref/output/)
- `formula:path`: [https://formula.modus.systems/ref/path/](https://formula.modus.systems/ref/path/)
- `formula:random`: [https://formula.modus.systems/ref/random/](https://formula.modus.systems/ref/random/)
- `formula:sevenz`: [https://formula.modus.systems/ref/sevenz/](https://formula.modus.systems/ref/sevenz/)
- `formula:simd`: [https://formula.modus.systems/ref/simd/](https://formula.modus.systems/ref/simd/)
- `formula:sort`: [https://formula.modus.systems/ref/sort/](https://formula.modus.systems/ref/sort/)
- `formula:strings`: [https://formula.modus.systems/ref/strings/](https://formula.modus.systems/ref/strings/)
- `formula:sync`: [https://formula.modus.systems/ref/sync/](https://formula.modus.systems/ref/sync/)
- `formula:tar`: [https://formula.modus.systems/ref/tar/](https://formula.modus.systems/ref/tar/)
- `formula:temporal`: [https://formula.modus.systems/ref/temporal/](https://formula.modus.systems/ref/temporal/)
- `formula:testing`: [https://formula.modus.systems/ref/testing/](https://formula.modus.systems/ref/testing/)
- `formula:tls`: [https://formula.modus.systems/ref/tls/](https://formula.modus.systems/ref/tls/)
- `formula:utf8`: [https://formula.modus.systems/ref/utf8/](https://formula.modus.systems/ref/utf8/)
- `formula:websocket`: [https://formula.modus.systems/ref/websocket/](https://formula.modus.systems/ref/websocket/)
- `formula:zip`: [https://formula.modus.systems/ref/zip/](https://formula.modus.systems/ref/zip/)

Executable & system formats:

- `formula:elf`: [https://formula.modus.systems/ref/elf/](https://formula.modus.systems/ref/elf/)
- `formula:elf_wrapper`: [https://formula.modus.systems/ref/elf_wrapper/](https://formula.modus.systems/ref/elf_wrapper/)
- `formula:module_image`: [https://formula.modus.systems/ref/module_image/](https://formula.modus.systems/ref/module_image/)
- `formula:pe`: [https://formula.modus.systems/ref/pe/](https://formula.modus.systems/ref/pe/)

Host OS:

- `formula:linux`: [https://formula.modus.systems/ref/linux/](https://formula.modus.systems/ref/linux/)
- `formula:modus`: [https://formula.modus.systems/ref/modus/](https://formula.modus.systems/ref/modus/)
- `formula:os`: [https://formula.modus.systems/ref/os/](https://formula.modus.systems/ref/os/)
- `formula:socket`: [https://formula.modus.systems/ref/socket/](https://formula.modus.systems/ref/socket/)
- `formula:threads`: [https://formula.modus.systems/ref/threads/](https://formula.modus.systems/ref/threads/)
- `formula:windows`: [https://formula.modus.systems/ref/windows/](https://formula.modus.systems/ref/windows/)
