// The SSA IR of one procedure: values in arrays, blocks with their lists of
// instructions. A value is the index of the instruction that makes it.
#ifndef FORMULA_IR_H
#define FORMULA_IR_H

#include "program.h"

// The machine type of a value. A value in a register is extended to 64 bits
// by its type: signed types by sign, unsigned types and booleans by zero.
typedef enum Ir_Type {
    IR_VOID = 0,
    IR_S8,
    IR_U8,
    IR_S16,
    IR_U16,
    IR_S32,
    IR_U32,
    IR_64,
} Ir_Type;

typedef enum Ir_Op {
    IR_NOP = 0,       // a value that was replaced: see replacements
    IR_CONSTANT,      // constant
    IR_PARAMETER,     // a: the index
    IR_PHI,           // c: list of operands, one for each predecessor in order
    IR_ADD, IR_SUBTRACT, IR_MULTIPLY,
    IR_DIVIDE, IR_REMAINDER, // signed by the type of the operands, in b2: 1 when signed
    IR_AND, IR_OR, IR_XOR,
    IR_SHIFT_LEFT, IR_SHIFT_RIGHT, // a by b; b2: 1 for an arithmetic right shift; c: the width in bits
    IR_NEGATE, IR_NOT,
    IR_EQUAL, IR_NOT_EQUAL, IR_LESS, IR_LESS_EQUAL, IR_GREATER, IR_GREATER_EQUAL, // b2: 1 when signed
    IR_CONVERT,       // a to the type of the value
    IR_SELECT,        // a ? b : c
    IR_SLOT,          // the address of a stack slot; a: the size; b: the alignment
    IR_LOAD,          // a: the address
    IR_STORE,         // a: the address; b: the value
    IR_CALL,          // a: the procedure; c: list of arguments
    IR_RESULT,        // a: the call; b: the index of the result
    IR_JUMP,          // a: the block
    IR_BRANCH,        // a: the condition; b: the block if true; c: the block if false
    IR_RETURN,        // c: list of values
    IR_TRAP,          // ud2
} Ir_Op;

#define IR_NO_VALUE 0xFFFFFFFFu

typedef struct Ir {
    Arena *arena;
    u8 *ops;
    u8 *types;
    u8 *b2;
    u32 *a;
    u32 *b;
    u32 *c;
    i64 *constants;
    u32 *blocks;       // the block of the instruction
    u32 *replacements; // a phi that was removed, to the value that takes its place
    u32 count;
    u32 capacity;

    U32_Array *block_instructions;
    U32_Array *block_predecessors;
    u32 block_count;
    u32 block_capacity;

    U32_Array extra;   // lists: a count, then the items
} Ir;

static inline bool ir_is_terminator(Ir_Op op) {
    return op == IR_JUMP || op == IR_BRANCH || op == IR_RETURN || op == IR_TRAP;
}

// The value that a value stands for, after the removal of trivial phis.
u32 ir_resolve(Ir *ir, u32 value);

// Lowers one procedure into the IR, in the arena.
void lower(Arena *arena, Program *program, u32 procedure, Ir *ir);

#endif
