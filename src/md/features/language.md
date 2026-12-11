# The language

## Purpose

formula is a low-level, data-oriented language for code that must be fast and must say what it does: an operating system, its libraries and its tools. Its base is base Odin, so that the Odin subset of modus converts to it mechanically ([../infrastructure/translator.md](../infrastructure/translator.md)). It adds what Jai showed: an implicit context ([context.md](context.md)) and compile-time execution with a compiler event loop ([metaprogramming.md](metaprogramming.md)).

## Constraints

- **The Odin of the `src` of modus converts by rule, not by hand.** 606,617 lines (2026-11-30). Each construct of that subset has one formula form, and the layouts of its types are the layouts of Odin. The tests (235,000 lines) and the tools (246,000 lines) import `core:`, so their conversion is not mechanical ([../infrastructure/translator.md](../infrastructure/translator.md), "The scope").
- **One pass of the compiler reads each line once.** The grammar needs no symbol table to parse, and a declaration can come after its use.
- **No hidden cost.** The compiler inserts no allocation, no exception path, no hidden copy of a large value and no call that the source does not show, except the checks of "Semantics" below.

## The shape

A reader of Odin reads formula with no new rule for the common code:

```
#module geometry

#import "base:intrinsics"

Vec4 :: #simd[4]f32

Shape_Kind :: enum u8 {
	None   = 0,
	Circle = 1,
	Box    = 2,
}

// One array for each field: a pass over the radii reads radii only.
Shapes :: struct {
	kind:   []Shape_Kind,
	center: []Vec4,
	radius: []f32,
	count:  int,
}

Fault :: enum u8 {
	None = 0,
	Full = 1,
}

shapes_add :: proc(s: ^Shapes, kind: Shape_Kind, center: Vec4, radius: f32) -> Fault {
	if s.count == len(s.kind) do return .Full
	s.kind[s.count] = kind
	s.center[s.count] = center
	s.radius[s.count] = radius
	s.count += 1
	return .None
}

sum :: proc(values: []$T) -> T where intrinsics.type_is_numeric(T) {
	total: T
	for v in values do total += v
	return total
}

TABLE_OF_SQUARES :: #run squares_make(256) // computed by the compiler
```

## The parts

| Part | Form | Note |
|---|---|---|
| Declarations | `name :: value` constant, `name: T = v` and `name := v` variable | As Odin. Order of declarations at file scope is free |
| Procedures | `proc(a: T, b: U) -> (R, S)`, named and default parameters, several results | Call forms: default (`"formula"`), `"c"`, `"contextless"`, `"win64"` (section "Procedures") |
| Records | `struct`, `#packed`, `#align(N)`, `#raw_union`, `using` of a field | Layout of Odin. Named `struct` declarations are nominal; unnamed `struct` types have structural identity |
| Enumerations | `enum u8 { A = 1, B = 2 }` | Closed: section "Enumerations" |
| Unions | `union { A, B }`, `#no_nil`, `#shared_nil` | Layout of Odin: the data, then the tag. `switch v in u` reads a copy of the variant; `switch &v in u` names the variant in `u` itself, so a write changes `u` |
| Distinct types | `Handle :: distinct u64` | No implicit conversion |
| Arrays | `[N]T`, `[]T` (slice: address and count), `[^]T` (multi-pointer), `string` (a slice of bytes of UTF-8), `cstring` | Bounds checked by default, `#no_bounds_check`. A slice literal `[]T{...}` keeps its elements in an array of the procedure, or, at the level of the file, in an array of the section of its variable, as in Odin; an element may name its index |
| Bit sets | `bit_set[E; u32]`, `bit_set[0..<64]`, `bit_set[0..<128; u128]` | A flag set is a bit set of an enumeration. A set of 128 bits lives in memory as an integer of 128 bits |
| Vectors | `#simd[N]T` | First class: section "Vectors" |
| Integers | `i8` to `i128`, `u8` to `u128`, `int`, `uint` (64 bits), `uintptr`, endian forms `u32le`, `u32be` | `i128` and `u128` are full types: section "Integers of 128 bits" |
| Floats | `f32`, `f64` | No `f16` and no 80-bit float until a user needs it |
| Control | `if`, `for` (three forms and `for x in`), `switch` (with `fallthrough` and `#partial`), `defer`, `break`, `continue` with labels, `#if` (a compile-time `if`) | `#if` replaces Odin's `when`, freeing `when` as an identifier |
| Patterns | patterns in the cases of `switch` (`case Key{code = .Escape, pressed}:`, `case int(0..<10):`, `&name`, `_`), a guard `case P if cond:`, the test `x is P` | [match.md](match.md). `is` is a keyword |
| Errors | several results, `or_return`, `or_else`, `or_break`, `or_continue` | Section "Errors" |
| Source modules | one folder is one source module (`#module name`), `#import "collection:path"`, `alias :: #import "collection:path"`; it builds to a module | [modules.md](modules.md) |
| Foreign & inline asm | `lib :: #foreign "system:c"`, `#foreign lib { ... }`, `#asm(...)` | Compile-time compiler directives start with `#`, freeing `module`, `import`, `foreign`, `when`, and `asm` as identifiers |
| Compile time | `#run`, `#insert`, `#code`, `#assert`, `#load` of a declared input, `#config`, `#if` | [metaprogramming.md](metaprogramming.md) |
| Places | `#location()` (its own place), `#location(name)` and `#location(module.name)` (the place of a declaration, as in Odin: its file, the line and column of its name, and the name of a procedure), `#caller_location`, `#line`, `#file`, `#procedure` | A `Source_Place` value. `#location` of a local or an expression is an error. A test names the place of a check from its procedure: `testing.place_below(#location(divide), 1)` ([../infrastructure/tests_as_code.md](../infrastructure/tests_as_code.md)). A constant of a place (`LOC :: #location()`) is a record constant: `LOC.line` reads its field, also in `#assert`; the interpreter gives its value |
| Context | `context`, `push_context`, `context = value` for the rest of a block, `#add_context` | [context.md](context.md) |

## Procedures

- **Four call forms.** The default form takes the context when the procedure needs it ([context.md](context.md), "How the context travels"); `"formula"` names it. `"contextless"` refuses any use of the context. `"c"` uses the AMD64 System V C ABI on non-Windows targets and the Win64 ABI when `--define TARGET_OS=Windows`, so one binding works on both Linux and Windows. `"win64"` always uses the Microsoft x64 convention (for example UEFI).
- **AMD64 System V C struct-by-value ABI for `"c"`.** On non-Windows targets, aggregates up to 16 bytes with naturally aligned fields classify per eightbyte as `INTEGER` (`rdi`, `rsi`, `rdx`, `rcx`, `r8`, `r9`; returns in `rax`, `rdx`) or `SSE` (`xmm0`..`xmm7`; returns in `xmm0`, `xmm1`), with `INTEGER` dominating `SSE` inside an eightbyte. If insufficient GP or XMM registers remain for all eightbytes of an aggregate, the entire aggregate passes by value on the stack without consuming remaining registers. Aggregates larger than 16 bytes or containing unaligned fields (`MEMORY`) pass by value on the stack and return through a hidden pointer in `rdi` returned in `rax`. Scalar returns narrow-canonicalise after `"c"` calls.
- **The names of Odin for System V on x86-64 are names of `"c"`**: `"cdecl"`, `"system"` and `"sysv"`. Odin gives the same calls to these four names on this target. The other names of Odin (`"stdcall"`, `"fastcall"`, `"naked"`, `"none"`) are errors: modus uses none, and each one is another convention or a procedure with no frame.
- **`"win64"` counts places, not classes.** The argument at place 0 to 3 goes to `rcx`, `rdx`, `r8` or `r9`, or to `xmm0` to `xmm3` for a float; the next ones go to the stack, 8 bytes each, above 32 bytes of shadow space that the caller reserves, with `rsp` on 16 bytes at the call. A record, an array or another value in memory of 1, 2, 4 or 8 bytes goes as its bytes in a register; any other size goes by the address of a copy that the caller makes, which the callee may write. The one result comes in `rax`, or `xmm0` for a float; a record of 1, 2, 4 or 8 bytes in `rax`; a larger one through a hidden pointer at place 0 (`rcx`), which the callee returns in `rax`. A procedure of `"win64"` has at most one result. It keeps `rbx`, `rbp`, `rdi`, `rsi`, `r12` to `r15` and `xmm6` to `xmm15`: it saves `rsi`, `rdi` and the ten xmm registers in its frame, because the procedures of formula that it calls do not keep them. The caller clears the bits of a result above its type, which the convention leaves undefined. It has no context, as `"c"`. At compile time a procedure of `"win64"` runs in the interpreter as any other: the form changes only the machine code.
- **The default form is System V with two changes.** It returns up to four integer results in `rax`, `rdx`, `rcx`, `r8`, and up to four float results in `xmm0` to `xmm3`. A record of more than 16 bytes passes by address, never by value in registers. More than four results go through memory that the caller gives as a hidden first argument, as a result in memory does. Reason: one convention, close to the one the processor and the debuggers know, with the multiple results of the language in registers.
- **A default value is a constant or caller-evaluated expression**, as in Odin: a number, a string, `nil`, a record or an array of constants (`{}`, `Rule{...}`, or the name of such a constant), a procedure, or a context expression such as `context.allocator`. When a parameter omits its explicit type (`proc(limit := 10, allocator := context.allocator)`), the checker infers its concrete type from the default expression (concretizing untyped integer to `int`, untyped float to `f64`, untyped string to `string`, and untyped boolean to `bool`) and propagates `uses_context` only to callers that omit a context-reading default.
- **A procedure takes any count of parameters and of results.** The checker and the selector keep them in lists that grow in the arena of the compile, so 70 or 300 parameters compile and run as 3 do (`tests/many_parameters.fm`, `tests/many_operands.fm`). Before, the checker cut a signature at 64 parameters and 32 results with no error. A polymorphic procedure, an `#expand` procedure and a target of `#bake_arguments` take at most 32 parameters, and a use past them is an error at the declaration: their compile-time parameters live in a mask of 32 bits (`tests/error_masked_parameter_limit.fm`, `tests/error_bake_parameter_limit.fm`). The other fixed limits of the checker are errors at their place too ([../infrastructure/compiler_architecture.md](../infrastructure/compiler_architecture.md), "Typecheck").
- **`name :: other` is a second name of a procedure** (`other` or `module.other`), polymorphic or not, as in Odin.
- **`#force_inline` and `#force_no_inline`** as Odin: 535 and 47 procedures of the `src` of modus keep their meaning. Before a call, as `#force_inline f(x)`, the call stays a call: it is a statement.
- **A call with several results as the one argument of a call** gives its results to the first parameters, and the defaults take the rest: `answer_of(open(...))`. Each result has the type of its parameter. Odin also spreads such a call among other arguments; modus has no such call, so formula refuses it.
- **A return takes calls with several results among its values**: `return nil, failed(outcome)` gives `nil` to the first result and the results of the call to the next ones, as in Odin.
- **A return gives as many values as its procedure has results**, each call counted by its results: else one error at the `return`, `` `return` gives `2` values, and the procedure returns `int` ``, and no error of the type of a value, whose place is no fact then (`return_count_error`). Until 2026-12-11 a procedure of one result took `return value, true` and the lowering stopped with an internal error (`tests/error_return_counts.fm`).
- **A declaration with no body** (`name :: proc "c" (...) ---`) names a procedure that the build binds: an export of an imported module, or a procedure of the runtime.
- **A `#foreign` block is a list of declarations of its scope.** `#foreign _ { ... }` and `#foreign name { ... }` parse at the level of the file and in a block, as in `#if`. Each declaration keeps the attributes of the block before its own (`@(link_prefix)`, for the build program). A procedure type with no call form takes the one of `@(default_calling_convention)`. The name of the library and `name :: #foreign "path"` (or `{"a", "b"}`) are read and dropped: the build binds a declaration with no body by its name, never by a library of the host.
- **An attribute on an import** (`@(require) #import "x"`) is read and dropped: each import is a part of the build.
- **Attributes.** The compiler acts on the attributes that it knows (`@(export)`, `@(private)`, `@(link_name)`, `@(rodata)`, `@(require_results)`, `@(optimization_mode)`, `@(enable_target_feature)`, `@(static)`). It keeps each other attribute on its declaration, with no check, for the build program: `@(log_fact)` of modus is read by the build program of modus, not by the compiler.
- **First-class inline assembly (`#asm(...)`) procedures and intrinsics.** Low-level processor instructions are written either as intrinsics (`base:intrinsics`, e.g. `x86_cpuid`, `x86_xgetbv`, `x86_rdrand`, `x86_rdseed`) or directly as typed `#asm(...)` procedures in the syntax of Modus:

  ```
  name :: #asm(param1: T1, param2: T2) -> (out1: R1, out2: R2) [
      param1 = %reg,
      param2 -> out1 = %reg,
      out2 = %flags.c,
      #volatile,
      #clobber memory,
      #clobber %flags,
      #clobber %rbx,
  ] {
      instruction operands...
  }
  ```

  An `#asm(...)` procedure has a normal procedure type (0 or more scalar/pointer parameters and 0, 1, or multiple results), explicit register or flag bindings (`name = %reg`, `in -> out = %reg`, `out = %flags.<cc>`), optional `#volatile` and `#clobber` directives, and an x86-64 Intel-syntax instruction body where operands reference parameters/results (`name` or `$name`), physical registers (`%rax`, `%cr0`, `%dr6`, etc.), immediates, and memory operands (`[base + index * scale + disp]`, `[%gs: 16]`, `[%fs: 0]`). The backend allocates free registers for unpinned operands, preserves any callee-saved registers that the template pins or clobbers, emits exact x86-64 machine code bytes, and canonicalises narrow results. Calls to `#asm(...)` procedures are never inlined, eliminated, merged, or hoisted, and `#clobber memory` acts as a full memory barrier in the optimiser. At compile time (`#run`), `#asm(...)` procedures stop the interpreter with a diagnostic because their behaviour depends on the target processor.
- **The instructions of a kernel also exist as intrinsics**, one for each instruction or fixed sequence that modus runs. Each one takes its operands in the registers of the instruction, and the optimiser never removes or moves it:

  | Intrinsic | Instruction |
  |---|---|
  | `x86_in_8(port: u16) -> u8`, `x86_in_16`, `x86_in_32` | `in` of al, ax or eax from dx |
  | `x86_out_8(port: u16, value: u8)`, `x86_out_16`, `x86_out_32` | `out` to dx |
  | `x86_rdmsr(register: u32) -> (low, high: u32)` | `rdmsr` |
  | `x86_wrmsr(register, low, high: u32)`, `x86_xsetbv(register, low, high: u32)` | `wrmsr`, `xsetbv` |
  | `x86_read_cr(N) -> u64`, `x86_write_cr(N, value: u64)` | `mov` from or to cr0, cr2, cr3, cr4 or cr8 |
  | `x86_read_dr(N) -> u64`, `x86_write_dr(N, value: u64)` | `mov` from or to dr0 to dr3, dr6 or dr7 |
  | `x86_cli()`, `x86_sti()`, `x86_stac()`, `x86_clac()` | `cli`, `sti`, `stac`, `clac` |
  | `x86_invlpg(address: rawptr)`, `x86_clflush(address: rawptr)`, `x86_lidt(descriptor: rawptr)` | `invlpg`, `clflush`, `lidt` of the memory at the address |
  | `x86_ltr(selector: u16)` | `ltr` |
  | `x86_gs_load(offset: uintptr) -> uintptr` | `mov` of the word at gs:offset |
  | `x86_div(low, high, divisor: u64) -> (quotient, remainder: u64)` | `div` of rdx:rax: the processor faults on a divisor of 0 and on a quotient past 64 bits |
  | `x86_rep_movsb(destination, source, count: u64) -> (destination_end, source_end, count_left: u64)` | `cld`, then `rep movsb`: upward, one byte after the other |

  N, the number of a register, is a constant: one intrinsic for each class of register, not one for each register. `x86_div` and `x86_rep_movsb` run at compile time with the results of the instruction; each other one stops the run, because it needs the processor of the target in its kernel mode. `stac` and `clac` around a copy are two calls: `x86_stac()`, then `x86_rep_movsb`, then `x86_clac()`.

  Each `x86_*` intrinsic and each `#asm(...)` procedure stands where only amd64 builds the code: in a file whose tags say amd64 (`_amd64.fm`, `#+build amd64`), or in the branch of `#if target.ARCH == .amd64`. Elsewhere, each amd64 build gives an error at the call or at the declaration ([../infrastructure/backends.md](../infrastructure/backends.md), "x86 intrinsics need a scope that only amd64 builds"). The cycle counter, `cpu_relax`, the fences and the atomics exist on each processor and need no scope.
- **No overload by type.** A procedure group (`proc{a, b}`) is an explicit list, as Odin.
- **Non-allocating scoped closures (`proc[..]`).** A closure type `proc[..](params) -> results` is a 16-byte fat pointer `{ fn, env }` (`nil`-comparable, zero-initialized to `{ nil, nil }`), where `fn` takes `env: rawptr` as its hidden first parameter. A closure literal `proc[x, &y](params) -> results { ... }` declares explicit captures: `x` copies into a stack-allocated environment record in the enclosing frame, `&y` borrows the address of an addressable local and auto-dereferences `y` inside the body, and `proc[]` captures nothing (`env == nil`). No closure allocates on a heap or arena; directly returning a capturing closure from its creating procedure is a compile-time error. A plain `proc` value converts automatically to a matching `proc[..]` type through a static thunk. In `--release` mode, indirect closure calls whose procedure pointer resolves to a constant procedure devirtualize to direct calls and inline cleanly.

## Polymorphism

- **`$T` in a parameter** makes a polymorphic procedure. `$N: int` takes a constant, and `$text: string` a constant string, a constant in the body: `len(text)` is a constant and a `#run` of the signature reads it ([string_value_parameters.md](string_value_parameters.md)). `where` clauses run at compile time on the types and constants.
- **A `$` parameter takes no default value**, value or type, as in Odin ("Constant parameters cannot have a default value"): its argument makes the instance, so each call names it. Decided on 2026-12-10. The error stands at the default, once, at the declaration, with a `help:` that proposes to remove it (`poly_parameter_default_error`); a call that leaves the argument out, at run time or in `#run`, adds no error of its own. Refused: a default that the instance takes when the call leaves the argument out. No program needs it, and it hides at the call which instance the call makes: `count()` and `count(3)` would be one instance under two spellings. A named argument gives a `$` parameter as a runtime one: `count(N = 4)`, `echo(text = "ab")`.
- **Polymorphic records**: `Pool :: struct($T: typeid, $N: int) { items: [N]T }`.
- **Unnamed records have structural identity.** Two unnamed `struct { ... }` types with the same field names, field types, order, and record flags (`#packed`, `#align(N)`, `#raw_union`, `using`) share one canonical type identity. Named declarations (`A :: struct { ... }`, `B :: struct { ... }`) remain nominal and distinct.
- **Structural interfaces (`$T/interface S` and `$T: typeid/interface S`)** check that `T` is a `struct` providing every field declared in `S` with a matching type, in any order, at any offset, directly or through `using`, alongside any extra fields. `interface` is a contextual keyword after `/` on `$T` or `typeid`, so `interface` remains a normal identifier everywhere else.
- **`S` is any `struct`**, named, unnamed, or polymorphic. Inside compound parameter shapes (`^$T/interface S`, `[]$T/interface S`, `[^]$T/interface S`, `[N]$T/interface S`), matching applies to the element type `T`. When `S` is a polymorphic `struct` template such as `Slice_Like($E)`, matching deduces `$E` from the fields of `T` and rejects conflicting deductions. On failure, the compiler reports the exact cause at the call site: non-struct type, missing field, or mismatched field type.
- **`[$E]T` against an enumerated array** binds `E` to its index type, as in Odin; against an array with a count, it binds the count.
- **A polymorphic procedure where a procedure type is expected** (an argument, a variable, a field) makes the instance whose parameter types are the ones of the expected type, as in Odin: `grow: Grow = arena_grow`. A parameter `$N` takes a constant, which no procedure type gives, so such a procedure is refused there.
- **A group chooses a polymorphic member only when the arguments fit the shapes and interfaces of its parameters**: a pointer for `^$T`, an instance of `Input` for `Input($T, $w)`, or a struct satisfying `$T/interface S`. A parameter of a record with a default value binds from the instance too.
- **One instance for each set of arguments.** The key of an instance is the procedure and the canonical type identities of its arguments. The cache of instances is shared by all threads ([../infrastructure/compiler_architecture.md](../infrastructure/compiler_architecture.md), "Typecheck").
- **Why not traits or dynamic interfaces.** `$T/interface S` reuses ordinary `struct` definitions for compile-time structural checks, with no second constraint language, no `impl` blocks, and no hidden vtables. `where` clauses handle arbitrary compile-time predicates alongside it, as in 386 files of modus.

## Enumerations

- **An enumeration names its backing type.** At a border (a record of the module contract, a field read from memory), each value has an explicit number.
- **A `switch` on an enumeration is complete**, or it says `#partial`. A switch with patterns is complete on a union, an enumeration, a boolean, a record or a fixed array too ([match.md](match.md), "Completeness").
- **`[E]T` has one element for each value from the least member to the greatest**, so an enumeration with gaps needs no other form, and a literal can leave elements out. `#sparse[E]T` and `#partial [E]T{...}` of Odin are read and give the same type.
- **A value read from memory can name no member.** `enum_valid(e)` gives true when the value names a member. The compiler makes no assumption that an enumeration value is a member: a missing member is data, not undefined behaviour.

## Vectors

- `#simd[N]T` holds N lanes of an integer, float or boolean type, N a power of two. The arithmetic and bitwise operators work lane by lane, and `op=` too. An untyped constant on one side goes to each lane. A comparison gives a vector of lane masks.
- **A vector converts to a vector of the same count of lanes**, each lane by the rule of its type: `cast(#simd[4]u16)bytes`. `transmute` keeps the bits.
- **The counts of `simd_shl` and `simd_shr` are a vector of unsigned integers** with the lanes of the first, of any width, as in Odin. A count of the width of a lane or more gives 0, or the sign for a signed `simd_shr`.
- **The operations that the instructions give and the operators lack** are intrinsics with the names of Odin: `simd.shuffle`, `simd.lanes_eq`, `simd.reduce_add_ordered`, `simd.saturating_add`, `simd.masked_load` and the others that modus uses.
- **Widths.** 128 bits map to SSE registers. 256 bits map to AVX2 when the target has it, else to two halves. 512 bits map to AVX-512 when the target has it, else to halves. The target features are options of the build, never the features of the build host.
- **The debug mode keeps vectors in memory.** Each operator and each `simd_*` intrinsic works lane by lane with the scalar operations of the IR, so the interpreter runs them with no new instruction. The release mode maps them to SSE and AVX registers.
- **No automatic vectorisation.** The program says where it uses vectors. Reason: the speed of the code does not depend on a heuristic of the compiler, and the compiler does not pay for the analysis.

## Atomics and volatile access

- **Atomics** are the intrinsics of Odin that modus uses (15 kinds; `atomic_load` alone has 603 uses in 67 files): `intrinsics.atomic_load_explicit(p, .Acquire)`, `atomic_store_explicit`, `atomic_add_explicit`, `atomic_compare_exchange_strong_explicit`, `atomic_exchange_explicit`, `atomic_thread_fence`, and the others. The compiler does not move a memory access across an atomic in the direction that its order forbids.
  - **The checker reads each order** (`check_atomic_order`, `checker/atomic_orders.fm`), in the intrinsics and in the methods of `Atomic(T)`: a constant member of `Atomic_Memory_Order`, `.Release` or `Atomic_Memory_Order.Release`, that the operation takes. The rules are those of Odin and C11, and each use in modus follows them (2026-12-10): a load takes no `.Release` or `.Acq_Rel`, a store no `.Consume`, `.Acquire` or `.Acq_Rel`, a fence no `.Relaxed` or `.Consume`, and a read-modify-write any order.
  - **Each atomic intrinsic has a plain and an explicit form**, as in Odin: `atomic_load(p)` is sequentially consistent and takes no order, and `atomic_load_explicit(p, .Acquire)` takes its order, two for a compare-exchange. A call of one form with the arguments of the other is an error that names the form to use (`` `atomic_load` takes no order: use `atomic_load_explicit` ``). Each name is its own intrinsic, so an alias keeps its form; the checker gives the call the operation of the plain form (`atomic_operation`, `checker/atomic_orders.fm`), and the later stages read one intrinsic for each operation. Before, the two names were one intrinsic, and `atomic_load(p, .Acquire)` and `atomic_load_explicit(p)` passed. Neither modus nor the library had such a call (2026-12-10: 1,333 calls in modus).
  - **The failure order of a compare-exchange** reads no more than its success order: `.Relaxed` after `.Relaxed` or `.Release`, `.Consume` after `.Consume`, `.Acquire` after `.Acquire` or `.Acq_Rel`, and `.Seq_Cst` only after `.Seq_Cst`. It never writes, so it is never `.Release` or `.Acq_Rel`.
  - Before, the checker read the order only in the methods of `Atomic(T)`, and as any value of the enumeration: `atomic_store_explicit(p, v, .Bogus)` passed, and the lowering took an order that it could not read as `.Seq_Cst`.
- **Volatile access** is `intrinsics.volatile_load(p)` and `volatile_store(p, v)` (86 files of modus): each one is exactly one access of its width, never merged, removed or split. As in Odin, it reaches a value of any type: a float, an array or a record is a copy of its bytes at that place in the order of the program.
- **`cpuid`, `read_cycle_counter`, `trap`, `debug_trap`, `unreachable`** are intrinsics too. `unreachable()` calls the handler of the context with "unreachable code was reached" and its place, then traps; `trap()` traps with no call ([context.md](context.md), "What the context holds").

## Memory, bits and overflow

These built-in procedures and intrinsics have the semantics of Odin.

- **`copy(dst, src)`** takes two slices of one element type, or a slice of bytes and a string. `copy_slice` and `copy_from_string`, the names of Odin for its two forms, are names of it. It copies the elements of the shorter count and gives that count. The bytes may overlap: the result is as if they went through a buffer. modus calls it 3,048 times.
- **`mem_copy`, `mem_copy_non_overlapping`, `mem_zero`, `mem_zero_volatile`** take `rawptr` and a count of bytes. The two copies are one operation that keeps an overlap right. The IR has a move and a fill of a counted number of bytes, which the backend writes as `rep movsb` (backward when the destination is inside the source, past its start) and `rep stosb`. No pass removes a fill, so `mem_zero_volatile` needs no other form.
- **`unaligned_load(p)`, `unaligned_store(p, v)`** are a read and a write through the pointer: x86-64 reads and writes at any address. A load of a value in memory is a copy. They take a value of any type, as `read` and `write` do: a record, an array, a union or a string is a copy of its bytes, and a 128-bit integer is its two halves. Until 2026-12-10 the lowering refused each value with no register form, and the module writer of modus did not build (`tests/memory_intrinsics_aggregates.fm`).
- **`count_ones`, `count_trailing_zeros`, `count_leading_zeros`, `byte_swap`** take an integer of up to 128 bits. They work on the bits of the type, so `count_trailing_zeros(x)` of 0 is the width, and a negative value has no leading zero: the baseline reads only the bits of the type before `bsr`, as `lzcnt` of x86-64-v3 does. Before 2026-12-10 it read the canonical 64-bit form, where a negative value repeats its sign, and `count_leading_zeros` of an `i8` of -117 was -56 in debug and release (found by `formulatool fuzz`). On 128 bits they work on each half of 64 bits. The lowering writes them with shifts, masks and products, because the x86-64 baseline has no `popcnt`, `lzcnt` or `tzcnt`.
- **`sqrt`** takes `f32` or `f64`: `sqrtss` and `sqrtsd`. The interpreter computes the root with integers, rounded to nearest, so a `#run` gives the bits of the instruction.
- **`overflow_add`, `overflow_sub`, `overflow_mul`** give the wrapped result and whether the exact result differs, as two results. They take integers of 64 bits at most.
- **`cpu_relax()`** is `pause`.
- **`has_target_feature(names)`** is a constant: true when each feature of the list, split at commas, is in the target. The target is the x86-64 baseline: `sse`, `sse2`, `cmov`, `cx8`, `fxsr` and `mmx` are true, each other feature false, until a build option adds features.
- **`simd_extract_msbs(v)`** gives the top bit of each lane of a vector of integers as a `bit_set[0..<N]`. The newer names of Odin `simd_bit_and`, `simd_bit_or`, `simd_bit_xor` and `simd_bit_and_not` are `simd_and` and its neighbours.

## Small rules of typing from Odin

- **A boolean converts to an integer**: `int(b)` is 0 or 1. An integer does not convert to a boolean: compare it.
- **An operator takes operands of one type**, as in Odin: `u32 + u64`, `int * f64` and `u32 == u64` are errors that name both types (`` mismatched types `u32` and `u64`: convert one of them ``). An untyped constant takes the type of the other side, even when the place of the expression gave it a type first (`pairs[2 * k]` with `k: u32`); a shift takes any integer count; a comparison takes a value and `nil`, a variant and its union, or a pointer and `rawptr`, as one side assigns to the other. Each operator takes the kinds of its operation: numbers, bit sets for `+ - & | ~ &~`, booleans for `& | ~ &~`, strings for `+`; `pointer + other` and `pair + pair` are errors (`` `+` takes no operand of the type `^u32` ``). Decided on 2026-12-10: the check took any two operands, so `u32 + u64` wrapped in 32 bits, `int + f64` dropped the fraction in native code but not in `#run`, and `u32 + bool` gave 0 (`formulatool fuzz`). Of the code of the repository and the 186 modules of modus, only the module `gears` of modus mixed types (4 lines).
- **The address of a value with no place**, `&0x3F`, `&count()` or `&LIMIT`, points to a copy of the value in a local of its concrete type, in native code and in `#run`; a write through it changes the copy. Before 2026-12-10 the check passed it, the lowering stopped with an internal error, and `#run` refused it as an assignment to a literal (`formulatool fuzz` found it in a mutant).
- **A conversion takes one value**: `i64()` and `u8(1, 2)` are errors at the type (`` a conversion to `i64` takes one value ``). It takes no named argument, and neither does a builtin: `int(value = 0)` and `len(value = text)` are errors at the name (`` a conversion to `int` takes a value, not a named argument ``, `` `len` takes no named argument ``); before 2026-12-11 the check took the value and the lowering stopped with an internal error (`formulatool fuzz` found it in a mutant). Before 2026-12-10 the check passed them: `i64()` stopped the lowering with an internal error, and the second value of `u8(1, 2)` was never read (`formulatool fuzz` found the first in a mutant).
- **A call that gives no value is a statement**: as an operand, an argument, a conversion or the value of an assignment it is an error at the callee: `` `nothing` gives no value: call it as a statement ``. A statement, a `defer` and a `#run` statement call it. Decided on 2026-12-10: the check passed it, so `value & nothing()` computed with whatever the call left in a register, and `value & atomic_store_explicit(...)` crashed the build after 7 to 41 s; `formulatool fuzz` found it in a mutant.
- **`!` takes a boolean**: `bool`, `b8` to `b64`, a named boolean such as `distinct bool`, or an untyped boolean constant. **It gives the type of its operand**, as in Odin: `!flag` of a `Flag :: distinct bool` is a `Flag`, and `!b` of a `b32` is a `b32` that holds 0 or 1 in its 4 bytes; an untyped constant takes the boolean type that its place expects (`f: Flag = !true`), else `bool`. Decided on 2026-12-10, at the request of the owner: `!` gave `bool`, so `f: Flag = !flag` was refused. An integer, a float, a string, a pointer, a record, a vector and a call that gives more than one value are refused, at the operand, with the name of its type: compare an integer or a pointer, and name the field of a record. The rule holds in a body and in each constant expression (a declaration, `#assert`, `#if`, the length of an array, the value of an enumeration member); the checker of bodies, the evaluator of constants and the interpreter of local constants each check it. Decided on 2026-12-10: the checker accepted any operand, so `!backend.legalize(...)` compiled in silence when `legalize` gave a record, `!7` was 0, and `!` on a vector of booleans stopped the lowering with an internal error.
- **`~` on a boolean is its negation**: `~true` is false, for a `bool`, a `b8` to `b64`, each element of an array of booleans and each lane of a vector of booleans. The result holds 0 or 1 in its bytes, as a comparison gives it; a value with other bits is true, so its negation is false. On a vector of booleans, `~` is the negation of each lane, as `!` takes one boolean. Decided on 2026-12-10: `~` flipped each bit of the bytes, so `~true` was 254, which is true, and `~` of a vector of booleans gave a vector of true lanes, in each mode, in constants and in `#run`.
- **A condition takes a boolean**: the condition of `if`, `for` and `a if c else b`, each operand of `&&` and `||`, and the condition of `#if` and `#assert`. An integer, a float, a string, a pointer or a record is refused at the condition, with the name of its type: compare it (`count != 0`, `pointer != nil`, `len(name) > 0`). The rule holds in a body and in each constant expression. Decided on 2026-12-10: the checker read any type there; a number or a pointer was true when it was not zero, and a string or a record stopped the build with an internal error.
- **`-` and `+` take a number**: an integer or a float, typed or untyped, or an array or a vector of them. **`~` takes an integer, a boolean or a bit set**, or an array or a vector of them. Another operand is refused with the name of its type, in a body and in each constant expression. Decided on 2026-12-10: `-"a"` and `-true` passed the check; a constant kept no value, and a body stopped the build with an internal error.
- **`#config(NAME, default)` has the type of its default**: a boolean when the default is a boolean expression (`true`, a comparison, `&&`, `!`, the name of a boolean constant), else an integer, a float (`f64`) or a string (`checker.config_kind`). A value of `-D NAME=value` is read as that type: `true` or `false` for a boolean, an integer literal for an integer, a float or an integer literal for a float, any text for a string. A value that does not parse as it is an error at the `#config`, once, that names the define and the type: `` the define `COUNT=abc` is no `int`, the type of the default of its `#config` ``; the default is then its value. Decided on 2026-12-10 by the owner: a float default was an internal error in a body and a string in a variable of the file, and an integer define that did not parse made the `#config` a string with no error (`tests/config_types.fm`). Decided on 2026-12-10: only the literals `true` and `false` gave a boolean, so the `#config` of modus whose default compares `build_target.OS` was an integer, and the rule of `!` refused `#if !WRITTEN_SHAPING_COMPILED_IN`.
- **A number converts to a vector, and an untyped constant goes to an array or a vector**: each lane or element takes it. `Sixteen_Bytes(0x80)`, `v = 0` and `bytes: [16]u8 = ' '` are valid.
- **`.Name` and `{...}` take their type from the other operand** of a binary operator: `x == {}`, `{} != x`, `.Write == flag`, `flags & {.Read} != {}`.
- **A polymorphic call gives a parameter of a plain type to its argument**: `record(file, .Records, index, Record)` finds the type of `.Records` in the parameter, checked in the file of the declaration.
- **A slice compares with `nil`**: it is nil when it has no data or no element.
- **Tagged unions and `Maybe(T)` compare with `==` and `!=`** when every variant is comparable, comparing tags first and then the active variant without reading inactive payload bytes; comparability propagates to structs and fixed arrays containing them. Any union still compares with `nil` by tag alone.
- **`nil` is a default value** of a slice, a pointer or a union parameter.
- **`nil` is the zero of an enumeration and of a bit set**, as in Odin: `return nil` for an error enumeration with `None = 0`. `(^u8)(nil)` converts `nil` to each type that has it.
- **An element of a constant array at a constant index is a constant value**: a variable of the file can start with `{ELL[0], ELL[1]}`. The base is a literal or the name of a constant literal, not the bytes of a `#run`. The base can also be a field or an element of another constant: `COLORS[1].value` where `COLORS[1]` is `THEME.accent.foreground`.
- **`+` of strings joins constants, at compile time**: no operator allocates, so a string made at run time comes from std:strings, and `name + "!"` on a variable is an error of the check. A slice of a constant string at constant bounds is a constant, as an element of a constant at a constant index is: `"abcdefghic"[:8] + " c"` is the constant `"abcdefgh c"` (`eval_const_string_in`). Before 2026-12-09 the checker accepted both joins and the lowering stopped with an internal error; refused: a join at run time, which would allocate in an operator.
- **A variable of the file and a default parameter with no declared type have the type of their value**, as a local has. The checker infers it from the form of the value before the bodies (`infer_default_param_type`): a literal, a name, a call, a conversion, `#run e` (the type of `e`), `u.(T)`, `u.?`, `or_else`, an index or a slice, a procedure literal and its call, `#config`. The check of the value then compares: a value of another type is an error at the variable, `` the type of `g` is not known from its value of the type `f64`: declare it `` (`#insert` gives a text that only the check reads). Until 2026-12-10 a form that the inference did not know took `int`, and the value was converted to it with no error: `g := #run half()` held 2 for 2.5 (`tests/global_inferred_types.fm`, `tests/error_global_inferred_type.fm`). Refused: check the value before the bodies to take its type, which would run each `#run` of a variable before the notes and the constants of `#run`, in another order than today.
- **A typed constant of the file checks its value against its type** (`check_typed_constant_value`, before the bodies), as a typed constant of a body does: `C : u8 : 300` is `` `300` does not fit in `u8` ``, and `C : Shape : [2]int{1, 2}` is an error at its value. After an error the constant has the invalid type, so a use gives no second error. Until 2026-12-10 the value was not checked: `C : u8 : 300` held 44 and `C : int : 2.5` held 0 (`tests/error_typed_constants.fm`).
- **A constant of a body takes a type as one of a file does**: `COUNT : u64 : 4`, `A, B : int : 3, 4`. Its value is checked against the type as an initializer is (`body_typed_constant`), the interpreter gives it as a value of that type, and a type of a procedure takes a procedure, a literal or a name. Until 2026-12-10 the parser refused it in a body (`tests/local_typed_constants.fm`, `tests/error_local_typed_constants.fm`).
- **A constant has one rule, in a module and in a body**: its value is known at compile time, so it reads no variable, and a call in it needs `#run`: `SIZE :: #run table_size()`. Reason: `#run` marks each place where the compiler runs the code of the program, so a reader sees it; a constant that called a procedure with no mark ran code, perhaps with effects, where the text looks like a value. Each is an error at its place (`tests/error_local_constant_rule.fm`), and a use of a refused constant gives no second error. Before 2026-12-09 a local constant ran a call with no `#run` and read the first value of a variable of the file; no site of the repository, nor of modus, did either (a check of each tree with the rule, and a scan of the text for the bodies that no check reaches).
- **A constant that reads itself is an error at each constant of the cycle, once**: directly (`A :: A + 1`), through another constant, or through a field or an element of a record or array constant (`SELF :: Pair{b = SELF.b}`): "this declaration depends on itself". A field that reads another field of its own constant is no cycle (`Pair{a = 1, b = P.a}`). The checker marks a constant busy while it evaluates a field or an element of it (`const_projection_enter`) or while the interpreter evaluates it, as it does for a declaration, and reports each declaration of a cycle once (`declaration_cycle_error`). Before 2026-12-09 a cycle through a field or an element recursed until the stack of the checker ran out, and a cycle of two scalars gave 48 copies of its error (`tests/error_constant_cycle.fm`).
- **An element or a field of a constant can be any constant**: the name, a field or an element of another constant (`[2]Color{PINK, THEME.accent.foreground}`), a field of a literal, a conversion, a ternary or a `#run`. The compiler writes a literal of names, fields and elements from its nodes (`const_initializer_is_written`), and the interpreter evaluates a constant with another form (`const_aggregate_settle`). The value of a constant reads no variable, and it calls a procedure only inside `#run`: each is an error at its place. Before 2026-12-09 each of these elements was zero in the data of the program, with no error; refused: an error for each form that the writer did not know, as each one is a constant of the language.
- **A constant can hold a procedure**: in an element or a field of a constant (`[2]Entry{{proc() -> int { return 3 }}, {seven}}`), as a constant of a procedure type (`F : Call : seven`, `F : Call : proc() -> int { return 7 }`, `F : Call : nil`), or in a value of `#run`. Its value is the address of the procedure, a call of `F` is a call of the procedure, and `#run` calls it too.
  - The checker makes a procedure of each literal in the value of a constant, as a body does with its literals (`procedure_literal_lift`, from `check_const_initializer`), so the writer of the data points to a symbol.
  - A scalar constant keeps the symbol of its procedure as its value (`const_is_procedure`, `constant_procedure`), whether its value is a name, a literal or a `#run`. A call of it is a direct call of the procedure, and a local constant of `#run` too.
  - The code generator emits each procedure that a constant names: from the nodes of a literal constant, and from the value of a `#run` (`dce_mark_value_procedures`). A value of `#run` in a body, in an initializer or in a note can hold one too: the checker records each such value with the procedure that holds it (`run_value_record`, `Program.run_values`), and the code generator marks its procedures when that procedure is reachable, or always for a value that no procedure holds. Refused: a test in the walk of the bodies, at each node that can hold such a value; it was simpler, but each test in that walk cost 0.5 to 9 million instructions in a debug build of `src/driver` (an extra saved register in a recursive procedure), where the list costs none.
  - A constant of a procedure type takes a procedure that is not polymorphic, of its type, its literal, or `nil`. A call of a nil constant is an error at the call.
  - Before 2026-12-10: a literal in an element of a constant was address 0 at run time; a procedure that only a value of `#run` named was not emitted, and the writer stopped with an internal error; a value of `#run` in a body stored the number of the symbol; a typed constant of a procedure type had no value and no error; and a call of a scalar constant of `#run` stopped the lowering (`tests/procedure_constants.fm`, `tests/error_procedure_constant.fm`).
- **A value of `#run` or of a note that holds a slice is constant data**, wherever a body, a global or a default reads it: the checker gives each recorded value whose type holds a slice, not behind a pointer, a constant of its own (`run_value_data_add`, `Run_Value.data`), whose value the writer lays out in read-only data with the elements of each slice and their relocations, as for a constant of a body; the lowering copies it into its place (`lower_run_value_data_into`), also as a variant of a union. The lowering lays out no data, so it could not point a slice of `#run` at its elements: `flag = f.note(Flag)` with `examples = []string{"a", "b"}`, `list := #run make_list()` and `G := #run make_flag()` were internal errors until 2026-12-11 (`tests/run_slice_values.fm`). A value of no slice keeps its form of scalars (`lower_ct_value_into`). Step 5 of [one_ir.md](../infrastructure/one_ir.md) makes each result of `#run` constant data; this constant is its form until then.
- **A constant of a union type is an aggregate constant**, as a record is: its bytes are in read-only data, its variant at the start and the tag of its layout after it. Its value is a variant (`C : Value : "text"`), a conversion (`Value(2.5)`), `nil`, the name of another constant or a `#run`; the writer takes a literal of a variant of the exact type (`const_initializer_is_written`), and the interpreter evaluates the others. A value of a type with no register form that `#run` gives lives in read-only data too, whatever form the interpreter holds: nil, a byte slice. The interpreter counts the variants of each union from 1, with 0 for nil, and each writer of its values (the data, the lowering, WASM, the walk of the reachable procedures) turns that count into the tag of the layout (`union_variant_tag`), which counts the variants of a `#no_nil` union from 0.
  - Before 2026-12-10: the writers read the count of a `#no_nil` union as its tag, so `G: Strict = #run make(0)` held the next variant; the lowering refused a union of the interpreter (`C.shape`); WASM wrote no union; and a constant of a union with no `#run`, or a nil of `#run`, had no place in read-only data, so its use recursed in the lowering until the compiler crashed (`tests/run_union_values.fm`).
- **A procedure is a value of the variant of its signature**: `Action(seven)` and `a: Action = seven` for `Action :: union { proc() -> int, int }`. A declared procedure keeps the names and the defaults of its parameters, so its type is another one than the signature written as a type; the variant matches by `types_assignable` (`checker.union_find_variant`), in the check and in the lowering. Until 2026-12-10 only the same type matched: the conversion was an internal error of the lowering and the assignment an error of the check (`tests/run_union_values.fm`, which builds the forms for Windows too).
- **`&u.(T)` of a union variable** is the address of the variant in the union, after the check of the tag that traps, as `u.(T)`.
- **A local of the body takes the name of a parameter**: `x := x`.
- **`f() or_return`** of a call whose one result is the error gives no value.
- **The untyped constants of a ternary** take the type of the place when both fit it. Where the place gives no type, an untyped branch takes the type of the other branch, in native code and in `#run`: before 2026-12-10 `#run` kept its untyped value, so `(u8(value) if c else 200) + 100` gave 300 there and 44 in native code (`tests/run_ternary_branch_type.fm`, found by `formulatool fuzz`).
- **`for x in f()` calls an iterator**, as in Odin: `f` gives `(T, bool)` or `(T, I, bool)`, and the loop calls it before each turn until its last result is false. The second name of the loop takes `I`.
- **`for e in set` gives the elements of a bit set**, from the least.
- **`a <= b` of bit sets is a subset**, `a >= b` a superset, and `<` and `>` the strict forms, as in Odin.
- **`p[low:]` of a multi-pointer is a multi-pointer**: it has no end to count. `p[low:high]` and `p[:high]` give a slice.
- **`len`, indexing, and slicing reach through a pointer** to an array, a slice, a `#simd` vector, or a string: `len(p)` and `p[i]` with `p: ^[]u8`. `len()` accepts `string`, `cstring` (NUL-terminated byte length at compile time and runtime, returning `0` on `nil`), slices (`[]T`, `#relative`), fixed arrays, `#simd` vectors, non-multi pointers to those types, and `enum`/`array`/`#simd` type expressions; it rejects structs, unions, scalars, enum values, multi-pointers (`[^]T`), `nil`, and arbitrary types at compile time.
- **`_` gives no value**: it takes the value that an assignment discards (`_ = f()`, `first, _ := pair()`), and an expression that reads it is an error at `_` (`` `_` gives no value: it only takes the value that an assignment discards ``). Before 2026-12-10 the check passed `take(_)` and `value := _`, and the lowering stopped with an internal error (`formulatool fuzz` found it in a mutant).
- **An untyped integer constant is exact** up to 128 bits, in the checker as in `#run`: `0xFFFFFFFFFFFFFFFF` is 2^64 - 1, not -1. An operator between two untyped integer constants works on 128 signed bits, and a constant keeps its high half (`Constant_Int.high` when `wide`, `Symbol_Info.const_high`), which a conversion to `u128` or `i128` reads; a value that fits in 64 signed bits keeps the form of an `i64`, so the readers of `eval_const_int` see no change. A constant that a variable of `int` takes keeps its low 64 bits, as before. Before 2026-12-11 the checker folded untyped constants on 64 signed bits: `0xFFFFFFFFFFFFFFFF > 0` was false, `0xFFFFFFFFFFFFFFFF / 3` was 0, `-16 >> 2` shifted in zeros, and `wide: u128 = BIG` with `BIG :: 0xFFFFFFFFFFFFFFFF` was 2^128 - 1 (`tests/untyped_constants_exact.fm`; found while fixing the same fault of `#run`, which `formulatool fuzz` found).
- **A constant of a `bit_set` of 16 bytes holds its 128 bits**, as a constant of a smaller set holds its bits: its high word is the high half of `Constant_Int` and of `Symbol_Info`, the set operations, `~`, `in` and `card` read both words, and a name of such a constant lowers to its two words. Until 2026-12-11 the fold of `card` read the low word alone: `#assert(card(Wide{100}) == 1)` failed (`tests/bit_set_literal_constants.fm`). Before 2026-12-11 the checker folded no set of more than 8 bytes, so `X :: S{.A, .C}` of `S :: bit_set[R; u128]` had no value and no type: `s := X` dropped the declaration of `s` with no error, and `s: S = X` stopped the lowering with an internal error (`tests/bit_set_wide_constants.fm`; found by the agent of the backends).
- **A set literal with no type takes the type of the set on the other side of its operator**, in a constant as in a body: `Y :: X - {.A}`, `S{.A} + {.B}`, `X == {.A}`. The fold of each binary operator gives the literal that type before it folds (`const_set_literals`), in each walk of a constant expression. Before 2026-12-11 only a set of 16 bytes read such a literal: for a smaller set, the constant had no value, and each use of it was the error "the constant `Y` has no value" (`tests/bit_set_literal_constants.fm`; found by the generator of `formulatool fuzz`, when it learned the constants of sets).
- **`min` and `max` take members of an enumeration**, ordered by their values.
- **`u.?` and `u.(T)` before `or_else` or `or_return`** give the variant and whether the union holds it, as in Odin.

## Integers of 128 bits

`i128` and `u128` live in two registers. Addition, subtraction, comparison, shifts and the bitwise operations are inline, `&~` and `&~=` too: before 2026-12-10 the lowering had no case for those two and stopped with an internal error (found by `formulatool fuzz` in a quarter of its programs). A conversion of an untyped constant, `u128(1 << 100)` or `i128(0x1_0000_0000_0000_0000)`, keeps its 128 bits, as `#run` does: before 2026-12-10 the lowering read it as a scalar and kept its low 64 bits. Multiplication is inline (`mul` and two `imul`). Division and remainder call two procedures of the runtime of formula, written in formula. 31 files of modus use them.

- **The debug mode keeps them in memory**, as a record of two words. The lowering writes each operation on the two halves with the operations of 64 bits of the IR, so the backend and the interpreter need no new instruction. The product of the low halves comes from four products of 32 bits, because the IR has no high multiply yet.
- **Division is a loop of 128 steps at each site** until the runtime library exists. Its divisor is checked as for the other integers ("Semantics").

## Semantics

These rules are fixed, so a program has no undefined behaviour from arithmetic:

- **Integers wrap** on overflow, as Odin.
- **A shift by the width or more** gives 0 (or the sign for `>>` on a signed value), as Odin.
- **An integer division or remainder checks its divisor**, in each mode, with no opt-out: `/`, `%`, `%%` and their `op=` forms, at each width. A divisor of zero calls the handler of the context with "division by zero" and the place of the operator, then traps. The least value of a signed type divided by -1 does the same with "the quotient of INT_MIN / -1 does not fit", for the remainder too, as the processor faults on both. A constant divisor of 0 is an error of the check; any other constant needs no check, and -1 checks only the dividend. Before 2026-12-09 a division by zero ended with `SIGFPE` and no report, and the least value divided by -1 wrapped. Refused: the wrap, as the processor faults on it and a quiet wrong quotient is worse than a report; a check in debug only, as a mode must not change the result of a program.
- **An index out of bounds, or a bound of a slice out of `0..=len` or below the low bound,** calls the bounds handler, unless `#no_bounds_check` is on the procedure or the block. The bounds handler stops the program with the place of the source ([context.md](context.md), "What the context holds").
- **`target op= right`** computes the place of the target, then runs the right side, then reads the target. A call in the right side that writes the target through a pointer is not lost, in each backend and in `#run`.
- **The layout of a type** is the layout of Odin for the same declaration: size, alignment, field offsets, the place of a union tag. A test compares the size and the offsets of each type of modus under both compilers ([../infrastructure/translator.md](../infrastructure/translator.md), "The checks").
- **A float literal** is the nearest double, ties to even, for any count of digits and any exponent. The compiler computes it with integers, not with the floats of its host, so each build of the compiler reads the same bits. A literal past the greatest `f64` is an error.
- **A `0h` literal gives the bits of a float**, as in Odin: 16 hex digits for an `f64`, 8 for an `f32`, with `_` between them. The value is exact: the bits of an `f32` widen to the `f64` of an untyped constant with integers, so a subnormal stays exact and a NaN keeps its payload. Another count of digits is an error.
- **The escapes of a string or a rune** are `\n \r \t \b \f \v \a \e \0 \\ \' \"`, then `\x` with 2 hex digits (one byte), `\u` with 4 and `\U` with 8 (a code point up to U+10FFFF, in UTF-8 in a string). Any other escape is an error at the literal, also a digit after `\0`: the language has no octal escape, and C reads `\012` as one. Refused: an unknown escape that gives its letter, as before 2026-12-09; `"\d"` or `'\101'` then meant something else in silence.
- **A rune literal holds one character or one escape**; any other content is an error at the literal.
- **The lexer checks each literal as it reads its bytes**, so a literal in a constant that nothing reads, in an attribute or in an import path is checked too, and a string with no `\` costs nothing more. The parser reports the first literal problem as the error of the file, as a syntax error. Refused: a check where the parser takes a token, which cost 6% of the parse of the compiler.
- **`_` goes between the digits of a number and after a base prefix**: `100_000`, `0x_FF`, `0b1111_0000`. `1_` and `1__0` are accepted: they never make a parse ambiguous.
- **A float operation** uses the instructions of SSE and AVX, round to nearest. The compiler never contracts `a * b + c` into one fused instruction unless the source calls `fused_mul_add`: the result of a float expression is the same at each optimisation level and in the interpreter of compile-time code.

## Errors

- **An error is a value.** A procedure that can fail returns an error value as its last result: an enumeration with `None = 0`, or a union. `or_return` returns the error to the caller; `or_else` gives a default.
- **No exception, no unwinding.** A program that cannot go on calls the assertion handler of its context, or traps.
- **The type `!`** is the result of a procedure that never returns.

## Memory and data orientation

- **No garbage collector, no reference count.** Memory is owned by the program.
- **Arenas are the default.** The base library gives `Arena` (a block of memory and a place), and `new`, `make` take the allocator of the context or an explicit one. The code of the system of modus passes an explicit arena, as it does today.
- **No hidden allocation.** No construct of the language allocates. A string literal is constant data. `[dynamic]T` and `map` are not types of the language: they are records of the base library (`Array($T)`, `Map($K, $V)`) whose procedures take an allocator. Reason: the reader sees each allocation as a call.
- **Structure of arrays.** `#soa[N]T` and `#soa[]T` store each field of `T` in its own array, with the syntax of an array of records. modus uses none today (0 files); the form exists because it is the main layout of data-oriented code, and the compiler pays for it only where a program uses it. A `#soa[]T` has the layout of Odin: one pointer for each field, then the length; a `#soa[]T` type has the count 0, which no `#soa[N]T` has.
- **Zero is a valid value.** Each declared variable is set to zero, unless it is declared with `---`.

## Source modules

- **A folder is a source module**: the package of Odin. The files of a source module parse in parallel and share one scope. A source module builds to a module, the binary of modus ([modules.md](modules.md)).
- **A collection** names a root folder: `base:`, `modus:`. The build program gives each root ([metaprogramming.md](metaprogramming.md), "The build program"). There is no search path of the host.
- **`@(private)`, `@(private="file")`** as Odin. A declaration `@(private="file")` is in a scope of its file, which the file reads before its source module: it shadows a declaration of the source module with its name, and two files may each declare one. **`@(export)`** marks an export of a module.
- **A declaration that is no type takes the name of a builtin type in a call.** `cstring :: proc(...)`, in a source module or in a procedure, is called by `cstring(x)`, as a local variable is; a type declared with that name (`int :: i32` of `std:sys/c`) does not replace the builtin type in its source module. The check, the inference of types, the constants and `#run` follow this one rule (`checker.call_names_declaration`). Before 2026-12-10 such a call was a conversion to the builtin type, and the lowering stopped on one with two arguments.

## The prelude

- **A conversion to an instance of a parametric type** is a conversion as `int(x)` is: `Maybe(int)(5)`, `Option(int)(5)`, in a body, in a constant of the file or of a body, and in `#run` (`call_names_parametric_type`: a call whose callee is `Maybe`, `Atomic` or a polymorphic type of the module or of an import). Until 2026-12-10 the check and the interpreter took `Maybe(int)` for a call of a procedure, and the inference of the type of a constant did not know the form, so `M :: Maybe(int)(5)` had no type and no error (`tests/parametric_type_conversions.fm`).- **Some types of the language are formula code.** The compiler loads a source module `base:builtin` from text that it holds, after the modules of the source, and looks a name up there after the names of the language. `Maybe :: union($T: typeid) { T }` is its first declaration. The integers of little-endian bytes of Odin, `u16le` to `u64le` and `i16le` to `i64le`, are distinct types there: the target has these bytes. Reason: a type that formula can write needs no code in the compiler.

## What formula drops from Odin

- **The implicit context of Odin.** formula has its own ([context.md](context.md)). modus uses none of the Odin context in `src`.
- **`[dynamic]T` and `map`** as built-in language types (they live in `std:collections` with explicit allocator ownership). Built-in `any` (`{data: rawptr, id: typeid}`) and `..any` variadic parameters are supported with demand-driven `.rodata` RTTI emitted only when `std:reflect.__compiler_type_infos` is reachable, keeping binary size and startup cost zero for programs that do not use reflection.
- **`core:`.** The library of formula is `base:` (the runtime, the intrinsics, arenas, `Array`, `Map`). modus imports `core:` only in its copy of the cryptography of Odin, which is then a source module of modus.
- **The linker of the host for `#foreign` blocks.** A declaration with no body names an import; on Linux, the ELF wrapper fills the imports that reach the system ([../infrastructure/outputs.md](../infrastructure/outputs.md)).
- **Matrices, `bit_field`, `#relative`, `#unroll`.** The `src` of modus uses none (report of 2026-12-01).

## Refused forms

- **A new syntax.** A syntax far from Odin makes the translation a rewrite, and a reader of modus learns a second language. The cost of an Odin syntax is zero for this user.
- **Undefined behaviour for speed** (signed overflow, a shift past the width, a value of an enumeration that names no member). Each one makes an optimisation possible and makes a fault silent. The cost is measured where it matters: the loops of modus that need a bound say it with an explicit check.
- **Operator overloading.** A reader of `a + b` knows the cost without the types. Vectors and integers of 128 bits get their operators from the language.
- **Automatic vectorisation.** Section "Vectors".

## Open questions

- **The set of intrinsics.** The 67 kinds that the `src` of modus uses ([../infrastructure/translator.md](../infrastructure/translator.md), "The counts of `src` and what they decide"), minus the 3 of WebAssembly. Each one gets a form in the interpreter and in the backend. The instructions of the 35 inline assembly procedures have theirs (section "Procedures").
- **`f16`.** No user today.
