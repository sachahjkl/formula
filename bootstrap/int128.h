// Integers of 128 bits for constants and for the folding of i128 and u128:
// chibicc has no __int128, so the compiler counts with two words.
#ifndef FORMULA_INT128_H
#define FORMULA_INT128_H

#include "base.h"

typedef struct Int128 {
    u64 low;
    u64 high;
} Int128;

Int128 int128_from_u64(u64 value);
Int128 int128_from_i64(i64 value);
bool int128_is_negative(Int128 a);
bool int128_equal(Int128 a, Int128 b);
// -1, 0 or 1, as signed values or as unsigned values.
int int128_compare(Int128 a, Int128 b, bool is_signed);
Int128 int128_add(Int128 a, Int128 b);
Int128 int128_subtract(Int128 a, Int128 b);
Int128 int128_negate(Int128 a);
Int128 int128_multiply(Int128 a, Int128 b);
// Division and remainder that round toward zero. The divisor is not zero.
Int128 int128_divide(Int128 a, Int128 b, bool is_signed, Int128 *remainder);
Int128 int128_and(Int128 a, Int128 b);
Int128 int128_or(Int128 a, Int128 b);
Int128 int128_xor(Int128 a, Int128 b);
Int128 int128_not(Int128 a);
Int128 int128_shift_left(Int128 a, u32 count);
Int128 int128_shift_right(Int128 a, u32 count, bool is_signed);
// The value cut to the bits, then extended by sign or by zero.
Int128 int128_truncate(Int128 a, u32 bits, bool is_signed);
// The signed product overflows 128 bits, for the checks of untyped constants.
bool int128_multiply_overflows(Int128 a, Int128 b);

#endif
