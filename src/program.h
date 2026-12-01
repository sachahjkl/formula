// A program through the whole compiler: the source, the types of its nodes,
// and the machine code of each procedure.
#ifndef FORMULA_PROGRAM_H
#define FORMULA_PROGRAM_H

#include "source.h"

typedef enum Type {
    TYPE_NONE = 0,
    TYPE_I8 = 1,
    TYPE_I16 = 2,
    TYPE_I32 = 3,
    TYPE_I64 = 4,
    TYPE_U8 = 5,
    TYPE_U16 = 6,
    TYPE_U32 = 7,
    TYPE_U64 = 8,
    TYPE_INT = 9,
    TYPE_UINT = 10,
    TYPE_COUNT = 11,
} Type;

typedef struct Type_Info {
    const char *name;
    u8 size;
    bool is_signed;
} Type_Info;

extern const Type_Info type_infos[TYPE_COUNT];

// The value of a constant of the type, as 64 bits: sign or zero extension of
// its low bits. Two equal constants have one form, so the code is the same.
i64 type_extend(Type type, u64 value);

// The parameters that this layer of the compiler passes: the six integer
// registers of System V. Parameters on the stack come with calls.
#define PARAMETER_MOST 6

typedef struct Program {
    Source source;

    // For each node: its type, and its value (an integer literal) or the
    // index of the parameter that a name reads.
    u8 *node_types;
    u64 *node_values;

    u32 procedure_count;
    u32 *procedure_nodes;
    u8 *result_types;
    u32 *parameter_counts;
    u8 *parameter_types; // PARAMETER_MOST for each procedure

    // The machine code of all procedures, one after the other, in the order
    // of the source.
    u8 *code;
    u32 code_size;
    u32 *code_starts;
    u32 *code_ends;
} Program;

Text procedure_name(Program *program, u32 procedure);
u32 procedure_find(Program *program, Text name);

bool check(Arena *arena, Program *program);
bool generate(Arena *arena, Arena *scratch, Program *program);

// Lexes, parses, checks and generates one source. Diagnostics go to the output.
bool compile(Arena *arena, Arena *scratch, Text path, Text text, Output *diagnostics, Program *program);

#endif
