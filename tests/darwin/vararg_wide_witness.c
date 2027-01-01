#include <limits.h>
#include <stdarg.h>

typedef unsigned __int128 Wide_Unsigned;
typedef int (*Reader)(int, ...);

extern int formula_vararg_wide(Reader reader, __int128 signed_wide, Wide_Unsigned unsigned_wide);
extern int formula_vararg_wide_forwarded(void);

// Compose independent expected values from two different nonzero words.
// The signed value is negative. The unsigned value has its high bit set.
enum { word_bits = sizeof(unsigned long long) * CHAR_BIT };
static const __int128 signed_value =
    -(((__int128)0x123456789abcdef0ULL << word_bits) | 0x0123456789abcdefULL);
static const Wide_Unsigned unsigned_value =
    ((Wide_Unsigned)0xfedcba9876543210ULL << word_bits) | 0xdeadbeefcafebabeULL;

int read_simple(int tag, ...) {
    // The fractional result and negative narrow value distinguish both default promotions.
    enum { direct_tag = 1, expected_negative_byte = -17 };
    const double expected_positive_fraction = 1.25;
    va_list arguments;
    va_start(arguments, tag);
    __int128 wide = va_arg(arguments, __int128);
    int narrow = va_arg(arguments, int);
    double promoted = va_arg(arguments, double);
    va_end(arguments);
    if (tag != direct_tag || wide != signed_value) return 1;
    if (narrow != expected_negative_byte || promoted != expected_positive_fraction) return 2;
    return 0;
}

static int read_indirect(int tag, ...) {
    // Sign extension of the unsigned halfword gives a different promoted int.
    enum { indirect_tag = 2, expected_high_halfword = 60000 };
    const double expected_negative_fraction = -2.5;
    va_list arguments;
    va_start(arguments, tag);
    Wide_Unsigned wide = va_arg(arguments, Wide_Unsigned);
    int narrow = va_arg(arguments, int);
    double promoted = va_arg(arguments, double);
    va_end(arguments);
    if (tag != indirect_tag || wide != unsigned_value) return 3;
    if (narrow != expected_high_halfword || promoted != expected_negative_fraction) return 4;
    return 0;
}

int read_register_edge(int first, int second, int third, int fourth, ...) {
    // Five integers occupy the first five SysV registers. The signed wide value leaves the sixth free.
    enum {
        expected_first = 3, expected_second = 5, expected_third = 7, expected_fourth = 9,
        expected_before_signed_wide = -21, expected_last_integer_register = 37,
        expected_after_unsigned_wide = 207
    };
    // An intervening stack word forces padding before the unsigned wide value.
    const unsigned long long expected_alignment_word = 0x1020304050607080ULL;
    const double expected_float_in_separate_bank = 6.5;
    va_list arguments;
    va_start(arguments, fourth);
    int before_signed_wide = va_arg(arguments, int);
    __int128 signed_wide = va_arg(arguments, __int128);
    int last_register = va_arg(arguments, int);
    unsigned long long alignment_word = va_arg(arguments, unsigned long long);
    Wide_Unsigned unsigned_wide = va_arg(arguments, Wide_Unsigned);
    int after_unsigned_wide = va_arg(arguments, int);
    double promoted = va_arg(arguments, double);
    va_end(arguments);
    if (first != expected_first || second != expected_second || third != expected_third ||
        fourth != expected_fourth || before_signed_wide != expected_before_signed_wide) return 5;
    if (signed_wide != signed_value || last_register != expected_last_integer_register) return 6;
    if (alignment_word != expected_alignment_word || unsigned_wide != unsigned_value) return 7;
    if (after_unsigned_wide != expected_after_unsigned_wide || promoted != expected_float_in_separate_bank) return 8;
    return 0;
}

int read_fixed_stack(unsigned char first, unsigned char second, unsigned char third,
                     unsigned char fourth, unsigned char fifth, unsigned char sixth,
                     unsigned char seventh, unsigned char eighth, unsigned char ninth,
                     int tenth, ...) {
    // Check Darwin's register order, the packed fixed stack values and the padding before each wide value.
    const unsigned char expected_registers[] = {1, 2, 3, 4, 5, 6, 7, 8};
    const unsigned char received_registers[] = {first, second, third, fourth, fifth, sixth, seventh, eighth};
    enum {
        expected_ninth_byte = 201, expected_last_fixed_integer = -101,
        expected_between_wide_values = -91, expected_after_wide_values = 79
    };
    va_list arguments;
    va_start(arguments, tenth);
    Wide_Unsigned unsigned_wide = va_arg(arguments, Wide_Unsigned);
    int between_wide_values = va_arg(arguments, int);
    __int128 signed_wide = va_arg(arguments, __int128);
    int after_wide_values = va_arg(arguments, int);
    va_end(arguments);
    for (unsigned int position = 0; position < sizeof expected_registers; ++position) {
        if (received_registers[position] != expected_registers[position]) return 9;
    }
    if (ninth != expected_ninth_byte || tenth != expected_last_fixed_integer) return 9;
    if (unsigned_wide != unsigned_value || between_wide_values != expected_between_wide_values) return 10;
    if (signed_wide != signed_value || after_wide_values != expected_after_wide_values) return 11;
    return 0;
}

int read_fixed_wide(int tag, __int128 fixed, int last, ...) {
    // Distinct scalars locate the fixed and variadic arguments on both sides of the boundary.
    enum { fixed_wide_tag = 13, expected_last_fixed_register = 31, expected_after_variadic_wide = -71 };
    va_list arguments;
    va_start(arguments, last);
    Wide_Unsigned wide = va_arg(arguments, Wide_Unsigned);
    int after = va_arg(arguments, int);
    va_end(arguments);
    if (tag != fixed_wide_tag || fixed != signed_value || last != expected_last_fixed_register) return 12;
    if (wide != unsigned_value || after != expected_after_variadic_wide) return 13;
    return 0;
}

int read_forwarded(int tag, ...) {
    // Check the argument before the aligned wide value and the cursor advance after it.
    enum { forwarded_tag = 17, expected_before_wide = -23, expected_after_wide = 61 };
    va_list arguments;
    va_start(arguments, tag);
    int before = va_arg(arguments, int);
    Wide_Unsigned wide = va_arg(arguments, Wide_Unsigned);
    int after = va_arg(arguments, int);
    va_end(arguments);
    if (tag != forwarded_tag || before != expected_before_wide) return 14;
    if (wide != unsigned_value) return 15;
    if (after != expected_after_wide) return 16;
    return 0;
}

int main(void) {
    int failure = formula_vararg_wide(read_indirect, signed_value, unsigned_value);
    return failure ? failure : formula_vararg_wide_forwarded();
}
