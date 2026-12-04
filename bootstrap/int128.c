#include "int128.h"

Int128 int128_from_u64(u64 value) {
    Int128 result = {value, 0};
    return result;
}

Int128 int128_from_i64(i64 value) {
    Int128 result = {(u64)value, value < 0 ? ~(u64)0 : 0};
    return result;
}

bool int128_is_negative(Int128 a) {
    return (a.high >> 63) != 0;
}

bool int128_equal(Int128 a, Int128 b) {
    return a.low == b.low && a.high == b.high;
}

int int128_compare(Int128 a, Int128 b, bool is_signed) {
    int result = 0;
    if (is_signed && int128_is_negative(a) != int128_is_negative(b)) {
        result = int128_is_negative(a) ? -1 : 1;
    } else if (a.high != b.high) {
        result = a.high < b.high ? -1 : 1;
    } else if (a.low != b.low) {
        result = a.low < b.low ? -1 : 1;
    }
    return result;
}

Int128 int128_add(Int128 a, Int128 b) {
    Int128 result;
    result.low = a.low + b.low;
    result.high = a.high + b.high + (result.low < a.low ? 1 : 0);
    return result;
}

Int128 int128_subtract(Int128 a, Int128 b) {
    Int128 result;
    result.low = a.low - b.low;
    result.high = a.high - b.high - (a.low < b.low ? 1 : 0);
    return result;
}

Int128 int128_negate(Int128 a) {
    return int128_subtract(int128_from_u64(0), a);
}

// The full product of two words, in two words.
static Int128 multiply_words(u64 a, u64 b) {
    u64 a_low = a & 0xFFFFFFFFu;
    u64 a_high = a >> 32;
    u64 b_low = b & 0xFFFFFFFFu;
    u64 b_high = b >> 32;
    u64 low_low = a_low * b_low;
    u64 low_high = a_low * b_high;
    u64 high_low = a_high * b_low;
    u64 high_high = a_high * b_high;
    u64 middle = (low_low >> 32) + (low_high & 0xFFFFFFFFu) + (high_low & 0xFFFFFFFFu);
    Int128 result;
    result.low = (low_low & 0xFFFFFFFFu) | (middle << 32);
    result.high = high_high + (low_high >> 32) + (high_low >> 32) + (middle >> 32);
    return result;
}

Int128 int128_multiply(Int128 a, Int128 b) {
    Int128 result = multiply_words(a.low, b.low);
    result.high += a.low * b.high + a.high * b.low;
    return result;
}

bool int128_multiply_overflows(Int128 a, Int128 b) {
    bool negative = int128_is_negative(a) != int128_is_negative(b);
    Int128 x = int128_is_negative(a) ? int128_negate(a) : a;
    Int128 y = int128_is_negative(b) ? int128_negate(b) : b;
    bool result = false;
    if (x.high != 0 && y.high != 0) {
        result = true;
    } else {
        // One of the two fits in a word: the product of the other's high
        // word with it must fit in the high word.
        Int128 low_product = multiply_words(x.low, y.low);
        Int128 cross = x.high != 0 ? multiply_words(x.high, y.low) : multiply_words(x.low, y.high);
        if (cross.high != 0) {
            result = true;
        } else {
            u64 high = low_product.high + cross.low;
            if (high < low_product.high) result = true;
            // The magnitude must fit in 127 bits, or be 2^127 for a negative product.
            else if ((high >> 63) != 0 && !(negative && high == ((u64)1 << 63) && low_product.low == 0)) result = true;
        }
    }
    return result;
}

static Int128 unsigned_divide(Int128 a, Int128 b, Int128 *remainder) {
    Int128 quotient = {0, 0};
    Int128 rest = {0, 0};
    for (int i = 127; i >= 0; i--) {
        rest = int128_shift_left(rest, 1);
        u64 bit = i >= 64 ? (a.high >> (i - 64)) & 1 : (a.low >> i) & 1;
        rest.low |= bit;
        if (int128_compare(rest, b, false) >= 0) {
            rest = int128_subtract(rest, b);
            if (i >= 64) quotient.high |= (u64)1 << (i - 64);
            else quotient.low |= (u64)1 << i;
        }
    }
    *remainder = rest;
    return quotient;
}

Int128 int128_divide(Int128 a, Int128 b, bool is_signed, Int128 *remainder) {
    Int128 result;
    if (!is_signed) {
        result = unsigned_divide(a, b, remainder);
    } else {
        bool a_negative = int128_is_negative(a);
        bool b_negative = int128_is_negative(b);
        Int128 rest;
        result = unsigned_divide(a_negative ? int128_negate(a) : a, b_negative ? int128_negate(b) : b, &rest);
        if (a_negative != b_negative) result = int128_negate(result);
        *remainder = a_negative ? int128_negate(rest) : rest;
    }
    return result;
}

Int128 int128_and(Int128 a, Int128 b) {
    Int128 result = {a.low & b.low, a.high & b.high};
    return result;
}

Int128 int128_or(Int128 a, Int128 b) {
    Int128 result = {a.low | b.low, a.high | b.high};
    return result;
}

Int128 int128_xor(Int128 a, Int128 b) {
    Int128 result = {a.low ^ b.low, a.high ^ b.high};
    return result;
}

Int128 int128_not(Int128 a) {
    Int128 result = {~a.low, ~a.high};
    return result;
}

Int128 int128_shift_left(Int128 a, u32 count) {
    Int128 result = {0, 0};
    if (count == 0) result = a;
    else if (count < 64) {
        result.high = (a.high << count) | (a.low >> (64 - count));
        result.low = a.low << count;
    } else if (count < 128) {
        result.high = a.low << (count - 64);
    }
    return result;
}

Int128 int128_shift_right(Int128 a, u32 count, bool is_signed) {
    u64 fill = is_signed && int128_is_negative(a) ? ~(u64)0 : 0;
    Int128 result = {fill, fill};
    if (count == 0) {
        result = a;
    } else if (count < 64) {
        result.low = (a.low >> count) | (a.high << (64 - count));
        result.high = is_signed ? (u64)((i64)a.high >> count) : a.high >> count;
    } else if (count < 128) {
        result.low = is_signed ? (u64)((i64)a.high >> (count - 64)) : a.high >> (count - 64);
        result.high = fill;
    }
    return result;
}

Int128 int128_truncate(Int128 a, u32 bits, bool is_signed) {
    Int128 result = a;
    if (bits < 128) {
        if (bits <= 64) {
            u64 mask = bits == 64 ? ~(u64)0 : (((u64)1 << bits) - 1);
            result.low = a.low & mask;
            result.high = 0;
            if (is_signed && ((result.low >> (bits - 1)) & 1) != 0) {
                result.low |= ~mask;
                result.high = ~(u64)0;
            }
        } else {
            u32 high_bits = bits - 64;
            u64 mask = ((u64)1 << high_bits) - 1;
            result.high = a.high & mask;
            if (is_signed && ((result.high >> (high_bits - 1)) & 1) != 0) result.high |= ~mask;
        }
    }
    return result;
}
