# Expressions in the IR

Status: **Implemented on 2026-12-09.** Part of step 2 of [one_ir.md](one_ir.md): the expressions that took the AST backend because the lowering had no form for them. Vectors have their own file, [ir_vectors.md](ir_vectors.md).

## Purpose

- **Each expression lowers to the IR with the result of the AST backend**, so the AST backend can go (step 4). The lowering reads the AST backend to learn a semantics, and writes it once.
- **No new IR operation when existing ones compute the value.** The equality of aggregates, the order of strings, the element-wise operators, `%%`, the saturating operators and `overflow_*` are branches, loops, compares and selects of scalar IR.

## Decisions

- **An intrinsic with several results writes them to memory.** `Intrinsic` gives one value in rax. `cpuid` (four `u32`), the 128-by-64 `div` (quotient and remainder), `rdrand` and `rdseed` (value and carry) and `xgetbv` (two `u32`) take the address of the tuple as their last argument (`Cpuid`, `Divide_Wide`, `Random`, `Random_Seed`, `Read_Extended_Control`); the selector stores each register at the offset of the tuple, and the lowering checks those offsets (`tuple_has_offsets`). The tuple slot escapes into the intrinsic, so the passes keep it in memory and reload it after the intrinsic. *Refused:* an operation that names "register r of intrinsic v" — the allocator would need a value with no instruction of its own; and one intrinsic for each result — `cpuid` and `div` would run four or two times.
- **`rep movsb` (`Repeat_Move_Bytes`) has no result.** It leaves rdi and rsi past the copied bytes and rcx at 0, so the lowering computes the tuple `(to + count, from + count, 0)`. The copy goes upward one byte after the other, so a destination one byte past its source repeats the first byte; a `Move_Memory` would copy as `memmove`. Win64 keeps rsi and rdi across a call: the selector pushes and pops them around the instruction.
- **`cpuid` writes rbx**, which every ABI keeps across a call; the selector keeps it in r10, free as the allocator treats the intrinsic as a call.
- **`Context_Default_Address` is the address of the default context** in the data of the program (`context_default()`). It has no operand and no effect; the selector writes the patchable address of the data. *Refused:* a `Global_Address` of a reserved symbol — every reader of `Global_Address` looks the symbol up.
- **`a == b` on aggregates is a chain of branches** (`lower_branch_values_equal`): a string by its bytes, a float as a float (NaN differs), a record field by field (placed fields aside), an array or a vector element by element (a loop past 16 elements), a union by its tag, then by the variant that the tag names; two nil unions are equal. The right side takes the type of the left, so a variant compares with a union.
- **`==` on cstrings compares bytes up to the NUL**; the same pointer is equal, one nil pointer is not, as the AST backend defines it.
- **A slice literal writes its elements into the hidden local that the checker gives the node**, so the backing lives as long as the procedure. The slice is written before the elements, as the AST backend orders it.
- **An `#soa` element is gathered and scattered field by field**, from the column of each field; a `#soa` slice moves each column pointer.
- **A conversion of an aggregate to a scalar reads its first bytes** (`cstring(text)` is the pointer of the string); a constant string keeps a pointer to its NUL in read-only data, also when it is empty.

## Faults that the IR path fixes

- **`==` on two cstrings compared their pointers** in a procedure that took the IR path (`tests/aggregate_equality.fm`, `cstring_parameters`).
- **`u32 *| u32` past 2^63 gave 0.** The AST backend compared the exact product as a signed value; the IR compares an unsigned product unsigned (`tests/saturating_unsigned_product.fm`).
- **An index or a slice through a pointer to a slice or a string** (`p[1]` for `p: ^[]u8`) used the slice header as the element array in `lower_address`; the procedure took the AST backend for another construct, which hid it.
- **`lower_copy_aggregate` copied 16 bytes of a `#soa` slice**, which holds one pointer for each field and its length.

## Subtleties

- **The lane forms of vectors and the element-wise operators of arrays share one procedure** (`lower_elementwise_into`): the operands go to slots in the type of the result, a scalar fills each element, and each element follows the scalar rule of its type (`lower_arithmetic`).
- **An operation that the lowering emits takes operands that are already emitted.** A release pass can hide an operand emitted after its user; debug selects the IR as lowered and fails.
