#include "output.h"
#include "system.h"

void output_flush(Output *output) {
    // An output with no stream keeps its bytes in memory, for the tests.
    if (output->stream < 0) return;
    system_write(output->stream, (Text){output->bytes, output->count});
    output->count = 0;
}

void output_text(Output *output, Text text) {
    for (u64 i = 0; i < text.count; i++) {
        if (output->count == sizeof(output->bytes)) {
            if (output->stream < 0) return;
            output_flush(output);
        }
        output->bytes[output->count++] = text.bytes[i];
    }
}

void output_c(Output *output, const char *text) {
    output_text(output, text_of_c(text));
}

void output_u64(Output *output, u64 value) {
    u8 digits[20];
    u64 count = 0;
    do {
        digits[19 - count] = (u8)('0' + value % 10);
        value /= 10;
        count++;
    } while (value != 0);
    output_text(output, (Text){digits + 20 - count, count});
}

void output_i64(Output *output, i64 value) {
    if (value < 0) {
        output_c(output, "-");
        output_u64(output, (u64)0 - (u64)value);
    } else {
        output_u64(output, (u64)value);
    }
}

void output_hex_byte(Output *output, u8 value) {
    static const char digits[] = "0123456789abcdef";
    u8 pair[2] = {(u8)digits[value >> 4], (u8)digits[value & 15]};
    output_text(output, (Text){pair, 2});
}
