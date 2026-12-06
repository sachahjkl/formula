// One source file through the front end: its tokens and its flat tree, as
// arrays. A node, a token and a type are u32 indexes, never pointers.
#ifndef FORMULA_SOURCE_H
#define FORMULA_SOURCE_H

#include "arena.h"
#include "output.h"
#include "token.h"



// The kinds of nodes. A node has a token and two u32 fields, a and b. A list
// is a range of extra: the index of its count, then its items. A record is a
// range of extra with a fixed count of fields. The comment of each kind says
// what a and b hold.
#define NODE_LIST(X) \
    X(NONE)                 /* the node 0: "no node" */ \
    X(FILE)                 /* a: list of declarations */ \
    /* Expressions */ \
    X(NAME)                 /* token: the name */ \
    X(INTEGER)              /* token */ \
    X(FLOAT)                /* token */ \
    X(RUNE)                 /* token */ \
    X(STRING)               /* token */ \
    X(UNDEFINED)            /* '---' */ \
    X(CONTEXT)              /* 'context' */ \
    X(IMPLICIT_SELECTOR)    /* .Name; token: the name */ \
    X(UNARY)                /* token: the operator; a: the operand */ \
    X(ADDRESS)              /* &x; a: the operand */ \
    X(DEREFERENCE)          /* x^; a: the operand */ \
    X(BINARY)               /* token: the operator; a, b: the operands */ \
    X(TERNARY)              /* x if c else y, c ? x : y, x when c else y; token: the first keyword; a: record [condition, then, else] */ \
    X(CALL)                 /* a: the callee; b: list of arguments */ \
    X(FIELD_VALUE)          /* name = value; a: the name; b: the value */ \
    X(SELECTOR)             /* x.name; a: the operand; token: the name */ \
    X(INDEX)                /* x[i]; a: the operand; b: the index */ \
    X(SLICE)                /* x[low:high]; a: record [operand, low or 0, high or 0] */ \
    X(CAST)                 /* cast(T)x, transmute(T)x, T(x) is a call; token: the keyword; a: the type; b: the value */ \
    X(AUTO_CAST)            /* a: the value */ \
    X(TYPE_ASSERTION)       /* x.(T), x.?; a: the operand; b: the type or 0 */ \
    X(OR_ELSE)              /* a: the value; b: the default */ \
    X(OR_RETURN)            /* a: the value */ \
    X(OR_BRANCH)            /* or_break, or_continue; token: the keyword; a: the value; b: the label or 0 */ \
    X(COMPOUND)             /* T{...}; a: the type or 0; b: list of elements */ \
    X(DIRECTIVE)            /* #name, #name(args); token: the name; a: list of arguments or 0 */ \
    X(TAGGED)               /* #name expression, as #simd[4]f32 or #force_inline proc; token: the name; a: the expression */ \
    X(PROCEDURE)            /* a: the procedure type; b: record [body or 0, tags list, where list, first node] */ \
    X(ASM_BODY)             /* asm body: token: '[' or '{'; a: record [spec_start, spec_end, body_start, body_end] */ \
    X(PROCEDURE_GROUP)      /* proc{a, b}; a: list of procedures */ \
    X(RANGE)                /* a..<b, a..=b; token: the operator; a, b: the ends */ \
    /* Types */ \
    X(POINTER_TYPE)         /* ^T; a: the element */ \
    X(MULTI_POINTER_TYPE)   /* [^]T; a: the element */ \
    X(ARRAY_TYPE)           /* [N]T, [?]T, [Enum]T; a: the count, or 0 for ?; b: the element */ \
    X(SLICE_TYPE)           /* []T; a: the element */ \
    X(STRUCT_TYPE)          /* a: record [flags, polymorphic parameters list or 0, where list, fields list, align or 0] */ \
    X(UNION_TYPE)           /* a: record [flags, polymorphic parameters list or 0, where list, variants list, align or 0] */ \
    X(ENUM_TYPE)            /* a: the backing type or 0; b: list of members (NAME or FIELD_VALUE) */ \
    X(BIT_SET_TYPE)         /* a: the element (a type or a range); b: the backing type or 0 */ \
    X(DISTINCT_TYPE)        /* a: the type */ \
    X(PROCEDURE_TYPE)       /* token: 'proc'; a: record [call form string token or 0, parameters list, results list, flags] */ \
    X(POLYMORPHIC_TYPE)     /* $T, $T/S, $T/interface S; token: the name; a: the specialisation or 0; b: POLYMORPHIC_* flags */ \
    X(TYPEID_TYPE)          /* typeid, typeid/T, typeid/interface T; a: the specialisation or 0; b: POLYMORPHIC_* flags */ \
    X(FIELD)                /* a parameter, a result, a field: a: record [flags, names list, type or 0, default or 0, tag token or 0] */ \
    /* Statements */ \
    X(EXPRESSION_STATEMENT) /* a: the expression */ \
    X(ASSIGN)               /* token: the operator; a: list of targets; b: list of values */ \
    X(DECLARATION)          /* a: record [flags, names list, type or 0, values list, attributes list] */ \
    X(BLOCK)                /* a: list of statements; b: the label or 0 */ \
    X(IF)                   /* token: 'if' or 'when'; a: record [init or 0, condition, then, else or 0, label or 0] */ \
    X(FOR)                  /* a: record [init or 0, condition or 0, post or 0, body, label or 0] */ \
    X(RANGE_FOR)            /* a: record [values list, expression, body, label or 0, flags] */ \
    X(SWITCH)               /* a: record [init or 0, tag or 0, clauses list, label or 0, flags] */ \
    X(CASE)                 /* a: record [patterns list (empty: the default), guard or 0]; b: list of statements */ \
    X(DEFER)                /* a: the statement */ \
    X(RETURN)               /* a: list of values */ \
    X(BRANCH)               /* break, continue, fallthrough; token: the keyword; a: the label or 0 */ \
    X(USING)                /* a: list of expressions */ \
    X(IMPORT)               /* token: the path string; a: the name token + 1, or 0 */ \
    X(COLLECTION)           /* #collection name "folder": token: the folder string; a: the name token */ \
    X(PUSH_CONTEXT)         /* a: the context or a list of field values; b: the block */ \
    X(ATTRIBUTE)            /* @(...), @name; a: list of elements (NAME or FIELD_VALUE) */

typedef enum Node_Kind {
#define NODE_ENUM(name) NODE_##name,
    NODE_LIST(NODE_ENUM)
#undef NODE_ENUM
    NODE_KIND_COUNT
} Node_Kind;

// The flags of a declaration.
enum {
    DECLARATION_CONSTANT = 1, // name :: value
    DECLARATION_USING = 2,
};

// The flags of a field.
enum {
    FIELD_USING = 1,
    FIELD_POLYMORPHIC_NAME = 2, // $N: int
    FIELD_VARIADIC = 4,         // ..T
    FIELD_NO_ALIAS = 8,
    FIELD_C_VARIADIC = 16,
    FIELD_ANY_INT = 32,
    FIELD_BY_POINTER = 64,
};

// The flags of a record type and a union type.
enum {
    STRUCT_PACKED = 1,
    STRUCT_RAW_UNION = 2,
    UNION_NO_NIL = 4,
    UNION_SHARED_NIL = 8,
};

// The flags of a procedure type.
enum {
    PROCEDURE_DIVERGING = 1, // -> !
};

// The flags of a polymorphic type ($T/interface S) and typeid/interface S.
enum {
    POLYMORPHIC_INTERFACE = 1,
};

// The flags of a range for and of a switch.
enum {
    LOOP_REVERSE = 1,
    LOOP_UNROLL = 2,
    SWITCH_PARTIAL = 4,
    SWITCH_TYPE = 8, // switch v in x
    LOOP_REFERENCE = 16, // for &x in xs
    SWITCH_REFERENCE = 32, // switch &v in x: v is the variant in x itself
    LOOP_SIMD = 64, // for #simd i in 0..<n: contract loop
    LOOP_NO_VECTORIZE = 128, // #no_vectorize for ...: opt out of vectorisation
};

#define FILE_MOST 65536
#define MODULE_MOST 4096
#define COLLECTION_MOST 16

// The collections of a compile: a name and the folder of its source modules.
typedef struct Collections {
    Text names[COLLECTION_MOST];
    Text paths[COLLECTION_MOST];
    u32 count;
} Collections;

// What a compile takes besides its root: the folders of its collections,
// and the folder where its build program writes its outputs (none: empty).
#define DEFINE_MOST 64

typedef struct Compile_Options {
    Collections collections;
    Text output_folder;
    // --define NAME=value: the values that #config reads.
    Text define_names[DEFINE_MOST];
    Text define_values[DEFINE_MOST];
    u32 define_count;
    // A build program: the texts that it adds to the root module, and a
    // check with no code.
    const Text *added_texts;
    u32 added_count;
    bool check_only;
    bool release;   // the passes of the release mode on the IR
    bool no_simd;   // forbid implicit SSE/AVX/XMM instructions (for kernels)
    bool impure;    // opt-in native x86-64 #run with host OS / foreign bindings
    u32 threads;    // --threads: the threads of the parallel phases; 0 for one for each processor
    u64 schedule_seed; // --schedule-seed: a shuffled order of the jobs, for the tests of determinism
    u32 chunk_tokens;  // --chunk-tokens: the tokens of a chunk of the parse; 0 for 16,384
} Compile_Options;

// The source modules and the files of one compile. The texts of the files
// are one after the other in one range of memory, each with 64 zero bytes
// after it, and the tokens and the nodes of all files share their arrays:
// an index means one token or one node in the whole compile.

typedef struct Source {
    Text text;
    Arena text_arena;

    u8 *token_kinds;
    u32 *token_starts;
    u32 token_count;
    u32 token_capacity;

    u8 *node_kinds;
    u32 *node_tokens;
    u32 *node_a;
    u32 *node_b;
    u32 *node_ends;     // the last token of each node, for the span that a diagnostic underlines
    u32 node_count;
    u32 node_capacity;
    U32_Array extra;

    // The files: their range of text, their path, their source module, the
    // node of their file, and their first token and node.
    u32 file_count;
    u32 file_starts[FILE_MOST];
    u32 file_ends[FILE_MOST];
    Text file_paths[FILE_MOST];
    u32 file_modules[FILE_MOST];
    u32 file_roots[FILE_MOST];
    u32 file_first_tokens[FILE_MOST];
    u32 file_first_nodes[FILE_MOST];
    // The ranges of nodes and their files, in the order of the nodes: two
    // words each, the first node and the file. A block that is parsed again
    // makes nodes of the file of the block after nodes of later files.
    U32_Array node_files;
    // A file of generated statements has a block as its root, not a file node.
    bool file_statements[FILE_MOST];

    // The source modules: their folder, and the name of their first file.
    // The module of "base:intrinsics" has no folder and no file.
    u32 module_count;
    Text module_paths[MODULE_MOST];
    Text module_names[MODULE_MOST];
    bool module_intrinsic[MODULE_MOST];

    u32 prelude_module;     // the module of the declarations that each compile has
    Text output_folder;     // where compiler.output_write writes; empty: no output
    const Compile_Options *options;
    Collections collections;
    u32 error_count;
    Output *diagnostics;
    // The arenas of the threads of the speculative check of bodies: what a
    // body that checks there makes lives until the end of the compile.
    Arena check_arenas[64];
    u32 check_arena_count;
} Source;

void source_create(Arena *arena, Source *source, Output *diagnostics);
// Gives back the reserve of the text. The other arrays are in the arena of the caller.
void source_destroy(Source *source);
void source_error(Source *source, u32 offset, const char *message);
// A diagnostic in two halves, for one that adds to its head: the head
// "path:line:column: message" with no end of line, then the end of the line
// and the line of the source with a caret under the bytes offset..end.
void diagnostic_begin(Source *source, u32 offset, const char *message);
void diagnostic_end(Source *source, u32 offset, u32 end);
// The end of the name or of the number at the offset, or the next byte.
u32 word_end(Source *source, u32 offset);
// The file, the line and the column of an offset of the text.
void source_place(Source *source, u32 offset, u32 *file, u32 *line, u32 *column);
u32 file_of_node(Source *source, u32 node);
u32 token_end(Source *source, u32 token);
Text token_text(Source *source, u32 token);

// Appends a file to the text and to the arrays: its tokens, then its nodes.
u32 source_add_file(Arena *arena, Source *source, Text path, Text bytes, u32 module);
bool lex(Arena *arena, Source *source, u32 file);
bool parse(Arena *arena, Source *source, u32 file);
// The system of the target: --define TARGET_OS, Linux by default.
Text target_system(const Source *source);
// The files of one source module, from the first one, on the job system:
// each file lexes into its own buffer and parses into its own ranges, and
// they join in the order of the files, with the tokens, the nodes and the
// first error of a parse of one file after the other.
bool lex_files(Arena *arena, Source *source, u32 first, u32 count);
bool parse_files(Arena *arena, Source *source, u32 first, u32 count);
// The attribute of the name on a declaration: its node (a NAME or a
// FIELD_VALUE), or 0.
u32 declaration_attribute(Source *source, u32 declaration, Text name);
// #caller_location: the default of a parameter that takes the place of the call.
bool is_caller_location(Source *source, u32 node);
// context / context.<field>: the default of a parameter evaluated from the caller's context.
bool is_context_default(Source *source, u32 node);

// Parses a generated file: declarations, with no module line, or statements.
bool parse_generated(Arena *arena, Source *source, u32 file, bool statements);
// Parses the tokens inside the braces of a block again, as new nodes with
// the places of the source: the insert of a Code value. Gives a block or a
// file node, or 0 after a diagnostic.
u32 parse_block_again(Arena *arena, Source *source, u32 block, bool statements);
// The file of a string of #insert: its path names the place of the insert
// and the hash of the text, and its line 1 names its origin. Gives the file,
// lexed and parsed, or FILE_MOST after a diagnostic.
u32 source_add_generated(Arena *arena, Source *source, u32 origin_offset, Text text, u32 module, bool statements);
// Loads the root (a file or a folder) and each source module that it imports.
bool source_load(Arena *arena, Source *source, Text root);
// Loads a virtual root source text (for inspecting built-in modules) and its imports + prelude.
bool source_load_virtual(Arena *arena, Source *source, Text root_src);
// The bytes of a file whose name is relative to the folder of the source
// module of the file. The name stays inside that folder: no "..", no "/" first.
// A text of a build program, added to the root module: its imports resolve
// and their modules load. Gives the file, or FILE_MOST after a diagnostic.
u32 source_add_root_text(Arena *arena, Source *source, Text text);
bool source_read_input(Arena *arena, Source *source, u32 file, Text name, Text *bytes);

// The items of a list node field: list_count(s, list) items from list_items(s, list).
static inline u32 list_count(Source *s, u32 list) { return s->extra.items[list]; }
static inline u32 *list_items(Source *s, u32 list) { return s->extra.items + list + 1; }
// The field i of a record node field.
static inline u32 record_field(Source *s, u32 record, u32 i) { return s->extra.items[record + i]; }

extern const char *const node_kind_names[NODE_KIND_COUNT];

#endif
