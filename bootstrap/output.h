// Buffered text for standard output and diagnostics, with a semantic styling
// adapter so callers never embed raw terminal escape codes.
//   OUTPUT_FORMAT_PLAIN: plain UTF-8 text (pipes, files, NO_COLOR, tests)
//   OUTPUT_FORMAT_ANSI:  ANSI SGR sequences for interactive terminals
//   OUTPUT_FORMAT_RUNS:  plain UTF-8 plus structured (offset, length, style) runs
#ifndef FORMULA_OUTPUT_H
#define FORMULA_OUTPUT_H

#include "base.h"

typedef enum Output_Style {
    OUTPUT_PLAIN = 0,
    OUTPUT_HEADING,
    OUTPUT_ACCENT,
    OUTPUT_COMMAND,
    OUTPUT_MUTED,
    OUTPUT_LOCATION,
    OUTPUT_ERROR,
    OUTPUT_SUCCESS,
} Output_Style;

typedef enum Output_Format {
    OUTPUT_FORMAT_PLAIN = 0,
    OUTPUT_FORMAT_ANSI,
    OUTPUT_FORMAT_RUNS,
} Output_Format;

typedef struct Output_Run {
    u64 offset;
    u64 length;
    Output_Style style;
} Output_Run;

typedef struct Output {
    u8 bytes[4096];
    u64 count;
    int stream;
    Output_Format format;
    Output_Style active_style;
    Output_Run *runs;
    u32 run_count;
    u32 run_capacity;
    u64 total_written;
    u64 run_start;
} Output;

void output_format_select(Output *output, Output_Format format);
void output_runs_attach(Output *output, Output_Run *runs, u32 capacity);
void output_style_begin(Output *output, Output_Style style);
void output_style_end(Output *output);
void output_styled(Output *output, Output_Style style, const char *text);
void output_styled_text(Output *output, Output_Style style, Text text);

void output_text(Output *output, Text text);
void output_c(Output *output, const char *text);
void output_u64(Output *output, u64 value);
void output_i64(Output *output, i64 value);
void output_hex_byte(Output *output, u8 value);
void output_flush(Output *output);

#endif
