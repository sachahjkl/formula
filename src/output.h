// Buffered text for the standard output and for diagnostics.
#ifndef FORMULA_OUTPUT_H
#define FORMULA_OUTPUT_H

#include "base.h"

typedef struct Output {
    u8 bytes[4096];
    u64 count;
    int stream;
} Output;

void output_text(Output *output, Text text);
void output_c(Output *output, const char *text);
void output_u64(Output *output, u64 value);
void output_i64(Output *output, i64 value);
void output_hex_byte(Output *output, u8 value);
void output_flush(Output *output);

#endif
