#include <stdbool.h>
#include <stdint.h>

// Vary every lane. The high bit of the first lane distinguishes its raw bits from a signed byte.
enum {
    first_byte = 131,
    byte_step = 11,
    register_lead = 5,
    register_tail = 19,
    // Different weights detect a swap of the scalars around the vector.
    lead_weight = 2,
    register_delta = lead_weight * register_lead + register_tail,
    first_half = 0x1234,
    second_half = 0xabcd,
    field_offset = 37,
    field_tail = 17,
    stack_prefix = 23,
    stack_tail = 91,
    last_register_offset = 41,
    second_pair_offset = 53,
    float_tail = 13,
    general_after_vectors = 29,
    // The seven arguments 1 through 7 leave one register free.
    register_sum = 7 * (7 + 1) / 2,
    // Leave status codes 1 to 10 for Formula-to-C failures.
    byte_pair_failure = 17,
    byte_quad_failure,
    bytes8_failure,
    bytes16_failure,
    bytes32_failure,
    bytes64_failure,
    half_pair_failure,
    fields_failure,
    stack_failure,
    vector_bank_failure,
};

#define BYTE_VECTOR(count)                                                     \
    typedef uint8_t Bytes##count __attribute__((ext_vector_type(count)));       \
    extern Bytes##count formula_bytes##count(uint64_t, Bytes##count, uint64_t);   \
    Bytes##count c_bytes##count(uint64_t lead, Bytes##count input, uint64_t tail) \
    {                                                                          \
        return input + (uint8_t)(lead_weight * lead + tail);                    \
    }                                                                          \
    static Bytes##count pattern##count(uint8_t delta)                          \
    {                                                                          \
        Bytes##count result;                                                   \
        for (unsigned lane = 0; lane < count; ++lane)                           \
            result[lane] = (uint8_t)(first_byte + byte_step * lane + delta);     \
        return result;                                                         \
    }                                                                          \
    static bool matches##count(Bytes##count result, uint8_t delta)              \
    {                                                                          \
        Bytes##count expected = pattern##count(delta);                          \
        for (unsigned lane = 0; lane < count; ++lane)                           \
            if (result[lane] != expected[lane])                                 \
                return false;                                                  \
        return true;                                                           \
    }

BYTE_VECTOR(2)
BYTE_VECTOR(4)
BYTE_VECTOR(8)
BYTE_VECTOR(16)
BYTE_VECTOR(32)
BYTE_VECTOR(64)

typedef uint16_t Halves2 __attribute__((ext_vector_type(2)));
typedef struct { Bytes2 first, second; Bytes4 third; } SmallFields;
typedef struct { Bytes8 first, second; } Pair8;
typedef struct { Bytes16 first, second; } Pair16;

extern Halves2 formula_halves2(uint64_t, Halves2, uint64_t);
extern SmallFields formula_small_fields(SmallFields, uint8_t);
extern bool formula_stack(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                          Bytes2, uint8_t, Bytes2, Bytes4, SmallFields, uint8_t);
extern Pair16 formula_vector_bank(double, double, double, double, double, double, double,
                                  Pair8, Pair16, Bytes8, Bytes16, float, uint64_t);
extern int32_t formula_call_c(void);

Halves2 c_halves2(uint64_t lead, Halves2 input, uint64_t tail)
{
    return input + (uint16_t)(lead_weight * lead + tail);
}

SmallFields c_small_fields(SmallFields input, uint8_t tail)
{
    return (SmallFields){input.first + tail, input.second + tail, input.third + tail};
}

bool c_stack(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f, uint64_t g,
             Bytes2 last_register, uint8_t prefix, Bytes2 two, Bytes4 four, SmallFields fields, uint8_t tail)
{
    return a + b + c + d + e + f + g == register_sum && matches2(last_register, last_register_offset)
           && prefix == stack_prefix && matches2(two, 0) && matches4(four, 0)
           && matches2(fields.first, 0) && matches2(fields.second, field_offset)
           && matches4(fields.third, 0) && tail == stack_tail;
}

Pair16 c_vector_bank(double a, double b, double c, double d, double e, double f, double g,
                     Pair8 first, Pair16 second, Bytes8 eight, Bytes16 sixteen, float tail, uint64_t general)
{
    if (a + b + c + d + e + f + g != register_sum
        || !matches8(first.first, 0) || !matches8(first.second, second_pair_offset))
        return (Pair16){0};
    if (!matches8(eight, last_register_offset) || !matches16(sixteen, field_offset))
        return (Pair16){0};
    return (Pair16){second.first + (uint8_t)tail, second.second + (uint8_t)general};
}

static int call_formula(void)
{
    if (!matches2(formula_bytes2(register_lead, pattern2(0), register_tail), register_delta))
        return byte_pair_failure;
    if (!matches4(formula_bytes4(register_lead, pattern4(0), register_tail), register_delta))
        return byte_quad_failure;
    if (!matches8(formula_bytes8(register_lead, pattern8(0), register_tail), register_delta))
        return bytes8_failure;
    if (!matches16(formula_bytes16(register_lead, pattern16(0), register_tail), register_delta))
        return bytes16_failure;
    if (!matches32(formula_bytes32(register_lead, pattern32(0), register_tail), register_delta))
        return bytes32_failure;
    if (!matches64(formula_bytes64(register_lead, pattern64(0), register_tail), register_delta))
        return bytes64_failure;

    Halves2 halves = formula_halves2(register_lead, (Halves2){first_half, second_half}, register_tail);
    if (halves[0] != first_half + register_delta || halves[1] != second_half + register_delta)
        return half_pair_failure;

    SmallFields input = {pattern2(0), pattern2(field_offset), pattern4(0)};
    SmallFields fields = formula_small_fields(input, field_tail);
    if (!matches2(fields.first, field_tail) || !matches2(fields.second, field_offset + field_tail)
        || !matches4(fields.third, field_tail))
        return fields_failure;
    if (!formula_stack(1, 2, 3, 4, 5, 6, 7, pattern2(last_register_offset), stack_prefix,
                       pattern2(0), pattern4(0), input, stack_tail))
        return stack_failure;
    Pair8 first = {pattern8(0), pattern8(second_pair_offset)};
    Pair16 second = {pattern16(0), pattern16(second_pair_offset)};
    Pair16 pair = formula_vector_bank(1, 2, 3, 4, 5, 6, 7, first, second,
                                      pattern8(last_register_offset), pattern16(field_offset),
                                      float_tail, general_after_vectors);
    if (!matches16(pair.first, float_tail) || !matches16(pair.second, second_pair_offset + general_after_vectors))
        return vector_bank_failure;
    return 0;
}

int main(void)
{
    int from_formula = formula_call_c();
    int from_c = call_formula();
    return from_formula == 0 ? from_c : from_formula;
}
