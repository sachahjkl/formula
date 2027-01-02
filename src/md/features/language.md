# The language

## Purpose

formula is a low-level, data-oriented language for code that must be fast and must say what it does: an operating system, its libraries and its tools. Its base is base Odin, so that the Odin subset of modus converts to it mechanically ([../infrastructure/translator.md](../infrastructure/translator.md)). It adds what Jai showed: an implicit context ([context.md](context.md)) and compile-time execution with a compiler event loop ([metaprogramming.md](metaprogramming.md)).

## Constraints

- **The Odin of the `src` of modus converts by rule, not by hand.** 606,617 lines (2026-11-30). Each construct of that subset has one formula form, and the layouts of its types are the layouts of Odin. The tests (235,000 lines) and the tools (246,000 lines) import `core:`, so their conversion is not mechanical ([../infrastructure/translator.md](../infrastructure/translator.md), "The scope").
- **One pass of the compiler reads each line once.** The grammar needs no symbol table to parse, and a declaration can come after its use.
- **No hidden cost.** The compiler inserts no allocation, no exception path, no hidden copy of a large value and no call that the source does not show, except the checks of "Semantics" below.

## Type layout

The compiler and the reflection tables use the same byte offsets and sizes.
An array length and the padded byte size of any type must each fit in `u32`.
An explicit alignment must be a positive power of two that fits in `u32`.
It can raise the alignment of the type. It cannot lower the alignment of a member.
Packing controls the alignment of fields. A placement can overlap an earlier field.
Two direct fields cannot expose the same name. The blank name `_` does not expose a field.
A value cannot contain itself, directly or through other values. A pointer can refer to the enclosing type.
The layout of `Maybe(T)` follows the rules for the single-variant union `union { T }`.
Big-endian integers store the most significant byte first, including in constant records and arrays.
A numeric conversion uses the integer value, including its sign, when it reads such an element.

A bare `{}` field default takes its type from the destination. It has no element or bound to check.
Do not open a nested layout walk for it. The record's layout walk follows the field type and rejects value cycles.
The record inherits the destination's default writes after that layout completes.

## Expression checking costs

The Build View can replay checking in a fresh workspace on its worker. Reuse
the build settings and skip output generation. Keep the replay separate from
the original build timeline: the sources can have changed, and clock reads
change the cost. Compile the expression hooks only with `GUI=true`. The
inspector reads the expression clock only in a replay. Run
`formula test tests/checker_typing_profile.fm --define GUI=true` to test recorded
counts and exclusive costs with a deterministic clock.

Count visits to the expression checker by syntax family. A repeated check,
including an aborted parallel attempt, is another visit. A call can resolve
its target without a separate identifier or selector visit. Put this work in
Calls. The table covers expression checking, not the entire Check phase.

Attribute elapsed time to the innermost active family on each worker. Charge
the parts of an iterative expression level to that same level, without a
second visit when the level resumes. Sum the workers after they join. This is
elapsed worker time, which can include pauses and can exceed wall time. Report
it as an instrumented cost with rounded units, without estimates for the
unmeasured parts of checking.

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
| Distinct types | `Handle :: distinct u64` | No implicit conversion. A distinct record keeps the fields of its base, in a selector and in a literal (since 2026-12-11; `tests/distinct_record_fields.fm`) |
| Arrays | `[N]T`, `[]T` (slice: address and count), `[^]T` (multi-pointer), `string` (a slice of bytes of UTF-8), `cstring` | Bounds checked by default, `#no_bounds_check`. A slice literal `[]T{...}` keeps its elements in an array of the procedure, or, at the level of the file, in an array of the section of its variable, as in Odin; an element may name its index |
| Bit sets | `bit_set[E; u32]`, `bit_set[0..<64]`, `bit_set[0..<128; u128]` | A flag set is a bit set of an enumeration. A set of 128 bits lives in memory as an integer of 128 bits |
| Vectors | `#simd[N]T` | First class: section "Vectors" |
| Integers | `i8` to `i128`, `u8` to `u128`, `int`, `uint` (64 bits), `uintptr`, endian forms `u32le`, `u32be` | `i128` and `u128` are full types: section "Integers of 128 bits" |
| Floats | `f32`, `f64` | No `f16` and no 80-bit float until a user needs it |
| Control | `if`, `for` (three forms and `for x in`), `switch` statements (with `fallthrough` and `#partial`), value-producing `switch` expressions ([match.md](match.md)), `defer`, `break`, `continue` with labels, `#if` (a compile-time `if`) | `#if` replaces Odin's `when`, freeing `when` as an identifier |
| Patterns | patterns in the cases of `switch` (`case Key{code = .Escape, pressed}:`, `case int(0..<10):`, `&name`, `_`), a guard `case P if cond:`, the test `x is P` | [match.md](match.md). `is` is a keyword |
| Errors | several results, `or_return`, `or_else`, `or_break`, `or_continue`, `or { ... }`, `or err { ... }`, `defer #on_error` | Section "Errors" |
| Source modules | one folder is one source module (`#module name`), `#import "collection:path"`, `alias :: #import "collection:path"`; it builds to a module | [modules.md](modules.md) |
| Foreign & inline asm | `#foreign "libc.so.6" "c" { ... }`, `#asm(...)` | Library and calling convention belong to the block. |
| Compile time | `#run`, `#insert`, `#code`, `#assert`, `#load` of a declared input, `#config`, `#if` | [metaprogramming.md](metaprogramming.md) |
| Places | `#location()` (its own place), `#location(name)` and `#location(module.name)` (the place of a declaration, as in Odin: its file, the line and column of its name, and the name of a procedure), `#caller_location`, `#line`, `#file`, `#procedure` | A `Source_Place` value. `#location` of a local or an expression is an error. A test names the place of a check from its procedure: `testing.place_below(#location(divide), 1)` ([../infrastructure/tests_as_code.md](../infrastructure/tests_as_code.md)). A constant of a place (`LOC :: #location()`) is a record constant: `LOC.line` reads its field, also in `#assert`; the interpreter gives its value |
| Context | `context`, `push_context`, `context = value` for the rest of a block, `#add_context` | [context.md](context.md) |

The source length must fit its unsigned 32-bit end offset. Each token's one-based line and byte column must fit the `i32` fields of `Source_Place`.
A file can exceed 2 GiB when the tokens still meet these bounds. See [source places](context.md).

The checker folds a direct position field such as `#location(target).line` with its declared field type.
The field uses the same position as a whole `Source_Place` constant, without allocating a record.
Conversions and aliases read the resulting constant value, even across imports.
If an aggregate defers its storage, the checker saves the field value for the static writer.
The name in `#procedure` and in a position without a named target comes from the enclosing procedure.
A constant keeps the name from its initializer, including when a nested procedure reads it.
At module scope the name is empty.
An omitted `#caller_location` argument still uses the procedure and position of the call.

An ordinary parameter default has a declaration site and an evaluation site.
`#procedure` and `#location()` describe the declaration, including the procedure name, even when the caller evaluates the expression.
The checked signature supplies the default. A procedure type written inside another procedure uses that enclosing procedure.
Never infer the name from a dynamic call target. A generic declaration uses the same name as its body.
An omitted argument that reads `#caller_location` uses the site of the call, including when it reads just one field.
Use the same rules in `#run`. Folding an omitted argument in the current body lost the procedure name or mixed two different places.
When evaluation of a nested default resumes, restore the declaration and call sites of that default.

An unresolved scalar constant can still have a valid expression type. A variable read in its initializer must fail at the declaration, before lowering needs the missing value. This applies even when the variable has a literal initializer or the constant has no uses.

An unannotated global uses the default value type of a named constant, including through an alias or a module qualifier.
For a default `#load`, this type is `[]u8`. An explicit `string` or `[]u32` load keeps its declared type.
Infer this type before the first use. Apply the same constant reference rule when checking the initializer, without changing when its dependencies evaluate.

## Procedures

- **Qualified types and layout queries.** In type syntax, a file import owns its qualifier even if a record or value has the same name. Without an import, a record type or instance can qualify a nested type. A layout query checks a local or imported qualifier before a global of the same name. Resolve each prefix of a selector as a layout operand before checking its type for a record parameter or nested type.
  For a bare operand, direct queries and their aliases use the same binding as a value reference.
  A winning local variable takes priority over a `using` field. The field takes priority over local constants and module declarations.
  A layout or fixed-length query needs only the field type. It does not read the record or follow pointers at run time.
  A record namespace declaration or record parameter can also use a value as its qualifier. Check the qualifier's type, but do not evaluate it.
  Calls, writes and transfers inside that qualifier do not affect the surrounding execution. A field selection still evaluates its base.
  Constant initializers and array lengths use the same checked selection. The constant walk skips a checked static qualifier and reads the selected value.
  An earlier parameter supplies the qualifier type for the same static selection in a signature length.
  The same parameter hides a global with that name when the length uses the name without a selector.
  A type query can inspect the parameter. An evaluated read still needs a constant value.
  A visible local with the same name takes priority over the parameter.
  Otherwise, the parameter takes priority over a promoted `using` field, as it does in the procedure body.
  An ordinary field still needs a receiver value.
  The checker and the constant fold share the signature bindings for that length, including nested `#if` and `#run` operands.
  Keep these bindings within the length's syntax. Do not lend them to a separate declaration, procedure, or file.
  Prepare a static selection in a conditional operand only when the fold reaches that operand.
  A skipped operand can supply a type and report errors without reading the selected constant.
  The name filter identifies candidates only. A matching field still needs a constant receiver in these contexts.
  A filter match does not bypass the rules for address constants or change the values that an array length accepts.
  Resolve an alias through a value with the declaration dependency walk. Follow each checked static selector to its type, regardless of declaration order.
  Collect possible static names from templates and extensions before checking bodies. A worker copies the name filter with the program.
  Test three positions in one word with separate parts of the name hash.
  A collision on a common field can otherwise send many bodies back to the coordinator.
  A missing bit rules out a static name without borrowing a probe checker or changing binding marks.
  A match only requests a type inquiry. Resolve the name in the requesting file, including its private extensions and promoted fields.
  Reuse the inquiry's consecutive field selections while checking the same chain. A repeated field name must not trigger a new walk of each prefix.
  An expression probe does not publish the unevaluated receiver flag. Use the inquiry's checked field bindings to identify consecutive direct record fields before restoring its annotations.
  Carry only the field count into the ordinary check. Stop at a static selection, another expression form, or any selection without a direct field binding.
  The ordinary check still validates the receiver, omitted arguments and each field. A failed or blocked inquiry provides no field count.
- **Nested procedure specialization.** A procedure literal keeps the constants, procedure names, static locals, and polymorphic bindings visible at its declaration. A specialization uses that scope for parameter types and its body, including when an expected procedure type selects it. Its own parameters can shadow those bindings. Specialization does not capture runtime locals or add names from the caller.

- **Four call forms.** The default form takes the context when the procedure needs it ([context.md](context.md), "How the context travels"); `"formula"` names it. `"contextless"` refuses any use of the incoming context. A failed check there calls the handler of the default context ([context.md](context.md), "A check with no context"). Procedure values keep their calling convention. The compiler can adapt a known contextless procedure to a Formula closure and preserve the effect check at its entry. `"c"` uses the AMD64 System V C ABI on non-Windows targets and the Win64 ABI when `--define TARGET_OS=Windows`, so one binding works on both Linux and Windows. `"win64"` always uses the Microsoft x64 convention (for example UEFI).
- **AMD64 System V C struct-by-value ABI for `"c"`.** On non-Windows targets, aggregates up to 16 bytes with naturally aligned fields classify per eightbyte as `INTEGER` (`rdi`, `rsi`, `rdx`, `rcx`, `r8`, `r9`; returns in `rax`, `rdx`) or `SSE` (`xmm0`..`xmm7`; returns in `xmm0`, `xmm1`), with `INTEGER` dominating `SSE` inside an eightbyte. If insufficient GP or XMM registers remain for all eightbytes of an aggregate, the entire aggregate passes by value on the stack without consuming remaining registers. Aggregates larger than 16 bytes or containing unaligned fields (`MEMORY`) pass by value on the stack and return through a hidden pointer in `rdi` returned in `rax`. Scalar returns narrow-canonicalise after `"c"` calls.
- **The names of Odin for System V on x86-64 are names of `"c"`**: `"cdecl"`, `"system"` and `"sysv"`. Odin gives the same calls to these four names on this target. The other names of Odin (`"stdcall"`, `"fastcall"`, `"naked"`, `"none"`) are errors: modus uses none, and each one is another convention or a procedure with no frame.
- **`"win64"` counts places, not classes.** The argument at place 0 to 3 goes to `rcx`, `rdx`, `r8` or `r9`, or to `xmm0` to `xmm3` for a float; the next ones go to the stack, 8 bytes each, above 32 bytes of shadow space that the caller reserves, with `rsp` on 16 bytes at the call. A record, an array or another value in memory of 1, 2, 4 or 8 bytes goes as its bytes in a register; any other size goes by the address of a copy that the caller makes, which the callee may write. The one result comes in `rax`, or `xmm0` for a float; a record of 1, 2, 4 or 8 bytes in `rax`; a larger one through a hidden pointer at place 0 (`rcx`), which the callee returns in `rax`. A procedure of `"win64"` has at most one result. It keeps `rbx`, `rbp`, `rdi`, `rsi`, `r12` to `r15` and `xmm6` to `xmm15`: it saves `rsi`, `rdi` and the ten xmm registers in its frame, because the procedures of formula that it calls do not keep them. The caller clears the bits of a result above its type, which the convention leaves undefined. It has no context, as `"c"`. At compile time a procedure of `"win64"` runs in the interpreter as any other: the form changes only the machine code.
- **The default form is System V with two changes.** It returns up to four integer results in `rax`, `rdx`, `rcx`, `r8`, and up to four float results in `xmm0` to `xmm3`. A record of more than 16 bytes passes by address, never by value in registers. More than four results go through memory that the caller gives as a hidden first argument, as a result in memory does. Reason: one convention, close to the one the processor and the debuggers know, with the multiple results of the language in registers.
- **A default value is a constant or caller-evaluated expression**, as in Odin: a number, a string, `nil`, a record or an array of constants (`{}`, `Rule{...}`, or the name of such a constant), a procedure, or a context expression such as `context.allocator`. When a parameter omits its explicit type (`proc(limit := 10, allocator := context.allocator)`), the checker infers its concrete type from the default expression (concretizing untyped integer to `int`, untyped float to `f64`, untyped string to `string`, and untyped boolean to `bool`) and propagates `uses_context` only to callers that omit a context-reading default.
  An ordinary procedure signature checks its defaults with the compile-time bindings visible where it is declared. This also applies to procedure values.
  If a type query needs an omitted value, resolve the default's condition before reading its selected operand.
  A type query that only validates the call does not request the omitted value.
  An indirect call takes names, defaults and variadic arguments from its static signature.
  A closure follows the same rule as a plain procedure value. Its hidden environment does not take a source argument.
  Use the same structural comparison for both kinds of callable. Names and defaults do not change canonical type identity.
  Keep the declaration's parameter fields separate from the canonical shape. Closures with that shape share one entry signature.
  A local signature in a concrete specialization keeps that specialization's bindings. Runtime parameter values are not compile-time bindings.
  Inference and lifting can create separate signatures for the same literal. They share completed compile-time results through the declaration's expression nodes.
  A parameter default can use `or_return`. When a call omits the argument, the status propagates to the enclosing procedure or expansion.
  The result type and defer rules of that scope apply, including through a chain of omitted arguments.
  A `return` statement in the default itself is invalid.
- **A procedure takes any count of parameters and results.** This includes polymorphic procedures, `#expand` and targets of `#bake_arguments`. Records and unions also accept more than 16 type or value arguments. See `tests/many_parameters.fm`, `tests/many_operands.fm` and `tests/many_poly_parameters.fm`.
- **`name :: other` is a second name of a procedure** (`other` or `module.other`), polymorphic or not, as in Odin.
- **`#force_inline` and `#force_no_inline`** as Odin: 535 and 47 procedures of the `src` of modus keep their meaning. Before a call, as `#force_inline f(x)`, the call stays a call: it is a statement.
- **A call with several results as the one argument of a call** gives its results to the first parameters, and the defaults take the rest: `answer_of(open(...))`. Each result has the type of its parameter. Odin also spreads such a call among other arguments; modus has no such call, so formula refuses it.
- **A return takes calls with several results among its values**: `return nil, failed(outcome)` gives `nil` to the first result and the results of the call to the next ones, as in Odin.
  Check each forwarded tuple element against its result slot by type identity or a valid `#as` projection.
  Other expressions in the same return keep their usual implicit conversions.
- **Count the values, not the expressions, in a return.** A call contributes all its results. Only a final success code can be implicit (see Errors). Report a wrong count at the return before guessing which position has a wrong type.
- **Every path to the end of a procedure with results needs a return.** Apply the same rule to a concrete generic instance,
  a lambda and an expansion. A `break` from `for {}` can reach the closing brace. It cannot supply an implicit result.
  A short success return still requires an explicit `return` and the preceding values.
  An enum switch without a default can miss an unnamed value. Keep the check for every member, then handle the unmatched path.
  A switch expression already traps on that path. An ordinary switch statement still runs no case.
  An unguarded pattern that matches every value ends the search. Only an explicit jump can then reach a later default.
  An evaluated pattern bound can transfer control before a match. Keep that transfer even in an `is` expression.
  A condition can have a known result after a choice. Only arms that reach the end of the expression supply a value.
  A true guard closes the search only on paths that match its pattern. A missed pattern skips the guard.
  A test can prove that one result excludes every closure write in that test. That edge keeps the exact incoming bindings,
  including captures from earlier tests. The other edge keeps the checker's ordinary join. This also applies during replay.
  Partition scalar facts by whether a closure write has occurred. Join each partition at every choice to avoid enumerating paths.
  Start with unknown locals. Boolean copies share the value at the copy site. Negation reverses its meaning.
  A direct pointer to a boolean local follows that slot through reassignment. An unknown mutation ends the proof.
  Only adjacent declarations can seed the first test. A first literal match can constrain a boolean subject in its guard.
  A return or jump removes its path from the normal result. At the next conditional, a branch that excludes
  the preceding conditional's writes takes the earlier bindings before any exit records them. Replay uses its own incoming bindings.
  Record a loop inside a deferred block with its jump destinations. Replay each iteration from its current bindings.
  Apply the preceding condition's proof before saving a break or continue, including jumps from switch tests and guards.
  If a short-circuit expression skips the whole loop, its incoming bindings also reach the next statement.
  Compare an integer result with a saved subject only while the original local still denotes that subject.
  This proof changes neither coverage nor control transfers.
  For a single known status, `true` or a zero enum member skips the failure action. A field of a variable remains unknown.
  For a computed array or a search, separate the first evaluation from later iterations. An empty input can skip the body.
- **A `-> !` body has no normal exit.** Its caller can rely on this promise in a return check, a switch arm or a failure handler.
  Reject a reachable return and any path to the body's closing brace. A deferred action starts after the exit decision.
  It cannot supply the proof. A nested procedure or expansion owns its own returns.
  Check each concrete body before publication. Use the declared signature for an import or an indirect call.
  An expansion can make the same promise. Its runtime arguments still execute before control enters its body.
  An ordinary call with no results carries no such promise, even if its implementation currently loops forever.
  A conversion between callable types cannot add this promise. The same restriction applies to a callback in a parameter or result.
  A conversion such as `Stop(callback)` evaluates its operand and produces a value. It does not invoke the callback.
  Only the outer call in `Stop(callback)()` uses the promise. Keep paths through the conversion for reads, returns and capture checks.
  A plain procedure has no slot for a closure's environment. Keep the closure type when converting a callback that needs that slot.
- **Evaluate runtime arguments in source order.** Use the declared parameter name for a named argument.
  Reordering arguments cannot turn a runtime expression into a compile-time argument or hide a transfer in that expression.
  The checker and lowering use the same argument mapping. The checked signature decides which defaults remain after a call with several results.
  Specialization can inspect arguments in parameter order. Discard its changes to the caller's closure bindings and deferred actions.
   An argument that needs a parameter type can wait for inference. If its inspection reports an error, stop that inference.
   Stop inference also when a dependency already reported the argument's error. Do not report a missing binding in either case.
   If a dependency is pending, let its owner retry the inspection. A wait does not prove a type mismatch.
   An error found only while probing a group member stays private to that probe.
  The outer call owns the checked calls in its arguments until binding ends. An inner call selects its target and runs `#modify` once.
  Candidate probes can read that result. They cannot consume the caller's pending reads or repeat a completed `#run`.
  A value block can need the parameter type for its final expression even when the only run belongs to a nested call.
  Inspect its statements in order. Let the checker select conditional branches and test the result against each candidate type.
  At the written position of a checked call, visit its runtime inputs for flow analysis and closure captures.
  Bindings from argument inspection do not publish unread-variable warnings. Inspection does not consume pending writes.
  The final check records unread locals and dead writes.
  Keep the selected signature and its effect diagnostics. Discard all call marks on every exit from the outer call.
  An inspected expansion keeps the specialized signature, the clone and the mapping of arguments to parameters.
  Bind its runtime arguments and enter its body at the written position. Only then can it write through a caller scope.
  A compile-time evaluation needs its own complete calls before the interpreter starts. It cannot wait for runtime binding.
  After specialization, check each explicit runtime argument once in source order against its parameter type. This includes fixed parameters that did not contribute to inference.
  Save each runtime argument that can carry closure state before checking the next argument. Include pointers and separate tuple results.
  Deferred calls save each argument at the same point during replay.
  Record one call after its inputs, even for a procedure with no result. A deferred call can write through a pointer.
  Replay binds snapshots to concrete parameter slots. The checked call signature supplies names and defaults even through a procedure alias.
  Walk positional arguments once. Each tuple projection advances both the template and runtime positions.
  Index concrete names only when the first named argument occurs. Baked names have no runtime slot.
  An expansion can reuse its caller's backing array for separate variadic elements. Ordinary calls acquire that storage only during lowering.
  An expansion binds its inputs before the cloned body runs. Inspection and unevaluated operands contribute no call steps.
  This capture check covers specialized procedure calls. Generic `#expand` calls bind syntax, scope, and runtime parameters in their own expansion path.
- **A declaration with no body** (`name :: proc "c" (...) ---`) names a procedure that the build binds: an export of an imported module, or a procedure of the runtime.
  The trailing `---` distinguishes this declaration from a procedure type. It has the same binding as a declaration in `#foreign _`.
  The checker records the import from the declaration and its absent body. A syntax capture retains these facts even when it predates the check.
  The linker needs a provider when an executable takes the address, even if the program never calls the procedure.
- **Declare a foreign procedure where its library is known.** In `#foreign "libc.so.6" "c" { ... }`, the first string selects a library. The second selects a calling convention. A name can stand for a reused library or a list of libraries. Use `_` when the block names no library. The compiler keeps the library for the executable writer.
  - The 1.0 freeze keeps the grammar and calling convention unchanged. Linux now enforces the declared library in native executables. The POSIX bindings and the Linux system link test used shorthand that could silently select a different library. Use the SONAME instead. Module imports keep their collection prefixes.
- **A signature inside a foreign block names a symbol.** The block already excludes a local implementation. A trailing `---` adds no information. Outside the block, the same bare signature declares a procedure type. This decision belongs to the parser, before symbol collection. An explicit member convention or `#abi` overrides the block. Never infer a calling convention from the library filename: one library can expose multiple conventions.
  A newline leaves the signature open for procedure directives. A semicolon ends it before a separate directive such as `#assert`.
  With `#type proc()`, the parser reads a type directly and skips the procedure declaration suffix.
- **A generic foreign procedure specializes its signature.** Explicit and inferred arguments select a concrete procedure type by the ordinary specialization rules.
  Each instance is still an import. Its link name and library come from the foreign declaration, independent of the specialization key.
  The calling convention of the declaration applies to every instance. Each signature used at a call must match the external procedure's ABI.
  Instances with the same link name follow the output's existing import resolution rules.
- **A foreign procedure is also a procedure value.** A WebAssembly module imports a foreign procedure when its code or emitted static data takes the procedure's address.
- **An attribute on an import** (`@(require) #import "x"`) is read and dropped: each import is a part of the build.
- **Attributes.** The compiler acts on the attributes that it knows (`@(export)`, `@(private)`, `@(link_name)`, `@(rodata)`, `@(require_results)`, `@(optimization_mode)`, `@(enable_target_feature)`, `@(static)`). It keeps each other attribute on its declaration, with no check, for the build program: `@(log_fact)` of modus is read by the build program of modus, not by the compiler.
- **A static local has one name and no caller frame.** Startup initializes it separately from calls to the enclosing procedure.
  Its initializer keeps the enclosing procedure as the owner of its source positions.
  This applies at startup, in `#run`, and in images without startup.
  Module and context initializers have no procedure owner, even when startup runs in a procedure.
  An omitted `#caller_location` argument in an initializer uses the initializer's owner and the call position.
  The checker uses the same local boundary as for a `#run` operand. The initializer can use its own locals, constants, globals and other static locals.
  A type query can inspect an outer local because the query does not evaluate it. A `compiles` probe checks its operand without using its value.
  A skipped `#if` branch adds no dependency. A jump must stay inside the initializer.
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
  Inputs and results must fit the available registers. A tied pair uses one register of the width of both values.
  A name can have only one binding. The same register can carry one input and one output.
  If an input and a result share a name, tie them to the same register. Two different registers leave the result inaccessible by name.
  Use `%` before a physical register. `$` always names a declared operand.
  `#clobber` reserves a register for the body. `#clobber memory` and `#clobber %flags` describe other effects.
  A repeat prefix applies to one string instruction. `lock` needs an operation that updates memory.
  Stack and frame pointers cannot hold bindings. The assembler rejects unknown constraints and instructions, extra operands and unencodable values.
  The instruction subset has no local labels or branches to labels. Dropping such a branch changes the result of the procedure.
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
  `intrinsics.arm64_swap_context(from, to)` saves the current continuation in `from` and resumes `to` on the same thread.
  Both arguments must point to separate, live `std:sys/abi.Arm64_Saved_Context` records. The procedure returns no value.
  Use an arm64 file tag or a `#if target.ARCH == .arm64` guard. The operation cannot run at compile time.
  Use `std:threads/fiber` to allocate and schedule stacks.
- **No overload by type.** A procedure group (`proc{a, b}`) is an explicit list, as Odin.
- **Non-allocating scoped closures (`proc[..]`).** A closure type `proc[..](params) -> results` is a 16-byte fat pointer `{ fn, env }` (`nil`-comparable, zero-initialized to `{ nil, nil }`), where `fn` takes `env: rawptr` as its hidden first parameter. A closure literal `proc[x, &y](params) -> results { ... }` declares explicit captures: `x` copies into a stack-allocated environment record in the enclosing frame, `&y` borrows the address of an addressable local and auto-dereferences `y` inside the body, and `proc[]` captures nothing (`env == nil`). No closure allocates on a heap or arena. E5051 rejects a direct return of a closure created in the current procedure when its environment holds captures. The check follows local bindings, conditional values, and explicit conversions that retain the closure value. If the condition is constant, only the selected arm contributes. Otherwise, either arm can contribute. The checker records each value block’s capture proof at its result, while its local bindings are in scope. It records each conditional arm’s proof before checking the other arm. Parallel assignment reads all tracked source values before it replaces any tracked destination value. An incoming callback or a procedure with no captures does not by itself prove a local environment. A plain `proc` or `proc "contextless"` value converts automatically to a matching `proc[..]` type of the default convention through a static thunk. In `--release` mode, indirect closure calls whose procedure pointer resolves to a constant procedure devirtualize to direct calls and inline cleanly.

  A by-value capture takes a snapshot when the literal runs. A 128-bit local can live in two SSA variables without a stack slot.
  Store both words directly in the environment at the field offset from the checker. Only addressable values can supply a memory copy.

  An unfinished procedure check does not prove that a call can reach a later return that exposes a capture.
  If a `#run` needs that active check to validate its callee, it reports E7065 before lowering the callee.

  Reading a field, dereferencing a known address and forwarding a parameter preserve the environment of the selected value.
  Use the [typed transfers of the called procedure](closure_calls.md) to identify each source.
  A local record copies the environment reference at the write. Track each callback field separately. A pointer to a callback names the local storage instead: read its current value and update it on a write through a unique target. Merge possible fields and targets at branches.
  A field index identifies a declaration, so two fields of the same record type share their nested field indices. Track captured callbacks by byte offset within the owning record. A subrecord copy rebases those offsets. A write replaces only the destination range. Read the source before removing any destination offsets.
  For `pointer.field` and `pointer^.field`, add the field offset to each possible target's offset in its local record.
  Read the current field at each target, including its loop sources. Resolve deferred accesses when the cleanup runs.
  Only a unique target permits a write to erase a previous capture. Other fields keep their own bindings.
  At each fixed array literal entry, use its checked position and snapshot its value. A later entry replaces the covered elements.
  A scalar fill repeats the converted leaf value with the same capture offsets. Copies and `#as` projections select and rebase those offsets.
  For a fixed array index, read the checked result of a value block and its integer conversions. This lookup runs no effects.
  When indexing through an array pointer or a tracked view, save the alias before evaluating the index.
  Translate an enum index from the array's lowest key. For an unknown index, include each in-bounds element.
  Represent repeated capture offsets with the same bounded pattern for literals, fills and selections. Clipping preserves the pattern phase.
  If a clip keeps only one occurrence of an enclosing pattern, drop that repetition before testing stride compatibility.
  Keep the original position of each capture, even if the remaining pattern's origin is before zero.
  On a read, clip the capture offsets to the selected array, fold them onto one element, then select its fields or nested elements.
  A zero-size field selects no capture offsets, even at the end of the largest type layout.
  An array loop binding reads the positions that its input can visit. Each zip input has its own positions, bounded by the shortest known input.
  A value binding copies the selected fields and loop dependencies before the body runs. A reference binding reads those positions in the current array.
  For an explicit view of a tracked array, keep its origin and restrict its range with each known bound.
  For `#soa[]`, track the known address of each column and keep the descriptor length separate.
  Copies and calls preserve these addresses. A write to a column pointer changes only that column of the selected descriptor.
  A row read or write uses the selected columns of the saved descriptor. A projected column pointer follows the raw pointer rules.
  The maximum length limits the zip count. An unknown start can still put any element in that range at the front of a short zip.
  With one known origin, an indexed read excludes positions before the minimum start plus the index. It keeps all remaining positions if the start is unknown.
  Iteration can combine positions from several known origins. Unknown bounds cannot prove a definite overwrite.
  Reverse iteration changes the order, but the capture check uses the same set of positions. An index binding does not correlate separate reads.
  A procedure journal saves each result at its evaluation point. It reads omitted named results last, before cleanup.
  An error in a deferred action excludes paths through the failed step. E5051 still applies to captures on other paths.
  The caller cannot use the rejected procedure as evidence that a capture escapes.
  Copy pending cleanups in reverse registration order on the returning path only. One end marker follows them, even for a void return.
  An expansion owns its returns. An inserted iterator body resumes the caller's return frame.
  Cleanup replay reads the iterable at the loop header during cleanup. Each replay pass binds its elements again before checking the body.
  A fresh element binding does not carry its previous value across a back edge. Only changes that can reach the next pass keep the replay active.
  Reserve the storage and journal slots for all element bindings before publishing any binding. A storage refusal leaves the incoming bindings intact.
  If overlapping union layouts have incompatible strides, retain every possible offset in the selected element.
  On a write, repeat only the selected offsets. Erase previous captures only for a definite target, including an array of length one through a unique alias.
  An alias repeats offsets within one local. A loop dependency can repeat destinations from one concrete source offset.
  An array read before a definite write observes the corresponding positions at loop entry. A definite write removes only its own destination positions.
  Keep an array entry dependency as a projection of its input positions. Apply that projection to captured offsets when the loop resolves its transfers.
  A projection follows copies, field offsets, aliases and cleanup reads. It covers only the positions that the read can select.
  For a fixed `#soa` array or `#aosoa` tile, an indexed field shares its capture state with the corresponding column slot.
  A copied row keeps its own capture state. A row assignment changes only the selected lane's fields.
  Propagate repeated destinations and project entry dependencies without expanding a declared dimension into individual offsets.
  Resolve a recognized shift or rotation from its distance and iteration count. Compose affine copies across bindings to skip complete cycles.
  Other transfers follow distinct capture states until the bound or a repeated state.
  The checker does not correlate two unknown index evaluations, even when they use the same expression.
  When a declaration or assignment decomposes a tuple, track each selected result independently.
  A direct return selects its expression by position. A bare return reads the named bindings at that exit.
  An earlier expression can change a later result. Later expressions cannot change an already copied result.
  When two result slots share a name, an identifier resolves to the last slot. A bare return still reads each slot by position.
  Apply the writes of the selected call, including calls whose result the caller discards.
  A call alone does not prove a capture in the caller's frame.
  Apply `#as` at every copy, including the argument to the parameter and the result to the caller's destination.
  Keep the selected field's captures. Rebase record offsets and adjust pointer targets by the field offset.
  When a positional tuple supplies several parameters, map each parameter to its own tuple result.
  Save those results at the argument boundary. A later argument or deferred write cannot change a saved result.
  Use the selected result's type for the conversion to the parameter. Never treat the entire tuple as a callback.
  Save each argument or assignment source before a later expression can replace its binding.
  A saved value can have no captures. A later write must not introduce a capture into that earlier value.
  Keep these snapshots private to each probe and to each execution of a deferred statement.
  A single assignment resolves its target before the source. Keep that target if the source changes a pointer.
  An explicit assignment list saves each source after its effects and before the next source.
  A tuple or comma-ok assignment saves each result before the first target.
  For multiple targets, resolve and write each target before evaluating the next one.
  An explicit list needs each target type before checking its source. Record the target's capture operations and roll back its provisional bindings.
  Replay those operations after the sources, without checking the target again.
  A deferred assignment uses the same order at cleanup. Save its targets and values from the bindings at cleanup, not at registration.
  An assertion of an aggregate union variant reads its payload at offset zero, with or without `#no_nil`.
  Copy the tracked fields in that payload range to the asserted value. The comma-ok status carries no captures.
  A write to a tracked payload field replaces only its range. These reads and writes also apply when a deferred assignment runs.
  The checker tracks local storage and known pointer targets. It does not infer a target from an untracked alias.
  An indirect call can return a local capture if any known target returns it. An unknown target proves no transfer.
  A call clears a capture in shared storage only when every normal exit clears the same location.
  An array view keeps its possible backing places through reslicing. An index or loop element can carry captures from any of those places.
  A write through a view clears a previous capture only when it selects one definite place.
  In a record or array, track the slice header at its own byte positions. A header is not a captured field.
  Reuse the same spans for copying, clipping and replacing headers. Keep the backing places and bounds in a separate immutable list.
  Rebinding a header leaves its copies unchanged. Indexing any copy reads the current fields of the backing storage.
  An unknown backing place prevents a strong write through a choice of headers.
  A loop carries the slice header separately from the captured fields of its backing arrays.
  A direct or indirect assignment changes the header for later accesses, including those on the next iteration.
  An iteration reference keeps the place selected when its loop starts. A nested loop selects that place again on each entry.
  A skipped body has no effect. A single iteration cannot read a header from a back edge.

  **Loop transfers for mutable views.** A copy graph alone cannot distinguish a read before a clear from a read after it.
  Keep the graph for invariant views. When a loop changes a local slice or its header pointer, replay the checked capture steps.
  Snapshot list sources before targets. Resolve each access against the current header. Freeze iteration inputs at loop entry.
  A nested entry evaluates its own inputs again. Recreate iteration locals on each back edge.
  Only normal completion and continue reach the post statement. Accumulate breaks separately and check returns at their read.
  Compare headers and captures together before skipping a period. Join unknown counts and widen sliding origins to backing ranges.
  Roll back provisional writes before replay. Publish the result only after the entire transfer succeeds.

  A published body can serve several independent replays. Keep its local numbers so typed steps need no rewriting.
  Copy the body's local metadata once per replay. Reset capture facts and write depths, and keep changes to loop flags private.
  The caller supplies private cells after the program's local range. Aliases share a cell number, even across loop iterations.
  A loop carries those cells and the body's preceding locals. It needs no lexical scope from the original checker.
  Install the frame only after allocation succeeds. Ordinary checking continues to use the program's locals.

  Track the backing places of a slice separately from the captures of its containing record or array.
  Compare the complete sets of backing places, including bounds. Reconstructing an equal header cannot postpone convergence.
  A write replaces a capture only for one definite place. Multiple possible origins keep the previous captures.
  A known count preserves the phase of a header rotation. A comparison with the first range index can select the initial pass.
  Other runtime conditions join paths. Element bindings cover the reachable span, without enumerating its positions.
  When the same reslice advances again within a backing range, widen the possible starts to the remaining extent.
  This can reject a safe final read after an earlier position held a capture. Unknown counts also include the skipped path when possible.
  Record each switch jump after its cleanups. Keep the destination with the recording so replay needs no label lookup.
  A break supplies the switch exit. A fallthrough supplies the next body without evaluating its tests again.
  Join each destination once. Keep returns and jumps to enclosing loops out of the normal case exits.
  A jump across a nested iteration must retain its bindings before that iteration releases its storage.

  For a runtime `if`, each arm starts with the incoming closure bindings. After the statement, a local can refer to this frame if any arm that falls through leaves it so. A missing `else` also preserves the incoming path. A later unconditional assignment replaces this result. This check must work with warnings disabled: the optional warning analysis can stop before it visits the return.

  A `switch` expression carries a local environment if a reachable value arm carries one. Record the result before the next arm changes local bindings. Each statement case starts with the incoming bindings. An explicit `fallthrough` also supplies the previous case's bindings to the next case. Merge only exits that can reach the statement after the switch. Include the unchanged path when no case can match.
  For statements and expressions, a known enumeration member or a known union tag can exclude a case from the closure check.
  In a nullable union without a stored tag, only a literal `nil` in the preceding declaration proves the tag.
  A missing case still reports a coverage error. This error does not hide a local capture returned by a reachable case.

  A loop can leave a binding untouched. Join the incoming closure with the body's final binding when the loop can run zero times. The initializer and first condition run before this choice. A post statement cannot erase the binding seen on the first iteration. Keep this local check independent of the warning pass.
  A local copy reads the source at the assignment. Track which incoming callbacks can reach each return and the end of each iteration. A simultaneous assignment reads every source before any destination changes. Stop propagation at the known iteration count or when no new binding can carry a capture.
  A nested loop reads the bindings at its own entry. Translate its copy sources into the enclosing loop's bindings before applying any outgoing writes. A return inside the loop can read an entry binding on the first iteration. Later reads also depend on copies from earlier inner iterations. Keep inner temporaries local to their loop.
  A jump bypasses later assignments. Keep the captures visible at a break until the target loop exits. A continue can end the last iteration of a finite loop. Only bindings in scope at the target loop's entry can survive it. Resolve labels before merging these paths.
  If the loop must run and no path reaches the post statement or the end of the body, only breaks to this loop contribute to its exit.
  Join the bindings after each break's deferred writes, including bindings with no captures. Resolve all field sources in the parent loop before replacing any binding.
  A direct return can read the previous iteration's value until every path to it overwrites the binding. Join captures by union and definite writes by intersection. Apply the post statement to normal and continue paths, before the next condition. A break skips the post statement. A skipped loop preserves the incoming binding.
  Keep an environment created in the loop distinct from every incoming local. The first parameter can have local index zero.
  A result or capture can also occupy the first local. Its position cannot change the escape check.
  A bare return reads the procedure's own result bindings even when a nested declaration shadows a result.
  The first iteration and the normal exit use the same checked bounds. A typed integer literal keeps its declared width and sign.
  Only a verified integer conversion can supply a bound. Do not execute a call or force a constant to decide whether a path exists.

### Procedure transfers

Record transfers during the concrete body check, before result defaults can run.
A caller can supply a capture even when the body creates none.
Keep the steps with the checked symbol so a discarded attempt also discards its transfers.
Only a procedure owns this pointer. Retirement must preserve the payload of every other symbol kind.
Inspect results and top-level pointer or slice parameters. A record passed by value can contain a writable pointer;
the current recording decision misses that path. Keep this limitation separate from type reachability.
Cache only complete layouts outside probes and workers. A signature can change during specialization, so never cache its decision.
Follow reverse edges from closures and `any` to classify all reachable types in one pass, including cycles and shared tails.
Store the result with the layout so a new type in the same slot starts without a result.
Only the coordinator records these bodies. Worker local indices and temporary storage expire at publication.
Replay each outer loop from its own marker so a mutable slice header cannot repeat earlier statements.

### Captures on failure paths

The success path of `or { ... }` skips its handler. Writes in the handler cannot replace the closure on that path.
Record a jump or return from the handler before restoring the success path.
With `or_else`, combine the closures reachable after success with those reachable after the fallback.
Replacing a local capture in the fallback alone still leaves the capture on success.
The value of the fallback can itself carry a local environment. Save that value before joining the two sets of bindings.
This applies to a callback, a field of an aggregate and a result copied into a named return slot.

An implicit `or_break` or `or_continue` carries the same bindings as an explicit jump to that target.
Check the preceding named results of `or_return` at the failure site. They can still refer to local captures.
This rule also applies when the success path replaces the capture before its own return.
Inspect the captured fields of each named result, including subrecords. Use the same rule for an explicit result and a bare return.
Take the return values before running deferred statements. A cleanup cannot clear an environment that these values already contain.
Checking a `defer` at its declaration cannot change the bindings of the next statement.
On an ordinary scope exit, apply its writes before checking the continuation. Read the sources at that exit, in cleanup order.
The cleanup records where it reads each result. A local can acquire or lose a capture after the `defer`.
Use the bindings at each read, including the two results of a choice, a switch arm and a fallible call.
A test that runs on every path can replace a capture before a deferred read.
Keep the paths that skip a write when the test can fail. The surrounding loop alone cannot make the write optional.
For an `if`, use the checked condition to select its possible paths. Do not evaluate the condition again to prove its value.
Apply each condition's effects before entering its body or testing the next condition. An unknown condition keeps both paths.
At the join, use only the capture bindings of paths that reach it.
A value block saves its result before its own cleanups. A later write cannot change that saved result.
Record a deferred read only for an operand that contributes to the checked result.
Keep its position among the writes. Replaying a second walk over the syntax loses that position.
Use the body checker's value table for both immediate and deferred reads. A syntax flag cannot describe several exits.
Keep the writes of an unconditional value block in order. Only a branch or an iteration can skip a write in that block.
For `&&`, `||`, `&&=` and `||=`, the right operand can leave the incoming bindings untouched.
If the left operand fixes the choice, use only the selected path. Keep a possible capture on either path otherwise.
For a switch expression, combine the values of the arms that return to the expression.
Carry the same field offsets, pointer targets and loop dependencies as for a conditional expression.
Taking one field from the result cannot expose the captures of a different field.

### Captures at switch exits

Take the bindings at each jump. A later assignment runs only on paths that skipped the jump.
Send a `break` to the exit of its actual target, including an outer labelled switch.
Send a `fallthrough` to the next case body. Combine it with direct entry there, before the body reads a closure.
In the last case, this jump goes to the switch exit. A later case can overwrite an incoming capture before it leaves.
Keep the bindings of a jump separate from the path that continues in the current case.
This also applies to a jump from a failure handler or from a loop inside the case.
If the other cases cover the subject, the default has no direct entry. Evaluate its effects only on incoming jumps.
A default without an incoming path contributes no value, assignment or jump to any enclosing target.

An iteration can leave a capture in a record field. A later iteration can read that field before the next write.
Keep the field path on each dependency through a copy, a jump or a return. A sibling field can still hold a borrowed callback.
For a fixed range, a copy can carry an initial capture out of the first iteration and lose it on the next one.
Use the last reachable value at the loop exit. A body with zero iterations has no return path.

## Scoped replacements

The two names in a `replace` binding identify static declarations, including
declaration aliases. Resolve them with the same lexical lookup and visibility as
call names. A procedure group keeps its identity until replacement pairs its
members by name. A procedure value, even one selected from a group, does not
identify a replacement target.

The replacement walk follows the checked operator binding, including indexed
stores. Specialize the operator body in its original lexical and injection scope.
Retarget each call in place. Keep operands in the original syntax to preserve
evaluation order and writable places. Store hidden arguments only for calls
that need them, separately from the operands and outside the source graph.
A compound indexed assignment keeps independent bindings for the read, the
in-place update and the store. Its read and store share one saved key.
Inspection operands do not execute in the replacement scope.

An inserted expression inherits the index role of its position on the target
path. A whole indexed target uses the assignment's store binding. A field
target uses the index address binding. The receiver and key remain in the
fragment, and the right operand and store binding remain with the assignment.
Check the operands in their own files. Evaluate the receiver and key once in
written order, before the read or right operand.

## Polymorphism

- **`$T` in a parameter** makes a polymorphic procedure. `$N: int` takes a constant, and `$text: string` a constant string, a constant in the body: `len(text)` is a constant and a `#run` of the signature reads it ([string_value_parameters.md](string_value_parameters.md)). `where` clauses run at compile time on the types and constants.
  Only polymorphic procedure declarations and literals, and structs and unions with parameters, have a specialization at which to check `where`.
  Reject other uses at the keyword, including on procedure types. A procedure type in a result leaves `where` to the enclosing procedure.
  Each declaration has one `where` list. A second keyword must fail at that keyword, even across directives.
  Otherwise a later condition can replace the earlier constraints. Commas keep all conditions in the same list.
  Fold each reached predicate once in the declaration scope with the final specialization bindings.
  A runtime parameter hides an outer constant even when its argument comes from `#run`.
  Preserve the existing integer fold: test both words for zero, including for a wide set.
  Use the checker's address identities for comparisons with nil. A failed fold cannot establish an interface match.
  Keep annotations private to the specialization. Another key can give the same syntax different values.
- **Concrete parameters of a polymorphic procedure use ordinary call conversion.** Inference matches the parameters that supply bindings. The checker uses the instance signature to check a concrete parameter, so it can give an untyped argument its contextual type. A group still gives a slice borrow lower priority.
- **Check fixed parameters before constraints.** Reject a candidate if a known argument cannot match a fixed parameter.
  Check named arguments, variadic elements and array borrows in calls and expansions.
  If `#modify` can change a parameter type, wait for the rewritten type.
  A fault in a constraint that executes keeps its diagnostic.
- **Polymorphic calls and `#expand` share argument inference.** Match concrete types before untyped literals. Check dot shorthand, untyped compound literals and contextual callbacks against the specialized parameter types. A bracket literal can supply missing bindings from its elements. A lambda or polymorphic callback can supply missing result bindings once its input types are known. Check the arguments against the final signature after `#modify`, including in probes.
  A template parameter shadows outer names even before the call binds it. In `(callback: proc(value: $T) -> T, source: T)`, only a typed callback can bind `T`. The bare `T` on `source` checks that binding. If a contextual callback still needs an input binding, report E6125 at the argument or reject the group candidate. Resolve other names normally. Keep the existing order for deduction from callback results.
  The same rule applies inside a typed callback. In `(callback: proc(T) -> $Result, source: $T)`, infer `Result` from the callback and `T` from the source. Until then, defer only the bare reference, even inside a pointer, slice or array. Continue matching the remaining fields in order.
  Record arguments can use expression syntax. In `Box(Box(T))`, defer resolution of the inner application until the call binds `T`. Check the complete callback type against the specialized signature.
- **A rewritten variadic type converts separate arguments.** For `..$T` or `..T`, retain the original binding of `T` for the argument check. If `#modify` changes the element type, apply the same numeric widening as for a fixed parameter. Store each converted value in order in the final element representation. The final bindings determine the specialization key. Inference still rejects conflicting bindings. A spread or named slice keeps its existing elements and must match the final slice type.
- **Group selection defers a callback that needs a procedure type.** A named polymorphic procedure or lambda can use the type supplied by another argument, regardless of argument position. In `callback: proc(T) -> T, source: $T`, the source supplies `T`. In `callback: proc(value: $T) -> T, source: T`, a typed callback supplies `T`. The bare `T` in the source parameter uses that binding.
- **A `$` parameter takes no default value**, value or type, as in Odin ("Constant parameters cannot have a default value"): its argument makes the instance, so each call names it. Decided on 2026-12-10. The error stands at the default, once, at the declaration, with a `help:` that proposes to remove it (`poly_parameter_default_error`); a call that leaves the argument out, at run time or in `#run`, adds no error of its own. Refused: a default that the instance takes when the call leaves the argument out. No program needs it, and it hides at the call which instance the call makes: `count()` and `count(3)` would be one instance under two spellings. A named argument gives a `$` parameter as a runtime one: `count(N = 4)`, `echo(text = "ab")`.
- **Polymorphic records**: `Pool :: struct($T: typeid, $N: int) { items: [N]T }`.
- **Unnamed records have structural identity.** Two unnamed `struct { ... }` types with the same field names, field types, order, and record flags (`#packed`, `#align(N)`, `#raw_union`, `using`) share one canonical type identity. Named declarations (`A :: struct { ... }`, `B :: struct { ... }`) remain nominal and distinct.
- **Structural interfaces (`$T/interface S` and `$T: typeid/interface S`)** check that `T` is a `struct` providing every field declared in `S` with a matching type, in any order, at any offset, directly or through `using`, alongside any extra fields. `interface` is a contextual keyword after `/` on `$T` or `typeid`, so `interface` remains a normal identifier everywhere else.
- **`S` is any `struct`**, named, unnamed, or polymorphic. Inside compound parameter shapes (`^$T/interface S`, `[]$T/interface S`, `[^]$T/interface S`, `[N]$T/interface S`), matching applies to the element type `T`. When `S` is a polymorphic `struct` template such as `Slice_Like($E)`, matching deduces `$E` from the fields of `T` and rejects conflicting deductions. On failure, the compiler reports the exact cause at the call site: non-struct type, missing field, or mismatched field type.
- **A bare polymorphic interface binds its parameters privately.** `interface Position` infers the common type of `x` and `y` without introducing `E` in the procedure. `interface Position($E)` shares the deduction with the signature. Both forms preserve the complete argument type. Every parameter must resolve, including array lengths. A false or undecidable `where` clause rejects the match, including during group selection and `compiles`.
- **An interface checks the applied record.** A nested field such as `Item(E)` supplies arguments only from an instance of the same declaration. Apply the interface record to the deductions. Its ordinary `#modify` and `where` checks decide whether it exists. Check parameter constraints and compare the resulting field types exactly. A failed match publishes no bindings or incomplete instance.
- **`[$E]T` against an enumerated array** binds `E` to its index type, as in Odin; against an array with a count, it binds the count.
- **A polymorphic procedure where a procedure type is expected** (an argument, a variable, a field) makes the instance whose parameter types are the ones of the expected type, as in Odin: `grow: Grow = arena_grow`. A parameter `$N` takes a constant, which no procedure type gives, so such a procedure is refused there.
  A new body starts with no callee and no statement call (`parser.NO_NODE`). The checker reuses stack storage. A stale node number can exempt an unrelated name from E4013 or let a void call supply a value.
  A callee belongs to one file. An insertion or expansion can reuse its node number in another file. Nested calls save and restore both parts together.
- **A group chooses a polymorphic member only when the arguments fit the shapes and interfaces of its parameters**: a pointer for `^$T`, an instance of `Input` for `Input($T, $w)`, or a struct satisfying `$T/interface S`. A parameter of a record with a default value binds from the instance too.
  Prefer an exact concrete match, then an assignable concrete match, then the first compatible polymorphic member in list order.
  A match that borrows an array as a slice comes last. Equal concrete matches at the winning priority are ambiguous.
  An exact procedure argument matches by canonical callable shape: purity, calling convention, flags, parameters and results.
  A named procedure then matches a written type with that shape, whatever its parameter names, defaults or type identifier.
  Check each contextual literal against the candidate's parameter type, including each variadic element. A named variadic argument supplies the slice type.
  A field, length, member or element mismatch rules out that candidate. A literal alone gives no preference between two valid destinations.
  Restore the argument's annotations after each check. Leave new runs and modifications to the selected call.
  A check that needs their results cannot prove a mismatch from their absence.
  For a procedure value, prefer an exact concrete member, then an assignable concrete member, then the first compatible polymorphic member in list order. An expansion has no address.
  A pending constraint can still change the result type or reject the member. Decide it before taking a later member.
- **A variadic parameter receives elements or one slice.** Positional arguments supply zero or more elements, or one slice with `..`. A named argument for the variadic parameter supplies one slice. The checker rejects a mix or a second spread before lowering. Named arguments can still supply later parameters, and omitted later parameters keep their defaults.
  An implicit tuple expansion can fill only fixed parameters before the variadic parameter. A slice result does not imply `..`.
  The argument mapper rejects an explicit `..` at its token unless the argument fills a typed variadic slot. A group rejects a candidate with a fixed slot at that position before it ranks the candidates. Calls with no parameter mapping, such as conversions and builtins, reject the marker before they check the operand.
- **Reject incompatible variadic arguments before requesting a specialization key.** Two candidates can require different widths for the same `#run` value parameter.
  A known mismatch in any element or in the supplied slice rules out that candidate without executing the argument.
  Leave contextual arguments for the selected signature. Stop the element check before later named parameters.
- **The variadic rule applies to each call form.** Direct calls, indirect calls, group members, polymorphic instances and `#expand` share the rule. Each argument must fit the element type or slice type for its form. A reused semantic query keeps the argument form and checks its value against the current signature.
- **A variadic pattern such as `..$T` can infer a type.** Match every independent element or the element type of a named or spread slice, even if the slice is empty. Defer arguments that need context until the bindings are known. Without any type evidence, the call cannot bind `T`. A parameter such as `..T` uses the binding from another parameter and checks its arguments against the specialized signature.
- **One instance for each set of polymorphic bindings.** Runtime arguments of concrete parameters do not identify an instance. A repeated call can reuse resolved bindings, but it still checks every argument against the instance signature. An argument that needs deferred inference cannot use this shortcut. All threads share the instance cache ([../infrastructure/compiler_architecture.md](../infrastructure/compiler_architecture.md), "Typecheck").
- **Why not traits or dynamic interfaces.** `$T/interface S` reuses ordinary `struct` definitions for compile-time structural checks, with no second constraint language, no `impl` blocks, and no hidden vtables. `where` clauses handle arbitrary compile-time predicates alongside it, as in 386 files of modus.

## Enumerations

- **An enumeration names its backing type.** At a border (a record of the module contract, a field read from memory), each value has an explicit number.
- **A constant bit field takes the complete enumeration value.** The field type resolves `.Member`. Both `.Member` and `Enum.Member` supply both words before packing limits the value to the field width.
- **A `switch` on an enumeration is complete**, or it says `#partial`. A switch with patterns is complete on a union, an enumeration, a boolean, a record or a fixed array too ([match.md](match.md), "Completeness").
- **`[E]T` has one element for each value from the least member to the greatest**, so an enumeration with gaps needs no other form, and a literal can leave elements out. `#sparse[E]T` and `#partial [E]T{...}` of Odin are read and give the same type.
- **A value read from memory can name no member.** `enum_valid(e)` gives true when the value names a member. The compiler makes no assumption that an enumeration value is a member: a missing member is data, not undefined behaviour.
  For a constant, compare the operand and each member as stored in the underlying integer type. Compare both words for 128-bit storage.
  Keep the raw discriminants for implicit numbering and bit set ranges. If evaluation fails, membership remains unknown.
  Fold only a call bound to the builtin. A procedure with the same name can have effects and requires `#run` in a constant.
  At run time, evaluate the argument once. An argument outside the enumeration types has no members and gives `false`.

## Vectors

- `#simd[N]T` holds N lanes of an integer, float or boolean type, N a power of two. The arithmetic and bitwise operators work lane by lane, and `op=` too. An untyped constant on one side goes to each lane. A comparison gives a vector of lane masks.
- **A vector converts to a vector of the same count of lanes**, each lane by the rule of its type: `cast(#simd[4]u16)bytes`. `transmute` keeps the bits.
- **The counts of `simd_shl` and `simd_shr` are a vector of unsigned integers** with the lanes of the first, of any width, as in Odin. A count of the width of a lane or more gives 0, or the sign for a signed `simd_shr`.
- **The operations that the instructions give and the operators lack** are intrinsics with the names of Odin: `simd.shuffle`, `simd.lanes_eq`, `simd.reduce_add_ordered`, `simd.saturating_add`, `simd.masked_load` and the others that modus uses.
- **Widths.** 128 bits map to SSE registers. 256 bits map to AVX2 when the target has it, else to two halves. 512 bits map to AVX-512 when the target has it, else to halves. The target features are options of the build, never the features of the build host.
- **The debug mode keeps vectors in memory.** Each operator and each `simd_*` intrinsic works lane by lane with the scalar operations of the IR, so the interpreter runs them with no new instruction. The release mode maps them to SSE and AVX registers.
- **No automatic vectorisation.** The program says where it uses vectors. Reason: the speed of the code does not depend on a heuristic of the compiler, and the compiler does not pay for the analysis.

## Conditional evaluation

For scalar booleans, evaluate the left operand first. A false left operand of `&&` or a true left operand of `||` determines the result. Skip the right operand in these cases. In `a if condition else b`, evaluate the condition before the selected branch. A skipped expression has no effects, including error propagation through `or_return`.
During `#run`, a read of a checked constant whose value is unavailable fails at the point where execution reaches it.
A path that execution skips makes no read. Name and type checks still apply.

## Assignment targets

An ordinary assignment writes a variable, a reference, or a writable projection of storage. A value alone cannot receive a write. A field of a parameter passed by value can receive a write even though the parameter itself cannot be rebound. A bit-field member receives an ordinary write through its backing value. It has no address of its own for `next`.

A bulk slice assignment writes elements through a descriptor. It can take a descriptor returned by a call or passed as a parameter. A direct slice or column view retains the writability of its backing elements. Constant arrays and strings do not gain writable elements when projected or sliced. This check follows the checked expression and does not infer provenance through mutable aliases or procedure calls.

A conditional view used for a write requires writable elements in both arms of an ordinary conditional. For `#if`, check only the arm selected by the expression checker. The storage check reads the recorded choice and does not evaluate the condition again.

A resolved indexed store follows the operator's contract. It need not expose an ordinary storage location.

In an explicit assignment list, a target with a known value type supplies that type to its source even if the target rejects writes. This lets the checker resolve forms such as `.Other` without a second error about missing type context. Check the other sources and targets independently.

## Compound assignment to a scalar in memory

Select the target once before evaluating the right operand. Keep its address even if the right operand changes the index or pointer. Read the stored value after the right operand finishes. For a bit field, retain the backing address and read the backing value after the call so that writes to adjacent fields survive.

## Results and deferred writes

A return or a value block captures its result before cleanup. Apply ordinary value semantics to each field. A fixed array needs a copy of its elements. A slice needs a copy of its address and length. Rebinding the source slice during cleanup cannot change the captured descriptor. Writes to its live elements remain visible through both aliases.

## Aliasing after conversion

If a `^T` points to live storage aligned for a `T` stored there, converting it to `rawptr` and back to `^T` preserves the alias. For a nonempty ordinary slice of live, aligned elements, `raw_data(slice)` points to its first element in the same storage. Neither operation copies the value or extends the storage lifetime.

A later read in the same thread sees a write to the same location through either alias, including across ordinary parameters. Keep that dependency when optimizing loads.

On native amd64, a pointer converted to `uintptr` and restored from the unchanged integer retains the same address. The integer can pass through an ordinary call. It does not own the allocation or renew its lifetime. Restrict this guarantee to the original live object and element type. An integer with the same width need not represent a valid address. Do not infer disjoint storage from the conversion.

## Atomics and volatile access

An acquire load can make another thread's writes visible. The IR also uses the volatile load flag for atomic loads. Until the IR distinguishes their orders, treat those loads as barriers for mutable reads. This applies both to reusing earlier values and to moving reads out of loops.

A volatile access can run a fault handler before it completes. A later mutable read must see the handler's writes.
This holds for scalars, vectors and records, even when the faulting address and the read address are disjoint.
Disjoint parameters exclude overlap between the arguments. A handler can still write through a global.

`#secure` keeps the writes of the marked assignment, including a zero fill of an array whose later use disappears.
The guarantee concerns these writes. It does not cover other copies of the old value.

Publication transfers access to a live payload, not ownership of its storage. A release followed by an acquire that observes it covers writes through aliases too. A reply needs its own release and acquire. Check the reply before joining the worker so the join cannot hide a missing dependency. In a single thread, a deferred call through a borrowed closure observes earlier writes to the storage behind a captured slice.

A loop condition can guard an address indirectly. A zero count can make a nil data pointer valid for the call. A direct nil comparison is not the only guard. Keep a conditional pointer read inside the loop unless the compiler proves the read safe before entry.

The caller supplies the complete value of an aggregate parameter. Its direct fields exist even when a loop runs zero times. Hoist fixed reads of the slice descriptor so the vectorizer sees an invariant length. The guarantee ends at the descriptor, before any access through its data pointer.

- **Atomics** are the intrinsics of Odin that modus uses (15 kinds; `atomic_load` alone has 603 uses in 67 files): `intrinsics.atomic_load_explicit(p, .Acquire)`, `atomic_store_explicit`, `atomic_add_explicit`, `atomic_compare_exchange_strong_explicit`, `atomic_exchange_explicit`, `atomic_thread_fence`, and the others. The compiler does not move a memory access across an atomic in the direction that its order forbids.
  - **The place of an atomic intrinsic is a pointer** to an integer, an enumeration, a boolean, a set or a pointer of 1, 2, 4 or 8 bytes (`atomic_place_check`): `` `atomic_add` takes a pointer to its place, not a value of the type `u32` ``, and `` `atomic_store` reads and writes an integer, a boolean, a set or a pointer of at most 8 bytes, not `f64` ``. Before 2026-12-11 a value that was no pointer passed the check as a place of `int`, and an element of another type passed too; the lowering stopped with an internal error (`formulatool fuzz` found `atomic_compare_exchange_strong(counter, ...)` in a mutant; `tests/error_atomic_places.fm`).
  - **The checker reads each order** (`check_atomic_order`, `checker/atomic_orders.fm`), in the intrinsics and in the methods of `Atomic(T)`: a constant member of `Atomic_Memory_Order`, `.Release` or `Atomic_Memory_Order.Release`, that the operation takes. The rules are those of Odin and C11, and each use in modus follows them (2026-12-10): a load takes no `.Release` or `.Acq_Rel`, a store no `.Consume`, `.Acquire` or `.Acq_Rel`, a fence no `.Relaxed` or `.Consume`, and a read-modify-write any order.
  - **Each atomic value operand follows assignment rules.** The place supplies the destination type for the value, including both compare-exchange operands. Intrinsics and methods share this check so IR lowering receives only operands that can convert to that type. Seed `755000615` exposed the missing check: an intrinsic store of a typed `u128` to a `u64` reached scalar lowering.
  - **Initialization and assignment to `Atomic(T)` use the scalar conversion to `T` for ordinary values.** This includes implicit `#as` projection, where the value can be the address of a field at a nonzero offset. A source of type `Atomic(T)` still requires an atomic load.
  - **Atomic methods take the same value operands as the intrinsics.** The receiver replaces the place pointer, and the orders of the explicit form are optional. A compare-exchange can supply just its success order. The checker uses the intrinsic forms to check the method's argument count before it reads any operands. This keeps missing values out of lowering and prevents it from silently dropping extra arguments.
  - **Atomic load, store and read-modify-write intrinsics have plain and explicit forms**, as in Odin: `atomic_load(p)` is sequentially consistent and takes no order, and `atomic_load_explicit(p, .Acquire)` takes its order, two for a compare-exchange. A call of one form with the arguments of the other is an error that names the form to use (`` `atomic_load` takes no order: use `atomic_load_explicit` ``). Each name is its own intrinsic, so an alias keeps its form; the checker gives the call the operation of the plain form (`atomic_operation`, `checker/atomic_orders.fm`), and the later stages read one intrinsic for each operation. Before, the two names were one intrinsic, and `atomic_load(p, .Acquire)` and `atomic_load_explicit(p)` passed. Neither modus nor the library had such a call (2026-12-10: 1,333 calls in modus).
  - **The failure order of a compare-exchange** reads no more than its success order: `.Relaxed` after `.Relaxed` or `.Release`, `.Consume` after `.Consume`, `.Acquire` after `.Acquire` or `.Acq_Rel`, and `.Seq_Cst` only after `.Seq_Cst`. It never writes, so it is never `.Release` or `.Acq_Rel`.
  - Before, the checker read the order only in the methods of `Atomic(T)`, and as any value of the enumeration: `atomic_store_explicit(p, v, .Bogus)` passed, and the lowering took an order that it could not read as `.Seq_Cst`.
  - **A fence takes one valid order or uses `.Seq_Cst` when the caller omits it.** The checker rejects extra arguments because lowering reads only the first order.
  - **A fence orders the compiler at its place, and the processor as its order asks** (decided on 2026-12-11, in the night mode of the owner). The IR has one fence: an intrinsic with an effect, which no pass moves a memory access across, and which holds the order of the processor (`Intrinsic_Kind.Fence`, `constants`). x86 keeps the order of its loads and the order of its stores, and only a later load can pass an earlier store: `atomic_thread_fence(.Acquire)`, `.Release` and `.Acq_Rel` write no instruction, and `.Seq_Cst`, or no order, writes `mfence`. `atomic_signal_fence` orders the compiler alone on each machine, as a handler of a signal runs on the thread that it stops: it holds the order `.Relaxed`. A fence and `cpu_relax` write no register, so a value lives across them in any register; before, the allocator took each of them for a call that destroyed nine registers. Before, each fence wrote `mfence`: in a loop of release stores, `mfence` after each one cost 45 cycles and the store alone 0.6 (2026-12-10). Refused: a second operation of the IR for the fence of the compiler, which each pass would have to know as a barrier too. Measured on 2026-12-11: the release code of `src/driver`, whose checker writes 9 release fences, loses its `mfence`; the 66 builds of `benchmarks/` keep their bytes. The cost of a `--threads 1` build of `src/driver`: debug +0.0002%, release +0.003%, `check` +0.0005% (`tests/atomic_store_fence.fm`).
- **Volatile access** is `intrinsics.volatile_load(p)` and `volatile_store(p, v)` (86 files of modus): each one is exactly one access of its width, never merged, removed or split. As in Odin, it reaches a value of any type: a float, an array or a record is a copy of its bytes at that place in the order of the program.
- **`cpuid`, `read_cycle_counter`, `trap`, `debug_trap`, `unreachable`** are intrinsics too. `unreachable()` calls the handler of the context with "unreachable code was reached" and its place, then traps; `trap()` traps with no call ([context.md](context.md), "What the context holds").

## Memory, bits and overflow

These built-in procedures and intrinsics have the semantics of Odin.

- **`copy(dst, src)`** takes two slices of one element type, or a slice of bytes and a string. `copy_slice` and `copy_from_string`, the names of Odin for its two forms, are names of it. It copies the elements of the shorter count and gives that count. The bytes may overlap: the result is as if they went through a buffer. modus calls it 3,048 times.
  For records, the temporary copy includes the elements of fixed array fields and the descriptors of slice fields. Overlap changes the order of the move, never the storage that a copied slice refers to.
- **`mem_copy`, `mem_copy_non_overlapping`, `mem_zero`, `mem_zero_volatile`** take `rawptr` and a count of bytes. The two copies are one operation that keeps an overlap right. The IR has a move and a fill of a counted number of bytes, which the backend writes as `rep movsb` (backward when the destination is inside the source, past its start) and `rep stosb`. No pass removes a fill, so `mem_zero_volatile` needs no other form.
- **`unaligned_load(p)`, `unaligned_store(p, v)`** are a read and a write through the pointer: x86-64 reads and writes at any address. A load of a value in memory is a copy. They take a value of any type, as `read` and `write` do: a record, an array, a union or a string is a copy of its bytes, and a 128-bit integer is its two halves. Until 2026-12-10 the lowering refused each value with no register form, and the module writer of modus did not build (`tests/memory_intrinsics_aggregates.fm`).
- **`count_ones`, `count_trailing_zeros`, `count_leading_zeros`, `byte_swap`** take an integer of up to 128 bits. They work on the bits of the type, so `count_trailing_zeros(x)` of 0 is the width, and a negative value has no leading zero: the baseline reads only the bits of the type before `bsr`, as `lzcnt` of x86-64-v3 does. Before 2026-12-10 it read the canonical 64-bit form, where a negative value repeats its sign, and `count_leading_zeros` of an `i8` of -117 was -56 in debug and release (found by `formulatool fuzz`). On 128 bits they work on each half of 64 bits. The lowering writes them with shifts, masks and products, because the x86-64 baseline has no `popcnt`, `lzcnt` or `tzcnt`.
- **`sqrt`** takes `f32` or `f64`: `sqrtss` and `sqrtsd`. The interpreter computes the root with integers, rounded to nearest, so a `#run` gives the bits of the instruction.
- **`overflow_add`, `overflow_sub`, `overflow_mul`** give the wrapped result and whether the exact result differs, as two results. They take integers of 64 bits at most.
- **`cpu_relax()`** is `pause`.
- **`has_target_feature(names)`** requires a constant string. A runtime value has no feature list at compile time. A `cstring` can share the bytes of a string but has a different type. The result is true when the target has each feature in the comma-separated list. The x86-64 baseline includes `sse`, `sse2`, `cmov`, `cx8`, `fxsr` and `mmx`.
- **Type queries** take a type. The `type_is_*` predicates classify it.
  The procedure parameter and return counts give zero for other types.
  `type_elem_type` requires a pointer, slice, array or SIMD vector.
  `type_proc_parameter_type` requires a procedure type and a constant integer index in range.
  Check the type of the folded index before its range. A boolean or an enum can have the same bits as a valid index.
  If an operand reports an error, keep that diagnostic. Check the other operand independently.
  A failed operand gives no evidence that the index is outside the signature.
  Bind each predicate to its own form. The call has one argument rule for all predicates.
  The callee identifies the predicate after an import, an alias or a specialization. Reading the last token of the call
  loses this information. A misspelled predicate has no binding and must give the same error as another unknown intrinsic.
- **`simd_extract_msbs(v)`** gives the top bit of each lane of a vector of integers as a `bit_set[0..<N]`. The newer names of Odin `simd_bit_and`, `simd_bit_or`, `simd_bit_xor` and `simd_bit_and_not` are `simd_and` and its neighbours.

## Array arguments

A parameter of type `[]T` asks for a view. For an array variable of type `[N]T`, passing `values` gives the same view as `values[:]`.
The call borrows the storage. Writes reach the original elements. The view does not extend their lifetime.

Resolve an exact array overload before a slice conversion, including for `#expand` members and variadic arguments passed as a slice.
Infer `T` in `[]$T` from the element type, never from the length.
Keep element identity: converting the elements requires new storage and breaks aliasing.
Restrict this rule to arguments. An assignment or return that creates a view still needs explicit slicing.

A bracket literal passed to an unconstrained `$T` supplies the whole fixed array type.
A bracket literal passed to a slice parameter uses the slice's element type and creates its own storage.
For `[]$T`, infer `T` from the other arguments first. If they do not supply `T`, infer it from the bracket literal's elements.

## Small rules of typing from Odin

- **Lookup order belongs to each reference form.** A bare name checks local bindings, `using` fields and local constants before module declarations. A selector checks compile-time scope and import forms before field access. After lookup, both forms share declaration typing. A failed lookup or instantiation stops before the checker records the node type. A declaration with an unresolved type still reaches the common recording step.
  A local type alias and an outer value can have the same name. Select the nearest visible declaration before deciding whether the name denotes a type or a value.
  Use the same selection for an expression, a conversion, `typeid_of`, `size_of` and `align_of`. Record the reference on the selected declaration only.
  If a type query finds no published value or type for a named constant, request its type from declaration inference.
  Record the inferred type on the operand. Do not publish a value or replace a failure of the declaration.
  For example, inside a block with `Item :: [2]u8`, `size_of(Item)` is 2 even when an outer constant is `Item :: i64(42)`.
  An inner value can also hide an outer alias. Leaving the block restores the outer declaration.
  Capture the visible bindings at the declaration of a nested procedure. Its own type parameters take precedence over captured values.
  The checker keeps separate tables for types, constants and runtime locals. Their storage order cannot decide which declaration wins.
  Evaluate a named constant in its declaration scope, even when a use in the same file starts the evaluation.
  In `LOCAL_BASE[index + OFFSET]`, the index uses the caller's `OFFSET`. The initializer of `LOCAL_BASE` uses its own `OFFSET`.
  Restore the caller's scope before publishing the result of a local projection. An inner query can need a separate body checker.
  For `size_of(box.V)`, select the binding of `box` first. The concrete instance of its type supplies the type argument `V`.
- **A reference to a named constant uses one rule to take its expected type.** Lookup supplies the declared type and whether an untyped string comes from `#load`. The type rule selects the result and identifies integer conversions that need a range check. The reference keeps its symbol and checks the value from that symbol's storage. A caller-scope selector checks the range for a module constant, as an import selector does. It does not check the range for a local constant. A module constant keeps an untyped boolean through a selector; a bare name or a reference to a local constant gives `bool`.
- **A boolean converts to an integer**: `int(b)` is 0 or 1. Both `bool(x)` and `cast(bool) x` require a boolean. Compare an integer to produce a boolean.
- **An explicit scalar conversion never reads the storage address of an aggregate or a closure.** Both spellings check the base types below `distinct`.
  Numbers, enumerations and pointers reject records, arrays, slices, columns, unions, strings, `any` values and closures.
  A string can still form a `cstring`. Use `raw_data` to obtain the data pointer of a string or slice.
  Apply the same check in a constant declaration and in `compiles` so that neither depends on how the compiler stores the value.
- **An operator takes operands of one type**, as in Odin: `u32 + u64`, `int * f64` and `u32 == u64` are errors that name both types (`` mismatched types `u32` and `u64`: convert one of them ``). An untyped constant takes the type of the other side, even when the place of the expression gave it a type first (`pairs[2 * k]` with `k: u32`); a shift takes any integer count; a comparison takes a value and `nil`, a variant and its union, or a pointer and `rawptr`, as one side assigns to the other. Each operator takes the kinds of its operation: numbers, bit sets for `+ - & | ~ &~`, booleans for `& | ~ &~`, strings for `+`; `pointer + other` and `pair + pair` are errors (`` `+` takes no operand of the type `^u32` ``). Decided on 2026-12-10: the check took any two operands, so `u32 + u64` wrapped in 32 bits, `int + f64` dropped the fraction in native code but not in `#run`, and `u32 + bool` gave 0 (`formulatool fuzz`). Of the code of the repository and the 186 modules of modus, only the module `gears` of modus mixed types (4 lines).
- **Saturation clamps the result.** For scalar `+|`, `-|` and `*|`, both operands must fit the operation's integer type. The type can come from either side of an enclosing comparison. Without an integer context, both operands must fit in `int`. An explicit conversion such as `u8(200 +| 200)` converts the result of the `int` operation.
- **The checker and constant evaluator recognize the same six comparisons.** Resolve operands before checking
  compatibility. A shorthand left operand needs the right operand's type first. Mixed untyped numbers use `f64`.
  A comparison does not fill a fixed array or SIMD vector from a scalar. Its peer can still supply an inferred literal's type.
  Keep the peer's type as context through result expressions and operator operands.
  Keep a saved scalar from `#run` in its scalar type until the comparison checks its operands. Scalar fill still applies to an assignment.
  An untyped number under `#run` can take its width from either side. Select that width before executing the operand.
  An untyped floating operand supplies `f64` to a division under `#run`. Converting the integer quotient loses the fraction.
  If the peer supplies a free operator's parameter type before execution, use it for the calculation.
  Otherwise compare the parameter with the arithmetic that actually ran. An untyped integer result uses both words of `i128`.
  Its default type `int` cannot prove that a shift discarded the same bits. An untyped float uses `f64`.
  A result slot alone cannot prove the width of a rotation, saturation or builtin inside it.
  Reuse a saved calculation across domains only when the whole value folds before conversion.
  A final range check cannot detect intermediate wraparound or rounding.
  Follow only the result of a block and the selected branch of `#if`. An ordinary conditional needs the guarantee on both results.
  Never repeat effects to recover a different value. Ask for an explicit type inside `#run` when the proof fails.
  Name the operator parameter type in the diagnostic. The default type of the saved result can hide a wider calculation.
  An abbreviated record literal under `#run` needs its peer's type, in either position.
  A typed `#run` keeps its own type. This rule also applies when a declaration asks for the value before the body checker runs.
  Preserve the distinction between incompatible operands and a type that does not support the operator.
  Shallow logical expressions and the explicit stack share operand checks and the final type annotation.
- **Each form of an operator takes what the operator takes** (`operator_takes`, after `binary_operator_takes`): a compound assignment (`moved += moved` of a record, `flag += flag`, `ratio &= ratio` of a float, `color += color` of an enumeration, `address += address` of a `rawptr` are errors, `` `+=` takes no operand of the type `Point` ``; `text += "x"` is the error of a join at run time; `_ &~= 0` reads `_`, which gives no value), a shift (an integer or an array of integers, by an integer count or an array of the same type: `1.5 << 2` and `ratio >> 1` of an `f64` are errors), and an array, which takes the operators of its element when the element is no array, no string and no `#soa` record (`points + points`, `texts + "c"`, `grid + 1` of `[2][2]int`). Two arrays are of one type, and a scalar for an array takes the type of its element: `pair + triple` and `pair + "s"` are `mismatched types`. An untyped number with an operand of another kind is `mismatched types` too: `1 + "a"`. An integer takes each operator, so the check reads the table only for another kind (0.2 % of `check src/driver` for the rules of this list). Before 2026-12-11 the check read no operand of these forms: each stopped the lowering with an internal error, or computed something with no meaning, as `[2]bool + [2]bool` and a shift of the bits of a float (`formulatool fuzz`, seeds 482000243 and 478500255; `tests/error_operator_operands.fm`, `tests/error_blank_value.fm`).
- **An array of integers of 128 bits takes the element-wise operators** as one of narrower integers: one scalar fills it (`return 127` for a `[5]u128`), and `+ - * / % %% & | ~ &~ << >>`, `-`, `~` and their compound assignments compute each element as its two words, by the rule of a scalar of 128 bits (`lower_i128_arithmetic`). An enumerated array (`[Color]int`) takes them too, and a compound shift of an array (`narrow <<= 2`). Before 2026-12-11 each one stopped the lowering with an internal error (`formulatool fuzz`, seed 478500255; `tests/array_wide_elements.fm`).
- **An expected type does not relax the operand rules.** A constant checked again against the other operand must be assignable to that operand's type. The operator must also support both scalar operand types. Otherwise, a numeric context can hide an invalid operation such as `2 * text` in a loop bound (`tests/error_operator_operands.fm`).
- **An index and a bound of a slice are integers or members of an enumeration**, which the lowering converts to `int` (`check_index_type`): `items[records:1]` of a `#soa` array, `items[1.5]`, `items["x"]` and `items[flag]` of a boolean are errors at the index, `` `bool` is no index: an index is an integer or a member of an enumeration ``. A boolean is refused, as in Odin. A bound of 128 bits is an index as one of 128 bits: a value with a high word is past every bound, so its check traps (`lower_index_int`). Before 2026-12-11 the check read no type of an index or a bound: a record, a float or a string stopped the lowering with an internal error, a boolean indexed by 0 and 1, and a bound of 128 bits stopped the lowering (`formulatool fuzz`, seed 475000305; `tests/error_index_types.fm`, `tests/array_wide_elements.fm`). No code of the repository or of the 186 modules of modus indexed with a boolean.
  Check the index before testing the array bound. If the check fails or waits, do not evaluate the index again for the bound.
  A failed constant projection also stops type inference from requesting the same index. After a wait, check the index again with the new bindings.
  Both literal and stored projections check the type of each position before using its numeric representation.
  An untyped `nil` (including a named constant) is not a position. An explicit integer conversion can supply a typed zero.
  A constant initializer cannot read a mutable position. Resolve the name in the scope of the projection.
  When folding a view access, check its index against the known length before reading storage.
  Keep both words of a wide index for the check and its diagnostic. An unknown length or index gives no bounds error.
  A type-only probe does not read view storage. An ordinary dynamic access still checks its bounds at run time.
  An index, a literal key or a slice bound can give an untyped operand a type.
  This context does not convert an already typed result of `#run`. Check the result like a value of its own type.
  A typed slice still requires an index of its key type. The same rules apply at module scope and inside a procedure.
- **An inclusive range visits its final value once.** Stop before stepping past that value, including after `continue`. At the maximum or minimum of the index type, a wrapping step can restart the loop. Empty ranges still skip the body (`tests/range_limits.fm`).
- **Check an exclusive reverse range for emptiness before subtracting one.** When the upper bound is the type minimum, no smaller starting value exists. A nonempty reverse range ends at its lower bound without a further decrement (`tests/range_limits.fm`).
- **A numeric range evaluates its lower bound and then its upper bound once.** Both evaluations precede the first iteration, even for an empty range. `#reverse` changes the traversal order. Changes to the bound variables inside the loop cannot change the range (`tests/loop_forms.fm`).
- **A loop is a jump target in its body and post statement.**
  The initializer, range bounds, iterable and condition can only jump to targets already active around them.
  A label names its own statement. It does not pass to loops in these operands.
  A named jump uses the nearest active label of that name.
  An unlabelled `break` selects the nearest active loop or switch. An unlabelled `continue` skips switches.
  A continue in the body reaches the post, if present. A continue in the post reaches the next condition.
- **A range variable holds the current value for one iteration.** Writes to it remain visible to the body and its deferred actions. Test the endpoint and advance from the original value, even after a labeled `continue`. Otherwise changing the binding can skip values or restart the range. A loop with an explicit post statement still evaluates that statement on the updated variables (`tests/range_binding.fm`).
- **An explicit loop post reads the results of cleanup.** On a labeled `continue`, run deferred actions from the innermost scope through the target body before evaluating its post. Skip the posts of intervening loops. A labeled `break` runs the same cleanup and skips the target post too (`tests/range_binding.fm`).
- **Every evaluation of a loop condition or post owns its expanded cleanups.** Keep the condition's acquisitions alive through the body. Release them after body cleanup and before the post, including on `continue`. A false condition releases them before loop exit. Finish post cleanup before testing again. An initializer runs once and keeps its registrations until loop exit. This bounds storage and pairs each acquisition with its own cleanup.
- **A collection index is a binding for one iteration.** Give the body the current position, key or byte offset. A direct or indirect assignment changes that binding for the rest of the iteration. Advance from the original position, including after `continue`. Otherwise an assignment can skip members or repeat a visit. This applies to named and implicit loops over enumeration types, arrays, slices, columns, strings, `#soa` and zipped inputs (`tests/collection_indices.fm`).
- **Bit set loops count members from zero.** Capture the set once and visit its members in increasing order. The named index and `it_index` both have type `int` and count visits, including a visit that ends with `continue`. Gaps and the word boundary of a 128-bit set do not affect the count. Keep the counter separate from the binding so a write cannot change later indices (`tests/bit_sets.fm`).
- **Bit set range bounds must fit in `int`.** The bounds must be in order and the range must contain 1 to 128 positions. Compute its span without wrapping at the limits of `int`.
  An enum bit set includes zero in its domain. Its lowest and highest positions must fit in a span of at most 128 bits that includes zero.
  An explicit backing type must have an integer representation with room for every position in that span. Signed and distinct integer types keep their representation.
- **A membership test takes a member of the set's element type**, as a set literal does (`bit_set_member_type_assignable`): an untyped integer takes the element type, a range set takes `int`, and an enum set takes a member of that enumeration or an untyped integer. A bare or named `nil` is no member. Before 2026-12-28 the left operand of `in` and `not_in` only had the element type as a context: `false in Set{1}` and `u8(1) in Set{1}` for `Set :: bit_set[0..<7]` passed the check, and a string, a slice, a record or a `u128` member stopped the lowering with an internal error (`tests/error_bit_set_membership.fm`, `tests/error_bit_set_membership_const.fm`). The folder of constants shares the rule, so a length, a constant and a directive report the same mismatch.
- **Set operators take two sets of the same type.** A number can name a member in a literal. It cannot supply a mask implicitly, in either operand order. A comparison gives a bare or named `nil` the opposite set type. Fold it as an empty set before comparing the masks, including both words of a wide set. Keep the type of an explicitly converted zero. Otherwise a named comparison can reach lowering without a scalar value (`tests/bit_set_values.fm`).
- **A signed storage type preserves the bits of a set.** `#run transmute(Set) i8(-128)` keeps the top bit without sign extension.
  Once the checker knows both types, it can read a constant set as an integer of the same size.
  A normal build and [restricted inspection](lpf_execution.md) share this rule. Keep both words of a 128-bit set.
  If the backing type or destination is big-endian, the scalar mask does not establish the result.
  An array length that needs the value before the checker has checked the conversion still has no constant value.
  Other forms of `transmute` keep their existing evaluation paths.
- **A range in a bit set literal contributes no members when empty or reversed.** Read both constant bounds in source order. Test for an empty range before finding the last included member. Check the first and last included members against the set's domain. Form the mask from bit indices relative to the set's base, with at most two words. This also handles a range that includes `max(int)` or excludes `min(int)` without stepping past either limit.
- **A type dimension uses the full constant value.** The compiler does not implicitly discard high bits. A cast can produce a smaller value before the dimension is checked.
- **An iterator index is local to the iteration.** Keep the count of successful calls separate from its binding. A write through the address of the index cannot redirect the next iteration (`tests/iteration.fm`).
- **An iterator call runs once per attempt.** Evaluate the call and its arguments again after each completed iteration or `continue`. A final false result stops the loop before binding values. A `break` makes no further call. For `(value, ok)`, the integer index counts successful calls from zero, including iterations that end with `continue`. For `(value, key, ok)`, use the returned key unchanged (`tests/iteration.fm`).
- **Reject unsupported reverse loops.** An iterator procedure supplies values on demand. Reversing them requires buffering and changes when side effects occur. Enumeration types and bit sets only support forward member traversal. Diagnose `#reverse` on these sources instead of silently running forward. An array indexed by an enumeration still supports reverse traversal (`tests/error_reverse_collection.fm`).
- **String loops report byte offsets in both directions.** Decode the captured bytes as UTF-8. Each invalid byte yields U+FFFD separately. `#reverse` visits the same rune and offset pairs in reverse order. A valid final rune starts at most four bytes before the current end. If no valid rune ends there, consume just the last byte (`tests/iteration.fm`).
- **A loop over a slice keeps its initial address and length.** Evaluate the slice once, even for an empty range. Read each element when its iteration starts. A reference binding writes to the original storage. The same rules apply in reverse order (`tests/iteration.fm`).
- **Capture a slice before evaluating its bounds.** Evaluate the slice expression, then the lower and upper bounds, each once. An omitted upper bound uses the captured length. Reassigning the slice variable cannot redirect the result. Writes to its original elements remain visible (`tests/slices.fm`).
- **Capture the slice before evaluating an index or slice bound.** Use the original length and backing addresses, including every column pointer of a `#soa[]` descriptor. Rebinding the slice cannot redirect a read, write or address calculation (`tests/slices.fm`, `tests/soa_slices.fm`).
- **Indexing and slicing see the same container.** Follow one ordinary pointer to an array, a slice or a string.
  A multi-pointer still addresses its elements directly. Only a direct array index gets the constant bounds check.
  A typed slice supplies its key for both operations. An array's enumeration supplies the index but not the slice bounds.
  Check both bounds in source order even when the first bound or the container has an error.
- **An array index keeps its full integer value.** A plain array starts at zero. An enumerated array starts at its least member.
  Subtract the minimum before narrowing the position. A borrow across the word boundary can still give a valid position.
  Constant projections, the bounds check for a direct array, and IR execution use the same positions.
  A static bounds check reports the original index. An invalid index expression keeps its own diagnostic.
  A literal key obeys the same rule. Resolve both ends of a range to positions before comparing them.
  Two consecutive members can lie on different sides of a signed word boundary.
  For overlapping initializers, a projection reads the last value written to its position.
  Dot access to one lane and a numeric index must agree with the stored array.
  A key can use a value already written in the same literal. That read sees the prefix before the active key.
  An unfinished key without a previous value cannot determine its own position. Track it in the constant request graph.
- **The address of a value with no place**, `&0x3F`, `&count()` or `&LIMIT`, points to a copy of the value in a local of its concrete type, in native code and in `#run`; a write through it changes the copy. Before 2026-12-10 the check passed it, the lowering stopped with an internal error, and `#run` refused it as an assignment to a literal (`formulatool fuzz` found it in a mutant).
- **A conversion takes one value**: `i64()` and `u8(1, 2)` are errors at the type (`` a conversion to `i64` takes one value ``). It takes no named argument, and neither does a builtin: `int(value = 0)` and `len(value = text)` are errors at the name (`` a conversion to `int` takes a value, not a named argument ``, `` `len` takes no named argument ``); before 2026-12-11 the check took the value and the lowering stopped with an internal error (`formulatool fuzz` found it in a mutant). Before 2026-12-10 the check passed them: `i64()` stopped the lowering with an internal error, and the second value of `u8(1, 2)` was never read (`formulatool fuzz` found the first in a mutant).
- **A conversion to a string, a slice, an array, a record or a union has a shape that the code makes**: the same type below `distinct`, `nil`, a variant to its union, a slice to a slice of the same element, a string and a slice of bytes, a `cstring` or an untyped string to a string, an array from one scalar, and a vector by its lanes (`conversion_shape_allowed`). Each other one is an error at the conversion: `` a value of the type `cstring` does not convert to `[]u8` ``. Before 2026-12-11 the check passed it, and the lowering stopped with an internal error (`formulatool fuzz` found `([]u8)(text)` of a `cstring` in a mutant; `tests/error_conversion_shapes.fm`).
- **A constant `raw_data` keeps the storage of its operand.** An array supplies its address. A slice or string supplies the first word of its descriptor.
  Preserve the target and byte offset even for an empty view. Only a missing address gives zero.
  For a constant slice or string, `&view[i]` borrows the same storage as `raw_data(view[i:])`.
  An element address requires an existing element. Check the index against the descriptor length before adding the byte offset.
  A slice can start at the end. An element address there fails with E7083, even if the backing allocation continues.
  Nested fields and indices add their offsets to the same relocation. They never copy the backing bytes.
  Keep byte slice literals as objects so a second reference cannot allocate a copy.
  Converting between a string and a byte slice changes the descriptor type. Reuse the storage and its offset in both directions.
  A content query can read the visible bytes. Emitting a descriptor needs its relocation, even if another allocation has identical bytes.
  Keep an array symbol as the target of an array view. Resolve its initializer through the constant request graph only when a reader needs the bytes.
  `raw_data` can take the address of a mutable fixed array or an offset within it. This requires only its layout.
  A constant slice or string cannot read a mutable array. A mutable slice also needs a descriptor read, even for `raw_data`.
  An alias, a field and a direct conversion must give the same data pointer, including for a non-nil empty view.
  A field can supply a view before the declaration pass reaches its initializer. Check the operand's type before reading its descriptor.
  An immediate length or element query folds only a constant view.
  A checked variable binding takes precedence over any constant with the same name, even during a nested `#run`.
  Lower executable view queries as reads of the live descriptor and its storage. This preserves dynamic indices, bounds and element effects.
  Equality compares the target and offset. A numeric conversion of a relocation needs execution.
  A direct pointer conversion and a named pointer use the same checked relocation in module and local constants.
  Taking an address does not read the element. Check the index once and stop on a diagnostic.
  Compare procedure targets by identity. Equal bytes do not merge private allocations.
  A procedure selected from a table keeps its target, even when both operands come from the table.
  A computed array compares references in the current element's scope. Reuse its checked bindings and saved effects.
  Only the selected branch supplies operands. A retry of one element must not reuse offsets from another element.
  A zero pointer compares as nil. Comparing a relocation with a nonzero numeric address needs execution.
  Record that requirement as an initializer failure only when folding evaluates the comparison.
  An unfinished operand suspends the reader. A failed operand read takes precedence over an unknown address.
  Read projected pointers from the selected element. A pointer comparison never needs the rest of a deferred array.
  A `cstring` comparison reads text up to the first NUL. Explicit pointer conversions compare the addresses instead.
  A completed comparison keeps its boolean result when a later run changes the backing storage.
  A probe cannot publish a value or force an inactive branch.
- **A bare `nil` takes its zero value from the destination.** A constant and an executed initializer use the same layout.
  A constant such as `EMPTY :: nil` retains that choice until use. A name in a module and a local name follow the same rule.
  Use the selected type for storage without changing the declaration. Another use can need a different layout.
  Without a destination, `len(EMPTY)` lacks a length and fails during checking. An inferred variable still takes a concrete type.
  Trame clears a map or an array descriptor with `nil`. A record with field defaults still needs all its bytes cleared.
  An overload has no destination yet. Match `nil` to nullable parameters before checking the selected call.
  In particular, `hash.crc32(nil)` selects the byte slice overload. A string also has a zero value but does not compete here.
  A null `typeid` names no type. A set or an enumeration can need two zero words.
  A union with `#no_nil` has no nil tag. Reject `nil` in both assignments and explicit conversions to that union.
  Reject it as a case or a nested pattern on that union too. The tag zero names the first variant.
  A local procedure constant can select a procedure or `nil`. Check the selected value before treating it as a direct call.
  Both operands of a comparison can have the same contextual type. Identify the literal by syntax and evaluate the other operand once.
  A slice compares to `nil` by length. The length follows the columns of a `#soa` slice or the offset of a relative slice.
- **An explicit conversion checks the source before folding its bits.** A directive or array length can fold before the expression checker visits the conversion.
  Both spellings use the same conversion rules as an ordinary expression. Only a boolean source can produce a boolean by conversion.
  Keep the source type through this check, including for a selected aggregate element. Leave an unresolved operand to the normal checker.
  A folded built-in supplies its result type even without an explicit annotation. A layout query or constant length gives an untyped integer.
  An untyped integer can take a contextual integer type. An unknown type cannot justify a conversion.
  A floating comparison can retry an operand after integer folding fails. Only a conversion to a float can read its operand as a float.
  For other destinations, use the result of the complete conversion. Reading through a rejected cast can turn its source into a valid number.
- **An explicit conversion of `nil` makes the zero of the destination.** After checking the conversion, use the same zero as executable code.
  A record conversion ignores field defaults. A nil procedure contains no procedure address. A nil closure has zero in both words.
- **A numeric constant needs a known address value.** Both conversion forms map `nil` to zero and keep explicit numeric addresses.
  A procedure symbol or a relocation identifies the target but gives no numeric address until the program runs.
  Keep that identity for calls, comparisons and address initializers. Reject a numeric constant that needs the address, including an array element.
- **Pointer conversions preserve the address.** A constant converted to `rawptr`, a typed pointer or `cstring` keeps the source relocation and its addend.
  Store a procedure as a reference to its code and a C string as a reference to its terminated storage.
  Nested conversions reuse this reference. If the checker cannot materialize the address, reject the constant before lowering.
  Read the length from the second descriptor slot. It starts at byte eight even on a target with four-byte pointers.
- **A floating conversion uses the source value before rounding.** The integer folder knows the representation of a boolean, an enumeration, a type ID, a bit set or a bit field.
  Use the same typed operand for these values and for integers. A separate float walk over their syntax loses unnamed values such as `typeid_of(42)`.
  A literal, a named constant and a stored field must give the same number as a procedure parameter.
- **Widening depends on the value's type.** A bit set is an unsigned mask even if the storage type is signed.
  A bit field has the sign of its storage type. Each member keeps its own sign.
  Normalize narrow values at the same width in a constant object and in the IR.
  When bit 63 is set, extend an unsigned mask or bit field with zeros. A negative signed bit field extends with ones.
- **A conversion from `cstring` to `string` keeps the pointer and reads the length up to the first zero.** A nil pointer gives an empty string. Both conversion forms apply the rule below `distinct`.
  A constant declaration computes the length once. An executable conversion reads the length when it runs, including in `#run`.
  A constant view keeps the complete backing storage and a separate visible length. A non-nil view with zero length still keeps its address.
  Converting a literal view back to `cstring` uses the original storage and offset when the view ends at a NUL.
  A constant literal view that ends earlier uses a terminated copy. This also applies to a view of a constant field in executable code.
  A constant `len` of a `cstring` conversion uses the same bytes whether the conversion is inline or named.
  If the known storage has no NUL at or after the address, the compiler rejects a constant `len` during declaration checking.
  A null string descriptor gives a null pointer. An empty `cstring` literal has a terminator and a non-null address.
  An untyped constant keeps the literal's terminator through aliases and imports. Contextual typing at a use site cannot remove it.
  An ordinary empty `string` has no storage. A zero-length view keeps its backing storage and byte offset.
  Direct `#run` calls pass a null `cstring` as a zero pointer, just like calls lowered in a procedure.
  Imports and aggregate copies preserve this distinction. Only a null address can fold to the integer zero.
  For private storage returned by `#run`, keep the relocation and its byte offset. Later writes change the bytes visible through the view, while its length stays fixed.
  Bindings, aggregate elements and static initializers carry the same view to each target. Only operations that construct new strings discard the backing storage.
  A constant string concatenation folds its operands to bytes before constructing the result.
  Procedure names and the text fields of `Source_Place` are constants in their source context.
  Use the same context to fold a string and to emit the corresponding directive, including inside omitted arguments.
  The context also applies to a length, index or comparison inside a slice bound or a branch condition.
  For example, `(#caller_location).procedure[:len((#caller_location).procedure)] + "!"` uses the caller for both reads.
  If a bound becomes invalid at the call site, evaluating the join uses the usual bounds check.
  The lowering supplies this context explicitly. It cannot infer an owner from an active body checker or repeat name resolution on a worker.
  The context carries the declaration owner and the call site for an omitted argument. A named target uses the checked binding.
  When a join converts a byte view to a string, the lowering reads the checked view. It builds the joined bytes in its own arena.
  A reference to a named constant keeps the context of its initializer.
  A `cstring` conversion of a constant file view that reaches the file terminator keeps the file address, including for a suffix.
  For a constant file view that ends earlier, the compiler uses an independent terminated copy. Later file mutations do not change that copy.
- **An untyped constant follows the same shape rules as a typed value.** A string constant can form a string or a byte slice. A numeric or boolean constant can fill an array of scalar elements. An untyped constant forms a union value only if the existing variant rules find a match. Both conversion forms apply these checks below `distinct`. Before these checks, `string(4)` and other invalid aggregate conversions passed type checking and stopped lowering (fuzz seed 1000000001112).
- **A slice does not convert directly to a pointer.** This rule covers relative slices and pointer targets such as `[^]T`, `^T` and `rawptr`. Use `raw_data(slice)` to obtain the data pointer explicitly. The checker applies this rule to both conversion forms and unwraps `distinct` on both sides. A campaign mutant passed the checker and failed during lowering when it sliced `([^]u8)((raw_registers))`, with `raw_registers: []u8`.
- **A struct does not convert to an integer, a float or an enum.** Indexing a `#soa` array or slice gives a struct value, so the same rule applies. Both `T(value)` and `cast(T) value` check the types below `distinct`. Select and convert the field that holds the value. In campaign seed 24000554416, `u16(p[5])` passed the checker and failed in lowering.
- **The key of an element of an array literal is a constant index**, or a member of the enum of an enumerated array: `` the key of an element of an array literal is `index`, not a constant ``. Before 2026-12-11 the check passed a key that is a variable, and the lowering stopped with an internal error (`formulatool fuzz` found `{..., pairs[1].first = 30, ...}` in a mutant; `tests/error_array_literal_keys.fm`).
  Resolve a bare key in its lexical scope, just like a parenthesized name. A variable hides an outer constant.
  Only an unbound bare key can name a member of the index enumeration. A declared name keeps its binding even while its value is pending.
  The explicit form `.Member` always selects the member. Resolve keys before saving positions for an inferred length.
  At module scope and in a procedure, a nonconstant key or range bound reports `E4039`.
  A division by zero in a key keeps its own diagnostic. An ordinary call in a constant element value reports `E7018`.
- **A call that gives no value is a statement**: as an operand, an argument, a conversion or the value of an assignment it is an error at the callee: `` `nothing` gives no value: call it as a statement ``. A statement, a `defer` and a `#run` statement call it. Decided on 2026-12-10: the check passed it, so `value & nothing()` computed with whatever the call left in a register, and `value & atomic_store_explicit(...)` crashed the build after 7 to 41 s; `formulatool fuzz` found it in a mutant.
- **`!` takes a boolean**: `bool`, `b8` to `b64`, a named boolean such as `distinct bool`, or an untyped boolean constant. **It gives the type of its operand**, as in Odin: `!flag` of a `Flag :: distinct bool` is a `Flag`, and `!b` of a `b32` is a `b32` that holds 0 or 1 in its 4 bytes; an untyped constant takes the boolean type that its place expects (`f: Flag = !true`), else `bool`. Decided on 2026-12-10, at the request of the owner: `!` gave `bool`, so `f: Flag = !flag` was refused. An integer, a float, a string, a pointer, a record, a vector and a call that gives more than one value are refused, at the operand, with the name of its type: compare an integer or a pointer, and name the field of a record. The rule holds in a body and in each constant expression (a declaration, `#assert`, `#if`, the length of an array, the value of an enumeration member); the checker of bodies, the evaluator of constants and the interpreter of local constants each check it. Decided on 2026-12-10: the checker accepted any operand, so `!backend.legalize(...)` compiled in silence when `legalize` gave a record, `!7` was 0, and `!` on a vector of booleans stopped the lowering with an internal error.
- **`~` on a boolean is its negation**: `~true` is false, for a `bool`, a `b8` to `b64`, each element of an array of booleans and each lane of a vector of booleans. The result holds 0 or 1 in its bytes, as a comparison gives it; a value with other bits is true, so its negation is false. On a vector of booleans, `~` is the negation of each lane, as `!` takes one boolean. Decided on 2026-12-10: `~` flipped each bit of the bytes, so `~true` was 254, which is true, and `~` of a vector of booleans gave a vector of true lanes, in each mode, in constants and in `#run`.
- **A condition takes a boolean.** The same rule applies in a body and in a constant expression.
  Check `if`, `for`, `a if c else b`, `#if`, `#assert`, both logical operands and [switch guards](match.md#the-order-of-the-tests).
  Check the first argument of `assert`, `ensure`, `assert_contextless` and `ensure_contextless` before lowering.
  A qualification mutant passed a record constant to `assert` and stopped lowering with an internal error.
  Earlier checks also treated nonzero numbers and pointers as true. Require an explicit comparison such as `count != 0` or `pointer != nil`.
  A procedure reference or address in `#assert` gives E4017 at the operand, even when the address is constant.
  E6058 describes an assertion failure after the operand passes the type check.
- **A condition supplies no storage type.** Check the source type of a condition or the operand of `!` before any conversion for storage.
  Both `if nil` and `yes() || EMPTY` with `EMPTY :: nil` give E4017.
  If an operand has no valid type, each enclosing `!` keeps it invalid.
  Giving `!!nil` the type `bool` adds a false conversion error for a `b8` destination or a record field.
  In `if id(nil)`, a parameter of type `bool` supplies the destination. The condition checks the result of `id`.
- **A skipped operand still needs a type.** If the left operand decides the result, check names and arguments on the right without executing it.
  Keep the evaluation phase explicit. In `#assert(true || (#run tick()))`, the constant evaluator skips `tick`.
  In ordinary code, `assert(true || (#run tick()))` contains a separate compile-time request.
   The checker evaluates that request before the runtime assertion can skip its right operand.
   [The regression](../../../tests/constant_short_circuit.fm) counts both the selected call and the separate request.
   If a directive needs IR to execute a call, keep the branch decisions from its check.
   Lower the evaluated prefix in order. A skipped operand can lack a value or a complete binding and must never reach IR.
   If a nested `#if` needs a new `#run` to select a branch, check the condition's type and leave both branches unchecked.
  A skipped choice gives no branch type. Keep checking independent operands. Never run a modifier to obtain a skipped value.
  Use the same inspection for directives and constant initializers in the current specialization.
  A deferred run explains only its own missing value. A mutable input still makes the condition nonconstant (E4107).
  Collect the same value reads for a deferred condition and a feature query. Keep the reads in the current evaluation frame.
  A type, a fixed length or a probe can discard the reads of its operand. A nested run checks its own inputs.
  A call that reads runtime state still depends on that state when it takes no arguments.
  Check call arguments before stopping at a modifier. Its result type can depend on code that must stay idle.
  When the choice is known, check only the selected branch. The other branch can contain undeclared names.
  Calls forbidden in module initializers still give E7018.
- **Check the source type before executing a directive condition.** A direct call in `#if` or `#assert` must produce one boolean.
  The interpreter can convert a result to a requested type. This conversion cannot establish that the source is boolean.
  Check the same operand when project execution is disabled. A checked type alone cannot make a mutable read constant.
  A pending name delays the choice. Keep completed `#run` results and visit only the selected branch.
  A body retry keeps each completed directive decision on its statement. Recheck the selected branch with the new bindings,
  without calling its predicate again. Each concrete body and unrolled iteration owns its syntax.
- **A declaration condition sees aliases of declarations already in scope.** Follow the ordinary name and visibility rules, even when the probe is in a constant read by the condition.
  Classify aliases without evaluating initializers or making a branch's declarations visible before it is selected.
  Resolve each known path on demand and share it across conditions. A new file-private declaration can shadow a previous target.
  Discard the provisional paths after such a declaration and before the normal declaration checks. Leave missing targets and cycles to those checks.
  Source links keep the name at each step of the path.
- **A case of a switch of values has the type of its subject**, as a value of a pattern does: `case "x"` of a switch on an `int` is `` the switch on `int` has no case of the type `string` ``, for each value and each bound of a range (`case_value_check`). A switch with no subject takes conditions: `case LIMIT` of an integer is `` `case` takes a boolean, not `untyped int` ``, and `case _` is an error, as `case:` is its default. Before 2026-12-11 the check read no type of such a case: `case "x"` and `case _` stopped the lowering with an internal error, and `case LIMIT` was true when not zero (`formulatool fuzz`, seed 485000120; `tests/error_switch_case_values.fm`).
- **`-` and `+` take a number**: an integer or a float, typed or untyped, or an array or a vector of them. **`~` takes an integer, a boolean or a bit set**, or an array or a vector of them. Another operand is refused with the name of its type, in a body and in each constant expression. Decided on 2026-12-10: `-"a"` and `-true` passed the check; a constant kept no value, and a body stopped the build with an internal error.
- **`#config(NAME, default)` has the type of its default**: a boolean when the default is a boolean expression (`true`, a comparison, `&&`, `!`, the name of a boolean constant), else an integer, a float (`f64`) or a string (`checker.config_kind`). A value of `-D NAME=value` is read as that type: `true` or `false` for a boolean, an integer literal for an integer, a float or an integer literal for a float, any text for a string. A value that does not parse as it is an error at the `#config`, once, that names the define and the type: `` the define `COUNT=abc` is no `int`, the type of the default of its `#config` ``; the default is then its value. Decided on 2026-12-10 by the owner: a float default was an internal error in a body and a string in a variable of the file, and an integer define that did not parse made the `#config` a string with no error (`tests/config_types.fm`). Decided on 2026-12-10: only the literals `true` and `false` gave a boolean, so the `#config` of modus whose default compares `build_target.OS` was an integer, and the rule of `!` refused `#if !WRITTEN_SHAPING_COMPILED_IN`. The default is a constant of its kind, checked as an expression in a body and walked for its names in a module constant: `#config(COMPARED, LEVELLEVEL > 2)` is `` `LEVELLEVEL` is not declared ``, and `#config(COUNT, local)` is `` the default of `COUNT` is no constant boolean, integer, float or string `` (`config_default_constant`). Before 2026-12-11 the check read no default, and the lowering found no value (`formulatool fuzz`, seed 482501171; `tests/error_config_default.fm`).
  A configuration constant stays under evaluation until both the type and the value are known. A comparison can establish the boolean type before its operands have values. Clearing the cycle marker at that point lets the operands start the same evaluation again.
- **The compiler supplies `FORMULA_BUILD_VERSION`.** The checker reads `version.FORMULA_BUILD_VERSION` before it looks for user defines. Direct, workspace and cross builds thus use the same identity of the compiler that runs the build. The regular string default lets bootstrap compilers that lack this key compile the source. Keep `FORMULA_COMMIT` as a separate input when building the compiler itself so the bootstrap fixed points do not depend on the previous stage's identity.
- **A number converts to a vector, and an untyped constant goes to an array or a vector**: each lane or element takes it. `Sixteen_Bytes(0x80)`, `v = 0` and `bytes: [16]u8 = ' '` are valid.
- **`.Name` and `{...}` take their type from the other operand** of a binary operator: `x == {}`, `{} != x`, `.Write == flag`, `flags & {.Read} != {}`.
- **A polymorphic call gives a parameter of a plain type to its argument**: `record(file, .Records, index, Record)` finds the type of `.Records` in the parameter, checked in the file of the declaration.
- **A slice compares with `nil`**: it is nil when it has no data or no element.
- **Tagged unions and `Maybe(T)` compare with `==` and `!=`** when every variant is comparable. A variant assignable to the union takes the union type on either side of the operator. Compare tags first, then the active payload. Comparability also applies to structs and fixed arrays that contain unions. A union with a nil state compares with `nil` by tag alone.
- **`nil` is a default value** of a slice, a pointer or a union parameter.
- **`nil` is the zero of an enumeration and of a bit set**, as in Odin: `return nil` for an error enumeration with `None = 0`. `(^u8)(nil)` converts `nil` to each type that has it.
- **An element of a constant array at a constant index is a constant value.** A variable of the file can start with `{ELL[0], ELL[1]}`.
  Follow the initializer of a literal or the typed value of a stored constant, including a result of `#run`.
  A projection can name another field or element: `COLORS[1].value` where `COLORS[1]` is `THEME.accent.foreground`.
  A row and a column keep their types. A keyed column keeps the index type and origin of the array.
  A field keeps its declared type and all its bits, including the high word of a 128-bit integer.
  If a projection requests a direct aggregate literal and the initializer fails, keep the invalid type.
  The declaration pass does not check the rejected initializer again.
  Once an operand reports an error, stop folding that expression. Trying a second representation can repeat the diagnostic.
  Only an actual wait leaves an initializer open for retry during declaration waves.
  Check and fold a field default in the scope that declares its record. Generated fields share that scope.
  Complete an explicit distinct field type before checking a default that supplies a constant value.
  The base type supplies the numeric range to the expression checker. This also works when a conditional selects the value.
  The early layout request skips `---` and bare `{}`: neither supplies a constant value to fold.
  A local constant can hide a specialization parameter. A runtime local hides an outer constant but cannot supply a default.
  A module record sees only its own parameters and module names, even when a local declaration requests its layout.
  A field default that waits for a name suspends the enclosing record before inference or constant folding.
  A partial field list cannot define a layout. Retry the record when the name arrives.
  On closure, report the missing name at its use. A resolved `nil` still needs an explicit field type.
  A completed initializer keeps its failure and diagnostic even if its reader waits later.
  If the static writer can represent the literal, the initializer check does not allocate its result.
- **`+` of strings joins constants, at compile time**: no operator allocates, so a string made at run time comes from std:strings, and `name + "!"` on a variable is an error of the check. A slice of a constant string at constant bounds is a constant, as an element of a constant at a constant index is: `"abcdefghic"[:8] + " c"` is the constant `"abcdefgh c"` (`eval_const_string_in`). Before 2026-12-09 the checker accepted both joins and the lowering stopped with an internal error; refused: a join at run time, which would allocate in an operator.
- **A constant string slice in a module constant must satisfy `0 <= low <= high <= len(text)`.** The evaluator reports the offending bound, even if no code uses the constant. An invalid bound leaves the constant with no type and cannot reach lowering. Speculative string folding still returns no value for an invalid bound. Slices evaluated at run time keep their bounds checks. Seed 131549 found that `WORD[22:5]` left a module constant without a type or a diagnostic.
- **An untyped number keeps its context until inference ends.** A variable can get its type from a later operand.
  Keep the number untyped across unary operators, arithmetic, `min`, `max`, `clamp` and conditional expressions.
  When a constant supplies a distinct numeric type, resolve its base before using it to convert another operand.
  Complete distinct wrappers when the base layout is ready. Leave other layout dependencies to the normal layout walk.
  Apply the default type only when the complete expression still has no concrete type.
  Applying it to the first operand made `2.0 * scale` fail at file scope when `scale` had type `f32`.
  The inferred type is a result, not an instruction to convert the operands.
  Supply a destination type to the value check only when the declaration specifies one.
  For a compile-time conditional, infer the type of the selected branch. The other branch can contain unknown names.
  The value check still enforces the range of each literal and the conversion rules for typed operands.
  For built-in arithmetic, an untyped integer and an untyped float give a floating result in either order.
  An integer destination cannot discard the fraction, even when it is zero.
  A typed integer needs an explicit conversion before arithmetic with a float.
  Apply these rules after free operator selection and before folding constants, including inside `#run`.

- **An inferred global or parameter default uses the same expression type as a local.**
  Resolve the overload and bind its signature without an expected type. A template alone cannot give the result of `same(target)`.
  An operator can return a type different from both operands. A conversion or a concrete signature can determine its result without its arguments.
  Let the expression checker request missing declarations. A separate name walk also visits inactive branches.
  Keep the declarations that define the result type, including member scopes inside containers.
  Restore the operand annotations before checking its value. Keep the results of `#run` conditions that selected a branch during inference.
  A speculative probe can only read completed runs. The value check executes ordinary initializer runs after notes and compile-time constants.
  A probe can reach a condition or length outside its own syntax through a declaration.
  Keep the annotations of each borrowed global and constant with its saved declaration. Restore both when the probe ends.
  Otherwise a later check can skip the input of a run whose procedure signature the probe discarded.
  An explicit record argument can also run while the checker infers the type. The value check reuses that result for the same bindings.
  This keeps `4.25` in `same(f32(4.25))` through a `#run` default (`tests/global_call_inference.fm`).
  Other forms can give their type directly. For example, `#run e` takes the type of `e`. The value check still rejects a different type: `#insert` supplies text only at that check. Before 2026-12-10, conversion to a guessed `int` silently truncated `g := #run half()` from 2.5 to 2 (`tests/global_inferred_types.fm`, `tests/error_global_inferred_type.fm`).
- **A typed constant of the file checks its value against its type** (`check_typed_constant_value`, before the bodies), as a typed constant of a body does: `C : u8 : 300` is `` `300` does not fit in `u8` ``, and `C : Shape : [2]int{1, 2}` is an error at its value. After an error the constant has the invalid type, so a use gives no second error. Until 2026-12-10 the value was not checked: `C : u8 : 300` held 44 and `C : int : 2.5` held 0 (`tests/error_typed_constants.fm`).
- **Each module constant owns its diagnostics.** Check its value with its declaration, before an error in another declaration can stop the next pass.
  If the walk of this initializer fails or waits, stop its check. A workspace retries the declaration as a unit.
  A reported dependency cycle ends that declaration's check. Keep checking independent declarations, including parameter defaults, before starting procedure bodies.
  If a global type or a procedure specialization fails, its value check must not repeat the failed lookup.
  If folding found no type, check the expression to locate the fault. For example, `FMIN :: min(9.75, "/etc/hosts", 2.5)` must fail at its argument.
  A successful fold checks binary operands (`const_binary_operands_valid`). It can still hide an invalid conversion inside a larger expression.
  The initializer walk reports that case to `check_typed_constant_value` without storing a flag on the syntax node.
  A literal or a name needs no second check. In particular, `_ :: intrinsics` names an import.
  A local constant checks its expression before evaluation. See `tests/error_untyped_constant_values.fm` and `tests/error_module_scalar_conversion.fm`.
- **A constant of a body takes a type as one of a file does**: `COUNT : u64 : 4`, `A, B : int : 3, 4`. Its value is checked against the type as an initializer is (`body_typed_constant`), the interpreter gives it as a value of that type, and a type of a procedure takes a procedure, a literal or a name. Until 2026-12-10 the parser refused it in a body (`tests/local_typed_constants.fm`, `tests/error_local_typed_constants.fm`).
- **A constant has one rule, in a module and in a body**: its value is known at compile time, so it reads no variable, and a call in it needs `#run`: `SIZE :: #run table_size()`. Reason: `#run` marks each place where the compiler runs the code of the program, so a reader sees it; a constant that called a procedure with no mark ran code, perhaps with effects, where the text looks like a value. Each is an error at its place (`tests/error_local_constant_rule.fm`), and a use of a refused constant gives no second error. Before 2026-12-09 a local constant ran a call with no `#run` and read the first value of a variable of the file; no site of the repository, nor of modus, did either (a check of each tree with the rule, and a scan of the text for the bodies that no check reaches).
  Each initializer evaluation owns one pending failure: a variable read, a procedure call, or an unknown address comparison.
  A dependency owns a separate evaluation and its errors take precedence. Discard causes from speculation, successful folds, and retries.
  An ordered type query can check a nested procedure before the value of its captured constant is ready.
  If replay changes its captured scope, check a failed procedure body again before running it. The failed body has no cached code.
  Report the read or call once. Bind the failed declaration so its uses do not report an undeclared name.
  An unselected branch, an address, and a type-only query need no read of the value.
  Bind a call before folding it. A procedure named `len` or `card` still requires `#run`, even through an alias.
  A builtin alias retains the original operation. A fixed length depends on the layout, even through an alias.
  An intrinsic reads the same checked arguments in a directive and in a procedure. Checking a feature list
  must distinguish strings from other values that share their storage representation.
  A feature query needs a constant string. A skipped operand can defer a run, but cannot take a runtime variable.
  A probe that needs new bytes from a run returns false. It never starts the run.
  A computed initializer checks the query in the loop scope. Fold the checked argument with each element's bindings.
  Only a computed binding or a pending constant value can postpone this check.
  Compare the exact element and index bindings in each enclosing array. A later local can belong to a nested block.
  A fixed length, an expression probe and a skipped branch do not read their operands' runtime values.
  Fold a known condition before collecting the inputs of its arms. An inspection cannot start a run to decide the condition.
  Reading the cycle counter needs runtime state even if the intrinsic takes no argument.
  A local constant can name a deferred run. Keep its type in a skipped block without reading its value.
  In a constant array, only a visited element needs the result of a deferred run. A probe of an empty initializer needs none.
  A direct probe of the query still needs the name. Knowing the type of an unresolved constant cannot supply its bytes.
  If a condition fails its type check, keep its diagnostic and do not fold that condition again.
  Keep the input of a nested query when its result supplies the outer name. A run owns its own inputs.
  A runtime loop still needs a constant name. An empty constant array still rejects a runtime feature name.
  A fixed array can keep its initializer as syntax. Read the selected string through the same projection as other constant elements.
  Resolve source directives in the procedure that owns the expression. Missing bytes do not mean a missing CPU feature.
  Check argument count, names and spreads before evaluating any argument of a builtin or conversion.
  A rejected call has no demand for the effects of `#run`, even when an argument determines its type.
  If a floating-point fold reports an error, stop at that error. Retrying as an integer can repeat the diagnostic or an effect.
  A directive or array dimension can consume the result without another check.
  `card` counts set members. Check the operand before reading the set bits.
  A boolean or an integer outside the member type can otherwise select a bit after truncation.
  - A local constant with no `#run` folds as a constant of the module does (`constant_value_fold`, 2026-12-11), with the same type: before, the interpreter of the AST evaluated it, and gave `len("abc")` the type `int` in a body, where the module gives an untyped integer (`tests/local_constant_fold.fm`).
    When explicit type inference gives no type, keep the boolean type supplied by the fold.
    A boolean constant can use integer storage without becoming an integer constant.
    Use the value from the selected binding so an alias keeps the type of the declaration it names.
- **A computed array constant checks its `yield` expression even when the array is empty.** Each `#if` selects its branch once. Each element evaluates the `#run` expressions that it reaches in operand order. See [Collection yield](collection_yield.md).
  An enclosing `#run` waits for the nested runs that its operand reaches. A known condition leaves the other arm unevaluated.
  An inactive call can satisfy an explicit destination with a compatible result signature. An operator, projection or `len` needs a common concrete result type.
  An ordinary call reached during the fold reports `E7018` and stops value evaluation at that call. Type prerequisites keep their order.
  A failed projection stops the enclosing element. A text comparison reads the left operand before the right operand.
  When a constant initializer, directive condition or array length reads an inline computed array, it evaluates the array before the index.
  When a directive folds a computed source, each reached source element evaluates its own `#run` expressions.
  A known choice in a directive skips the effects of the unused operand, even inside an interpreted array loop.
  An array in runtime code or in the operand of an explicit `#run` can still use runtime values.
- **A constant can read a different field of the same literal.** For example, `P :: Pair {a = 1, b = P.a}` has no cycle.
  Track the selected initializer separately from the declaration's value and the storage for the whole aggregate.
  Read an existing object directly. A request for an address or for a projection without a literal initializer needs the whole aggregate.
  The declaration owns failures of the whole aggregate, including a failed dependency. A reader must not fold the rejected literal again in its own scope.
  After a diagnostic, stop the current fold before trying a different representation. Continue checking independent declarations.
  Resolve an explicit destination type before conversion. An untyped alias keeps the target's value and storage.
  - A projection gives an independent literal priority in source order. Prepare the array base before evaluating the index.
    Finding a projection's type does not require the address of its base.
  - Initialization order adds no dependency on the entire literal. If the reader can suspend, realize the literal independently.
    If the reader is already executing, stop the ordered walk when it needs that reader. Then request only the selected initializer.
    In `A: int: V.b` and `V :: Pair {A, 42}`, `V.a` needs `A`, but `A` only needs `V.b`.
  - An ordered walk does not restart an executing compile-time procedure. Keep completed initializer expressions.
    If an IR instruction needs the live reader, keep the frames, registers and memory at that instruction.
    Retry the request before publishing its address or procedure. Keep a reserved address for recursive references.
    An initializer that has started keeps its own frames and completed defaults. Resume its blocked instruction before continuing the caller.
    When a relocation waits for a global, keep the converted object's ID, byte offset, destination and patch cursor.
    Folding an initializer or creating a projected default again can change object identity. Hide unfinished objects until patching resumes.
    Match the owner, entry procedure and [concrete run site](metaprogramming.md) on resumption.
    A computed element includes its object and index in that site. A captured run local cannot outlive its binding.
    A constant declared inside a concrete block belongs to that site. Checking the block again cannot repeat its runs.
    A binding inherited from a template can vary across uses. Only a concrete instance owns its results.
    A run loads each retained allocation on first use. It keeps that private copy while suspended.
    At success it publishes the bytes it wrote. See [retained storage](metaprogramming.md#retained-storage-no_reset).
    Yield only across the ordering edge. An address or a dependency that closes a cycle without that edge still fails.
    During initialization, request only the selected field. A probe cannot start initialization.
    If another initializer has a cycle, its error does not make the selected initializer unavailable.
    If the selected initializer waits or fails, the reader gets no value.
- **A cycle belongs to its participating declarations.** Report `E7016` once per declaration. Give no cycle error to an outside reader.
  Follow actual reads. A scan of the syntax includes skipped branches and unrelated fields.
  Include `transmute` operands even if the conversion cannot fold. Check the other required operands after a cycle, but produce no value.
  A cyclic argument prevents the call from starting. A procedure that requests its own unfinished body has a separate procedure cycle.
  - Keep requests on an explicit stack. Index them by declaration or exact projection.
    A read of an active request closes a path. Also look in enclosing walks when the interpreter starts a synchronous evaluation.
  - Keep a finished request on the component stack while it still reaches an active ancestor.
    Another operand can add members to the same strongly connected component. Report the members when the component closes.
    Rechecking alone loses members when a failed check prevents lowering a `#run` body (`tests/error_run_constant_cycle_indirect.fm`).
  - Share terminal failures with later readers. Do not retry a failed operation with another representation.
    When the interpreter cannot prepare a projection because its base failed, preserve that dependency failure.
    A reader of the rejected aggregate must not report a second failure at its own `#run`.
    A suppressed check counts the cycle but leaves the diagnostic for a check that can report it.
    Mark a declaration as reported only after retaining its diagnostic across retries.
    The interpreter can suspend the current walk while an enclosing check can still discard provisional errors.
- **Suspension preserves completed work.** Discard secondary diagnostics of the interrupted attempt.
  Keep the values, diagnostics and effects of completed dependencies. A workspace wait leaves the initializer unfinished.
  The scalar arithmetic folder visits the right operand first in a module constant. A computed array element visits the left operand first.
  These walks do not order independent runs across checking and folding. Checking a local initializer can already supply their values.
  A conditional does not change this order inside the selected operand. An inactive `#if` arm contributes no effects.
  The result type of a conditional guides its arms. In its condition, an implicit enum member takes its type from the other comparison operand.
  For example, `target.OS == .Windows` compares two values of `target.Os` even when the arms return `compiler.Workspace_System`.
  This rule also applies inside an enum initializer. A missing member of the comparison enum cannot refer to a member of the enclosing enum.
  Without an enum operand, `.First` and `First` can still read an earlier member as an integer of the backing type.
  A suspended chain keeps each operand's status and evaluation order.
  Once a run can have effects, never restart it. A suspended projection resumes at the interrupted instruction.
  If the run cannot keep its state, resolve the dependency synchronously.
- **A probe owns its provisional answers.** It borrows declaration state and annotations. It publishes no execution result or cycle.
  A suspended probe has no boolean result. A failed nested probe returns false without rejecting its caller.
  A type query, a procedure value and a call to a named concrete procedure can use the signature alone.
  When the probe creates and directly calls a procedure literal, check its body as for a new specialization.
  - `is_constant` reports errors in its operand, including the index of a projection.
    A new `#run` is unavailable to this probe, even when its operand is an integer literal.
    A nested probe still applies this rule inside `compiles` or a group candidate.
    It uses the checked relocations of known addresses and compares procedure targets by identity.
    An address that depends on a mutable index or unavailable execution gives false.
    A fixed array has an address before its elements are ready. A slice needs its stored descriptor.
    A probe can use that descriptor after initialization. It cannot start initialization to obtain the descriptor.
    A probe borrows the selected initializer of a named aggregate. The declaration owns errors in that initializer.
    Return a suppressed initializer diagnostic to the requesting read. The probe returns false without folding the whole aggregate again.
    A missing execution result alone is provisional. Let the declaration walk resume or try the aggregate fold.
    Do not turn an unresolved reference into a final false answer.
    Keep source references during the borrowed check. A wait still suspends the probe.
    Distinct calls can fail independently. Priority initialization checks sibling calls even when the first call prevents folding.
  - Nested probes with matching diagnostic modes and no temporary bindings can share the active walk.
    Resolve each dependency outside the suspended operand check. Replay its failure at the requesting read.
    The outer probe owns reusable provisional declarations. Each operand retains its own annotations, branch choices, diagnostics and counters.
  - A result that depends on a busy ancestor belongs to the requesting frame. Lend its changes only for the read.
    Release the scratch storage when the check ends.
  - Independent probes can revisit the same suffix of a declaration chain. Even a cache scoped to one walk can select the wrong branch.
    In `tests/nested_constant_probes.fm`, a completed run changes a valid array length into a negative one before the condition resumes.
    The undo log records writes. Reuse requires tracking reads, missing names and active ancestors, and preserving references for the source index.
- **An element or a field of a constant can be any constant**: the name, a field or an element of another constant (`[2]Color{PINK, THEME.accent.foreground}`), a field of a literal, a conversion, a ternary or a `#run`. The compiler writes a literal of names, fields and elements from its nodes (`const_initializer_is_written`), and the interpreter evaluates a constant with another form (`const_aggregate_settle`). The value of a constant reads no variable, and it calls a procedure only inside `#run`: each is an error at its place. The walk of the value of each module constant finds a call of a procedure, also in a scalar constant (`const_value_callee`): `` the value of a constant calls `seven` ``, with the help to write `#run`; until 2026-12-11 `SEVEN :: seven()` passed the check and the lowering stopped at its use (`tests/error_constant_calls.fm`). A conversion of a float to an integer converts toward zero, as in a body and in `#run` (`eval_const_int_converted`, `tests/constant_conversions.fm`). Before 2026-12-09 each of these elements was zero in the data of the program, with no error; refused: an error for each form that the writer did not know, as each one is a constant of the language.
- **Each name in the value of a module constant is declared**: a declaration of the module, an import, a builtin, a type, or a parameter of a polymorphic declaration (`const_value_name_declared`). A name that a builtin takes as an argument is left alone: it can be a field or a type (`offset_of(op.Log_Record, text)` of modus, which the first form of the check refused). Another name is an error at the name, `` `WORD` is not declared ``, also when nothing reads the constant, and the constant takes the invalid type, so a use gives no second error. Before 2026-12-11 the check passed it, and the lowering stopped with an internal error at a use (`formulatool fuzz` found `SHORT :: WORD[:]` in a mutant; `tests/error_constant_undeclared_names.fm`).
- **A constant can hold a procedure**: in an element or a field of a constant (`[2]Entry{{proc() -> int { return 3 }}, {seven}}`), as a constant of a procedure type (`F : Call : seven`, `F : Call : proc() -> int { return 7 }`, `F : Call : nil`), or in a value of `#run`. Its value is the address of the procedure, a call of `F` is a call of the procedure, and `#run` calls it too.
  - The checker makes a procedure of each literal in the value of a constant, as a body does with its literals (`procedure_literal_lift`, from `check_const_initializer`), so the writer of the data points to a symbol.
  - A scalar constant keeps the symbol of its procedure as its value (`const_is_procedure`, `constant_procedure`), whether its value is a name, a literal or a `#run`. A call of it is a direct call of the procedure, and a local constant of `#run` too.
  - The code generator follows procedure addresses in literal constants and in the results of `#run` (`dce_mark_value_procedures`).
    The checker records each value with its reader (`run_value_record`). A global initializer has no owning procedure and keeps its value unconditionally.
    A type query can bind an aggregate many times while it resolves missing inputs.
    The interpreter and each local binding share the data symbol of the constant.
    An inspection adds no reader to the image. When a probe discards the symbol, it also removes the link from the value.
    A note gets a reader when a body selects its value. Evaluating a note for the descriptor alone must leave its payload out of the image.
    The reachability walk follows the list for each reachable reader. It needs no additional test at every expression.
  - A constant of a procedure type takes a procedure that is not polymorphic, of its type, its literal, or `nil`. A call of a nil constant is an error at the call.
  - A local closure literal in a constant initializer cannot capture a variable. A capture needs an environment in the enclosing frame. The checker rejects the capture at the declaration, even if the constant has no uses. A `proc []` literal has a nil environment and can initialize a constant with or without an explicit closure type. A named literal can call itself through that constant.
  - A module constant of a procedure type stays busy while the checker resolves its initializer. Each constant in the cycle gets the same error as other module constants.
  - The checker tracks each encounter with a cycle, even after it reports the error. This prevents a second error about the initializer on later reads.
  - The static type of the callee supplies parameter names and defaults. The procedure held in the constant supplies the implementation.
  - An explicit procedure type keeps those names and defaults. Canonical type identity ignores them, so two signatures with the same shape can have different call syntax.
  - Before 2026-12-10: a literal in an element of a constant was address 0 at run time; a procedure that only a value of `#run` named was not emitted, and the writer stopped with an internal error; a value of `#run` in a body stored the number of the symbol; a typed constant of a procedure type had no value and no error; and a call of a scalar constant of `#run` stopped the lowering (`tests/procedure_constants.fm`, `tests/error_procedure_constant.fm`).
- **A value of `#run` or of a note that holds a slice is constant data**, wherever a body, a global or a default reads it: the checker gives each recorded value whose type holds a slice, not behind a pointer, a constant of its own (`run_value_data_add`, `Run_Value.data`), whose value the writer lays out in read-only data with the elements of each slice and their relocations, as for a constant of a body; the lowering copies it into its place (`lower_run_value_data_into`), also as a variant of a union. The lowering lays out no data, so it could not point a slice of `#run` at its elements: `flag = f.note(Flag)` with `examples = []string{"a", "b"}`, `list := #run make_list()` and `G := #run make_flag()` were internal errors until 2026-12-11 (`tests/run_slice_values.fm`). A value of no slice keeps its form of scalars (`lower_ct_value_into`). Step 5 of [one_ir.md](../infrastructure/one_ir.md) makes each result of `#run` constant data; this constant is its form until then.
- **A constant of a union type is an aggregate constant**, as a record is: its bytes are in read-only data, its variant at the start and the tag of its layout after it. Its value is a variant (`C : Value : "text"`), a conversion (`Value(2.5)`), `nil`, the name of another constant or a `#run`; the writer takes a literal of a variant of the exact type (`const_initializer_is_written`), and the interpreter evaluates the others. A value of a type with no register form that `#run` gives lives in read-only data too, whatever form the interpreter holds: nil, a byte slice. The interpreter counts the variants of each union from 1, with 0 for nil, and each writer of its values (the data, the lowering, WASM, the walk of the reachable procedures) turns that count into the tag of the layout (`union_variant_tag`), which counts the variants of a `#no_nil` union from 0.
  - Before 2026-12-10: the writers read the count of a `#no_nil` union as its tag, so `G: Strict = #run make(0)` held the next variant; the lowering refused a union of the interpreter (`C.shape`); WASM wrote no union; and a constant of a union with no `#run`, or a nil of `#run`, had no place in read-only data, so its use recursed in the lowering until the compiler crashed (`tests/run_union_values.fm`).
- **A procedure is a value of the variant of its signature**: `Action(seven)` and `a: Action = seven` for `Action :: union { proc() -> int, int }`. A declared procedure keeps the names and the defaults of its parameters, so its type is another one than the signature written as a type; the variant matches by `types_assignable` (`checker.union_find_variant`), in the check and in the lowering. Until 2026-12-10 only the same type matched: the conversion was an internal error of the lowering and the assignment an error of the check (`tests/run_union_values.fm`, which builds the forms for Windows too).
- **`&u.(T)` of a union variable** is the address of the variant in the union, after the check of the tag that traps, as `u.(T)`.
- **A local of the body takes the name of a parameter**: `x := x`.
- **`f() or_return`** of a call whose one result is the error gives no value.
- **The untyped constants of a ternary** take the type of the place when both fit it. Where the place gives no type, an untyped branch takes the type of the other branch, in native code and in `#run`: before 2026-12-10 `#run` kept its untyped value, so `(u8(value) if c else 200) + 100` gave 300 there and 44 in native code (`tests/run_ternary_branch_type.fm`, found by `formulatool fuzz`).
  An inner `#run` must know this type before its first execution. An untyped float selects floating division without fixing the final precision.
  Inspect the types without executing either arm. Use only a type that existed before inspection.
  Check the condition and the arms in their original order. A later conversion cannot recover a lost fraction or change a completed rotation.
  An explicit floating destination supplies its type through the expressions that produce its value.
  A literal element or field has its own destination. A block passes its destination to its result, and a conditional passes it to its value arms.
  A type inferred from a sibling expression is only a hint. An explicit conversion still checks the source independently.
  If a visible free operator can supply the destination's result, keep its numeric parameter independent of the destination.
  A free operator's result does not determine the precision of its numeric operand.
  A direct call or the last call in a block can have a modifier that fixes the record type before its acceptance test.
  Use the same proof as for a conditional branch. Inspect the output without running the modifier or selecting a member.
  A group with one member has the same output proof as that member. The real call still checks its acceptance.
  A known compile-time choice supplies only the selected arm's type.
  If all possible arms agree on the parameter, leave the condition for the right operand.
  If they require different parameters, resolve the condition first when a possible parameter changes the left integer calculation.
  If the left calculation already has a floating domain, keep operand order and check the saved calculation after selection.
  If the proof fails, evaluate the left calculation before the right modifier. The modifier can read the effects of that calculation.
  A symmetric match reverses parameter positions only. A record on the left cannot supply the type of a conditional on the right.
  Inspect a conditional on either side for a contextual calculation. Only the matching parameter can give that calculation its type.
  If a shorthand run needs an unresolved right call to supply its type, require an explicit type before either effect.
  An ordinary conditional can contain saved calculations even when the conditional itself has no saved value.
  Before binding a late operator parameter, check the results of both arms against the selected arithmetic.
  If the parameter remains unknown, keep the saved calculation checks above.
- **`for x in f()` calls an iterator**, as in Odin: `f` gives `(T, bool)` or `(T, I, bool)`, and the loop calls it before each turn until its last result is false. The second name of the loop takes `I`.
- **`for e in set` gives the elements of a bit set**, from the least.
- **The bounds of a range are integers of at most 64 bits or enumerations**: `for i in a ..< b` and `a ..= b` take an integer type, a rune, a distinct integer, an enumeration or an untyped integer (`range_bound_check`). Another type is an error at the bound, `` the bound of a range is an integer of at most 64 bits or an enumeration, not a value of the type `[]i32` ``; the end takes the type of the start, so a refused start is the one error. Before 2026-12-11 the check read no type of a bound: a slice, a string, a float, a record or a `u128` stopped the lowering with an internal error, and a boolean or a pointer counted (`formulatool fuzz` found `for i in 0 ..< n` with `n` a slice in a mutant; `tests/error_range_bounds.fm`). Decided in the night mode of the owner: a 128-bit counter is refused, not lowered; no code of `tests/`, `library/` or `src/` has one, and the loop of the lowering counts in one register.
- **`a <= b` of bit sets is a subset**, `a >= b` a superset, and `<` and `>` the strict forms, as in Odin.
- **`p[low:]` of a multi-pointer is a multi-pointer**: it has no end to count. `p[low:high]` and `p[:high]` give a slice.
- **`len`, indexing, and slicing reach through a pointer** to an array, a slice, a `#simd` vector, or a string: `len(p)` and `p[i]` with `p: ^[]u8`. `len()` accepts `string`, `cstring` (NUL-terminated byte length at compile time and runtime, returning `0` on `nil`), slices (`[]T`, `#relative`), fixed arrays, `#simd` vectors, non-multi pointers to those types, and `enum`/`array`/`#simd` type expressions; it rejects structs, unions, scalars, enum values, multi-pointers (`[^]T`), `nil`, and arbitrary types at compile time.
  For a fixed array or SIMD result, `len(call())` reads the result type. It does not evaluate the call or its omitted arguments.
- **`_` gives no value**: it takes the value that an assignment discards (`_ = f()`, `first, _ := pair()`), and an expression that reads it is an error at `_` (`` `_` gives no value: it only takes the value that an assignment discards ``). Before 2026-12-10 the check passed `take(_)` and `value := _`, and the lowering stopped with an internal error (`formulatool fuzz` found it in a mutant).
- **A type name has no storage for assignment.** Check the resolved binding of each target in simple, compound, parallel, and tuple assignments. A variable of type `typeid` or a local that hides a type name remains a valid target. A mutant with `int, status = named(false)` passed checking and failed in lowering (seed 24000256985).
- **The check refuses each form that the lowering cannot give a meaning to** (found by `formulatool fuzz` in mutants on 2026-12-11; before, each passed the check and stopped the lowering with an internal error; `tests/error_mutant_forms.fm`, `tests/error_builtin_values.fm`):
  - **`transmute` keeps the bits of a value of the size of its type**: `transmute(string)0` is an error that names both types; an untyped constant has the size of its default type, so `transmute(u64)-1` and `transmute(f64)1` stay valid.
  - **`overflow_add`, `overflow_sub` and `overflow_mul` take operands of one type**, as an operator does: `overflow_add(uint(x), wide)` of a `u128` `wide` is the error `mismatched types`.
  - **`&` takes a value**: `&counter` of `counter :: i64`, a type, is an error at the name.
  - **A case of a value has the type of the subject of its `switch`**: `case 46` of a switch on a union of records is an error that names both types; a union is matched by its variants, `nil` and the patterns of a variant.
  - **A builtin gives no value of its own**: its name is an operand only as the callee of a call (`check_builtin_name`), so `2147483647 + min`, `x := len` and `intrinsics.count_ones` with no call are errors at the name.
  - **A builtin of a fixed count of arguments takes that count** (`builtin_argument_count`): `size_of`, `align_of`, `typeid_of`, `raw_data`, `abs` and `enum_valid` take one, `clamp` three, `min` and `max` one or more; `size_of()` stopped the lowering, and `clamp()` gave no value with no error. The table holds each builtin and intrinsic whose lowering reads a fixed count, so `intrinsics.simd_extract(v, )` (`` `simd_extract` takes two arguments ``), `simd_replace` with two, `overflow_mul()`, `assert()`, `type_proc_parameter_count()` and a `syscall` of no value or of more than seven are errors; the atomic intrinsics, the x86 kernel intrinsics (`x86_kernel_argument_count`), `len` and `simd_shuffle` check their own count (`formulatool fuzz`, seeds 474000053, 479501000 and 487500481; `tests/error_builtin_argument_counts.fm`). Decided in the night mode of the owner: the commit of the fuzz agent that made the table waited three hours unlanded while each push of CI failed on its class, so the agent of the checker landed it with the intrinsics.
  - **Each builtin takes the kinds that its lowering reads** (`tests/error_operand_kinds.fm`, found by the audit of the lowering): `raw_data` takes a slice, a string, an array or a `#relative` slice, or one of the first three through a pointer, and no `#soa` one (`raw_data_operand`); `copy` takes no `#soa` slice; `overflow_add`, `overflow_sub` and `overflow_mul` take integers of at most 8 bytes; `%%`, `+|`, `-|` and `*|` take integers, not floats; a lane of `#simd` takes at most 8 bytes; `&` takes no name of a procedure, whose name is its address, and no element of a `#soa` array, which is spread over its columns. `copy` of elements of no bytes gives its count and moves nothing.
  - **A literal gives each value a place of its type** (`tests/error_literal_shapes.fm`, found by the audit of the lowering): `Point{1, 2, 3}` of two fields, `[]int{-1 = 5}`, a positional element after a key of an enumerated array that runs past its end (`[Color]int{.Blue = 1, 2}`: the next positional element follows the key, as the lowering places it), and a range in a set literal whose bound is no constant (`{low ..= high}`) are errors. A range of members of an enumeration (`{.Red ..= .Blue}`) is constant, in the check and in the lowering (`set_range_bound_constant`, `lower_set_range_bound`).
  - **A polymorphic procedure has a value only where its instance is made**: as the callee of a call, or where a procedure type is expected; `return same_pair` is `` `same_pair` is polymorphic and has no value: call it, or put it where a procedure type is expected `` (`formulatool fuzz`, seed 479000255; `tests/error_polymorphic_value.fm`).
  - **`#c_vararg` belongs to a foreign procedure**: formula writes no callee of C variadic arguments, so a procedure with a body and such a parameter is an error at its declaration (`tests/error_c_vararg_body.fm`).
  - **A typed 128-bit C variadic argument keeps all its bits.** Use `i128` or `u128` for the C `__int128` types on SysV AMD64, Darwin arm64 and Win64 with a compiler that supports those types. Aliases, distinct types and enumerations use their backing integer type. An untyped integer must fit in `int`. If the target or calling convention does not support the argument, the checker reports E4006. See [the ABI layout](calling_conventions.md#check-the-register-lists-and-the-signature-separately) and `tests/darwin/vararg_wide_witness.c`.
- **A literal with a base takes digits of its base only, one at least**: `0b` takes 0 and 1, `0o` 0 to 7, `0x` 0 to 9 and a to f, each with `_` between them. The lexer reads each hex digit after a base, so `0b1012`, `0o19` and `0x` are one token each, which `lexer.literal_problem` gives `.Integer_Digit`, and the parser reports at the literal, as an escape that does not exist. Before 2026-12-11 such a literal had no error and no value: a constant of it built with a wrong value, and a conversion stopped the lowering with an internal error (`formulatool fuzz` found `u8(0b1010_00000b1010_0000)` in a mutant; `tests/error_literal_base_digits.fm`, `tests/literal_forms.fm`). A decimal literal cannot have the fault: its loop reads decimal digits only, so `12ab` is two tokens.
- **An untyped integer constant is exact** up to 128 bits of magnitude. For example, `0xFFFFFFFFFFFFFFFF` is 2^64 − 1. Two untyped integers use signed 128-bit arithmetic. Check the mathematical value before an implicit conversion to `int` or any other integer type. Only an explicit conversion can discard significant bits. Preserve both words in the checker and in `#run`. When the low word alone represents a signed value, recover the high word by sign extension. See `tests/untyped_constants_exact.fm` and `tests/run_typed_wide_constants.fm`.
- **Wide set conversions.** A conversion to a 16-byte `bit_set` keeps both words of an integer or set of that size. The same rule applies to aliases and identity conversions. Read the source once: a call can supply both words and have side effects. A narrower integer follows the usual integer widening rule. The reverse conversion to a narrow integer takes the low bits. The checker excludes a 16-byte set as a source for `u128` or `i128`; use `transmute` for the full representation. See `tests/bit_set_wide_conversions.fm`.
- **A constant of a `bit_set` of 16 bytes holds its 128 bits**, as a constant of a smaller set holds its bits: its high word is the high half of `Constant_Int` and of `Symbol_Info`, the set operations, `~`, `in` and `card` read both words, and a name of such a constant lowers to its two words. Until 2026-12-11 the fold of `card` read the low word alone: `#assert(card(Wide{100}) == 1)` failed (`tests/bit_set_literal_constants.fm`). A comparison of such a set with an operand of no value, a local, has the type of a comparison, a boolean: the first form of the fold of wide sets gave it the type of the set, so `a % ((3 if (Range{1} == ranks) || x else 5) + 1)`, whose divisor the checker folds for a division by zero, was refused (`tests/bit_set_wide_constants.fm`; found by `formulatool fuzz`). Before 2026-12-11 the checker folded no set of more than 8 bytes, so `X :: S{.A, .C}` of `S :: bit_set[R; u128]` had no value and no type: `s := X` dropped the declaration of `s` with no error, and `s: S = X` stopped the lowering with an internal error (`tests/bit_set_wide_constants.fm`; found by the agent of the backends).
- **A set literal accepts members and constant ranges.** Named and keyed initializers assign values to fields or indices, which a set does not have. The checker and constant evaluator reject these initializers at the entry. A constant declaration of the form `C : Set : {...}` supplies the type for the fold. Before this check, `Set{hash = 0}` reached the lowering as a member expression (CI fuzz seed 623501000).
- **A SIMD vector literal supplies lanes in order.** The checker and constant evaluator reject initializer keys, even when a constant reads only one lane. Fixed arrays still accept index and range keys. Before this check, a vector literal such as `Lanes{0 = 1}` passed the array key checks and stopped the lowering.
- **A set literal with no type takes the type of the set on the other side of its operator**, in a constant as in a body: `Y :: X - {.A}`, `S{.A} + {.B}`, `X == {.A}`. The fold of each binary operator gives the literal that type before it folds (`const_set_literals`), in each walk of a constant expression. Before 2026-12-11 only a set of 16 bytes read such a literal: for a smaller set, the constant had no value, and each use of it was the error "the constant `Y` has no value" (`tests/bit_set_literal_constants.fm`; found by the generator of `formulatool fuzz`, when it learned the constants of sets).
- **`min` and `max` take members of an enumeration**, ordered by their values.
- **`min`, `max` and `clamp` compare values of one type that orders them**: integers, floats, members of an enumeration or pointers (`check_ordered_arguments`). A string, a boolean, a record or an array is an error at the first argument, `` `min` takes numbers, enumerations or pointers, not `string` ``, and an argument of another type is `mismatched types`: `max(count, ratio)` of an `int` and an `f64`, `clamp(count, small, 7)` of a `u8`. One argument is a type of an integer, a float or an enumeration, which gives its bound, or a `#simd` vector, which gives its least or greatest lane: `min(count)` of a value and `min(string)` are errors. `abs` takes a number or a vector of numbers. Before 2026-12-11 the check took any argument: `min(9.75, "/etc/hosts", 2.5)` and `min(text, other)` stopped the lowering with an internal error, `max(count, ratio)` dropped the fraction, and `min(set)` stopped the lowering (`formulatool fuzz`, seed 479000082; `tests/error_operator_operands.fm`).
- **`u.?` and `u.(T)` before `or_else` or `or_return`** give the variant and whether the union holds it, as in Odin.

- **Fold each typed integer operation at its own width.** Truncate before the next operation, then extend according to the operand sign. Keep the declared type, including a distinct type. Untyped operands keep their mathematical range until conversion. The positive value `1 << 127` needs an explicit conversion to become the minimum of `i128`.
- **Bounds are typed constants.** Compare both words of enum members in the order of the backing type. Keep both words of the selected member or integer bound through declarations, constraints and specialization. The low word alone cannot distinguish the two ends of a signed range.

## Integers of 128 bits

An untyped integer can take a floating-point type when its magnitude fits.
Compare the two words with the finite limit before rounding. For example,
the largest `u128` fits in `f64` but exceeds the largest finite `f32`.
Convert the magnitude as for a typed 128-bit integer: add the low word to
the high word times 2^64 in `f64`, restore the sign, then round to `f32`
when requested. Keep both words through names and integer operations.

Use the same limit for an implicit conversion of a finite floating-point
constant. Filter candidates before ranking them, in either operand order.
The check never changes a candidate's argument. Explicit conversions can
round to infinity. IEEE division by zero, NaNs and explicit infinity bits
keep their values. A decimal literal must parse as an `f64` before any
conversion. Division in a floating-point context keeps its fraction:
`x: f32 = 1 / 2` gives 0.5. A typed integer still needs an explicit conversion.

An explicit scalar conversion checks its operand without a destination type.
Convert the result of that operation, as both `cast` and conversion calls
do in the IR. Thus `f32(1 / 2)` gives 0.0, while `f32(1.0 / 2)` gives 0.5.
Passing the destination down to the operands changes integer division and
can round away bits before a shift, mask or subtraction. Keep both integer
words until the conversion. Parentheses do not change the type of the operand.
In an integer expression, a conditional result stays integer when an enclosing
operator consumes it. For example, `f64((5 / 2 if true else 3) + 1)` gives 3.0.
An ordinary conditional uses the common branch type. A compile-time conditional
uses only the selected branch type. Constant folding preserves these types at
module scope, in a procedure and under `#run`.
An assignment or parameter of type `f32`
supplies a floating-point context directly, so `single(1 / 2)` gives 0.5.
The same distinction applies when a specialization reads the argument.

An implicit conversion checks the value before it narrows. Keep the sign of a
literal through names and unary signs: the maximum of `u128` and `-1` have
the same two words. Check the complete negation so `-2^127` fits in `i128`.
A literal needs at most 128 magnitude bits, even in an explicit conversion.
An explicit conversion such as `u128(-1)` takes the low bits.
For a signed target narrower than 64 bits, compare both words against
the sign-extended lower bound. The low word of `-18446744073709551615`
is 1. Its high word still rules out every narrow signed type.

Two untyped operands still compute on signed 128-bit words. Check the result
once, before binding it to a type or storing a specialization key. A left
shift of a nonnegative constant can set the top bit of a mask (`1 << 127`).
Keep that magnitude for conversion. Signed comparisons, division and right
shifts still interpret the two words as signed. A bitwise operation makes
a mask. Either 128-bit type can take its bits, including `~0` and
`1 | 1 << 127`. A divisor is zero only when both words are zero.

An integer destination checks the result of an untyped operation. It cannot change
the operation's sign or introduce a runtime division. Lower the folded pair of
words even when the result node has the destination type. In particular,
`0xffffffffffffffffffffffffffffffff / 2` divides the signed value −1 by 2.
The result is zero in a `u128` slot, argument or return, as in a named constant.

For a shift of two untyped constants, test the count's mathematical sign
before interpreting its bits. A negative magnitude can have a positive low word.
A positive count can set bit 63 or bit 127. Preserve both words through
the shift. A typed left operand gives an untyped count the `uint` context.
Rotations also use that context because they need a concrete width.

Without a concrete integer context, rotate an untyped value in signed `int`.
Keep the result untyped so ordinary arithmetic and shifts use both words again.
For example, `((1 <<< 1) << 65) >> 64` gives 4.
A concrete arithmetic operand on either side can still set the rotation width.
A typed shift or rotation count never supplies that width.

`i128` and `u128` live in two registers. Addition, subtraction, comparison, shifts and the bitwise operations are inline, `&~` and `&~=` too: before 2026-12-10 the lowering had no case for those two and stopped with an internal error (found by `formulatool fuzz` in a quarter of its programs). A conversion of an untyped constant, `u128(1 << 100)` or `i128(0x1_0000_0000_0000_0000)`, keeps its 128 bits, as `#run` does: before 2026-12-10 the lowering read it as a scalar and kept its low 64 bits. Multiplication is inline (`mul` and two `imul`). Division and remainder call two procedures of the runtime of formula, written in formula. 31 files of modus use them.

- **An explicit numeric conversion cannot use the address of aggregate data as its value.**
  Both `T(value)` and `cast(T)value` reject strings, arrays, slices (including relative slices), columns, records, unions and `any` boxes.
  This applies to integers, floats and enumerations below `distinct`, even for a literal or a one-element array.
  A body can otherwise read an address, and a constant can fail only when a later expression uses it.
  Folding an outer operator can hide an invalid conversion, as in `int(Choice(1)) + 1` for a union.
  The initializer walk marks expressions that contain conversions. It skips probe operands, `#run` bodies and inactive `#if` branches.
  The expression checker validates marked initializers even when folding already supplied their type.
  This keeps evaluation in its original order and avoids another walk of ordinary folded constants.
- **An explicit conversion to a 128-bit integer accepts a scalar that it can widen or an integer that already has two words.**
  The same shape check applies to `T(value)` and `cast(T)value`, including distinct types and enumerations.
  The check uses the operand's type even when `#run` produced its value.
  The array in fuzz seed 666500161 passed the check and failed during lowering.
- **Saturating addition, subtraction and multiplication** (`+|`, `-|`, `*|`) clamp to the bounds of `i128` or `u128` when the operands or their context supply that type. For example, `u128(0xffff_ffff_ffff_ffff) +| 1` is `1 << 64`. See [arithmetic and bits](constructs.md#arithmetic-and-bits) for untyped operands and checked operators.
- **The debug mode keeps them in memory**, as a record of two words. The lowering writes each operation on the two halves with the operations of 64 bits of the IR, so the backend and the interpreter need no new instruction. The product of the low halves comes from four products of 32 bits, because the IR has no high multiply yet.
- **Division is a loop of 128 steps at each site** until the runtime library exists. Its divisor is checked as for the other integers ("Semantics").

## Semantics

These rules are fixed, so a program has no undefined behaviour from arithmetic:

- **Integers wrap** on overflow, as Odin.
- **A scalar shift count** is an unsigned integer or a nonnegative untyped integer constant. The count keeps its own width in both an expression and a compound assignment. The signedness of the shifted value controls sign extension for a right shift. An array of integers takes a scalar count or an array of the same type for element-wise counts. A bit set or enumeration does not become an integer count because it has integer storage.
- **A shift by the width or more** gives 0 (or the sign for `>>` on a signed value), as Odin.
- **An integer division or remainder checks its divisor**, in each mode, with no opt-out: `/`, `%`, `%%` and their `op=` forms, at each width. A divisor of zero calls the handler of the context with "division by zero" and the place of the operator, then traps. The least value of a signed type divided by -1 does the same with "the quotient of INT_MIN / -1 does not fit", for the remainder too, as the processor faults on both. A constant divisor of 0 is an error of the check; any other constant needs no check, and -1 checks only the dividend. Before 2026-12-09 a division by zero ended with `SIGFPE` and no report, and the least value divided by -1 wrapped. Refused: the wrap, as the processor faults on it and a quiet wrong quotient is worse than a report; a check in debug only, as a mode must not change the result of a program.
- **A float division by zero follows IEEE in each place**: the code, `#run`, a constant of a body and a constant of the module give the same infinity or NaN, as `INF_F64 :: f64(1e308) * f64(10.0)` of std:math does (decided on 2026-12-11, in the night mode of the owner). `POSITIVE :: 1.0 / 0.0` is the infinity, and `ZERO / ZERO` a NaN. Two integer constants divide as integers in a place of a float too: `x: f64 = 1 / 0` and `C : f32 : 1 / 0` are `a division of constants by zero`. Before, a module constant `1.0 / 0.0` had no value and no error, and the lowering stopped with an internal error at its use; a constant of a body was `floating-point division by zero in #run` (`tests/float_division_by_zero.fm`). Refused: an error for a float constant divided by zero, as Go and Odin give; std:math makes its infinity with a constant that overflows, and `tests/poly_proc_lit_and_float_abs.fm` writes `-1.0 / 0.0` in a body, so the constants of floats are IEEE already.
- **An index out of bounds, or a bound of a slice out of `0..=len` or below the low bound,** calls the bounds handler, unless `#no_bounds_check` is on the procedure or the block. The bounds handler stops the program with the place of the source ([context.md](context.md), "What the context holds").
- **A primitive `target op= right`** computes the place once, evaluates the right side, then reads and updates the target. This order applies to local bindings and places in memory, including in `#run`.
  The operators `&&=` and `||=` read the target first and skip the right side and the write when the target decides the result.
  A compound assignment through `[]` and `[]=` calls the getter before the right side and calls the setter last.
- **The layout of a type** is the layout of Odin for the same declaration: size, alignment, field offsets, the place of a union tag. A test compares the size and the offsets of each type of modus under both compilers ([../infrastructure/translator.md](../infrastructure/translator.md), "The checks").
- **A float literal** is the nearest double, ties to even, for any count of digits and any exponent. The compiler computes it with integers, not with the floats of its host, so each build of the compiler reads the same bits. A literal past the greatest `f64` is an error.
- **A `0h` literal gives the bits of a float**, as in Odin: 16 hex digits for an `f64`, 8 for an `f32`, with `_` between them. The value is exact: the bits of an `f32` widen to the `f64` of an untyped constant with integers, so a subnormal stays exact and a NaN keeps its payload. Another count of digits is an error.
  A bare `0h` or `0H` is a float token with zero digits. Report E3016 before lowering, which requires a value for every float token.
- **The escapes of a string or a rune** are `\n \r \t \b \f \v \a \e \0 \\ \' \"`, then `\x` with 2 hex digits (one byte), `\u` with 4 and `\U` with 8 (a code point up to U+10FFFF, in UTF-8 in a string). Any other escape is an error at the literal, also a digit after `\0`: the language has no octal escape, and C reads `\012` as one. Refused: an unknown escape that gives its letter, as before 2026-12-09; `"\d"` or `'\101'` then meant something else in silence.
- **A rune literal holds one character or one escape**; any other content is an error at the literal.
- **The lexer checks each literal as it reads its bytes.** This includes unused constants, attributes and import paths.
  The parser reports the earliest syntax or literal error in a file or fragment. `#insert` and `code_add` follow the same rule.
  Checking each token again in the parser added 6% to the time to parse the compiler.
- **`_` goes between the digits of a number and after a base prefix**: `100_000`, `0x_FF`, `0b1111_0000`. `1_` and `1__0` are accepted: they never make a parse ambiguous.
- **A float operation** uses the instructions of SSE and AVX, round to nearest. The compiler never contracts `a * b + c` into one fused instruction unless the source calls `fused_mul_add`: the result of a float expression is the same at each optimisation level and in the interpreter of compile-time code.

## Errors

### Implicit success

In a procedure with at least two results and a final `@(error)` enum, a nonempty
return can give just the preceding values. Write zero to the last result before
running deferred code. For example, in `(int, Count_Error)`, `return count * 2`
means `return count * 2, .None` if the zero member is named `None`.
The member name does not select the behavior. The error type defines success.

Count results after expanding calls. A call returning the full result list
forwards its error, including failures. Evaluate every expression once.
A bare return still reads named results. A short explicit return overwrites a
previously assigned named error. Both forms use the existing result layout.

Do not infer missing data from an error alone. Do not extend the rule to
Booleans, ordinary enums or nullable values. Those types have no uniform success
value. Keep explicit success legal. Only remove an explicit zero member when
its type is known and the edit preserves the other expressions and comments.

### Error handling

- **An error enum is an ordinary enum marked with `@(error)`.** Declare a named member with value zero for success. For example, use `None = 0`.
- **Handle a returned error.** Check the result, propagate it with `or_return`, or discard it explicitly with `_`. Use `or_else` to supply a default.
- **Evaluate the fallback only on failure.** Evaluate the left operand of `or_else` once. On failure, evaluate the right operand once. A nested fallback stops at the first success. Keep the old assignment target available to the fallback until the result is ready.
- **Propagate a supported status.** `or_return` propagates a Boolean failure, an error enum, or a nullable union. An ordinary enum, integer or pointer cannot act as an `or_return` status.
- **Exit only the selected scopes.** Inside a switch in a loop, `or_break` exits the switch. `or_continue` exits the case and loop body before the loop post. Both run ordinary cleanup for the scopes they leave. A later `or_return` runs error cleanup only for scopes still active.
- **Select the call target before evaluating arguments.** Replacing a stored callback during argument evaluation affects the next read of that callback. The pending call uses the procedure it already selected (`tests/indirect_calls_and_expand.fm`).
- **Evaluate explicit arguments in source order.** Names select parameter slots without reordering the expressions. A jump skips all remaining arguments in source order, even those bound to earlier parameters (`tests/named_argument_places.fm`).
- **Capture each value argument when its expression runs.** A later argument can modify the source before the procedure starts. A fixed array retains the earlier elements. A slice retains its earlier address and length but exposes changes to the elements (`tests/array_arguments.fm`).
- **An `any` argument borrows storage.** A variable supplies its own address. A computed value uses temporary storage. A later argument can change the variable before the callee reads it. Copying an `any` copies the address and type identifier without extending the storage lifetime (`tests/any_variadic_rtti.fm`).
- **A conversion to `any` boxes a concrete value once.** Implicit conversion, `cast(any) value` and `any(value)` use the same storage rules. A constant box holds a relocation to a static copy of the value. The copy keeps its relocations. An untyped `nil` makes an empty box. A typed nil pointer still has a type and an address for its payload.
  When the value denotes a type, the payload holds its ID. The box's own ID describes `typeid`.
  This applies to type names, `typeid_of` and type queries such as `type_elem_type`, including in an initializer read early by `#run`.
  An integer representation of the ID does not change the payload type.
- **An `any` literal initializes `data` and `id` directly.** The record literal rules apply to `any{...}` and to a literal that takes its type from its destination. Omitted fields are zero. A static address in `data` keeps its relocation. The literal creates no payload copy.
- **A constant can infer `any` from a conversion.** A constant record or array can store an `any` value. A projection or copy of an existing box keeps its address and type identifier.
- **A variadic parameter borrows a slice.** Separate arguments supply element values in temporary storage for the call. Spreading a slice passes its existing storage and range. Assigning to an element affects the caller's slot only in the spread case. A copied element can still contain references to shared storage (`tests/variadic.fm`).
- **Evaluate omitted defaults after the explicit arguments.** Each omitted default runs once, in parameter declaration order. If an explicit argument exits the call, no default runs (`tests/named_arg_skip_default.fm`).
- **A jump in a positional argument abandons the call.** Earlier arguments keep their side effects. Later arguments, the called procedure and the assignment of its result do not run. Cleanup sees the effects that preceded the jump (`tests/defer_jump_order.fm`).
- **Jump targets belong to the code that runs them.** A procedure, a `#run` operand, an expansion, a static initializer
  and a deferred statement each start with no enclosing loop or switch. Restore the caller's labels and targets after checking the body.
  Saving the length of a shared label stack lets a nested declaration overwrite the caller's label.
  An ordinary `#insert` runs in its enclosing scope. A jump there can still leave an enclosing loop or switch.
  A `continue switch` requires a reachable enclosing `#threaded switch` in the same evaluation.
  A `fallthrough` requires the body of a switch statement case. It cannot enter a case that needs new pattern bindings.
- **Explain possible errors.** The checker follows the last result of a procedure when it is an error enum. The inferred set does not change the declared result type.
- **`expr or { ... }` and `expr or err { ... }` handle failure in a diverging block.** `or` is contextual in expression position right before `{` or `ident {`, so existing identifiers named `or` keep their meaning. A local branch can also inspect a nonzero ordinary enum, integer or pointer. It does not declare an error domain. The operand can be: `u.(T)`, `u.?`, checked arithmetic (`+?`, `-?`, `*?`), a multi-result expression whose last result is a failure type, or a single failure value used as a statement. On success, the expression produces the unwrapped value (or tuple for multi-value targets, or void for a single failure value). On failure, the optional `err` identifier binds the failure value as a read-only local in a fresh scope for the block, and `_` discards it. Every control-flow path through the block must exit with `return`, `break`, `continue`, `err or_return`, `trap()`, `unreachable()`, `panic(...)`, `panic_contextless(...)`, or a `#noreturn` call; a block that can fall through is a compile-time error. A `return` inside the block runs enclosing `defer` and `defer #on_error` statements normally (`tests/or_block.fm`, `tests/error_or_block.fm`).
- **A deferred call reads its target and arguments when the statement runs.** A later assignment can change which procedure runs and which values it receives. A skipped error cleanup evaluates neither the target nor its arguments (`tests/defer.fm`).
- **`defer #on_error <stmt>` runs cleanup only on an error return.** It runs in reverse order with other deferred statements. The last result signals failure: `false` for a Boolean, a nonzero error enum, or a non-null pointer or nullable union. Normal block exit and loop control skip this cleanup. `return` and `or_return` cannot appear inside deferred statements (`tests/defer_on_error.fm`, `tests/error_defer_on_error.fm`).
- **One return uses one failure decision across all scopes it exits.** A cleanup can change a named result that later cleanups read. This changes neither the captured result nor which error cleanups run. The same rule applies to failure propagated by `or_return` (`tests/named_return_defer.fm`).
- **No exception, no unwinding.** A program that cannot go on calls the assertion handler of its context, or traps. On Linux and Windows a program with no handler of its own writes the failure to the standard error, then traps ([context.md](context.md), "The handler of the system"; [diagnostics.md](diagnostics.md), "A failed check of a program").
- **The type `!`** is the result of a procedure that never returns.

## Memory and data orientation

- **No garbage collector, no reference count.** Memory is owned by the program.
- **Arenas are the default.** The base library gives `Arena` (a block of memory and a place), and `new`, `make` take the allocator of the context or an explicit one. The code of the system of modus passes an explicit arena, as it does today.
- **No hidden allocation.** No construct of the language allocates. A string literal is constant data. `[dynamic]T` and `map` are not types of the language: they are records of the base library (`Array($T)`, `Map($K, $V)`) whose procedures take an allocator. Reason: the reader sees each allocation as a call.
- **A slice with zero length can keep a backing address.** A view of live storage keeps its address after `#run`, including at the end of the storage. A nil slice has a null address. An empty view does not extend the lifetime of its backing storage.
- **Structure of arrays.** Each field of a record has one column. A distinct type keeps the columns of the record it names.
  An array `#soa[N]T` stores the columns inline. A tile `#aosoa[N]T` also aligns them for vector loads.
  An enum in place of `N` supplies the index range. Its span must satisfy the same size rules as an integer length.
  A slice `#soa[]T` holds one pointer per field and the length. Its row can contain another slice of the same type.
  A key in a slice literal selects the next position. The highest occupied position determines the length. Gaps contain zeros.
  Each direct field needs independent storage. A row cannot declare `#place` or `#raw_union`.
  A nested record can use either: all its bytes occupy one column.
  A conversion cannot change between contiguous and column storage. The two forms use different addresses for the same field.
  An index outside the range fails before any column is read or written.
- **Zero is a valid value.** Each declared variable is set to zero, unless it is declared with `---`.

## Source modules

- **A folder is a source module**: the package of Odin. The files of a source module parse in parallel and share one scope. A source module builds to a module, the binary of modus ([modules.md](modules.md)).
- **A collection** names a root folder: `base:`, `modus:`. The build program gives each root ([metaprogramming.md](metaprogramming.md), "The build program"). There is no search path of the host.
- **An import that names no folder with a `.fm` file is an error at its path**, which names it: `` the import `imports/nowhere` names no folder that holds a .fm file `` (`module_folder_error`). The loader finds the first `#import` that names the module; the root of the program, which the command names, has no import, so its error names its path with no place. One text covers a folder that does not exist, one that the loader cannot read, and one with no `.fm` file. Before 2026-12-11 the error named no place and no path: `cannot read module folder or folder has no .fm files` (`tests/error_import_missing.fm`).
- **`@(private)`, `@(private="file")`** as Odin. A declaration `@(private="file")` is in a scope of its file, which the file reads before its source module: it shadows a declaration of the source module with its name, and two files may each declare one. **`@(export)`** marks an export of a module.
- **A declaration that is no type takes the name of a builtin type in a call.** `cstring :: proc(...)`, in a source module or in a procedure, is called by `cstring(x)`, as a local variable is; a type declared with that name (`int :: i32` of `std:sys/c`) does not replace the builtin type in its source module. The check, the inference of types, the constants and `#run` follow this one rule (`checker.call_names_declaration`). Before 2026-12-10 such a call was a conversion to the builtin type, and the lowering stopped on one with two arguments.

## The prelude

- **A conversion to an instance of a parametric type** is a conversion as `int(x)` is: `Maybe(int)(5)`, `Option(int)(5)`, in a body, in a constant of the file or of a body, and in `#run` (`call_names_parametric_type`: a call whose callee is `Maybe`, `Atomic` or a polymorphic type of the module or of an import). Until 2026-12-10 the check and the interpreter took `Maybe(int)` for a call of a procedure, and the inference of the type of a constant did not know the form, so `M :: Maybe(int)(5)` had no type and no error (`tests/parametric_type_conversions.fm`).- **Some types of the language are formula code.** The compiler loads a source module `base:builtin` from text that it holds, after the modules of the source, and looks a name up there after the names of the language. `Maybe :: union($T: typeid) { T }` is its first declaration. The integers of little-endian bytes of Odin, `u16le` to `u64le` and `i16le` to `i64le`, are distinct types there: the target has these bytes. Reason: a type that formula can write needs no code in the compiler.

## What formula drops from Odin

- **The implicit context of Odin.** formula has its own ([context.md](context.md)). modus uses none of the Odin context in `src`.
- **`[dynamic]T` and `map`** as built-in language types (they live in `std:collections` with explicit allocator ownership). Built-in `any` (`{data: rawptr, id: typeid}`) and `..any` variadic parameters are supported with demand-driven `.rodata` RTTI emitted only when a runtime `type_info` lookup is reachable, keeping binary size and startup cost zero for programs that do not use reflection.
  - **`map[K]V` is an error that says so**, at `map`, in an expression and in a type: `` formula has no map type: `Map(Key, Value)` of `std:collections` holds a table `` (`MAP_TYPE_MESSAGE` of the parser). In a type, a name before `[` is never a type, so the test is sure; in an expression, `map[x]` can index a variable named `map`, so only a name right after the `]` (`map[int]int`) shows the map. Before 2026-12-11 the parser read a name and an index, and the error named no map (`tests/error_map.fm`, `tests/error_map_type.fm`).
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
