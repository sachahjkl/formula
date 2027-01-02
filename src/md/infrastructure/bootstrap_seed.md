# Trusting-Trust Bootstrap Seed (`bootstrap/`)

## Purpose

The primary Formula compiler in `src/` is self-hosted in pure Formula ([selfhost.md](selfhost.md)). `bootstrap/` is the sole cold-start bootstrap chain for both x86-64 Linux (ELF64) and x86-64 Windows (PE32+), replacing the deleted C11 bootstrap compiler ([bootstrap.md](bootstrap.md)). An auditor inspects plain-text hexadecimal, assembly, and minimal Formula sources and builds the full self-hosted compiler without any pre-existing C compiler, assembler, linker, or external library.

Both bootstrap runners read [seed_programs.txt](../../../bootstrap/tests/seed_programs.txt)
and [seed_refusals.txt](../../../bootstrap/tests/seed_refusals.txt). Count proto tests separately.
Each program runs on its host. The `windows` suffix marks the `seed_windows_*` programs.
Linux only builds those programs for Windows. Only `seed_foreign_library` forces Windows for a refusal.

Each refusal names its source relative to `bootstrap/tests` and gives a diagnostic prefix.
Include the subfolder for `seed_constants_refused`. Name the two malformed text files with their
`.txt` extension so an empty folder cannot hide the input. Copy them as Formula sources for the seed.
Require status 1 and the diagnostic. A different failure can hide a regression.

`formulatool check` checks both lists together. Every seed case must occur exactly once.
Check names, sources, targets and nonempty lists here so the cold start needs no installed compiler.
Accept LF and CRLF in both lists. A refusal ending in `.txt` must name a regular file.
A directory with that name fails even if it contains Formula sources. Both runners copy the file
before compilation. Only the root of `bootstrap/tests/` also holds the inventories and files for other tests.
Every entry in `seed_constants_refused/` must be a case directory with Formula sources.
A loose file there escapes both runners.
The runners only parse the entries they execute.

Generated seed tests share a temporary folder. Keep each binary stem and append the host executable suffix, regardless of the seed target.
The refusal check requires status 1, the expected diagnostic and no output binary. A prior successful test must use a different path.

## Untyped integer ordering

The seed folds `min`, `max`, `clamp` and `abs` on untyped integer
constants. Like ordinary comparisons, ordering without a concrete type
compares signed 128-bit words. Keep the selected operand's magnitude and mask
metadata for conversion. Use the mathematical sign for untyped `abs`.

A concrete argument or an implicit destination sets the ordering type.
Check every argument before ordering, including arguments that cannot win.
An explicit conversion consumes the result without supplying its type.
An implicit 128-bit destination can order untyped constants at that width.
The seed still rejects a scalar intrinsic with a concrete 128-bit argument.

An intrinsic can probe a conditional without a type and then evaluate it
again with a destination. Remember each successful branch type by expected
type on the conditional itself. Otherwise each fold checks both branches
again, multiplying the work at every level. Keep checking both branches
when preparing code generation. Generic procedure clones start with no saved types.

Generic structures and procedures use type IDs to identify each instance.
Reuse a fixed array ID for the same element ID, count and index enum ID.
Set the index enum before sharing the array. Otherwise an enum bound can change an existing integer-indexed array.
Keep the declared element ID so distinct types stay separate through nested dimensions.

Generic structures share their field syntax. A conditional in an array length
can therefore have the same expected type but a different result width for
each instance. Keep only the latest set of type bindings per expected type.
The last binding identifies the whole prefix because the arena keeps binding
arrays alive and inference only appends bindings.

An implicit floating operand rejects a direct integer complement, including
one under parentheses or a sign. An explicit conversion can consume the
completed integer result.

In a checked expression, an ordered call passes its current operand type
to the next argument. A nested ordered call must check its own arguments
against that type before the outer destination applies. A concrete operand
in the nested call still wins. A bare untyped module constant has no
checking context until a use supplies one.

Dispatch numeric calls before entering the general builtin checker. The
bridge reserves space for all its locals, including the unrelated builtins,
at each recursive call. A legal chain of 124 calls must fit in 2 MiB.

## Syntax used by the compiler

The first reader of formatted project sources is the seed. Proto reads
`bootstrap/bridge` and bridge reads `bootstrap/seed`. Keep identifiers in
these two inputs contiguous. Neither earlier reader needs alignment syntax.
Set `formula_align_identifier_suffixes = false` for `bootstrap/**/*.fm`.
This also keeps test inputs that the early readers consume contiguous.
Keep the other formatting rules active for these files.

The seed reads `src/bootstrap` and its dependencies. It must join identifier
parts across a backslash and one or more ASCII spaces, including repeated
breaks. Reject empty parts and split keywords. Keep the original token span
for diagnostics and a separate name for lookup. Never rewrite file bytes:
import paths, strings and comments can contain the same characters.
The resulting bootstrap uses the project lexer to read `src/driver`.
The shared word scan makes `std:text/ascii` a dependency of the seed build.
The seed reads every procedure in that module, including the case conversions.
Check allocation errors there with explicit results. The seed cannot parse a named `or` block.
The seed reads anonymous `or { ... }` blocks because compiler sources use them for cleanup and error handling.
Keep `or` contextual: only an identifier spelled `or` followed by `{` starts this suffix.
The refusal block has its own scope. The seed verifies that every path returns or transfers control out of the block.
In a switch with a default, check the destination of each case. A jump to the next case follows its body.
An exit from a loop or switch inside the block does not prove that the block exits.
Use the checked truth of a constant condition, including a short circuit that skips a transfer.
Both boolean cases close the search. Only a jump can then reach a default.
Recognize termination from the checked callee. A local declaration can shadow a builtin of the same name.
The seed accepts `panic()`, `panic(message)` with a string, and `intrinsics.trap()`.
Evaluate the message before stopping. Its expression can transfer control out of the procedure.
If evaluation completes, both builtins emit a silent trap without a context handler.
An array literal key must be a constant index. Dropping a nonconstant key can hide a transfer and store the element at the wrong index.
On success, keep the payload and pending operands. Only the refusal path discards pending operands before executing the block.
Use ordinary statement checking and emission so control transfers run the existing cleanup and return logic.

The seed reads direct fields. Keep member annotations under `notes` and allocation limits under `frame`.
An explicit path shows which record owns the state and avoids duplicating field promotion in the seed.
Use a named path for imports of the parent module. The seed derives an implicit import name from the final path component.
Use the length of the register array to size the assembly plan. A second count can diverge from the supported register set.

Keep invalid spellings in test data. The formatter must read every tracked
`.fm` file. Check the lexical diagnostic because a missing input also fails.
Keep negative tests that parse as `.fm` files. Use `.txt` for invalid syntax and copy it to a private `.fm` file before testing.
For each anonymous `or` and constant `len` regression, check exit status 1 and the diagnostic on both targets.
An older parser can reject an `or` block before checking its exit. That diagnostic does not verify the exit rule.

When a parameter defaults to a typed record literal, use its declared record
type. An integer placeholder loses the fields and changes the call layout.

In `for &token in tokens`, the local aliases an element. Store its address
in the loop slot but keep its element type. The lexer updates the alignment
flag through that alias and passes the token by value to `token_text`.
Passing the slot itself as a token corrupts the source span.

The compiler and its tools enforce the same analysis policy as new code.
Keep the seed able to read the resulting source. Lower field shorthand to the
existing named initializer representation. Infer array literals from a known
element type or homogeneous elements. Reuse slice lowering when a fixed array
place binds to a slice parameter. Check each change by building the migrated
compiler through the cold chain and verifying the self-hosted fixed point.
Bind each type parameter by name. Include all bindings in the instance cache key:
the style analysis uses a map from names to token indices. A cache keyed only by
the first type can reuse a map with a different value type. For loop exits inside
expressions, discard temporary values before transferring control to the loop.
Do not maintain an expanded copy of the compiler or exempt whole source trees.

The seed must publish explicit results to their named locals before cleanup. For example,
`program_create` releases its tables on failure. If its guard sees the initial `false` on success,
the next compiler starts with unmapped tables. Capture all results before publishing any of them.
A deferred write changes the local that a later cleanup reads. It cannot change the captured result.
Use the checker's first result local because captures can follow the parameters.

## Architecture of the Seed Chain

The seed can load modules while checking bodies. It can also clone nodes while checking a generic call.
The compiler grew past the seed's 1,500,000 nodes. Its next limits were the token array and the 768 MiB arena.
Use arena blocks allocated on demand. A block never moves. The process owns the blocks for its one compilation.
This keeps a small build small on Windows and avoids reserving terabytes of virtual addresses for a small input.
The bridge provides allocation and process exit on both hosts. The seed cannot import the library it is building.

Grow tables by doubling. Validate the final count and byte size before publishing any entry.
Keep the files, modules and symbols at stable addresses. Their directories can move.
These records remain live across nested loads, symbol resolution and procedure checks.
For the other tables, keep an ID or a value across a call that can grow the table.
Compute a child before taking the address of the parent field that will contain its ID.
Reserve a complete field range before resolving any field. Nested declarations must use different ranges.
Rebuild the module symbol index from its occupied slots. Synthetic symbols must stay private.
The tag bits of a symbol ID separate module symbols, builtins and locals.

Load a module only when a lookup reaches it. Publish declarations only after reading and parsing all of its files.
During registration, a top-level condition can read an unconditional declaration from the same module.
In each selected branch, register all direct declarations before evaluating nested conditions in source order.
Keep each selected branch. A later file-private declaration can change the target of an alias in that file.
During selection, follow plain aliases at lookup time in each declaring file. Do not publish the intermediate bindings.
This keeps later conditions and final resolution independent of earlier lookups, including lookups inside expressions and type layouts.
The driver keeps values already computed for expressions and annotated constants. Do not replay those expressions or earlier branches.
If a condition needs a name that no active declaration supplies yet, refuse it. The seed has no deferred condition pass.
Reject a reached `#defined` query. The seed cannot answer it by assuming every name is absent.
Only selected declarations claim names. Reject two different declarations of one name in the same scope, even across files or registration passes.
Revisiting a declaration or rebuilding the index does not claim another name. A discard (`_`) claims none.
An explicit `@(private = "file")` gives the declaration a separate file scope. Search that scope before the module for unqualified names.
Resolve group members in the group's file. Qualified imports and the program entry point see only module names.
A failed read or parse ends that lookup and every later lookup in the module. Never register the readable prefix.
Keep the file size separate from the allocation size. The last byte of a source can have offset `max(u32) - 1`.
Use an explicit end-of-file check on Windows, where the bridge has no file-size query.

Never discard an import, a directory entry, a path component, a binding, an argument or part of a source file.
A dropped entry can make a correct program use another declaration. A short read can make a truncated program look complete.
Keep the byte limits of source offsets, code offsets, relocations and target image fields. Check them before narrowing.
The length of a temporary list follows its input. It cannot change which arguments or assignments take effect.

An ordinary call has two orders. Evaluate explicit arguments once in source order, then missing defaults in parameter order.
The calling convention assigns locations in parameter order. Keep the correspondence through checking and emission.
Infer a generic parameter from the argument bound to it. Named arguments can supply those values in a different order.
Bind explicit type parameters by name before inferring types from values, including during candidate selection.
Otherwise a literal before its named type argument can bind the default integer type and reject the requested type.
Keep value expressions in source order. The instance key pairs each type with its parameter name regardless of argument order.
Do not silently remove an unknown, duplicate or extra argument. A missing required argument cannot leave an uninitialized slot.
`std:path.join` takes `..string` before its named options. The bootstrap reaches it when resolving source paths.
Treat `..T` as `[]T` in the body. Collect the positional tail into one slice literal at the call site.
A named slice supplies that same parameter directly. Reuse slice checking, storage and emission for both forms.
Refuse native variadic calls in the seed. They need a different calling convention.

Preserve each right-hand value before the first store, from left to right. An aggregate needs its own copy.
Then evaluate and write each target from left to right, as the [reference](../../../docs/README.md) requires.
In `index, values[index] = 2, 8`, the second target sees index 2. A discarded result still needs the call's actual return convention.

Validate a record literal's fields before emission. A missing field has no offset and cannot use the first field by default.
Resolve an enum shorthand key against the index type of the array. Store the checked index for both emitters.
The same index type applies through a pointer to the array.

The entry procedure runs the global initializers before its own body. Its frame owns their temporary values.
A global slice can keep a reference to its initializer's array for the whole call to the entry procedure.
Check the full extent of a frame, including its padding and any saved pointers, before encoding a signed stack displacement.
For a Win64 aggregate passed indirectly, the caller owns a separate copy. A stack argument slot holds only its pointer.
Count the hidden return buffer before assigning argument slots. Both ends of the call must agree on every position.
Classify each incoming and outgoing argument with one rule. Keep the register kind, register index and stack offset separate.
The prologue adds its saved frame pointer and return address to the caller's stack offsets.
Use one layout for record and tuple fields. Check each aligned position and the final padding before reducing the size to 32 bits.
The seed copies tuple results in order. Each target must match its result type, even when both types have the same size.
Check an explicit declaration type against every result, including discarded results. Keep aliases and matching aggregate copies.
Use one type comparison for assignments, projections, arguments and returns. Compare array lengths, index types, vector widths and element types.
Apply it to each field and element before copying a literal. The outer type alone cannot prove that a nested copy fits.
Check both branches of a conditional, including in a constant initializer. Evaluate only the chosen branch.
Use the type of the constant condition after folding. The constant evaluator also supports type predicates that have no run-time instruction.
The parser represents both `nil` and `---` with one node kind. Only `---` can initialize arbitrary storage.
Use the address of terminated literal bytes for `cstring`, including the empty literal. A `string` value also stores a length.
Keep an untyped string constant untyped at its declaration. Choose its representation at the use, including through an alias or import.
Indexing and slicing require a `string`. Reading an untyped constant as a scalar there loses the data pointer.
For `string(cstring_value)`, keep the address and count bytes up to the first zero. For `cstring(string_value)`, keep the address.
Preserve the distinction between a nil pointer and the address of a terminated empty literal, even during constant folding.
An ordinary empty `string` stores two zero words. Converting this value to `cstring` reads its zero address.
In a `cstring` context, an untyped empty literal still denotes a terminator. A view can have zero length and retain that address.
Keep the complete literal behind a view, including bytes after the first zero. Share storage by complete byte content.
Assign image offsets on first emission in source traversal order. Host addresses must have no effect on the image.
Compare two `cstring` values by their bytes up to the first zero. A nil pointer equals only another nil pointer.
Two untyped string literals compare as strings. Embedded zeros do not end either string.
Keep each test failure code between 1 and 255. Linux discards the upper bits of an exit status.
Check comparison operands before folding constants or selecting an instruction. Equal widths do not make typed numbers or enums interchangeable.
Keep named types nominal through aliases. For comparisons only, match anonymous records by field names, types, order and layout.
Allow pointers to the same element and their conversion to rawptr. A cstring compares text and cannot take an arbitrary address.
A named nil has no storage. Read the other operand, even when nil is on the right or inside parentheses.
Test the length of a slice or string and the code pointer of a closure. Keep record and array comparisons with nil outside the seed subset.
Reject boolean, integer and rune literals compared with nil. Reject an untyped integer or rune even through a name.
A named boolean supplies bool in a procedure body. Constant evaluation rejects an untyped boolean compared with nil.
An untyped float supplies binary64. Compare it with positive zero, including when both operands are constant.
Size, alignment and field offsets are untyped integers until a peer supplies the integer type.
For records, tuples and arrays, compare the fields and elements. A byte comparison observes padding and the addresses of strings.
Check the reachable field types once. Stop at pointers and reject fields that lack an equality operation, including slices.
An array comparison emits one loop, even when the element is another array. Keep the pending fields and loops off the compiler stack.

Keep the proof for `type_is_simple_compare` with the type layout. Repeated fields reuse the same proof.
For a record, each field must start at the end of the preceding field, and the final alignment must add no padding.
Exclude raw unions even when the sum of the field sizes matches the record size.
Arrays and distinct types inherit the proof from their element or base type.
Reject `#place`, `#soa` and `#aosoa` explicitly. The seed does not compute view offsets or column layouts.

Use the same conversion rules in constant evaluation and procedure bodies. A failed constant conversion cannot become a run-time local.
Truncate a floating value toward zero before applying the integer or enum width. Reject constants outside the supported integer range.
A numeric `cstring` can supply address bits. Only literal bytes can supply text during folding.
Keep the complete terminated bytes behind each constant string view. Its visible length can end before the last byte.
Give a nil aggregate its full storage, including in constant data. Reject scalar array fills and unsupported union construction before emission.
Reject conversions or comparisons whose target layout or value semantics the seed cannot implement.

Check the range of an untyped constant at the copy, before narrowing. A typed operand also constrains an untyped sibling.
Check the complete value. An intermediate integer can exceed the final width. An explicit conversion can truncate.
Keep integer arithmetic until the final conversion to `f32` or `f64`. Rounding each operand separately changes `16777217 + 1` in `f32`.
Division in a floating-point context is floating-point division. Keep the sign of a wide unsigned integer during conversion.
Classify each integer expression while checking its children. Each check replaces its previous classification, including during a contextual retry.
An operator reads only its two checked operands. Rescanning each left prefix makes even a flat addition chain quadratic.
Reject an unrepresentable result. Only explicit conversions can turn an integer into a pointer or a bit set.

### Instruction bit fields in the seed

The bootstrap compiles the same A64 instruction formats as the self-hosted compiler.
Keep the named `bit_field` declarations in `std:arch/arm64`, including procedure-local formats.
The seed needs only unsigned byte and 32-bit backing integers. Both fit in one scalar register.
The backing type determines the size and alignment. The fields never have byte addresses.

Assign bits from low to high in declaration order. Each name in a group consumes the full declared width.
Check the member type and width before advancing the bit offset. Reject a layout that exceeds its backing integer.
Start a named literal at zero, then mask each supplied member before inserting it.
This keeps omitted bits clear and confines a negative displacement to its field.
Read a member from the scalar value, including the result of an equal-size `transmute`.
Extend signed members from the declared bit width. Reject field writes and address-taking in the seed.
The full compiler keeps its wider set of forms.

### Integers that span two words

The bootstrap uses `i128` for timestamps, array lengths and dimension checks. The interpreter divides a pair of words as `u128`.
Both types need separate identities, a size of 16 bytes and 16-byte alignment. A 64-bit alias loses carries even when the final result fits.
Keep each named constant in the same representation as its evaluated expression. Local names and imported names must preserve the high word.
Represent a typed integer by its low word and its high word in two's complement. Widen from the signedness of the source.
Use both words for comparison, shifts, arithmetic and storage. A count outside the width shifts out all original bits.
When either comparison operand is nil, give it two zero words. Use the other operand's signedness for the high word.
Division works on magnitudes. Restore the sign of the quotient from both operands and the sign of the remainder from the dividend.
At run time, trap on zero and on the signed minimum divided by minus one, including for a remainder.
Constant folding keeps the low 128 bits of the quotient and a zero remainder for this overflow.

An untyped literal keeps all 128 bits of its magnitude. Its mathematical sign can differ from bit 127.
Decode each integer token once. Keep both words on the node so a contextual retry sees the same literal.
Report a bad digit, a missing digit or overflow at the token before any narrowing.
Track that difference through unary minus. Binary operators use signed 128-bit arithmetic.
Keep bitwise results as masks so either signed or unsigned 128-bit storage can take all the bits.
Check the full expression before an implicit conversion. An intermediate carry can disappear before that check.
Emit the folded value of an integer subtree. Evaluating it in the destination width can change a quotient or comparison.
For value calls to `min`, `max`, `clamp` and `abs`, resolve the operand type before folding.
Apply [the integer ordering rules](#untyped-integer-ordering) to both words. Preserve the selected constant's sign and mask.
An explicit conversion takes the folded result. An implicit destination checks each argument.
Keep the one-argument type limits and the refusal of typed 128-bit operands to scalar value calls.
For a scalar `min` or `max`, evaluate every operand in source order. A typed operand sets the width and range for any untyped sibling.
For a shift of two untyped constants, validate the count's mathematical sign and use both words.
Only a typed left operand requires an untyped count to fit in `uint`.
An explicit conversion to a float takes a completed integer argument. A floating destination can select floating division inside its initializer.
Parentheses, unary operators and nested conditionals do not pass the explicit conversion's float type into its argument.
Preserve the integer result in a procedure body, a constant declaration and a compile-time condition.

The seed passes a two-word integer like other 16-byte values and returns it through the caller's result slot.
During expression evaluation the low word lives in `rax` and the high word in `rdx`. Save both before evaluating the next operand.
Use the resolved type for each width check. A long alias chain must not hide a 128-bit backing type from the bit set check.
Keep the seed's bit sets and enum discriminants within one word. Reject a wider backing type before emitting code.
Check the width where an operation consumes a single word. This includes range bounds, switch subjects, indices,
slice bounds, scalar intrinsics and the value behind an atomic pointer. Array iteration only counts elements,
so its element type can still span two words. Type limits and ordinary memory transfers preserve both words.
The bit intrinsics and overflow intrinsics consume one integer word. Resolve the operand type before checking its width.
Check the full untyped constant against that type before emission. Use both words even when the expected type already labels the expression.
For overflow intrinsics, a typed operand supplies the type of either untyped operand. Use `int` when both operands are untyped.
`card` counts the bits of a bit set. An integer is not a bit set, even if it fits in one word.
`raw_data` needs an array, slice or string value, or a pointer to one. An integer does not hold a data pointer.
Reject unsupported arithmetic and foreign signatures during type checking. A transmute must preserve the byte count.

Check root globals and defaults of concrete root procedures even if no call reads them. Imported modules can contain unused declarations outside the seed subset.
Queue root aggregate constants even without a read. Both element checking and constant data emission can reject an initializer.
Only root declarations require independent checks. Imported module assertions can depend on unused generated data, such as the terminal width table.
Do not force those assertions or their dependencies. A reached procedure still needs its own assertions, including in an imported module.
Preserve the existing selection of imported procedure branches. The seed uses the scalar map path.
It cannot specialize grouped probing or bind the compiler's compile-time value parameters.
Collect assertions only in selected declarations. Drain them after registration so they can name later declarations without nesting module checks.
Check statement assertions in each reached body with its local constants and type bindings.
Require a constant boolean for assertions, declaration conditions and root procedure conditions.
Reject active root execution directives without running user code.
Each parameter owns its checked default. An omitted argument uses that expression at the call site. A second omission while checking the same default is a cycle.
Compare each tuple field and each callable parameter, including the calling convention, result and variadic flags.
For a callable conversion, `..T` and `[]T` pass the same slice. Their signatures still differ when selecting an exact match.
The C variadic convention never converts to a slice. Purity can relax only at the outermost conversion.
Only aliases share a named type. A distinct type requires an explicit conversion.
During a comparison, link equivalent types and queue each link for inspection. This bounds the work on repeated signatures and avoids native recursion.
Remove every link before the next comparison, including after a mismatch.
Include the element and backing types in the identity of a `bit_set`.
An omitted backing type selects the smallest unsigned integer that covers the domain. The seed supports at most 64 bits.
Keep the signed lower bound, the bit count and the valid mask together. An enum domain includes zero and can have holes.
Build the domain from the raw discriminants. Check that each one fits in signed `int` with the enum's signedness.
Compute distances only after ordering the bounds. A cast of either endpoint to `u32` can change the domain or its width.
Both constant evaluation and native code subtract the same lower bound. A shift outside the storage width contributes no bit.
Reject a constant literal member outside the declared domain. Complement masks out unused bits. Order means inclusion; addition means union.
A set context gives direct or named nil the empty value. A comparison takes that context from either operand.
For union and other set operations, the left set supplies the type of the right operand. An integer never supplies a set mask.
Membership checks the element type separately. Check both words before using a constant as a member or bound.
The seed rejects 128-bit elements and bounds outside the signed range of int.
An enum keeps each raw discriminant in one word, even if the backing type is narrower.
Module constants and the next implicit discriminant use the raw word. Increment it modulo 2^64.
Run-time values, including direct member references, use the width and signedness of the backing type.
Local enum constants also use the backing type's representation.
Reject a nonconstant initializer, a noninteger initializer or a value that needs more than one word before publishing the enum.
Include `#pure` in a procedure signature. A pure procedure can satisfy an impure parameter. Nested signatures must match exactly.
Reject a mutable global, context access or an impure call in a pure body. For a group, check the selected member.

Match a call against the supplied parameters. A shared first parameter cannot distinguish `memory.arena_clone` of a string from the byte slice overload.
Use the same argument positions for selection and binding, including names and omitted parameters.
Test a literal against the candidate parameter after the other arguments supply its type bindings.
A shorthand literal alone cannot bind a type parameter. A rejected candidate cannot annotate the caller's literal.
Bind `..$T` to the element type of a supplied slice or to the types of its positional elements.
Keep the identity of a bound type when passing it as `typeid`.
An exact concrete signature wins before conversions. Then try generic members in declaration order. Array borrows come last.
The first compatible generic member wins even when a later one needs fewer conversions.
When the seed cannot distinguish two concrete members, reject the call. A guess can select a different return layout.
The length of a fixed array or a pointer to a fixed array takes the integer or enum context of its use. A slice length has type `int`.
For a return, check the number of results before copying. A single tuple can supply the entire result list.
Only a final `@(error)` enumeration can be omitted from an explicit list. A bare return requires named results or no results.
Reject scalar fills of arrays and vectors in declarations and assignments. A single store cannot repeat the value across elements.
For a SIMD type, check the lane count and the total width before using the width as alignment.
The two seed targets use the baseline 16-byte vector register for `#simd[auto]`. The number of lanes depends on the element size.
Resolve a dimension in the scope that declares it. An unresolved count is not four lanes.
The seed can compute the layout of a vector. It cannot implement a vector intrinsic by returning zero.
Reject a reached intrinsic that the seed cannot emit. A disabled compile-time branch never reaches that call.
An alignment reported for a vector also applies to a record field and to storage that exposes the vector's address.
The caller guarantees only 16-byte stack alignment. A larger requirement needs realigned storage or an explicit refusal.
An explicit `#align` affects the type's size and the stride of an array of that type, including a packed record.
Resolve it when computing the layout. Ignoring the directive changes the offsets of fields in the enclosing record.
Keep an untyped dimension exact until the conversion that sets its width. Reject a computation outside the seed's range.
A wrapped value can turn an invalid alignment into a valid power of two.
The shifted value supplies the result type. A count such as the `u8` register number in `1 << encoder.R11`
must not narrow the register mask or change a signed right shift into a logical shift.
Compare the full count with the operand width. The processor masks the count, but Formula shifts out all original bits.
Likewise, a comparison produces a boolean but evaluates its operands in their common type.
If both operands are untyped numbers, use the default numeric type. A byte would lose the sign and high bits.
The seed places static sections on 4 KiB boundaries. Reject stronger storage requirements even when the type itself fits.
For a tagged union, place the tag after the largest payload and pad the result once.
Resolve the variants before requesting their sizes. A pointer can refer to the union within one of its variants.

The seed checks one queued body at a time. Scope bindings live only until that body finishes.
Share one binding table across the queue. Each fresh body starts with a count of zero and writes
each binding before reading it.

The procedure queue, alias stack and generic instance table grow independently.
The old limit of 256 instances silently disabled reuse. Repeated calls then cloned the same bodies until the seed ran out of memory.
Parsing and cloning share one checked node allocator.

The seed also processes generated input. A long expression can reach the checker, constant folding, temporary placement
and code emission through the same tree. No stage can depend on one native stack frame per operator.
Keep the pending work in the seed arena. Preserve the order of effects and the grouping of the original operations.
If the seed cannot process a nested form, stop with a diagnostic before entering the unsafe traversal.
The seed uses the stack of the bootstrap host. Increasing its size hides the missing bound.
Both bootstrap targets reserve 8 MiB for the stack on the supported hosts. Keep a recursive walk below a quarter of that size.
The bridge emits frames of up to 9 KiB per nested statement. A budget of 128 nested forms leaves room for helpers.
Charge a nested form once, even when two parser procedures process it. A flat chain of aliases has no syntax nesting.
Count `defer { ... }` as one form. Its block contains the statements of that cleanup.
Resolve such chains with pending work in the arena. Stop a cycle at the reference that closes it.

The seed reads a folded boolean in two places. Conditions use its signed value. Emission uses the unsigned bits.
Construct both views together for literals, comparisons and logical operators. A global or local constant must keep the same truth as its expression.

### Forward branches in the seed

The number of branches depends on the source. A switch with 256 explicit cases once lost its default case.
The 1,025th match could also disappear. Both builds succeeded and returned the wrong value.

Keep a list for each destination. Until the destination is known, each pending `rel32` field holds the offset of the previous field.
Zero ends the list. An instruction opcode always precedes the field, so its offset cannot be zero.
Read the next offset before writing the final displacement. No pending link can reach the executable.

Walk the case list once for comparisons and once for bodies. Keep the pending head of each case only during emission.
Restore the enclosing switch or loop when leaving a nested statement. The nearest loop owns `continue`.
The nearest loop or switch owns `break`. The current procedure owns all returns, including `or_return`.
The size of the code buffer bounds the number of pending branches. No separate table can truncate a list.

After a call, bind an exit to that operand before applying unary or binary operators.
For example, `!opt_inline_calls(...) or_return` tests the returned flag only after checking the status.
If the left side of `&&` is false, neither the right call nor its exit runs.
Other exits keep their low precedence. `or_else` associates to the right, so a second fallback can handle the first fallback's failure.
For `or_else`, require a value and a status. Check the fallback against the value type.
For `or_return`, require a boolean status or an `@(error)` enum compatible with the final result.
Neither a boolean literal nor an ordinary enum supplies a status for `or_return`.
Reject type assertions outside the seed subset. A zeroed result would make even a matching variant report failure.

Preserve labels from parsing through emission. In `library/os/process_linux.fm`, `continue inherited` leaves the loop over
excluded environment names. Jumping only around that inner loop puts an excluded entry back into the environment.
`src/checker/body_checking.fm` uses the same rule to keep parameters ahead of captured statics.
Resolve a labelled jump to the nearest matching declaration. Reject a missing label and a `continue` aimed at a switch.
`continue switch` needs a threaded switch. Never emit a no-op for a jump with no matching target.

An ordinary `fallthrough` is a jump at its source position, including inside an `if` or a nested loop.
Run the cleanups from that position down to the case boundary. Enter the next body without repeating a comparison.
The last case transfers control to the switch exit. A switch has only one default.
Reject a type switch if the seed cannot emit its body. Omitting the body can change any result of the next compiler.

### Deferred statements in the seed

The seed emits the same deferred statement at several exits. Each exit sees the list for its own lexical path.
While emitting a cleanup, hide that entry and every later entry. A nested cleanup must leave the saved list intact.
Restoring only its length lets the nested cleanup overwrite a statement needed by the next return.
Keep context restoration in the same reverse order. Stop on storage refusal before omitting any cleanup.
While checking a deferred statement, hide the enclosing control targets. Its own loops and switches can still take jumps.
An explicit return cannot leave a cleanup.
The number of declarations, rather than a separate limit of 128, bounds the active list.

```text
Plain text    hex0         hex2         m0           proto         bridge       seed         bootstrap      Self-hosted
hex0.hex  ──► hex0     ──► hex2     ──► m0       ──► proto     ──► bridge   ──► seed     ──► bootstrap  ──► build/formula-debug
(POSIX sh /   (397 B Lin / (1176 B Lin/ (4096 B Lin/ (16384 B Lin/ (262 KiB /   (variable /  (src/bootstrap) build/formula
 certutil)     1536 B Win)  2560 B Win)  2560 B Win)  9216 B Win)   in proto)    in bridge)
```

### Stage 0: `hex0`

- **Sources**: `linux/hex0.hex0` + `linux/hex0.hex`, `windows/hex0.hex0` + `windows/hex0.hex`.
- **CLI**: `hex0 <input> <output>` on both platforms.
- **Semantics**: strips `#` and `;` line comments, ignores non-hex whitespace, pairs hex nibbles high-then-low, and writes raw bytes. On Linux, `open` creates `<output>` with mode `0755` (`0x1ED`). On Windows, `GetCommandLineA` parses quoted and unquoted arguments, and `CreateFileA` opens and creates files in binary mode to avoid shell pipe encoding issues.
- **Two text forms**: `hex0.hex0` holds byte-by-byte comments for human audit. `hex0.hex` holds pure hex pairs because Windows `certutil -decodehex` rejects `#` comments. Self-reproduction verifies `hex0(hex0.hex0) == decode(hex0.hex)`.
- **POSIX decoding**: `linux/bootstrap.sh` runs `LC_ALL=C awk` emitting octal escapes into POSIX `printf` instead of `awk printf "%c"` (which emits UTF-8 multi-byte sequences for bytes >= `0x80` under UTF-8 locales) and instead of non-POSIX `xxd`.

### Stage 1: `hex2`

- **Sources**: `linux/hex2.hex0` (1,176-byte ELF64), `windows/hex2.hex0` (2,560-byte PE32+).
- **Directives**:
  - `#` / `;`: line comments.
  - `XX`: hex byte pairs (strict superset of `hex0`).
  - `"..."`: raw ASCII string bytes.
  - `:label`: record `label = vaddr` in Pass 1.
  - `%label`: 32-bit LE PC-relative offset `i32(target - (vaddr + 4))`.
  - `!label`: 8-bit signed PC-relative offset `i8(target - (vaddr + 1))`.
  - `&label`: 32-bit LE `u32(target)` (PE32+ RVA or low-4 GiB address).
  - `@label`: 64-bit LE `u64(target)` (ELF64 VA or PE32+ 64-bit ILT/IAT entry).
  - `=HEX`: set current `vaddr` without advancing output file offset `pos`.
  - `^HEX`: zero-pad `pos` and `vaddr` up to a power-of-2 alignment boundary.
- **Why `=HEX` and `^HEX` exist**: PE32+ separates file offsets (`0x200`, `0x400`, `0x800`) from virtual RVAs (`0x1000`, `0x2000`, `0x3000`). Tracking `pos` and `vaddr` separately allows one identical linker core to emit both ELF64 and multi-section W^X PE32+ binaries cleanly, including cross-section RIP-relative IAT calls (`FF 15 %iat_ExitProcess`).
- **Fixed point**: because `hex2` is a strict superset of `hex0`, `hex2(hex2.hex0) == hex2` byte for byte on both platforms. Undefined symbols exit with status `2`.
- **Shared core**: `linux/hex2` and `windows/hex2` execute the exact same two-pass x86-64 core with a 32,768-slot open-addressed symbol table in a 16 MiB RW arena (`mmap` on Linux, `VirtualAlloc` on Windows).

### Stage 2: `m0`

- **Sources**: `linux/m0.hex2` (4,096-byte ELF64), `windows/m0.hex2` (2,560-byte PE32+).
- **CLI**: `m0 <defs> <input> <output>`.
- **Role**: single-pass symbolic macro expander written directly in `hex2` using labels and relocations. Records `DEFINE NAME BODY` lines into a 32,768-slot hash table and expands matching tokens into `hex2` output while passing strings, hex bytes, and `hex2` directives through untouched.
- **Shared instruction set**: `common/x86_64.def` defines human-readable x86-64 macros used by `proto.m0`.

### Stage 3: `proto`

- **Sources**: `linux/proto.m0` (16,384-byte ELF64), `windows/proto.m0` (9,216-byte PE32+).
- **CLI**: `proto [--pe] <input.fm> <output.hex2>`.
- **Design decision — emit `hex2` text instead of raw ELF/PE bytes**: `proto` writes symbolic `hex2` text (`:fn_name`, `%fn_name`, `:L<n>`, `%L<n>`, `:S<n>`) and delegates linking, forward-call resolution, branch patching, and padding to Stage 1 `hex2`. Passing `--pe` emits a W^X Windows PE32+ preamble and Win64 `kernel32.dll` IAT call wrapper (`wincall`), so Linux and Windows build `bridge` from the same Formula-0 compiler core.
- **Language surface (Formula-0)**:
  - `#module <name>`, `//` and `/* ... */` comments.
  - Top-level integer constants (`NAME :: 123`, hex `0x...`, char literals `'A'`, negative constants).
  - Top-level procedures (`name :: proc(a: T, b: T) -> T { ... }`, up to 6 SysV AMD64 parameters, recursive and forward calls).
  - Local declarations (`x := expr`, `x: T = expr`), assignments (`x = expr`), up to 256 locals per procedure.
  - Control flow: `if` / `else if` / `else`, `for cond { ... }`, `for { ... }`, `break`, `continue`, `return [expr]`.
  - Full expression precedence: unary `- ! ~`, multiplicative `* / %`, additive `+ -`, shifts `<< >>`, relational `< <= > >=`, equality `== !=`, bitwise `& ^ |`, short-circuit logical `&& ||`, string literals with escapes (`\n`, `\r`, `\t`, `\0`, `\\`, `\"`), `true`/`false`/`nil`.
  - Low-level systems intrinsics: `load8`/`store8`, `load32`/`store32`, `load64`/`store64`, `syscall(num, a1..a6)` on Linux, and `wincall(slot, a1..a7)` on Windows.
- **Closed-loop proof**: `tests/hex0_proto.fm` implements a complete `hex0` binary in Formula-0. Compiling it with `proto` + `hex2` and running it on `linux/hex0.hex0` reproduces Stage 0 `hex0` byte for byte (397 bytes).

### Stage 4: `bridge`

- **Sources**: `bridge/os_linux.fm` (or `bridge/os_windows.fm`) concatenated with `bridge/core.fm` in Formula-0.
- **CLI**: `bridge [--target linux|windows] -o <output.hex2> <file1.fm> [file2.fm ...]`.
- **Role**: Formula-1 compiler written in Formula-0 and compiled by `proto` + `hex2`. Adds multi-file lexing, structs, enums, slices, fixed arrays, strings, typed pointers, compound assignments, and direct ELF64 / PE32+ `hex2` output so `seed` can be written in structured Formula-1.
- **Output layout and capacity**: the bridge sizes the seed image from the bytes it emits instead of assuming a fixed 1 MiB image.
  It reads its own `hex2` text once after code and strings, and once after the PE import tables, to measure the emitted file positions.
  The ELF `PT_LOAD` covers the actual image rounded up to 4 KiB.
  For PE32+, `.text` has its actual virtual size and a raw size rounded up to 0x200, and `.rdata` starts at the next 0x1000 RVA and at raw offset 0x200 plus the rounded `.text` raw size.
  The PE size fields and both section headers are patched from those measured values.
  The import and IAT directory entries address their labels, so their RVAs follow `.rdata`.
  The input buffer of `hex2` holds `0x3FFFFF` bytes. Its output buffer holds `0x400000` bytes before the symbol table.
  Reject an output that exceeds either buffer or the 32,768 slots for labels. A full table cannot insert another symbol.
  A refusal exits with status 1 and does not write a truncated image.
  `.text` holds code and the string pool; `.rdata` holds the import tables on PE32+.
  *Refused:* a second compilation pass to measure sizes, raising the fixed 1 MiB constant, and silent truncation by `hex2`.

### Stage 5: `seed`

Resolve named types and inferred type bindings in compile-time equality comparisons.
Compare their type identities. The radix sort uses these comparisons to select an
insertion sort for small buckets. If the seed drops those branches, the bootstrap
compiler passes unsorted rebases to the PE writer, which rejects the image.

An array index must be an integer or an enum. Evaluate the base once, before the index.
Save the base in the frame because the index can call another procedure or leave the expression.
The seed uses raw integer offsets for array indices. It accepts an enum as an array bound only when its least value is zero.
The greatest value plus one gives the length, including gaps. Both declaration and body checking use this rule.
An unresolved bound must fail. Treating it as zero reserves no storage and skips the prefix sum over `[checker.Type_Kind]u32` in the runtime descriptor writer.
A local constant declaration with type syntax or a reference to a type binds that type in its lexical scope.
Resolve array bounds in that scope and use the same type for layout queries and typed literals.
Constant evaluation resolves the type in a cast or compound literal in the same scope as body checking.
Do not allocate or initialize a local value for a type alias. A type has no address to copy.
Reject a parenthesized type expression without a conversion operand. Preserve parenthesized names, values and conversions.
Constant `len` reads the element count of a named module-level constant array in the current or an imported module.
At run time, require one value: a fixed array (including a local), pointer to a fixed array, slice or string.
Reject type expressions in both `len` and `panic`. A type name has no storage for the emitter to read.
Check the operand of each unary operator before the operator hides its name. Parentheses do not turn a type into a value.
The seed emits scalar arithmetic and complement instructions. Reject elementwise negation and complement of arrays and vectors.
Reject other operands. Only slices and strings store a length directly after their data pointer.
In the EditorConfig parser, call the line iterator explicitly. The seed cannot infer a string from an iterator loop.
Keep the existing string rule. Reject ordinary calls as array bounds and validate the elements of a constant array used only through `len`.
A string loop binds each element as `rune` decoded from UTF-8 and its index as the starting byte offset.
Each malformed byte yields U+FFFD and advances one byte. Check the remaining length before each multi-byte sequence so a truncated sequence at the end yields U+FFFD for each byte.
Advance from the captured offset, so a write to the index binding or `continue` does not change the next offset.
Reject `&value` over a string and `#reverse` over a string instead of emitting a wrong loop.
The consumers `std:devenv/actions` and `std:lang/source/codec` pass each rune to `unicode.is_control_rune`.
`bootstrap/tests/seed_string_iteration` checks decoding, invalid bytes, end checks and index binding.

- **Sources**: The seed uses `seed/os_linux.fm` or `seed/os_windows.fm` and the shared files in `seed/`.
  The Linux and Windows bootstrap commands pass the same shared files to the bridge, in the same order.
- **CLI**: `seed [--target linux|windows] build <root> -o <out>`.
- **Entry status**: A void `main` gives the process status zero on Linux and Windows.
  A void procedure leaves the return register undefined. Clear the exit argument after the call.
  If `main` returns an integer, move its low 32 bits to the exit argument.
  Both instructions take two bytes without a REX prefix. This keeps the rest of each entry stub at its existing offsets.
- **Windows imports**: the seed links `kernel32.dll`, `ntdll.dll` and `advapi32.dll`.
  `std:sync` uses the address wait and wake procedures from `ntdll.dll`.
  Publishing an IR file preserves its access rights through the security descriptor procedures from `advapi32.dll`. An unqualified
  foreign block uses `kernel32.dll`. Resolve a named block through its
  `#foreign` declaration in the same file. The seed accepts the system import
  library names `system:kernel32.lib`, `system:ntdll.lib` and `system:advapi32.lib` regardless of case.
  A reached procedure from another library remains an error.
  Deduplicate names within each DLL. Give each used DLL its
  own descriptor and terminated lookup and address tables. Keep `kernel32.dll`
  first, including the entry stub's `ExitProcess`. Omit a DLL with no imports, including a gap between two used DLLs.
  Adding a supported DLL cannot change a file that never uses it. The seed runners build
  `bootstrap/tests/seed_windows_imports` on both hosts and run it on Windows.
- **Conditional initializers**: the compiler uses braced `if` expressions with one expression per arm.
  Parse that subset as the existing ternary. Require the closing brace immediately after the value.
  The seed must reject a statement prefix rather than drop its effects.
- **Concrete slice overloads must match the element type.** Only a generic slice can match by shape alone.
  The backend packs a weight and a task index into each `u64` of its dispatch table.
  Selecting the first slice in `sort.american_flag_sort` sorts the first half as `f32` and turns weights into invalid indices.
  `bootstrap/tests/seed_slice_borrow` checks this choice without starting workers.
- **Local slice literals need backing storage.** Give each nonempty positional literal its own array in the procedure frame.
  Borrow the array with the same slice operation as an explicit `[:]`. Evaluate the elements once in source order.
  Keep the original argument list on the slice. An empty literal needs no array. The seed rejects keyed slice literals.
  Zeroing just the slice header silently discarded the reflected `Type_Kind` members and the arguments of `strings.concatenate`.
- **`#caller_location` defaults carry the place of the call**: the checker puts a directive node with the token of the call where an argument is left out, and keeps the default in its operand `a`, which the code generator reads. The internal error of a procedure that the IR path refuses names the line of the compiler that refused it from that place. `Lower_Failure.reason` records the refusal even if the place is zero.
- **`#for` is parsed, not compiled**: a module that the compiler imports can hold a polymorphic procedure with `#for` (`hash_any_key` of `std:collections`, the parser of `std:command_line`) that `src/bootstrap` never calls. `seed` parses the header and skips the body into a `Stmt_Comptime_For` node, and its checker refuses that node if a reached body holds it, so `seed` never drops code in silence. *Refused:* unroll `#for` in `seed`, a second copy of the field and variant descriptors of the checker in the seed. The command line of `src/driver` needs `#for` and `#run` (2026-12-10), so `seed` builds `src/bootstrap` instead (below).
- **Map keys used by the bootstrap must support byte comparison.** Padding in a record selects the field walk in `hash_any_key` and `equal_any_key`.
  The `Constant_Request` key uses a 32-bit tag alongside its 32-bit indices. An 8-bit tag leaves three padding bytes and selects `#for`.
- **`#load` is a constant string, and a value that `seed` does not compute is an error** (2026-12-10). `seed` evaluates `#load(path)` to the bytes of the file, its path relative to the folder of the file that names it, as the compiler does; `string(#load(...))` is then a constant string (the export lists of `std:sys/windows`, which the writer of Windows reads). A constant that `seed` cannot evaluate (`#run`, a `#load` that it cannot read) and a directive with no value in `seed` in a reached expression are errors. Before, `seed` evaluated `#load` to nothing and typed the constant `int` with no value: the `bootstrap.exe` of the Windows seed read the export list of kernel32.dll at address 0 on its first import and stopped with an access violation and no message, while the `bootstrap` of Linux, which writes no PE file, did not read it. The seed runners build and run `bootstrap/tests/seed_load` and check that `seed` refuses `bootstrap/tests/seed_refuses`, on Linux and on Windows. *Refused:* keep `#load` out of the modules that `bootstrap` compiles: a rule that nothing checks, and the next use fails the same way.
- **Write each constant array element or record field, or reject it at its source.**
  The checker applies the same copy rules at every nesting level. A floating destination accepts untyped integers and rejects implicit copies of typed integers.
  Evaluate each floating initializer in its destination context. Store binary64 directly. For binary32, match the runtime conversion with integer operations because the bridge lacks floating arithmetic.
  Preserve signed zero and round ties to even, including subnormal results.
  A conversion from a typed `f32` must see its rounded value, even when the evaluator keeps binary64 bits.
  Normalize that value once before another conversion. Integer truncation consumes the normalized bits.
  Check both words of an untyped integer against the finite `f32` limit before rounding.
  The first integer above that limit has the same binary64 representation as the limit.
  For a two-word magnitude, round each word to binary64 before adding the scaled high word.
  A single rounding of the exact 128-bit magnitude can disagree with the compiler and native code.
  An explicit `nil` in a floating field or element requests the same positive zero as an omitted initializer.
  Nested arrays and records can name other constants. A string stores its address and length. A `cstring` stores only the address.
  The image loads at a fixed base, so `Rodata_Address` fills in the absolute address after layout.
  Silent zero substitution once erased DLL names and prevented Windows from loading the compiler (see [Windows imports](../features/windows_availability.md)).
  Both seed runners execute `bootstrap/tests/seed_constants` and check each refusal under `bootstrap/tests/seed_constants_refused`.
- **`#force_inline proc` and `max(T)` in a constant are no Formula-2** (2026-12-10): `seed` reads `#force_inline proc` as no procedure, so each call of it is "expression is not callable", and it cannot evaluate `max(u32)` as a constant. The code that `bootstrap` compiles writes `proc` and `u32(0xFFFF_FFFF)`. The release build inlines a small leaf procedure with no directive: three procedures of `src/checker/flow.fm` lost `#force_inline`, and the cost of `check src/driver` stayed the same.
- **A typed note is parsed and dropped**: `@(command_line.Flag{short = 'o'})` on a field of `formula:commands` is a value that `seed` parses as an expression and keeps nowhere, as it keeps no other note.
- **No context defaults**: `seed` builds the base `Context` with its fields and reads `#add_context` and `#context_default`, but gives no field a default; `base:target` has `DEBUG :: true`. The compiler installs its own allocators on the main thread and in each worker, so `bootstrap` does not need them; a compiler worker creates a private temporary `Growing_Arena` and does not use the default thread-local temporary arena. `debug-1` is built by `bootstrap`, which applies them.
- **Role**: Formula-2 compiler written in Formula-1 and compiled by `bridge` + `hex2`. Implements `#import` / `std:*` / `base:*` loading, `struct`, `enum`, `union`, `bit_set`, `distinct`, `switch`, `defer`, `#if`, `using`, `or_return`/`or_else`/`or_break`, multi-return, `proc{...}` overloading, and direct ELF64 / PE32+ emission without requiring any external linker.

The single-argument forms of `min` and `max` name integer limits, finite float limits or enum endpoints. Fold them before binary comparison lowering.
Keep the exact widened value for named float constants and the native bits for immediate results.
The checker widens `max(f32)` to distinguish overflow from infinity.

Resolve the intrinsic module before checking its identity. The first predicate can run before any other use loads the module.
The layout of `collections.Map` depends on both key size and integer type. Evaluate `type_is_integer` on the bound type.
Only eight-byte integer keys need the extra slice. An eight-byte record takes the same branch as a smaller integer.
The `seed_limits` fixture checks these layouts and both signs of each float limit.

Compare enum members using the signedness of the base type. The signed storage slot preserves the bits of a high `u64` member, not its order.
During enum initialization, give constant evaluation and branch checking the private prefix of completed members.
Both `First` and `.First` read a raw discriminant with the backing integer type.
An opposite enum operand owns a dotted comparison operand on either side, even if its member lookup fails.
Publish the enum type only after all member values are ready. A dependency resolved from an initializer gets its own scope.
The descriptor writer checks its allocation against `max(u32)`. Comparing against a missing second operand rejects valid tables.

### Bootstrap Compiler & Self-Hosted Fixed Points: `bootstrap -> build/formula-debug -> build/formula`

- `seed` compiles `src/bootstrap` into `build/bootstrap/stages/bootstrap[.exe]`: the commands of `formula:commands` (`src/commands`) with the smallest command line, `[--threads N] build <root> -o <path> [-O] [--cache <mode>] [--collection name=dir]`. The command line of `src/driver` reads its records with `#for` (`std:command_line`) and draws with tables that `#run` builds (`std:term`), which `seed` does not compile; `bootstrap` only builds `src/driver`. *Refused:* a test on a fact of `seed` inside `src/driver` (`#if compiler.HOST_OS == .Unknown`): a second path in the program that ships.
- `bootstrap --threads 1 build src/driver -o debug-1` and `debug-1 build src/driver -o debug-2` verify the debug fixed point (`debug-1 == debug-2` -> `build/formula-debug`).
- `debug-1 build src/driver -o release-1 --release` and `release-1 build src/driver -o release-2 --release` verify the release fixed point (`release-1 == release-2` -> `build/formula`).
- **Output layout and quiet negative tests (2026-12-11)**: `build/` holds only the three binaries developers invoke (`build/formula`, `build/formula-debug`, `build/formulatool`), while all seed and fixed-point intermediates live under `build/bootstrap/{seed,stages,verify}`. Seed unit and negative tests run under `--test` / `-Test` with captured output so a passing bootstrap never prints intentional error diagnostics.

### Decimal and floating constants

The bridge has integer operations only. The seed uses bounded integer ratios for decimal input and finite binary64 constant arithmetic.
A binary64 midpoint has at most 768 significant decimal digits. Keep 800 digits and record any nonzero tail to break ties.
Round the ratio to nearest, ties to even, including the reduced precision of subnormals.
Keep integer operations exact within the seed evaluator until a float context requires division or conversion.
Reject a zero divisor in integer constant expressions, even in a float context. Floating division keeps IEEE results.
For scalar floats, the seed evaluates unary signs, addition, subtraction, multiplication, division and comparisons in constant expressions.
Typed operands must have the same type. A typed float accepts an untyped numeric operand that fits its range.
Narrow each operand and each result of a typed f32 operation to binary32 before its next use.
Keep the widened binary32 bits in the evaluator. Binary64 has enough precision to round these four arithmetic operations on binary32 operands.
An expected f32 type alone does not narrow the intermediate results of an untyped expression.
Reject mixed float widths without an explicit conversion. The seed does not evaluate floating remainder or convert typed 128-bit integers to floats.
For arithmetic and comparisons, a typed operand sets the range for its untyped peer in either order.
An expected type can already appear on both nodes. It does not make either operand intrinsically typed.
When both operands are untyped, check the folded result. Two finite values outside the f32 range can cancel.
Keep that classification on each binary node. Re-evaluating the left prefix at each operator makes long chains quadratic.
Check an integer against the exact limit before converting its two words. The first integer above the limit rounds back to it.

## Security & W^X Binary Invariants

### Linux ELF64
- Base virtual address `0x00400000`, static `ET_EXEC`, zero libc, zero dynamic linker.
- Two program headers only: `PT_LOAD` (`PF_R | PF_X = 5`) and `PT_GNU_STACK` (`PF_R | PF_W = 6`).
- Zero RWX segments. All mutable buffers come from `mmap(PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS)`.

### Windows PE32+ (Defender-Clean Layout)
- Standard `ImageBase = 0x140000000`, `SectionAlignment = 0x1000`, `FileAlignment = 0x200`, `SizeOfHeaders = 0x200`, `Subsystem = 3` (Windows CUI), `DllCharacteristics = 0x0120` (`HIGH_ENTROPY_VA | NX_COMPAT`).
- Two sections only:
  - `.text` (`0x60000020`: `CNT_CODE | MEM_EXECUTE | MEM_READ`)
  - `.rdata` (`0x40000040`: `CNT_INITIALIZED_DATA | MEM_READ`, containing IDT, ILT, IAT, Hint/Name entries, and DLL names). Data Directory 1 points to the IDT and Data Directory 12 points to the IAT so the Windows loader resolves imports and keeps the IAT read-only afterward.
- Zero RWX sections. All code uses RIP-relative calls (`FF 15 <disp32>`) to IAT slots and preserves Win64 16-byte stack alignment plus 32-byte shadow space.
- Minimum mathematical size for a 2-section PE32+ with `FileAlignment = 0x200` is 3 sectors (`0x200` headers + `0x200` `.text` + `0x200` `.rdata` = 1,536 bytes).

## Refused Forms

- **Single RWX segment/section**: triggers W^X violations on Linux and Windows Defender heuristics on PE32+.
- **Putting `#` comments inside `windows/hex0.hex`**: `certutil -decodehex` rejects comments; keeping commented `hex0.hex0` alongside comment-stripped `hex0.hex` (verified equal by `hex0`) satisfies both `certutil` and human auditing.
- **Emitting raw binary ELF/PE directly from `proto`**: duplicates `hex2`'s label and relocation engine inside hand-written assembly and breaks text-level auditability.
- **Using a C compiler in the Windows zero-tool seed**: defeats the zero-installed-tools requirement on stock Windows.
