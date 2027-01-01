# Expressions in the IR

Status: **Implemented on 2026-12-09.** Part of step 2 of [one_ir.md](one_ir.md): the expressions that took the AST backend because the lowering had no form for them. Vectors have their own file, [ir_vectors.md](ir_vectors.md).

## Purpose

- **Each expression lowers to the IR with the result of the AST backend**, so the AST backend could go (step 4, done). The lowering read the AST backend to learn a semantics, and writes it once.
- **No new IR operation when existing ones compute the value.** The equality of aggregates, the order of strings, the element-wise operators, `%%`, the saturating operators and `overflow_*` are branches, loops, compares and selects of scalar IR.

## Decisions

- **Use the checked selector base to distinguish a namespace from a field.**
  If a selector has a base with no checked value type, its binding names the selected declaration.
  The base can be an expression with a computed value. Lower the declaration without evaluating that expression.
  The reachability walk retains the declaration and skips the base.
  If a second selector projects a field from the selected constant, derive its address from the constant's storage.
  Use the same storage for an indexed read or an address of that field.

- **Read a primitive compound assignment target after the right operand.**
  Resolve the place once before evaluating the right operand.
  For an SSA local, read the binding in the block where evaluation finishes.
  This includes changes from a branch or cleanup in the right operand.
  If evaluation leaves the procedure, that path performs no update.
  A logical assignment reads the target first to decide whether to evaluate the right operand.
  An overloaded indexed assignment keeps its [getter order](../features/closure_calls.md#operator-calls).

- **Keep both words until an untyped rotation or saturating operation.**
  A shift or division can bring high bits back into range, including across a switch join.
  An inserted expression must keep both words when lowering switches to its generated file.
  At shift count 63, narrowing `1 << count` before a right shift also changes its sign.
  Reuse the two-word chain to evaluate operands once in source order.
  The operation itself still uses signed `int` when no context supplies a width.
  At that boundary, check both saturation operands and only the value of a rotation.
  For a dynamic operand, the high word must equal the sign extension of the low word.
  Otherwise trap at the operator in native code and in `#run`, including release builds.
  The checker handles known values. A rotation distance needs only its low bits.
  Sign-extend its result if an enclosing calculation needs both words.

- **`enum_valid` evaluates its argument once.** A distinct type keeps the members of its underlying enum.
  Compare each member in the storage type. For a 128-bit enum, both words must match the same member.
  Other types have no members. Discard their value after evaluation to preserve side effects.

- **An untyped integer ordering builtin selects its result before narrowing.**
  Use the shared constant fold for `min`, `max`, `clamp` and `abs` when their operands have constant values.
  Keep both words until an implicit range check or an explicit conversion consumes the result.
  A concrete argument or an implicit destination can supply the operation type. In that case, check the operands against that type.
  An explicit conversion uses the result of the operation in its own type.
  Early type and value queries resolve the same callee as a checked call. A name can refer to an alias or to a declaration that hides a builtin.
  A constant comparison can supply an integer type from either side.
  If a fold finds an untyped ordering operation, fold its side again with the peer type.
  Reuse any run value from the first fold.
  In a predicate, a run can reveal the first concrete operand type during the fold.
  Use that type for earlier operands too. Read the saved run value when repeating the fold.
  If the arguments need evaluation, evaluate each argument once in source order.

- **Saturation preserves both words of a 128-bit integer.** The operand type sets the bounds, including when a destination supplies that type.
  Add and subtract with the existing carry and borrow. Compare both words for unsigned overflow; use the high word for signed overflow.
  Multiply unsigned magnitudes. Overflow is any nonzero contribution beyond the first two words, including a carry from their sum.
  For a signed product, compare the magnitude with the bound selected by the operand signs. The negative bound admits one more magnitude.
  An explicit conversion does not change the sign used by the operation.
  Without an integer context, the default `int` bounds clamp the exact untyped result. A wide untyped operand must not lose its upper bits before that clamp.
  An early fold can learn the width from the other operand after folding a subexpression. Re-evaluate only a subexpression that used the default bounds.
  Keep pending unary and binary operators of a wide integer chain in the lowering arena.
  A mixed chain uses the same walk as a chain of one operator. Lower each left operand before the right operand.
  Use the checked type of each operator. A conversion of its result preserves both words and cannot change its sign rules.
  Restore the work stack and stop at the first lowering refusal.
  The checker folds the same arithmetic on two words. Lowering uses existing scalar IR so native code and `#run` agree.
  The checked operators keep their 64-bit limit on both operands. A narrow left operand must not hide a 128-bit right operand from the checker.

- **Numeric conversions of 128-bit sets and packed fields use integer words.**
  Evaluate the operand once. A set is unsigned even with signed storage. A packed field takes the sign of its backing integer.
  Floating-point conversions need both words, including the sign at bit 127. Narrow integers keep the low bits.
  Use the same IR as integer conversions so native code and `#run` agree.
  Keep both words in typed constants too. The sign of the low word cannot recover the upper fields.

- **An omitted argument runs at its call site.** Its expression belongs to the parameter's declaration file, which can differ from the call's file.
  Checking a parameter default records the status types that its `or_return` expressions can propagate.
  The parameter field in the call's signature owns this check. A type on the default's syntax node does not prove that the field has its contract.
  Mark a field ready only after its complete check. Resume a dependent check after its required field is ready.
  Keep the dependency request on the checker for that expression. A nested procedure or a probe completes its own check.
  If a dependency reaches a field whose check is active, report one cycle.
  A probe restores the field state and its expression annotations. Reuse an existing `#run` result when checking the same expression again.
  Check those types against the call site's return target and defer scope when an argument is omitted.
  If that call is in another default, pass the requirement on until an omission has a return target.
  An expansion body or procedure literal has its own return target. Expansion arguments still run in the caller.
  A `return` statement in the default itself has no enclosing procedure.
  A chain of omitted arguments can cross arbitrarily many declarations. Keep pending evaluations in the lowering arena.
  Split the call's block at a nested omission. Share the instructions for a concrete field at the same written call in a default.
  Keep the declaration owner, the caller's source position and the effective checks. A procedure type can supply different defaults from its target.
  Use the closure's static parameter fields for both checking and lowering. Its ABI entry supplies the hidden environment separately.
  An entry has one predecessor per visit. If an earlier argument diverges, record no visit for a remaining argument.
  A body starts its own cleanup chain. Its source range belongs to its declaration. Each failing continuation restores its caller's chain.
  Each visit evaluates the expression again. A continuation selects the rest of that call, in argument order.
  Split a large set of continuations into two equal ranges until each range fits one IR jump table.
  This bounds the depth by the width of the visit index. The size of one jump table cannot limit the number of callers.
  This bounds the code by the checked graph. Copying an expression at each visit doubles the code at each level of a diamond.
  Keep the graph in the enclosing IR function. A private procedure can return an address into its dead frame.
  The graph also keeps the caller's context and return target without publishing symbols in a checked program or its image view.
  Pass the original destination for an aggregate. Capture a scalar at its own continuation before another visit can replace it.
  A shared exit adds paths to the control flow graph. Restore SSA for values that cross these paths before publishing the function.
  A temporary whose address escapes must keep its own bytes at each use. Lay out those bytes in the caller, including at startup.
  An argument copy and a private result buffer can be reused. Only observable storage grows with the number of distinct uses.
  Lay out children before parents. Reject an incomplete graph before publishing the function.
  At the first lowering refusal, stop all IR and default graph mutations. Keep the first reason and restore the caller's lowering state.
  Check that each dispatch consumes all its visits before sealing any continuation.
  Retain active defers until the pending evaluations complete. A default that returns early uses the defers active at its call site.
  Capture the outgoing results first. Run the cleanups of each enclosing default along the failing call's continuations.
  An initializer gives a named result its first value. Copy this value on failure even when no assignment or cleanup mentions the result.
  A bare return and a propagated failure share the same tuple writer. The failure supplies the last field separately.
  A cleanup keeps the source positions of its registration. An inner failure cannot change the enclosing procedure or caller in a deferred statement.
  If a defer lowers an expansion, complete its defaults before sealing the expansion's exit block.

- **An error enum succeeds only when its whole value is zero.** A 128-bit enum has two words in memory.
  Use the same test for a failure action and for `defer #on_error`. Propagation keeps both words, including in a named result.
  The interpreter and each target consume this decision in the common IR.

- **An overloaded operator uses the ordinary call result convention.** Pass the destination address only for a result returned in memory. Store a register result after the call, including during startup. The backend uses the destination operand to select the result convention and place the arguments.

- **A bit field takes its value in the declared member type.** Literals and assignments evaluate each value once. A 128-bit integer or enum produces two words even for a four-bit member. Only insertion uses the offset and width to select bits and preserve adjacent members.

- **Unary plus preserves its operand.** Evaluate a memory-backed operand before writing the destination. A literal can read the previous value of that destination. Skip a chain of plus signs together so it consumes no extra stack per sign.

- **An intrinsic with several results writes them to memory.** `Intrinsic` gives one value in rax. `cpuid` (four `u32`), the 128-by-64 `div` (quotient and remainder), `rdrand` and `rdseed` (value and carry) and `xgetbv` (two `u32`) take the address of the tuple as their last argument (`Cpuid`, `Divide_Wide`, `Random`, `Random_Seed`, `Read_Extended_Control`); the selector stores each register at the offset of the tuple, and the lowering checks those offsets (`tuple_has_offsets`). The tuple slot escapes into the intrinsic, so the passes keep it in memory and reload it after the intrinsic. *Refused:* an operation that names "register r of intrinsic v" — the allocator would need a value with no instruction of its own; and one intrinsic for each result — `cpuid` and `div` would run four or two times.
- **`rep movsb` (`Repeat_Move_Bytes`) has no result.** It leaves rdi and rsi past the copied bytes and rcx at 0, so the lowering computes the tuple `(to + count, from + count, 0)`. The copy goes upward one byte after the other, so a destination one byte past its source repeats the first byte; a `Move_Memory` would copy as `memmove`. The allocator treats the intrinsic as a call that destroys rsi and rdi, so a procedure that preserves them saves them in its prologue ([../features/calling_conventions.md](../features/calling_conventions.md), "Selection in the IR").
- **`cpuid` writes rbx**, which every ABI keeps across a call; the selector keeps it in r10, free as the allocator treats the intrinsic as a call.
- **`context_default()` copies the record at `Context_Default_Address`** ([ir_context.md](ir_context.md)).
- **`a == b` on aggregates is a chain of branches** (`lower_branch_values_equal`): a string by its bytes, a float as a float (NaN differs), a record field by field (placed fields aside), an array or a vector element by element (a loop past 16 elements), a union by its tag, then by the variant that the tag names; two nil unions are equal. For a union and a variant, the union supplies the comparison type. Pack the variant as in an assignment, without swapping the operands.
  A byte comparison would include padding and distinguish the signs of zero. An address shortcut would make a record with a NaN field equal to itself. Keep field comparisons even when both operands use the same storage. Map keys have a separate [NaN rule](../features/standard_library.md).
- **Equality of two `cstring` values compares bytes up to the first NUL.** Two nil pointers are equal. A nil pointer differs from an empty string. Apply the same rule to fields, array elements and union payloads before comparing ordinary scalar representations. Comparing pointer addresses here makes equality depend on where the strings were allocated.
  Constant evaluation must use the same terminator rule. Keep bytes after the terminator in the literal storage. Only the comparison stops early.
  A single pointer-sized variant can use its null representation for the empty state. Compare the payload by its type even without a separate tag. This preserves pointer identity for `Maybe(^T)` and byte equality for `Maybe(cstring)`. A union with a separate tag can hold a null pointer in an active variant.
  Nested options retain each level of presence. An empty inner option is a valid payload of the outer option. Test the outer tag for equality with `nil`, extraction and fallback. Clearing the payload through its address leaves that tag set.
- **Address extraction selects the storage once.** A successful `&slot.?` aliases the payload. On failure it returns a null address and a false flag. If the fallback fills the slot, keep the fallback result for this evaluation. A later extraction sees the new payload.
- **A failed two-result extraction overwrites both destinations.** Return the zero value and `false` for an inactive variant or an empty option. Never expose bytes from another variant or retain a previous result. A successful value extraction copies the payload, while address extraction aliases its storage.
- **A nonempty slice literal borrows a checked fixed array.** The checker keeps its type on a hidden local or on the literal in a global initializer. Startup slots have static storage on native targets and WASM. The largest occupied index determines the length. Check the count before narrowing it and let array layout check the byte size.
  Build the full slice before filling the array. This preserves evaluation order. The usual array initializer clears gaps and scatters each `#soa` row into its columns. A `#soa` slice stores one pointer per column before the length. An empty literal clears the entire header.
  A constant slice refers to one stored array. Each column pointer is a relocation with its own offset into that array.
  The length occupies the final word, including for a record with no fields. An empty slice has no relocations.
- **An `#soa` element is gathered and scattered field by field**, from the column of each field; a `#soa` slice moves each column pointer.
  Check one index before touching any column. A direct field, a gathered row and a scattered row use the same address calculation.
  An enum index counts from the least member, as in an ordinary array. A loop exposes the key and keeps its position separate.
  A row literal first fills one temporary record. Scatter the finished record into its columns, including repeated elements.
  Copy an entire column array by its storage size. The layout of a row includes different padding.
  Keep the column pointers of a slice when entering a loop. A write to the source header cannot redirect an iteration.
  A row has no single address. Read and assign it through the same column list for indexing and reference loops.
  A field promoted by `using` keeps the first direct field on its path. That field selects the column.
  Subtract its offset from the first address calculation. Offsets after a pointer load are relative to its target.
  Compare the elements of corresponding columns. Never compare the padding between columns or assume the stride of an ordinary array.
- **`cstring(text)` reads the pointer of the string.** Ordinary constant strings point to read-only data. A direct `#load` view points to the writable bytes of its resource. Record the resource identity on the checked directive. Lowering uses that identity because the path expression can depend on bindings that exist only during the check. A slice keeps the same address and counts whole elements. The checker rejects numeric conversions of structs before lowering, including elements gathered from `#soa` columns.
- **A loaded file owns one alignment.** A checked `#load` slice view requires the alignment of its element. String and byte views need no extra alignment. Record the largest request on the file identity so aliases, constants and retained views use the same storage. A slice type alone does not impose a request. Native images and Wasm place each emitted file at its own alignment. A flat native image reports the largest alignment of the files that it emits as part of its writable region requirement.
- **A loaded view keeps its length unit in every evaluation mode.**
  Count bytes for the default byte view and for strings. Divide the byte count by the element stride for a typed slice, discarding any incomplete element.
  The slice descriptor holds the resource relocation and an element count. A subview checks its bounds in elements before adding a byte offset.
  A zero-size element keeps the initial byte count and contributes no byte offset.
  Check constant slice bounds even if only the length is needed. The same check applies to a slice literal and a loaded view.
  A required constant read can read the resource during the check. Executed code reads the shared storage, including when a constant supplies its descriptor.
  Lowering still evaluates a dynamic view and its bounds.
- **A substring of a loaded resource is a view, including in a constant declaration.**
  Use the checked range index to lower its resource address and byte offset, with its own length.
  Fold the bounds when known. Read the bytes when the code runs, including for constant indices and string matches.
- **Read-only literals and constant `cstring` arguments share addresses in a run.**
  Intern them by their full contents, including any bytes after an embedded NUL.
  The table belongs to one run and uses its bounded data arena. A nested run has its own table.
  Keep writable resource views keyed by file identity and byte offset.
  A `cstring` copy of a nonterminal resource view uses read-only text storage.
  A committed `cstring` keeps the full text backing, including bytes after its first NUL.
  A projection from a committed object keeps the descriptor relocation when the target owns private bytes.
  A modified resource has its own target. Rebuilding the descriptor from its contents loses aliases and non-null empty views.
  Constant evaluation can inspect the bytes without changing the target or its offset.
  `#no_reset` still commits objects between runs. It does not keep the intern table.
- **The instructions of a kernel are one `Intrinsic` each** (`lower_kernel_intrinsic`): `Port_In` and `Port_Out` (the width in `constants`), `Read_Model_Specific` (two `u32` at the address of the tuple, as `xgetbv`), `Write_Model_Specific`, `Set_Extended_Control`, `Read_Control`, `Write_Control`, `Read_Debug` and `Write_Debug` (the number of the register in `constants`, a constant that the checker verifies), `Interrupts_Off`, `Interrupts_On`, `User_Access_On`, `User_Access_Off`, `Invalidate_Page`, `Flush_Cache_Line`, `Load_Interrupt_Table`, `Load_Task_Register` and `Load_Through_Gs`. Each takes its operands in rax, rcx, rdx or r11, which the allocator gives up at an intrinsic, and the checker gives each argument the type of its parameter. *Refused:* one `Intrinsic` for each control or debug register — eleven operations that differ by one byte of the encoding.
- **A call of a `base:compiler` procedure in compiled code traps** (`lower_host_builtin`): those procedures exist only in the interpreter of `#run` ([../features/metaprogramming.md](../features/metaprogramming.md)). A Formula procedure first calls the handler of the context with "a procedure of base:compiler runs only in #run", as `panic` does. *Refused:* an error of the check — one procedure can run in `#run` and also be compiled, and only the reach of the code generation knows that a compiled call runs.
- **A shift by a 128-bit count** uses both words, including when only the count is constant.
  A nonzero high word puts the count past every width. The result is zero, or the sign bit repeated for a signed right shift.
  The variable path uses the largest `u64` for this case. The constant path must test the high word before selecting instructions for the low word.
  A rotation only uses the low word because each supported width divides `2^64`.
- **An enumeration of 16 bytes is its backing 128-bit integer** (`type_is_int128`), as an enumeration of 1 to 8 bytes is its integer (`ir_type_from_checker`): its locals are pairs of SSA values, its members are two constants (`lower_wide_enum_member`), and `==`, `<`, `switch` and the conversions take the paths of `u128`. An index of an enumerated array over it is the difference with the least member in 128 bits (`wide_enum_least_member`); a difference with a high word is past the bounds. The AST backend compared the low words only.
- **`min`, `max`, `clamp` and `abs` of 128-bit integers compare in the type of the call**, not in the type that the expression around them asks for: the lowering of `u128(max(x, 0))` of an `i128` x asks the call for a `u128`, and the comparison of the call is signed, then the conversion keeps the bits (`lower_i128_builtin`). Until 2026-12-11 the call compared in the type that was asked, so `u128(max(i128(-96), 0))` was 2^128 − 96 in native code and 0 in `#run` (`tests/int128_min_max_conversion.fm`; found by `formulatool fuzz`).
- **A return list spreads the results of a call over the next fields** (`return nil, pair()`, `return pair(), 9`, also in the return of an `#expand`, `lower_return_values_into`): the call writes a tuple of its own, then each result moves to its field.
- **The padding of a record holds no value.** A copy by leaves (`lower_copy_aggregate`) writes the fields only; a copy by bytes, a `---`, a write of a field and the bytes after the tag of a union keep what the place held. Code that reads the raw bytes of a record with padding (to hash, compare or write them) must not depend on them: `hash_any_key` and `equal_any_key` of `std:collections` work by fields ([../features/standard_library.md](../features/standard_library.md)). *Refused:* zero the padding on each copy by leaves (`lower_zero_padding`). A copy by bytes, a `---` and a write of a field still left other bytes, and the zero word that covered a narrow field made SROA keep the slot of each record with padding. *Refused:* zero the whole destination before each copy, which writes each field twice and leaves the same holes.

A small aggregate can contain a long chain of named records. A chain of 24,000 wrappers still fits in one register.
Plan a field copy in a single walk. Recounting the remaining leaves at each level made lowering quadratic.
Bound the plan by the existing scalar copy budget. Use explicit work storage for input depth and skip empty subtrees.
Keep the plan private until every leaf qualifies. If it does not fit, emit one byte copy before emitting any field store.
Copy an aggregate containing relative fields as a region. A standalone relative value still needs its destination offset.

## Faults that the IR path fixes

- **`==` on two cstrings compared their pointers** in a procedure that took the IR path (`tests/aggregate_equality.fm`, `cstring_parameters`).
- **`u32 *| u32` past 2^63 gave 0.** The AST backend compared the exact product as a signed value; the IR compares an unsigned product unsigned (`tests/saturating_unsigned_product.fm`).
- **An index or a slice through a pointer to a slice or a string** (`p[1]` for `p: ^[]u8`) used the slice header as the element array in `lower_address`; the procedure took the AST backend for another construct, which hid it.
- **The instructions of a kernel gave no instruction.** No path of the compiler wrote `x86_in_8`, `x86_read_cr` and the others: the IR refused them, and the AST backend wrote nothing for them. The procedures were not reached in a test run, and the old `// code:` line checked no bytes ([tests_as_code.md](tests_as_code.md), "Rules of a test file").
- **A call of a `base:compiler` procedure in compiled code did nothing** in the AST backend, and gave garbage (`tests/compiler_procedures_trap.fm`).

## Subtleties

- **Equality captures the left value before evaluating the right operand.** An address alone is insufficient when the right operand can change that storage. Preserve the array elements, record fields or union tag and payload together. Copy a string descriptor without copying its bytes. Keep direct comparisons for operands known to leave the left storage unchanged.
- **String comparisons capture descriptors and then read bytes.** Rebinding the left string during evaluation of the right operand cannot redirect the comparison. A write to the original mutable storage is visible. Compare unsigned bytes through the first difference, including bytes after an embedded zero. For equal prefixes, compare lengths.

- **The lane forms of vectors and the element-wise operators of arrays share one procedure** (`lower_elementwise_into`): the operands go to slots in the type of the result, a scalar fills each element, and each element follows the scalar rule of its type (`lower_arithmetic`).
- **An operation that the lowering emits takes operands that are already emitted.** A release pass can hide an operand emitted after its user; debug selects the IR as lowered and fails.
