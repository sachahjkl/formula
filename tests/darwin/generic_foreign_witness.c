#include <stdint.h>

// Use signed and unsigned markers with their high bits set to reveal incorrect extension.
enum { input = -23, byte_marker = 0xa5, half_marker = 0xb6c7 };

// The three providers return distinct values to detect a call to the wrong symbol.
enum { identity_result = 3, plain_result = 5, measure_result = 7 };
static unsigned identity_calls, plain_calls, measure_calls;

extern int32_t entry(int32_t value, uint8_t byte, uint16_t half);

int32_t identity(int32_t value) {
    ++identity_calls;
    return value == input ? identity_result : 0;
}

int32_t plain_link(int32_t value) {
    ++plain_calls;
    return value == input ? plain_result : 0;
}

int32_t measure(int32_t first, int32_t second, int32_t third, int32_t fourth,
                int32_t fifth, int32_t sixth, int32_t seventh, int32_t eighth,
                uint8_t byte, uint16_t half) {
    ++measure_calls;
    if (first != input || second != input || third != input || fourth != input ||
        fifth != input || sixth != input || seventh != input || eighth != input ||
        byte != byte_marker || half != half_marker) return 0;
    return measure_result;
}

int main(void) {
    // Two calls share one inferred instance. Two explicit instances share a link name.
    enum { inferred_calls = 2, explicit_calls = 2 };
    const int32_t expected = inferred_calls * identity_result + plain_result + explicit_calls * measure_result;
    const int32_t result = entry(input, byte_marker, half_marker);
    return result != expected || identity_calls != inferred_calls || plain_calls != 1 || measure_calls != explicit_calls;
}
