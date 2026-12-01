// The SSA IR of one procedure: one array for each field. A value is the
// index of the instruction that makes it.
#ifndef FORMULA_IR_H
#define FORMULA_IR_H

#include "program.h"

typedef enum Ir_Op {
    IR_PARAMETER = 0, // a: the index of the parameter
    IR_CONSTANT = 1,  // constant: the value, extended by the type
    IR_ADD = 2,       // a, b
    IR_SUBTRACT = 3,  // a, b
    IR_MULTIPLY = 4,  // a, b
    IR_NEGATE = 5,    // a
    IR_RETURN = 6,    // a: the value, or IR_NO_VALUE
} Ir_Op;

#define IR_NO_VALUE 0xFFFFFFFFu

typedef struct Ir {
    u8 *ops;
    u8 *types;
    u32 *a;
    u32 *b;
    i64 *constants;
    u32 count;
    u32 capacity;
} Ir;

// Lowers one procedure. The folding of constants happens while each
// instruction is built, so no pass of folding runs after.
void lower(Arena *scratch, Program *program, u32 procedure, Ir *ir);

#endif
