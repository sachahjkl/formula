# Vectors in the IR

Status: **Decided on 2026-12-09 (the recommendation that the owner approved), implemented for vectors of 16 bytes.** Part of step 2 of [one_ir.md](one_ir.md): the `#simd` code of `std:strings`, `std:text/utf8`, `std:simd` and the tests takes the AST backend because the IR knows only a few vector forms.

## Purpose

- **Each `#simd` construct lowers to the IR**, so a procedure with vectors takes the one path, and the passes (inlining, SROA, GVN) see it.
- **No vector program gets slower than with the AST backend.** That backend computes most SIMD builtins lane by lane through the frame; it uses one SSE2 instruction only for `simd_lanes_eq`, the bit operations, `simd_add` and `simd_extract_msbs`.

## The representation

- **A `#simd` type of 16 bytes is one `Vector_128` value**, for each lane type: 8-, 16-, 32- and 64-bit integers, `bool` (a byte), `f32` and `f64`. 32 and 64 bytes stay `Vector_256` and `Vector_512` under `--cpu x86-64-v3` and `v4`, with the lane types that the selector has today.
- **Each vector operation carries its lane type** (`operand_c` of `Vector_Value`, `Vector_Broadcast`, `Vector_Mask`). The selector reads the lane width there, never from the vector type: one `Vector_128` holds sixteen bytes or two `f64`.
- **A mask has the lanes of the mask type** of the checker (`simd_mask_vector_type`: `u8`, `u16`, `u32` or `u64` lanes of the width of the compared lanes), each lane all ones or zero, as the AST backend writes it.

## Two forms

- **A native form** is one `Vector_Value` when baseline x86-64 (SSE2) has one instruction for every lane type that the operation accepts: add, subtract, and, or, xor, and-not, equal. `Vector_Mask` gives the bit of each lane (`simd_extract_msbs`, `bits` of an integer vector): `pmovmskb` for bytes, `packsswb` then `pmovmskb` for 16-bit lanes, `movmskps` and `movmskpd` for 32- and 64-bit lanes.
- **A lane form** for every other builtin: the lowering writes each source vector to a slot, computes each lane with scalar IR (the same compare, select or shift as the scalar code), writes each result lane, and loads the result vector. This is what the AST backend does today, so it is not slower; SROA can then keep the lanes in registers. A native form replaces a lane form only with a measure that shows the gain.
- **The decomposition is in the lowering**, not in the selector. The selector stays a selector ([one_ir.md](one_ir.md), "Decisions").

## The semantics, as the AST backend defines them

- **`simd_lanes_lt`, `_le`, `_gt`, `_ge`, `_ne`** compare signed or unsigned as the lane type says, floats as floats, and give a lane of all ones or zero.
- **`simd_shl` and `simd_shr`** take a count for each lane. A count at or past the lane width gives zero, or the sign in each bit for `simd_shr` of a signed lane.
- **`simd_extract_msbs` and `bits`** of `bool` lanes test each lane against zero; of integer lanes, they take the top bit.
- **`simd_shuffle`** takes constant lane indices into the two sources (the second from `lanes`).
- **`simd_select`** takes each lane from the second argument where the mask lane is not zero, else from the third.
- **`a < b` and the other comparison operators** give a `#simd[N]bool`: one byte for each lane, 1 where the lanes compare true. `==` and `!=` on sixteen byte lanes are native (`pcmpeqb`, then `and` or `and-not` with a broadcast of 1); the others are lane forms. A result of fewer than 16 bytes is an aggregate.
- **`-v` and `~v`** are native: `~v` is an xor with all ones, `-v` is `0 - v` on integer lanes and an xor of the sign bit on float lanes, as the AST backend does with `pxor`.
- **The counts of `simd_shl` and `simd_shr` keep their own lane type**, also in a vector narrower than 16 bytes (`#simd[4]u8`), which is an aggregate in memory.

## Calls

- **A vector crosses a call as an aggregate in memory.** `sysv_classify_type` gives a `#simd` the class MEMORY, and the AST backend passes it so; `type_is_register_value` keeps the IR on the same convention. A vector parameter arrives as an in-memory `Parameter`, a vector result returns through `sret`, and a call that returns a vector writes a slot that the caller loads (`call_returns_in_memory`).

## Other forms

- **A vector literal** writes each lane into a zeroed slot and loads the vector (`lower_vector_literal`); `{}` and `---` give a broadcast of zero (`lower_vector_zero`).
- **A vector constant** is an aggregate constant in read-only data: one `Vector_Load` at its `Global_Address`.
- **`transmute` of a 16-byte aggregate to a vector** goes through a slot.
- **`[N]T = scalar`** fills each element when `N` is at most 64 (`ARRAY_FILL_MOST_ELEMENTS`).
- **An operator with no packed instruction** (an integer division, a multiply of 8- or 64-bit lanes and of 32-bit lanes without `--cpu x86-64-v3`, a shift, a saturating operator) is a lane form ([ir_expressions.md](ir_expressions.md), "Subtleties").

## Vectors with no IR type

A `#simd` type that is not 16 bytes, nor 32 bytes under `--cpu x86-64-v3` or 64 bytes under `v4` with the lane types of the selector (`#simd[4]u8`, `#simd[8]u8`, `#simd[2]u16`, `#simd[4]bool`, `#simd[8]i32` and `#simd[16]i16` without `--cpu`), has no `Ir_Type`.

- **Decision: it is memory, and each operation on it is the lane form, lane by lane.** Its bytes live in a slot, a parameter or a return buffer, as any aggregate (`type_is_in_memory`), and the calling conventions pass it in memory already. A literal writes each lane (the path of an array), `transmute` copies its bytes, and a copy is a `Copy`. An operation reads each lane of each source with scalar IR and writes each lane of the result, as the lane form above does for a vector of 16 bytes.
- **Refused: two `Vector_128` halves for 32 bytes without AVX2.** Each pass and the selector would need a pair of values for one vector, as for 128-bit integers; the lane form needs nothing new and SROA can still keep its lanes in registers. A native form replaces it only with a measure that shows the gain.
- **Refused: widening a small vector to 16 bytes.** The lanes past the type would need a value at each operation, and a `bits` or a `reduce` would read them.

## Refused for now

- The conversions and the builtins of a vector with no IR type (above) still refuse, each at its node. Its literal, copy, `transmute`, parameter, result, lane index, operators and comparisons lower.

## The first measure (2026-12-09)

A program that runs `strings.index_byte`, `utf8.is_valid`, `utf8.rune_count` and `strings.count` over 32 MiB of valid UTF-8 text, built in release mode, gives the same output with both compilers: 3,725 M cycles and 9,410 M instructions with the base (c213697), 2,198 M cycles and 5,073 M instructions with the IR forms (−41% and −46%). The inliner can now take these procedures into their callers; it never inlines a procedure that the lowering refuses (`INLINE_CACHE_NEVER`).
