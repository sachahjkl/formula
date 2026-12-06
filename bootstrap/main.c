#include "program.h"
#include "system.h"

#define FORMULA_VERSION "0.8.1"

static Output standard_output = {.stream = SYSTEM_OUT};
static Output standard_error = {.stream = SYSTEM_ERROR};

void fault_stop(const char *file, int line, const char *what) {
    output_styled(&standard_error, OUTPUT_ERROR, "formula: fault of the compiler at ");
    output_style_begin(&standard_error, OUTPUT_LOCATION);
    output_c(&standard_error, file);
    output_c(&standard_error, ":");
    output_u64(&standard_error, (u64)line);
    output_style_end(&standard_error);
    output_c(&standard_error, ": ");
    output_c(&standard_error, what);
    output_c(&standard_error, "\n");
    output_flush(&standard_error);
    system_exit(3);
}

static void usage_row(Output *out, const char *name, const char *args, u32 width, const char *description) {
    u32 name_len = (u32)text_of_c(name).count;
    u32 args_len = (u32)text_of_c(args).count;
    output_c(out, "  ");
    output_styled(out, OUTPUT_COMMAND, name);
    if (args_len > 0) {
        output_c(out, " ");
        output_styled(out, OUTPUT_MUTED, args);
        name_len += 1 + args_len;
    }
    u32 padding = name_len < width ? width - name_len : 2;
    for (u32 i = 0; i < padding; i++) output_c(out, " ");
    output_c(out, description);
    output_c(out, "\n");
}

static int usage(Output *out, int exit_code) {
    output_styled(out, OUTPUT_ACCENT, "formula");
    output_styled(out, OUTPUT_MUTED, " " FORMULA_VERSION "  -  ");
    output_c(out, "low-level systems language and compiler\n\n");

    output_styled(out, OUTPUT_HEADING, "Usage\n");
    output_c(out, "  ");
    output_styled(out, OUTPUT_COMMAND, "formula");
    output_c(out, " ");
    output_styled(out, OUTPUT_MUTED, "[options]");
    output_c(out, " ");
    output_styled(out, OUTPUT_HEADING, "<command>");
    output_c(out, " ");
    output_styled(out, OUTPUT_MUTED, "[arguments]");
    output_c(out, "\n\n");

    output_styled(out, OUTPUT_HEADING, "Commands\n");
    usage_row(out, "build",   "<file>",                34, "Run a Formula build program (debug Stage 0 seed)");
    usage_row(out, "version", "",                      34, "Show compiler version");
    usage_row(out, "help",    "",                      34, "Show this help message");
    output_c(out, "\n");

    output_styled(out, OUTPUT_HEADING, "Options");
    output_styled(out, OUTPUT_MUTED, "  (before the command, or after build)\n");
    usage_row(out, "--no-simd",       "",                34, "Disable implicit SSE/XMM codegen (for kernels)");
    usage_row(out, "--impure",        "",                34, "Allow native host #run (OS calls, foreign DLLs)");
    usage_row(out, "--out",           "<folder>",        34, "Output folder for build (default: build/out)");
    usage_row(out, "--collection",    "<name>=<folder>", 34, "Map an import collection to a folder");
    usage_row(out, "--define",        "<NAME>=<value>",  34, "Set a compile-time #config value");
    usage_row(out, "--threads",       "<N>",             34, "Worker threads (0: all processors)");
    usage_row(out, "--schedule-seed", "<N>",             34, "Deterministic job shuffle seed");
    usage_row(out, "--chunk-tokens",  "<N>",             34, "Lex/parse chunk size in tokens");
    output_c(out, "\n");

    output_styled(out, OUTPUT_HEADING, "Examples\n");
    output_c(out, "  ");
    output_styled(out, OUTPUT_MUTED, "formula --out build/selfhost build src/build.fm\n");
    return exit_code;
}

// The options of the command line: --collection name=folder, --out folder.
static Compile_Options command_options;

static bool program_read(Arena *arena, Text path, Program *program) {
    bool result = compile(arena, path, &command_options, &standard_error, program);
    return result;
}

// The build program of a file runs during its compile: its #run writes the
// outputs into the folder of --out, "build/out" when none is given.
static int command_build(Arena *arena, int count, Text *arguments) {
    int result = 1;
    Program program;
    if (count != 1) {
        result = usage(&standard_error, 2);
    } else {
        if (command_options.output_folder.count == 0) command_options.output_folder = TEXT("build/out");
        if (program_read(arena, arguments[0], &program)) result = 0;
    }
    return result;
}

// The collection "std": the library of the language, in FORMULA_ROOT/library,
// or else beside the compiler, which builds into <root>/build/<name>/formula.
// It is the first collection, so a --collection std=folder replaces it.
#if defined(_WIN32)
u64 system_env_get(const char *name, u8 *bytes, u64 capacity);
#endif

static bool library_probe(u8 *path, u64 prefix_len, const char *suffix, u64 *used) {
    Text tail = text_of_c(suffix);
    bool found = false;
    if (prefix_len + tail.count < 4096) {
        memcpy(path + prefix_len, tail.bytes, tail.count);
        Text candidate = {path, prefix_len + tail.count};
        if (system_directory_exists(candidate)) {
            *used = candidate.count;
            found = true;
        }
    }
    return found;
}

static void library_collection(char **environment) {
    static u8 path[4096];
    u64 used = 0;
#if defined(_WIN32)
    (void)environment;
    u64 env_length = system_env_get("FORMULA_ROOT", path, sizeof(path) - 16);
    if (env_length > 0 && env_length + 8 < sizeof(path)) {
        memcpy(path + env_length, "/library", 8);
        used = env_length + 8;
    }
#else
    for (char **at = environment; *at != NULL && used == 0; at++) {
        Text variable = text_of_c(*at);
        Text name = TEXT("FORMULA_ROOT=");
        if (variable.count > name.count && memcmp(variable.bytes, name.bytes, name.count) == 0 && variable.count - name.count + 9 < sizeof(path)) {
            used = variable.count - name.count;
            memcpy(path, variable.bytes + name.count, used);
            memcpy(path + used, "/library", 8);
            used += 8;
        }
    }
#endif
    if (used == 0) {
        u64 exe_len = system_executable_path(path, sizeof(path) - 32);
        // Probe portable archive (<exe_dir>/library), Nix/FHS (<exe_dir>/../share/formula/library),
        // parent (<exe_dir>/../library), and in-repo build (<exe_dir>/../../library).
        u64 cuts[3] = {0, 0, 0};
        u32 found_slashes = 0;
        u64 cursor = exe_len;
        while (cursor > 0 && found_slashes < 3) {
            cursor--;
            if (path[cursor] == '/' || path[cursor] == '\\') {
                cuts[found_slashes++] = cursor;
            }
        }
        bool located = false;
        if (found_slashes >= 1) located = library_probe(path, cuts[0], "/library", &used);
        if (!located && found_slashes >= 2) located = library_probe(path, cuts[1], "/share/formula/library", &used);
        if (!located && found_slashes >= 2) located = library_probe(path, cuts[1], "/library", &used);
        if (!located && found_slashes >= 3) located = library_probe(path, cuts[2], "/library", &used);
        if (!located && found_slashes >= 3) {
            memcpy(path + cuts[2], "/library", 8);
            used = cuts[2] + 8;
        }
    }
    Collections *collections = &command_options.collections;
    if (used > 0) {
        collections->names[collections->count] = TEXT("std");
        collections->paths[collections->count] = (Text){path, used};
        collections->count++;
    }
}

static bool environment_has_no_color(char **environment) {
    bool result = false;
#if defined(_WIN32)
    (void)environment;
    u8 buffer[16];
    result = system_env_get("NO_COLOR", buffer, sizeof(buffer)) > 0;
#else
    Text prefix = TEXT("NO_COLOR=");
    for (char **at = environment; *at != NULL && !result; at++) {
        Text variable = text_of_c(*at);
        if (variable.count > prefix.count && memcmp(variable.bytes, prefix.bytes, prefix.count) == 0) {
            result = true;
        }
    }
#endif
    return result;
}

int formula_main(int argument_count, char **argument_values) {
    int result = 2;
    static Thread_Context main_thread;
    Text arguments[64];
    int count = 0;
    bool options_ok = true;
    char **environment = argument_values + argument_count + 1;
    bool no_color = environment_has_no_color(environment);
    output_format_select(&standard_output, !no_color && system_stream_is_terminal(SYSTEM_OUT) ? OUTPUT_FORMAT_ANSI : OUTPUT_FORMAT_PLAIN);
    output_format_select(&standard_error, !no_color && system_stream_is_terminal(SYSTEM_ERROR) ? OUTPUT_FORMAT_ANSI : OUTPUT_FORMAT_PLAIN);
    library_collection(environment);
    for (int i = 1; i < argument_count && count < 64; i++) {
        Text argument = text_of_c(argument_values[i]);
        bool accept_option = count == 0 || (count == 1 && text_equal(arguments[0], TEXT("build")));
        if (accept_option && text_equal(argument, TEXT("--collection")) && i + 1 < argument_count) {
            Text value = text_of_c(argument_values[++i]);
            u64 equal = 0;
            while (equal < value.count && value.bytes[equal] != '=') equal++;
            Collections *collections = &command_options.collections;
            if (equal == value.count || equal == 0 || collections->count == COLLECTION_MOST) {
                options_ok = false;
            } else {
                collections->names[collections->count] = (Text){value.bytes, equal};
                collections->paths[collections->count] = (Text){value.bytes + equal + 1, value.count - equal - 1};
                collections->count++;
            }
        } else if (accept_option && text_equal(argument, TEXT("--define")) && i + 1 < argument_count) {
            Text value = text_of_c(argument_values[++i]);
            u64 equal = 0;
            while (equal < value.count && value.bytes[equal] != '=') equal++;
            if (equal == value.count || equal == 0 || command_options.define_count == DEFINE_MOST) {
                options_ok = false;
            } else {
                command_options.define_names[command_options.define_count] = (Text){value.bytes, equal};
                command_options.define_values[command_options.define_count] = (Text){value.bytes + equal + 1, value.count - equal - 1};
                command_options.define_count++;
            }
        } else if (accept_option && text_equal(argument, TEXT("--no-simd"))) {
            command_options.no_simd = true;
        } else if (accept_option && text_equal(argument, TEXT("--impure"))) {
            command_options.impure = true;
        } else if (accept_option && (text_equal(argument, TEXT("--threads")) || text_equal(argument, TEXT("--schedule-seed")) || text_equal(argument, TEXT("--chunk-tokens"))) && i + 1 < argument_count) {
            Text value = text_of_c(argument_values[++i]);
            u64 number = 0;
            for (u64 k = 0; k < value.count; k++) {
                if (value.bytes[k] < '0' || value.bytes[k] > '9') options_ok = false;
                else number = number * 10 + (u64)(value.bytes[k] - '0');
            }
            if (value.count == 0) options_ok = false;
            if (text_equal(argument, TEXT("--threads"))) command_options.threads = (u32)number;
            else if (text_equal(argument, TEXT("--chunk-tokens"))) command_options.chunk_tokens = (u32)number;
            else command_options.schedule_seed = number;
        } else if (accept_option && text_equal(argument, TEXT("--out")) && i + 1 < argument_count) {
            command_options.output_folder = text_of_c(argument_values[++i]);
        } else {
            arguments[count++] = argument;
        }
    }
    Arena arena;
    if (!thread_context_create(&main_thread) || !arena_create(&arena, (u64)1 << 36)) {
        output_styled(&standard_error, OUTPUT_ERROR, "error:");
        output_c(&standard_error, " the system refused to reserve memory\n");
        result = 1;
    } else {
        thread_context_select(&main_thread);
        if (count >= 1 && (text_equal(arguments[0], TEXT("-h")) || text_equal(arguments[0], TEXT("--help")) || text_equal(arguments[0], TEXT("help")))) {
            result = usage(&standard_output, 0);
        } else if (count >= 1 && (text_equal(arguments[0], TEXT("-V")) || text_equal(arguments[0], TEXT("--version")) || text_equal(arguments[0], TEXT("version")))) {
            output_c(&standard_output, "formula " FORMULA_VERSION "\n");
            result = 0;
        } else if (count < 1 || !options_ok) {
            result = usage(&standard_error, 2);
        } else if (text_equal(arguments[0], TEXT("build"))) {
            result = command_build(&arena, count - 1, arguments + 1);
        } else {
            result = usage(&standard_error, 2);
        }
    }
    output_flush(&standard_output);
    output_flush(&standard_error);
    return result;
}
