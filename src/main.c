#include "program.h"
#include "runner.h"
#include "system.h"

int test_run(Text folder);

static Output standard_output = {.stream = SYSTEM_OUT};
static Output standard_error = {.stream = SYSTEM_ERROR};

void fault_stop(const char *file, int line, const char *what) {
    output_c(&standard_error, "formula: fault of the compiler at ");
    output_c(&standard_error, file);
    output_c(&standard_error, ":");
    output_u64(&standard_error, (u64)line);
    output_c(&standard_error, ": ");
    output_c(&standard_error, what);
    output_c(&standard_error, "\n");
    output_flush(&standard_error);
    system_exit(3);
}

static int usage(void) {
    output_c(&standard_error,
             "usage: formula test <folder>\n"
             "       formula run <file> [procedure] [integer arguments]\n"
             "       formula code <file>\n"
             "       formula measure <file>\n");
    output_flush(&standard_error);
    return 2;
}

static bool integer_argument(Text text, i64 *value) {
    bool negative = text.count > 0 && text.bytes[0] == '-';
    u64 i = negative ? 1 : 0;
    if (i == text.count) return false;
    u64 result = 0;
    for (; i < text.count; i++) {
        u8 c = text.bytes[i];
        if (c < '0' || c > '9') return false;
        result = result * 10 + (u64)(c - '0');
    }
    *value = negative ? (i64)((u64)0 - result) : (i64)result;
    return true;
}

static bool program_read(Arena *arena, Arena *scratch, Text path, Program *program) {
    Text text;
    if (!system_file_read(arena, path, &text)) {
        output_c(&standard_error, "formula: cannot read the file ");
        output_text(&standard_error, path);
        output_c(&standard_error, "\n");
        return false;
    }
    return compile(arena, scratch, path, text, &standard_error, program);
}

static int command_run(Arena *arena, Arena *scratch, int count, Text *arguments) {
    if (count < 1) return usage();
    Program program;
    if (!program_read(arena, scratch, arguments[0], &program)) return 1;
    Text name = count >= 2 ? arguments[1] : TEXT("main");
    u32 procedure = procedure_find(&program, name);
    if (procedure == 0xFFFFFFFFu) {
        output_c(&standard_error, "formula: the program has no procedure ");
        output_text(&standard_error, name);
        output_c(&standard_error, "\n");
        return 1;
    }
    i64 values[PARAMETER_MOST] = {0};
    u32 given = count >= 2 ? (u32)count - 2 : 0;
    if (given != program.parameter_counts[procedure]) {
        output_c(&standard_error, "formula: the procedure takes ");
        output_u64(&standard_error, program.parameter_counts[procedure]);
        output_c(&standard_error, " arguments\n");
        return 1;
    }
    for (u32 i = 0; i < given; i++) {
        if (!integer_argument(arguments[2 + i], &values[i])) {
            output_c(&standard_error, "formula: an argument is not an integer\n");
            return 1;
        }
    }
    i64 result;
    if (!run(&program, procedure, values, &result)) {
        output_c(&standard_error, "formula: the system refused executable memory\n");
        return 1;
    }
    output_i64(&standard_output, result);
    output_c(&standard_output, "\n");
    return 0;
}

static void measure_line(const char *phase, u64 nanoseconds, u64 lines) {
    output_c(&standard_output, phase);
    output_c(&standard_output, ": ");
    output_u64(&standard_output, nanoseconds / 1000);
    output_c(&standard_output, " us, ");
    output_u64(&standard_output, nanoseconds == 0 ? 0 : lines * 1000000000u / nanoseconds);
    output_c(&standard_output, " lines per second\n");
}

// The time of each phase on one thread, for the measures of ROADMAP.md.
static int command_measure(Arena *arena, Arena *scratch, int count, Text *arguments) {
    if (count != 1) return usage();
    Program program;
    memset(&program, 0, sizeof(program));
    program.source.path = arguments[0];
    program.source.diagnostics = &standard_error;
    u64 t0 = system_clock_nanoseconds();
    if (!system_file_read(arena, arguments[0], &program.source.text)) return usage();
    u64 t1 = system_clock_nanoseconds();
    if (!lex(arena, &program.source)) return 1;
    u64 t2 = system_clock_nanoseconds();
    if (!parse(arena, &program.source)) return 1;
    u64 t3 = system_clock_nanoseconds();
    if (!check(arena, &program)) return 1;
    u64 t4 = system_clock_nanoseconds();
    if (!generate(arena, scratch, &program)) return 1;
    u64 t5 = system_clock_nanoseconds();
    u64 lines = 0;
    for (u64 i = 0; i < program.source.text.count; i++) lines += program.source.text.bytes[i] == '\n';
    output_c(&standard_output, "lines: ");
    output_u64(&standard_output, lines);
    output_c(&standard_output, ", tokens: ");
    output_u64(&standard_output, program.source.token_count);
    output_c(&standard_output, ", nodes: ");
    output_u64(&standard_output, program.source.node_count);
    output_c(&standard_output, ", code bytes: ");
    output_u64(&standard_output, program.code_size);
    output_c(&standard_output, "\n");
    measure_line("read", t1 - t0, lines);
    measure_line("lex", t2 - t1, lines);
    measure_line("parse", t3 - t2, lines);
    measure_line("check", t4 - t3, lines);
    measure_line("generate", t5 - t4, lines);
    measure_line("lex to generate", t5 - t1, lines);
    return 0;
}

static int command_code(Arena *arena, Arena *scratch, int count, Text *arguments) {
    if (count != 1) return usage();
    Program program;
    if (!program_read(arena, scratch, arguments[0], &program)) return 1;
    for (u32 i = 0; i < program.procedure_count; i++) {
        output_text(&standard_output, procedure_name(&program, i));
        output_c(&standard_output, ":");
        for (u32 b = program.code_starts[i]; b < program.code_ends[i]; b++) {
            output_c(&standard_output, " ");
            output_hex_byte(&standard_output, program.code[b]);
        }
        output_c(&standard_output, "\n");
    }
    return 0;
}

int formula_main(int argument_count, char **argument_values) {
    if (argument_count < 2) return usage();
    Text arguments[64];
    int count = argument_count - 1 < 64 ? argument_count - 1 : 64;
    for (int i = 0; i < count; i++) arguments[i] = text_of_c(argument_values[i + 1]);

    int code;
    if (text_equal(arguments[0], TEXT("test")) && count == 2) {
        code = test_run(arguments[1]);
    } else {
        Arena arena;
        Arena scratch;
        if (!arena_create(&arena, (u64)1 << 36) || !arena_create(&scratch, (u64)1 << 34)) {
            output_c(&standard_error, "formula: the system refused to reserve memory\n");
            output_flush(&standard_error);
            return 1;
        }
        if (text_equal(arguments[0], TEXT("run"))) {
            code = command_run(&arena, &scratch, count - 1, arguments + 1);
        } else if (text_equal(arguments[0], TEXT("measure"))) {
            code = command_measure(&arena, &scratch, count - 1, arguments + 1);
        } else if (text_equal(arguments[0], TEXT("code"))) {
            code = command_code(&arena, &scratch, count - 1, arguments + 1);
        } else {
            code = usage();
        }
    }
    output_flush(&standard_output);
    output_flush(&standard_error);
    return code;
}
