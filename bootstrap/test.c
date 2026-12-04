// The tests of the compiler are formula files. Each file says what it
// expects in comments that start a line:
//   // run: name(1, -2) == 3      the call gives the value
//   // code: name: b8 2a 00 00 00 c3      the machine code of the procedure
//   // release code: name: b8 2a 00 00 00 c3      the same in the release mode
//   // error: 2:29: this name is not declared      a diagnostic holds the text
// A file with an error line must not compile; a file with no such line must.
#include "program.h"
#include "runner.h"
#include "system.h"

static bool contains(Text haystack, Text needle) {
    if (needle.count > haystack.count) return false;
    for (u64 i = 0; i + needle.count <= haystack.count; i++) {
        if (memcmp(haystack.bytes + i, needle.bytes, needle.count) == 0) return true;
    }
    return false;
}

static bool starts_with(Text text, Text prefix) {
    return text.count >= prefix.count && memcmp(text.bytes, prefix.bytes, prefix.count) == 0;
}

static Text text_after(Text text, u64 count) {
    return (Text){text.bytes + count, text.count - count};
}

static Text trim(Text text) {
    while (text.count > 0 && (text.bytes[0] == ' ' || text.bytes[0] == '\t')) text = text_after(text, 1);
    while (text.count > 0 && (text.bytes[text.count - 1] == ' ' || text.bytes[text.count - 1] == '\t' || text.bytes[text.count - 1] == '\r')) text.count--;
    return text;
}

static bool integer_parse(Text text, i64 *value) {
    text = trim(text);
    bool negative = text.count > 0 && text.bytes[0] == '-';
    if (negative) text = text_after(text, 1);
    if (text.count == 0) return false;
    u64 result = 0;
    for (u64 i = 0; i < text.count; i++) {
        u8 c = text.bytes[i];
        if (c < '0' || c > '9') return false;
        result = result * 10 + (u64)(c - '0');
    }
    *value = negative ? (i64)((u64)0 - result) : (i64)result;
    return true;
}

typedef struct Test_File {
    Output *report;
    Text path;
    Text folder;
    const Collections *collections;
    u32 failures;
} Test_File;

static void failure(Test_File *t, Text line, const char *what) {
    t->failures++;
    output_styled(t->report, OUTPUT_ERROR, "FAIL");
    output_c(t->report, " ");
    output_styled_text(t->report, OUTPUT_LOCATION, t->path);
    output_c(t->report, ": ");
    output_text(t->report, line);
    output_c(t->report, ": ");
    output_c(t->report, what);
    output_c(t->report, "\n");
}

// "name(1, 2) == 3"
static void check_run(Test_File *t, Program *program, Text line, Text expectation) {
    u64 open = 0;
    while (open < expectation.count && expectation.bytes[open] != '(') open++;
    u64 close = open;
    while (close < expectation.count && expectation.bytes[close] != ')') close++;
    if (close >= expectation.count) {
        failure(t, line, "the run line has no call");
        return;
    }
    Text name = trim((Text){expectation.bytes, open});
    i64 arguments[6] = {0};
    u32 argument_count = 0;
    Text inside = (Text){expectation.bytes + open + 1, close - open - 1};
    while (trim(inside).count > 0) {
        u64 comma = 0;
        while (comma < inside.count && inside.bytes[comma] != ',') comma++;
        if (argument_count == 6 || !integer_parse((Text){inside.bytes, comma}, &arguments[argument_count])) {
            failure(t, line, "an argument is not an integer, or there are more than 6");
            return;
        }
        argument_count++;
        inside = comma < inside.count ? text_after(inside, comma + 1) : (Text){inside.bytes + inside.count, 0};
    }
    Text rest = trim(text_after(expectation, close + 1));
    i64 expected;
    if (!starts_with(rest, TEXT("==")) || !integer_parse(text_after(rest, 2), &expected)) {
        failure(t, line, "the run line has no '== value'");
        return;
    }
    u32 procedure = procedure_find(program, name);
    if (procedure == NO_PROCEDURE) {
        failure(t, line, "the procedure does not exist");
        return;
    }
    if (program->types.field_counts[program->procedure_types[procedure]] != argument_count) {
        failure(t, line, "the count of arguments is not the count of parameters");
        return;
    }
    i64 result;
    if (!run(program, procedure, arguments, &result)) {
        failure(t, line, "the system refused executable memory");
        return;
    }
    if (result != expected) {
        failure(t, line, "the result is another value");
        output_c(t->report, "    result: ");
        output_i64(t->report, result);
        output_c(t->report, "\n");
    }
}

// "name: b8 2a 00 00 00 c3"
static void check_code(Test_File *t, Arena *arena, Program *program, Text line, Text expectation) {
    u64 colon = 0;
    while (colon < expectation.count && expectation.bytes[colon] != ':') colon++;
    if (colon == expectation.count) {
        failure(t, line, "the code line has no ':'");
        return;
    }
    u32 procedure = procedure_find(program, trim((Text){expectation.bytes, colon}));
    if (procedure == NO_PROCEDURE) {
        failure(t, line, "the procedure does not exist");
        return;
    }
    Output *code = ARENA_PUSH_ARRAY(arena, Output, 1);
    code->stream = -1;
    for (u32 b = program->code_starts[procedure]; b < program->code_ends[procedure]; b++) {
        if (b > program->code_starts[procedure]) output_c(code, " ");
        output_hex_byte(code, program->code[b]);
    }
    if (!text_equal((Text){code->bytes, code->count}, trim(text_after(expectation, colon + 1)))) {
        failure(t, line, "the machine code is other bytes");
        output_c(t->report, "    code: ");
        output_text(t->report, (Text){code->bytes, code->count});
        output_c(t->report, "\n");
    }
}

static void test_file(Test_File *t, Arena *arena, Text text) {
    Output *diagnostics = ARENA_PUSH_ARRAY(arena, Output, 1);
    diagnostics->stream = -1;
    // The programs live in the arena: a Program holds the tables of 65,536
    // files, and two of them on the stack passed it in the -O2 build.
    Program *program = ARENA_PUSH_ARRAY(arena, Program, 1);
    // The folder of the tests is the collection "tests", plus the compiler's
    // collections (including the built-in "formula" standard library).
    Compile_Options options = {0};
    options.collections.names[0] = TEXT("tests");
    options.collections.paths[0] = t->folder;
    options.collections.count = 1;
    if (t->collections != NULL) {
        for (u32 i = 0; i < t->collections->count && options.collections.count < COLLECTION_MOST; i++) {
            options.collections.names[options.collections.count] = t->collections->names[i];
            options.collections.paths[options.collections.count] = t->collections->paths[i];
            options.collections.count++;
        }
    }
    bool compiled = compile(arena, t->path, &options, diagnostics, program);
    Text said = {diagnostics->bytes, diagnostics->count};

    bool expects_error = false;
    bool skip_run_on_host = false;
    u32 directives = 0;
    Text rest = text;
    while (rest.count > 0) {
        u64 end = 0;
        while (end < rest.count && rest.bytes[end] != '\n') end++;
        Text line = trim((Text){rest.bytes, end});
        rest = end < rest.count ? text_after(rest, end + 1) : (Text){rest.bytes + rest.count, 0};
        if (starts_with(line, TEXT("// host:"))) {
#if defined(_WIN32)
            if (text_equal(trim(text_after(line, 8)), TEXT("linux"))) skip_run_on_host = true;
#endif
        } else if (starts_with(line, TEXT("// error:"))) {
            expects_error = true;
            directives++;
            if (!contains(said, trim(text_after(line, 9)))) failure(t, line, "no diagnostic holds this text");
        } else if (starts_with(line, TEXT("// run:"))) {
            directives++;
            if (compiled && !skip_run_on_host) check_run(t, program, line, trim(text_after(line, 7)));
        } else if (starts_with(line, TEXT("// code:"))) {
            directives++;
            if (compiled) check_code(t, arena, program, line, trim(text_after(line, 8)));
        } else if (starts_with(line, TEXT("// release code:"))) {
            // Checked on the program of the release mode, below.
            directives++;
        }
    }
    if (directives == 0) failure(t, TEXT("(file)"), "the file says nothing to check");
    if (expects_error && compiled) failure(t, TEXT("(file)"), "the file compiled, and an error was expected");
    if (!expects_error && !compiled) failure(t, TEXT("(file)"), "the file did not compile");
    if (t->failures > 0 && said.count > 0) output_text(t->report, said);
    source_destroy(&program->source);
    arena_destroy(&program->rodata);
    arena_destroy(&program->data);
    // The release mode: the same file, the same results of each run line.
    if (compiled && !expects_error) {
        Compile_Options release = options;
        release.release = true;
        Program *optimized = ARENA_PUSH_ARRAY(arena, Program, 1);
        diagnostics->count = 0;
        if (!compile(arena, t->path, &release, diagnostics, optimized)) {
            failure(t, TEXT("(file)"), "the file did not compile in the release mode");
            output_text(t->report, (Text){diagnostics->bytes, diagnostics->count});
        } else {
            Text lines = text;
            while (lines.count > 0) {
                u64 end = 0;
                while (end < lines.count && lines.bytes[end] != '\n') end++;
                Text line = trim((Text){lines.bytes, end});
                lines = end < lines.count ? text_after(lines, end + 1) : (Text){lines.bytes + lines.count, 0};
                if (starts_with(line, TEXT("// run:")) && !skip_run_on_host) check_run(t, optimized, line, trim(text_after(line, 7)));
                if (starts_with(line, TEXT("// release code:"))) check_code(t, arena, optimized, line, trim(text_after(line, 16)));
            }
        }
        source_destroy(&optimized->source);
        arena_destroy(&optimized->rodata);
        arena_destroy(&optimized->data);
    }
}

static Text parent_folder_of(Text path) {
    u64 slash = path.count;
    while (slash > 0 && path.bytes[slash - 1] != '/' && path.bytes[slash - 1] != '\\') slash--;
    Text result = slash > 1 ? (Text){path.bytes, slash - 1} : TEXT(".");
    return result;
}

static bool has_formula_extension(Text path) {
    bool result = path.count >= 4 && memcmp(path.bytes + path.count - 3, ".fm", 3) == 0;
    return result;
}

static bool test_run_single(Output *report, Text path, const Collections *collections) {
    Arena arena;
    if (!arena_create(&arena, (u64)1 << 34)) fault_stop(__FILE__, __LINE__, "the system refused to reserve memory");
    Test_File t = {report, path, parent_folder_of(path), collections, 0};
    Text text;
    if (!system_file_read(&arena, t.path, &text)) {
        failure(&t, TEXT("(file)"), "cannot read the file");
    } else {
        test_file(&t, &arena, text);
    }
    bool passed = t.failures == 0;
    arena_destroy(&arena);
    output_flush(report);
    return passed;
}

int test_run(Text target, Output_Format format, const Collections *collections) {
    Output report = {.stream = SYSTEM_OUT};
    output_format_select(&report, format);
    Arena names_arena;
    Arena arena;
    int result = 1;
    if (has_formula_extension(target)) {
        bool passed = test_run_single(&report, target, collections);
        output_style_begin(&report, passed ? OUTPUT_SUCCESS : OUTPUT_ERROR);
        output_u64(&report, passed ? 1 : 0);
        output_c(&report, " of 1 test files pass");
        output_style_end(&report);
        output_c(&report, "\n");
        output_flush(&report);
        result = passed ? 0 : 1;
    } else if (!arena_create(&names_arena, (u64)1 << 30)) {
        output_styled(&report, OUTPUT_ERROR, "error:");
        output_c(&report, " formula test: the system refused to reserve memory\n");
        output_flush(&report);
    } else {
        Text *names;
        u32 count;
        if (!system_folder_list(&names_arena, target, &names, &count)) {
            output_styled(&report, OUTPUT_ERROR, "error:");
            output_c(&report, " formula test: cannot read ");
            output_text(&report, target);
            output_c(&report, "\n");
            output_flush(&report);
        } else {
            u32 files = 0;
            u32 failed_files = 0;
            for (u32 i = 0; i < count; i++) {
                Text name = names[i];
                if (!has_formula_extension(name)) continue;
                // A fresh arena for each file: its pages come as zero, with no cost.
                if (!arena_create(&arena, (u64)1 << 34)) fault_stop(__FILE__, __LINE__, "the system refused to reserve memory");
                u8 *path_bytes = arena_push(&arena, target.count + 1 + name.count, 1);
                memcpy(path_bytes, target.bytes, target.count);
                path_bytes[target.count] = '/';
                memcpy(path_bytes + target.count + 1, name.bytes, name.count);
                Test_File t = {&report, (Text){path_bytes, target.count + 1 + name.count}, target, collections, 0};
                Text text;
                files++;
                if (!system_file_read(&arena, t.path, &text)) {
                    failure(&t, TEXT("(file)"), "cannot read the file");
                } else {
                    test_file(&t, &arena, text);
                }
                if (t.failures > 0) failed_files++;
                arena_destroy(&arena);
                output_flush(&report);
            }
            bool ok = failed_files == 0 && files > 0;
            output_style_begin(&report, ok ? OUTPUT_SUCCESS : OUTPUT_ERROR);
            output_u64(&report, files - failed_files);
            output_c(&report, " of ");
            output_u64(&report, files);
            output_c(&report, " test files pass");
            output_style_end(&report);
            output_c(&report, "\n");
            output_flush(&report);
            result = ok ? 0 : 1;
        }
        arena_destroy(&names_arena);
    }
    return result;
}
