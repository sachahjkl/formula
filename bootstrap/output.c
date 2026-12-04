#include "output.h"
#include "system.h"

static void output_raw_bytes(Output *output, const u8 *bytes, u64 count) {
    for (u64 i = 0; i < count; i++) {
        if (output->count == sizeof(output->bytes)) {
            if (output->stream < 0) break;
            output_flush(output);
        }
        output->bytes[output->count++] = bytes[i];
    }
}

static const char *output_ansi_sequence(Output_Style style) {
    const char *result = "";
    switch (style) {
    case OUTPUT_PLAIN:    result = "\x1b[0m";    break;
    case OUTPUT_HEADING:  result = "\x1b[1m";    break;
    case OUTPUT_ACCENT:   result = "\x1b[1;31m"; break;
    case OUTPUT_COMMAND:  result = "\x1b[1;36m"; break;
    case OUTPUT_MUTED:    result = "\x1b[2m";    break;
    case OUTPUT_LOCATION: result = "\x1b[1m";    break;
    case OUTPUT_ERROR:    result = "\x1b[1;31m"; break;
    case OUTPUT_SUCCESS:  result = "\x1b[1;32m"; break;
    }
    return result;
}

static void output_run_commit(Output *output) {
    if (output->format == OUTPUT_FORMAT_RUNS && output->active_style != OUTPUT_PLAIN &&
        output->runs != NULL && output->run_count < output->run_capacity &&
        output->total_written > output->run_start) {
        Output_Run run = {output->run_start, output->total_written - output->run_start, output->active_style};
        output->runs[output->run_count++] = run;
    }
}

void output_format_select(Output *output, Output_Format format) {
    output->format = format;
    output->active_style = OUTPUT_PLAIN;
}

void output_runs_attach(Output *output, Output_Run *runs, u32 capacity) {
    output->format = OUTPUT_FORMAT_RUNS;
    output->runs = runs;
    output->run_count = 0;
    output->run_capacity = capacity;
    output->total_written = 0;
    output->run_start = 0;
    output->active_style = OUTPUT_PLAIN;
}

void output_style_begin(Output *output, Output_Style style) {
    if (output->active_style != style) {
        if (output->format == OUTPUT_FORMAT_RUNS) {
            output_run_commit(output);
            output->run_start = output->total_written;
        } else if (output->format == OUTPUT_FORMAT_ANSI) {
            Text code = text_of_c(output_ansi_sequence(style));
            output_raw_bytes(output, code.bytes, code.count);
        }
        output->active_style = style;
    }
}

void output_style_end(Output *output) {
    if (output->active_style != OUTPUT_PLAIN) {
        if (output->format == OUTPUT_FORMAT_RUNS) {
            output_run_commit(output);
            output->run_start = output->total_written;
        } else if (output->format == OUTPUT_FORMAT_ANSI) {
            Text reset = TEXT("\x1b[0m");
            output_raw_bytes(output, reset.bytes, reset.count);
        }
        output->active_style = OUTPUT_PLAIN;
    }
}

void output_styled(Output *output, Output_Style style, const char *text) {
    output_style_begin(output, style);
    output_c(output, text);
    output_style_end(output);
}

void output_styled_text(Output *output, Output_Style style, Text text) {
    output_style_begin(output, style);
    output_text(output, text);
    output_style_end(output);
}

void output_flush(Output *output) {
    // An output with no stream keeps its bytes in memory, for the tests.
    if (output->stream >= 0) {
        if (output->count > 0) {
            system_write(output->stream, (Text){output->bytes, output->count});
            output->count = 0;
        }
    }
}

void output_text(Output *output, Text text) {
    output_raw_bytes(output, text.bytes, text.count);
    output->total_written += text.count;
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
