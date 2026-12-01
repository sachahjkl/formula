// The tests of the compiler: each one compiles a source in memory, then
// checks its diagnostic, its machine code, or the result of a call.
#include "program.h"
#include "runner.h"
#include "system.h"

typedef struct Test {
    const char *name;
    const char *source;
    const char *procedure;
    i64 arguments[PARAMETER_MOST];
    i64 result;
    // When not NULL: the code of the procedure, as hexadecimal bytes.
    const char *code;
    // When not NULL: the diagnostic must hold this text.
    const char *error;
} Test;

static const Test tests[] = {
    {"a constant", "module t\nmain :: proc() -> i32 { return 42 }\n", "main", {0}, 42, "b8 2a 00 00 00 c3", NULL},
    {"folding at construction", "module t\nmain :: proc() -> i32 {\n\treturn 6 * 7\n}\n", "main", {0}, 42, "b8 2a 00 00 00 c3", NULL},
    {"two parameters", "module t\nadd :: proc(a, b: i64) -> i64 { return a + b }\n", "add", {40, 2}, 42, NULL, NULL},
    {"precedence", "module t\nf :: proc(a, b, c: i64) -> i64 { return (a - b) * 3 + -c }\n", "f", {20, 5, 3}, 42, NULL, NULL},
    {"subtraction keeps its order", "module t\nf :: proc(a, b: int) -> int { return b - a }\n", "f", {50, 8}, -42, NULL, NULL},
    {"a value used two times", "module t\nf :: proc(a: i64) -> i64 { return a * a + a }\n", "f", {6}, 42, NULL, NULL},
    {"i32 wraps", "module t\nf :: proc(a: i32) -> i32 { return a + 1 }\n", "f", {2147483647}, -2147483648L, NULL, NULL},
    {"u8 wraps", "module t\nf :: proc() -> u8 { return 200 + 100 }\n", "f", {0}, 44, NULL, NULL},
    {"a negative constant", "module t\nf :: proc() -> i64 { return -42 }\n", "f", {0}, -42, "48 c7 c0 d6 ff ff ff c3", NULL},
    {"a large constant", "module t\nf :: proc() -> u64 { return 0x1_0000_0000 }\n", "f", {0}, 0x100000000L, "48 b8 00 00 00 00 01 00 00 00 c3", NULL},
    {"comments", "module t // a\n/* b /* nested */ */\nf :: proc() -> int { return 1 } // c\n", "f", {0}, 1, NULL, NULL},
    {"no module", "f :: proc() -> int { return 1 }\n", NULL, {0}, 0, NULL, "a file starts with 'module'"},
    {"an unknown name", "module t\nf :: proc() -> int { return x }\n", NULL, {0}, 0, NULL, "t.fm:2:29: this name is not declared"},
    {"an unknown type", "module t\nf :: proc() -> f99 { return 1 }\n", NULL, {0}, 0, NULL, "this type is unknown"},
    {"a literal past its type", "module t\nf :: proc() -> i8 { return 128 }\n", NULL, {0}, 0, NULL, "does not fit in the type"},
    {"the least i8", "module t\nf :: proc() -> i8 { return -128 }\n", "f", {0}, -128, NULL, NULL},
    {"a missing return", "module t\nf :: proc() -> int { }\n", NULL, {0}, 0, NULL, "must end with a return"},
    {"code after a return", "module t\nf :: proc() -> int {\n\treturn 1\n\treturn 2\n}\n", NULL, {0}, 0, NULL, "never runs"},
    {"two parameters with one name", "module t\nf :: proc(a, a: int) -> int { return a }\n", NULL, {0}, 0, NULL, "two parameters have this name"},
    {"two procedures with one name", "module t\nf :: proc() -> int { return 1 }\ng :: proc() -> int { return 2 }\nf :: proc() -> int { return 3 }\n", NULL, {0}, 0, NULL, "t.fm:4:1: a declaration has this name already"},
    {"a statement on one line", "module t\nf :: proc() -> int { return 1 2 }\n", NULL, {0}, 0, NULL, "expected the end of the statement"},
};

static bool contains(Text haystack, Text needle) {
    if (needle.count > haystack.count) return false;
    for (u64 i = 0; i + needle.count <= haystack.count; i++) {
        if (memcmp(haystack.bytes + i, needle.bytes, needle.count) == 0) return true;
    }
    return false;
}

int test_run(void) {
    Output out = {.stream = SYSTEM_OUT};
    Arena arena;
    Arena scratch;
    if (!arena_create(&arena, (u64)1 << 32) || !arena_create(&scratch, (u64)1 << 32)) {
        output_c(&out, "formula test: the system refused to reserve memory\n");
        output_flush(&out);
        return 1;
    }
    u32 failed = 0;
    for (u32 t = 0; t < COUNT_OF(tests); t++) {
        const Test *test = &tests[t];
        arena_reset(&arena);
        arena_reset(&scratch);
        // The diagnostics of a test stay in memory: stream -1 writes nowhere.
        Output *diagnostics = ARENA_PUSH_ARRAY(&arena, Output, 1);
        diagnostics->stream = -1;
        Program program;
        bool compiled = compile(&arena, &scratch, TEXT("t.fm"), text_of_c(test->source), diagnostics, &program);
        Text said = {diagnostics->bytes, diagnostics->count};
        const char *fault = NULL;
        if (test->error != NULL) {
            if (compiled) fault = "the source compiled, and a diagnostic was expected";
            else if (!contains(said, text_of_c(test->error))) fault = "the diagnostic is not the expected one";
        } else if (!compiled) {
            fault = "the source did not compile";
        } else {
            u32 procedure = procedure_find(&program, text_of_c(test->procedure));
            i64 result = 0;
            if (procedure == 0xFFFFFFFFu) {
                fault = "the procedure of the test does not exist";
            } else if (test->code != NULL) {
                Output *code = ARENA_PUSH_ARRAY(&arena, Output, 1);
                code->stream = -1;
                for (u32 b = program.code_starts[procedure]; b < program.code_ends[procedure]; b++) {
                    if (b > program.code_starts[procedure]) output_c(code, " ");
                    output_hex_byte(code, program.code[b]);
                }
                if (!text_equal((Text){code->bytes, code->count}, text_of_c(test->code))) fault = "the machine code is not the expected one";
            }
            if (fault == NULL && procedure != 0xFFFFFFFFu) {
                if (!run(&program, procedure, test->arguments, &result)) fault = "the system refused executable memory";
                else if (result != test->result) fault = "the result is not the expected one";
            }
        }
        if (fault != NULL) {
            failed++;
            output_c(&out, "FAIL ");
            output_c(&out, test->name);
            output_c(&out, ": ");
            output_c(&out, fault);
            output_c(&out, "\n");
            if (said.count > 0) output_text(&out, said);
        }
    }
    output_u64(&out, COUNT_OF(tests) - failed);
    output_c(&out, " of ");
    output_u64(&out, COUNT_OF(tests));
    output_c(&out, " tests pass\n");
    output_flush(&out);
    return failed == 0 ? 0 : 1;
}
