#include "program.h"
#include "runner.h"
#include "system.h"

int test_run(Text folder);
void ir_print(Arena *arena, Program *program, u32 procedure, Output *out);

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
             "       formula measure <file>\n"
             "       formula ir <file> [procedure]\n");
    return 2;
}

static bool integer_argument(Text text, i64 *value) {
    bool negative = text.count > 0 && text.bytes[0] == '-';
    u64 i = negative ? 1 : 0;
    bool result = i < text.count;
    u64 magnitude = 0;
    for (; i < text.count && result; i++) {
        u8 c = text.bytes[i];
        if (c < '0' || c > '9') result = false;
        else magnitude = magnitude * 10 + (u64)(c - '0');
    }
    *value = negative ? (i64)((u64)0 - magnitude) : (i64)magnitude;
    return result;
}

static bool program_read(Arena *arena, Text path, Program *program) {
    Text text;
    bool result = system_file_read(arena, path, &text);
    if (!result) {
        output_c(&standard_error, "formula: cannot read the file ");
        output_text(&standard_error, path);
        output_c(&standard_error, "\n");
    } else {
        result = compile(arena, path, text, &standard_error, program);
    }
    return result;
}

static int command_run(Arena *arena, int count, Text *arguments) {
    int result = 1;
    Program program;
    if (count < 1) {
        result = usage();
    } else if (program_read(arena, arguments[0], &program)) {
        Text name = count >= 2 ? arguments[1] : TEXT("main");
        u32 procedure = procedure_find(&program, name);
        i64 values[6] = {0, 0, 0, 0, 0, 0};
        u32 given = count >= 2 ? (u32)count - 2 : 0;
        u32 parameter_count = procedure != NO_PROCEDURE ? program.types.field_counts[program.procedure_types[procedure]] : 0;
        bool arguments_ok = true;
        for (u32 i = 0; i < given && i < 6; i++) {
            if (!integer_argument(arguments[2 + i], &values[i])) arguments_ok = false;
        }
        i64 value;
        if (procedure == NO_PROCEDURE) {
            output_c(&standard_error, "formula: the program has no procedure ");
            output_text(&standard_error, name);
            output_c(&standard_error, "\n");
        } else if (given != parameter_count || given > 6) {
            output_c(&standard_error, "formula: the procedure takes ");
            output_u64(&standard_error, parameter_count);
            output_c(&standard_error, " arguments\n");
        } else if (!arguments_ok) {
            output_c(&standard_error, "formula: an argument is not an integer\n");
        } else if (!run(&program, procedure, values, &value)) {
            output_c(&standard_error, "formula: the system refused executable memory\n");
        } else {
            output_i64(&standard_output, value);
            output_c(&standard_output, "\n");
            result = 0;
        }
    }
    return result;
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
static int command_measure(Arena *arena, int count, Text *arguments) {
    int result = 1;
    Program program;
    memset(&program, 0, sizeof(program));
    program.source.diagnostics = &standard_error;
    if (count != 1) {
        result = usage();
    } else {
        program.source.path = arguments[0];
        u64 t0 = system_clock_nanoseconds();
        bool ok = system_file_read(arena, arguments[0], &program.source.text);
        u64 t1 = system_clock_nanoseconds();
        ok = ok && lex(arena, &program.source);
        u64 t2 = system_clock_nanoseconds();
        ok = ok && parse(arena, &program.source);
        u64 t3 = system_clock_nanoseconds();
        ok = ok && check(arena, &program);
        u64 t4 = system_clock_nanoseconds();
        ok = ok && generate(arena, &program);
        u64 t5 = system_clock_nanoseconds();
        if (ok) {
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
            result = 0;
        }
    }
    return result;
}

static int command_code(Arena *arena, int count, Text *arguments) {
    int result = 1;
    Program program;
    if (count != 1) {
        result = usage();
    } else if (program_read(arena, arguments[0], &program)) {
        for (u32 i = 0; i < program.procedure_count; i++) {
            output_text(&standard_output, procedure_name(&program, i));
            output_c(&standard_output, ":");
            for (u32 b = program.code_starts[i]; b < program.code_ends[i]; b++) {
                output_c(&standard_output, " ");
                output_hex_byte(&standard_output, program.code[b]);
            }
            output_c(&standard_output, "\n");
        }
        result = 0;
    }
    return result;
}

static int command_ir(Arena *arena, int count, Text *arguments) {
    int result = 1;
    Program program;
    if (count < 1) {
        result = usage();
    } else if (program_read(arena, arguments[0], &program)) {
        for (u32 i = 0; i < program.procedure_count; i++) {
            if (count < 2 || text_equal(procedure_name(&program, i), arguments[1])) ir_print(arena, &program, i, &standard_output);
        }
        result = 0;
    }
    return result;
}

int formula_main(int argument_count, char **argument_values) {
    int result = 2;
    static Thread_Context main_thread;
    Text arguments[64];
    int count = argument_count - 1 < 64 ? argument_count - 1 : 64;
    for (int i = 0; i < count; i++) arguments[i] = text_of_c(argument_values[i + 1]);
    Arena arena;
    if (!thread_context_create(&main_thread) || !arena_create(&arena, (u64)1 << 36)) {
        output_c(&standard_error, "formula: the system refused to reserve memory\n");
        result = 1;
    } else {
        thread_context_select(&main_thread);
        if (count < 1) result = usage();
        else if (text_equal(arguments[0], TEXT("test")) && count == 2) result = test_run(arguments[1]);
        else if (text_equal(arguments[0], TEXT("run"))) result = command_run(&arena, count - 1, arguments + 1);
        else if (text_equal(arguments[0], TEXT("measure"))) result = command_measure(&arena, count - 1, arguments + 1);
        else if (text_equal(arguments[0], TEXT("code"))) result = command_code(&arena, count - 1, arguments + 1);
        else if (text_equal(arguments[0], TEXT("ir"))) result = command_ir(&arena, count - 1, arguments + 1);
        else result = usage();
    }
    output_flush(&standard_output);
    output_flush(&standard_error);
    return result;
}
