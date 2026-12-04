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
    IR_F32,           // a float: its bits in the low half of a word
    IR_F64,
    IR_V128,          // a vector of 16 bytes: the release mode only, in an xmm register
} Ir_Type;

static inline bool ir_type_is_float(Ir_Type type) {
    return type == IR_F32 || type == IR_F64;
}

typedef enum Ir_Op {
    IR_NOP = 0,       // a value that was replaced: see replacements
    IR_CONSTANT,      // constant
    IR_PARAMETER,     // a: the index; b2: PARAMETER_IN_MEMORY when it is the address of
                      // a parameter in memory, which the body only reads
    IR_PHI,           // c: list of operands, one for each predecessor in order
    IR_ADD, IR_SUBTRACT, IR_MULTIPLY,
    IR_DIVIDE, IR_REMAINDER, // signed by the type of the operands, in b2: 1 when signed
    IR_AND, IR_OR, IR_XOR,
    IR_SHIFT_LEFT, IR_SHIFT_RIGHT, // a by b; b2: bit 0 = arithmetic right shift, bit 1 = shift count proven < width; c: width in bits
    IR_NEGATE, IR_NOT,
    IR_EQUAL, IR_NOT_EQUAL, IR_LESS, IR_LESS_EQUAL, IR_GREATER, IR_GREATER_EQUAL, // b2: 1 when signed
    IR_CONVERT,       // a to the type of the value
    IR_SELECT,        // a ? b : c
    IR_SLOT,          // the address of a stack slot; a: the size; b: the alignment
    IR_LOAD,          // a: the address; b2: LOAD_VOLATILE for a volatile or atomic load,
                      // which no pass removes, merges or moves. addresses_fold (the release
                      // mode) adds the rest of the address: constants, a displacement; c, an
                      // index or IR_NO_VALUE, times 1 << (b2 >> ADDRESS_SCALE_SHIFT)
    IR_STORE,         // a: the address; b: the value; constants, c and the scale as IR_LOAD
    IR_CALL,          // a: the procedure; c: list of arguments; b2: CALL_WIN64 for the call form "win64"
    IR_RESULT,        // a: the call; b: the index of the result
    IR_JUMP,          // a: the block
    IR_BRANCH,        // a: the condition; b: the block if true; c: the block if false
    IR_RETURN,        // c: list of values
    IR_TRAP,          // ud2
    IR_COPY,          // a: the destination; b: the source; c: the count of bytes
    IR_ZERO,          // a: the destination; c: the count of bytes
    IR_BOUNDS,        // a: the index; b: the length: a trap unless index < length, unsigned;
                      // c: IR_NO_VALUE, or the offset of the Source_Place for bounds_failed,
                      // which runs before the trap; b2: 1 for a bound of a slice, | 2 when
                      // c is in the piece of the procedure, not in rodata
    IR_DATA,          // the address of data: a: the section; b: the offset. No instruction, as a slot
    IR_PROCEDURE,     // the address of a procedure: a: the procedure
    IR_CALL_INDIRECT, // a: the address of the procedure; b: the slot of the results or IR_NO_VALUE; c: list of arguments; b2 as IR_CALL
    IR_CONTEXT,       // the address of the current context, from r15
    IR_SET_CONTEXT,   // a: the address of the new context, to r15
    IR_ATOMIC,        // a: the address; b: the value or the expected value; c: the new value of a CAS; b2: kind | order << 4
    IR_FENCE,         // b2: the order
    IR_CYCLES,        // rdtsc
    IR_CPUID,         // a: eax; b: ecx; the results eax, ebx, ecx, edx
    IR_XGETBV,        // a: ecx; the results eax, edx
    IR_RDRAND,        // the results: the value, and 1 when the processor gave one
    IR_RDSEED,        // the results: the value, and 1 when the processor gave one
    IR_BREAKPOINT,    // int3
    IR_SYSCALL,       // c: list of the number then up to 6 arguments; the result of rax
    IR_HOST,          // a: the builtin of base:compiler; c: list of arguments. The interpreter only
    IR_MULTIPLY_HIGH, // a, b: words; the high word of their unsigned product of 128 bits
    IR_VECTOR,        // a: the destination; b, c: the operands: addresses of 16 bytes each;
                      // the type: the type of a lane; b2: the Vector_Op. An SSE operation
    // The vectors as values, which only the release mode makes (vectors_promote):
    IR_VECTOR_LOAD,   // a: the address; the 16 bytes there, of the type IR_V128. The loop
                      // vectorisation adds the rest of the address as IR_LOAD: constants, c, the scale
    IR_VECTOR_STORE,  // a: the address; b: the vector; the rest of the address as IR_VECTOR_LOAD
    IR_VECTOR_VALUE,  // a, b: vectors; b2: the Vector_Op; c: the type of a lane
    IR_VECTOR_EXTRACT,// a: the vector; c: the index of the lane; the type of the lane
    IR_VECTOR_INSERT, // a: the vector; b: the value of the lane; c: its index
    IR_MOVE,          // a: the destination; b: the source; c: the count of bytes, a value.
                      // The bytes may overlap: the result is as if they went through a buffer
    IR_FILL,          // a: the destination; b: the count of bytes, a value: zeroes. No pass
                      // removes it, so it is the form of mem_zero_volatile too
    IR_PAUSE,         // pause: the hint of a spin loop
    IR_SQRT,          // a: a float; its square root, rounded to nearest
    IR_X86,           // an instruction of a kernel: b2: the builtin minus BUILTIN_X86_FIRST;
                      // a, b, c: the operands, IR_NO_VALUE past the last; constants: the
                      // number of the control or debug register. The results 1 and 2 as
                      // those of a call, in rdx and rcx
    IR_VECTOR_BROADCAST, // a: a scalar; c: its type; the vector with the scalar in each lane.
                      // The release mode only
    IR_VECTOR_PAIR,   // a, b: two f64; the vector of a in lane 0 and b in lane 1. The release mode only
    IR_ROTATE,        // a rotated right by b, a constant from 1 to c - 1; c: the width in bits, 32
                      // or 64. The release mode only
    IR_FLOAT_MIN,     // a, b: floats of the same type; a < b ? a : b (matches SSE2 minsd/minss)
    IR_FLOAT_MAX,     // a, b: floats of the same type; a > b ? a : b (matches SSE2 maxsd/maxss)
    IR_BYTE_SWAP,     // a: unsigned word with zeros above c bits; c: width in bits (8, 16, 32, 64)
    IR_CLZ,           // a: unsigned word with zeros above c bits; c: width in bits (returns c if 0)
    IR_CTZ,           // a: unsigned word with zeros above c bits; c: width in bits (returns c if 0)
    IR_VECTOR_MASK,   // a: address (b2=0) or v128 value (b2=1) of 16 bytes; c=0 MSB mask, c=1 bool non-zero mask
    IR_BITCAST,       // a: value of same byte width; reinterprets raw bits as the result type (e.g. i64 <-> f64, u32 <-> f32)
    IR_SLOT_END,      // a: stack slot whose lexical scope / inline lifetime ends here (emits zero machine code)
} Ir_Op;

#define IR_OP_COUNT (IR_SLOT_END + 1)

// The kind of each operand field (a, b, c) of an IR instruction.
typedef enum Ir_Field_Kind {
    IR_FIELD_NONE = 0,
    IR_FIELD_VALUE,
    IR_FIELD_BLOCK,
    IR_FIELD_LIST,
    IR_FIELD_IMM,
    IR_FIELD_TYPE,
    IR_FIELD_PROC,
} Ir_Field_Kind;

// Static properties of an Ir_Op (ir_op_info).
enum {
    IR_OP_HAS_EFFECT = 1,
    IR_OP_HAS_RESULT = 2,
    IR_OP_TERMINATOR = 4,
    IR_OP_CALL = 8,
    IR_OP_COMMUTATIVE = 16,
};

typedef struct Ir_Op_Info {
    const char *name;
    u8 a;
    u8 b;
    u8 c;
    u8 flags;
} Ir_Op_Info;

extern const Ir_Op_Info ir_op_info[IR_OP_COUNT];

// The operations of IR_VECTOR on each lane.
typedef enum Vector_Op {
    VECTOR_ADD = 0,
    VECTOR_SUBTRACT,
    VECTOR_MULTIPLY,
    VECTOR_DIVIDE,
    VECTOR_AND,
    VECTOR_OR,
    VECTOR_XOR,
    VECTOR_AND_NOT,
    VECTOR_SHIFT_LEFT,
    VECTOR_SHIFT_RIGHT,
    VECTOR_EQUAL,
} Vector_Op;

// The kinds of IR_ATOMIC. Each one but STORE gives the value before it.
typedef enum Atomic_Kind {
    ATOMIC_STORE = 0,
    ATOMIC_ADD,
    ATOMIC_SUBTRACT,
    ATOMIC_AND,
    ATOMIC_OR,
    ATOMIC_XOR,
    ATOMIC_NAND,
    ATOMIC_EXCHANGE,
    ATOMIC_CAS,       // the old value, and its result 1: whether it held the expected value
} Atomic_Kind;

// The flags in b2 of IR_PARAMETER, IR_LOAD, IR_STORE and IR_COPY.
enum { PARAMETER_IN_MEMORY = 1, LOAD_VOLATILE = 1, STORE_VOLATILE = 1, COPY_VOLATILE = 1, ADDRESS_SCALE_SHIFT = 1 };
// The flags in b2 of IR_CALL and IR_CALL_INDIRECT.
enum { CALL_WIN64 = 1, CALL_SYSV_C = 2 };

// The orders of Atomic_Memory_Order, as their values.
enum { ORDER_RELAXED = 0, ORDER_CONSUME, ORDER_ACQUIRE, ORDER_RELEASE, ORDER_ACQUIRE_RELEASE, ORDER_SEQUENTIAL };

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
    return (ir_op_info[op].flags & IR_OP_TERMINATOR) != 0;
}

// The value that a value stands for, after the removal of trivial phis.
u32 ir_resolve(Ir *ir, u32 value);
static inline u32 ir_operand(Ir *ir, u32 value) {
    return value == IR_NO_VALUE ? value : ir_resolve(ir, value);
}

// Unbounded operand iteration driven by ir_op_info: visits every resolved value
// operand of instruction v (including all extra-list elements).
#define IR_FOR_EACH_OPERAND(ir_, v_, op_var_, body_)                                                     \
    do {                                                                                                 \
        const Ir_Op_Info *info_ = &ir_op_info[(ir_)->ops[v_]];                                           \
        if (info_->a == IR_FIELD_VALUE && (ir_)->a[v_] != IR_NO_VALUE && (ir_)->a[v_] < (ir_)->count) {  \
            u32 op_var_ = ir_operand((ir_), (ir_)->a[v_]);                                               \
            body_;                                                                                       \
        }                                                                                                \
        if (info_->b == IR_FIELD_VALUE && (ir_)->b[v_] != IR_NO_VALUE && (ir_)->b[v_] < (ir_)->count) {  \
            u32 op_var_ = ir_operand((ir_), (ir_)->b[v_]);                                               \
            body_;                                                                                       \
        }                                                                                                \
        if (info_->c == IR_FIELD_VALUE && (ir_)->c[v_] != IR_NO_VALUE && (ir_)->c[v_] < (ir_)->count) {  \
            u32 op_var_ = ir_operand((ir_), (ir_)->c[v_]);                                               \
            body_;                                                                                       \
        }                                                                                                \
        if (info_->c == IR_FIELD_LIST && (ir_)->c[v_] != IR_NO_VALUE) {                                  \
            u32 list_ = (ir_)->c[v_];                                                                    \
            u32 list_n_ = (ir_)->extra.items[list_];                                                     \
            for (u32 list_i_ = 0; list_i_ < list_n_; list_i_++) {                                        \
                u32 raw_ = (ir_)->extra.items[list_ + 1 + list_i_];                                      \
                if (raw_ != IR_NO_VALUE && raw_ < (ir_)->count) {                                        \
                    u32 op_var_ = ir_operand((ir_), raw_);                                               \
                    body_;                                                                               \
                }                                                                                        \
            }                                                                                            \
        }                                                                                                \
    } while (0)

// Shared IR core operations (src/ir.c).
u64 ir_size(Ir_Type type);
i64 ir_canonical(Ir_Type type, i64 value);
bool ir_fold_binary(Ir_Op op, Ir_Type type, u32 width, bool is_signed, i64 x, i64 y, i64 *result);
static inline bool ir_is_constant(Ir *ir, u32 value) {
    return value != IR_NO_VALUE && value < ir->count && ir->ops[value] == IR_CONSTANT;
}
void ir_values_grow(Ir *ir, u32 extra);
u32 ir_value_new(Ir *ir, Ir_Op op, Ir_Type type, u32 block);
u32 ir_constant_new(Ir *ir, Ir_Type type, i64 value);
u32 ir_block_add(Ir *ir);
u32 ir_list_add(Ir *ir, u32 count);
void ir_insert_before(Ir *ir, u32 block, u32 place, u32 value);
void ir_nops_remove(Ir *ir);
u32 ir_terminator(Ir *ir, u32 block);
u32 ir_successors(Ir *ir, u32 block, u32 out[2]);
bool ir_has_effect(Ir *ir, u32 v);

// Decoded memory access for alias / load-forwarding / SLP passes (src/ir.c).
typedef struct Ir_Access {
    u32 base;
    u32 index;
    u32 scale;
    i64 displacement;
    u8 type;
} Ir_Access;

void ir_access_of(Ir *ir, u32 v, Ir_Access *out);
bool ir_access_same(const Ir_Access *x, const Ir_Access *y);
bool ir_access_apart(Ir *ir, const Ir_Access *x, const Ir_Access *y);

// Shared CFG, dominators, and natural loops (src/ir_cfg.c).
#define IR_CFG_BLOCKS_MOST 4096

typedef struct Ir_Cfg {
    u32 block_count;
    u32 *order;             // reachable blocks in RPO
    u32 *rpo;               // block -> RPO index, or IR_NO_VALUE
    u32 *idom;              // block -> immediate dominator, or IR_NO_VALUE
    u32 count;              // reachable block count

    u32 loop_count;
    u32 *loop_headers;      // loop -> header block (in RPO order of headers)
    u32 *loop_outside;      // loop -> outside predecessor when outside_count == 1
    u32 *loop_outside_count;// loop -> number of non-loop predecessors
    u64 *loop_members;      // loop_count * block_words bitset of blocks in each loop
    u32 block_words;        // (block_count + 63) / 64
    u32 *block_depths;      // block -> natural loop nesting depth
    u8 *block_cyclic;       // block -> 1 if block belongs to any natural loop
} Ir_Cfg;

void ir_cfg_compute(Ir *ir, Arena *arena, Ir_Cfg *out);
bool ir_cfg_dominates(const Ir_Cfg *cfg, u32 a, u32 b);
bool ir_cfg_in_loop(const Ir_Cfg *cfg, u32 loop, u32 block);

// A value of this type lives in memory: an expression of it gives its address.
bool type_in_memory(Types *types, u32 type);

// The results of a procedure that has one in memory go through a hidden
// pointer to a record of all its results: their offsets, and its size.
bool results_in_memory(Types *types, u32 procedure_type);
// The call form "win64" passes a value in memory of 1, 2, 4 or 8 bytes as its
// bytes in a register, and returns it in rax: the type of that register, or
// IR_VOID for any other type.
Ir_Type win64_register_type(Types *types, u32 type);
u64 results_layout(Types *types, u32 procedure_type, u64 *offsets, u32 *align);

// AMD64 System V ABI eightbyte classification for `proc "c"` on non-Windows targets.
typedef enum Sysv_Class {
    SYSV_NO_CLASS = 0,
    SYSV_INTEGER = 1,
    SYSV_SSE = 2,
    SYSV_MEMORY = 3,
} Sysv_Class;

enum { SYSV_COUNT_MEMORY = 0xFF };

typedef struct Sysv_Type {
    u8 classes[2]; // Sysv_Class per eightbyte
    u8 sizes[2];   // byte width of each eightbyte (1..8)
    u8 count;      // 0 = empty/void, 1 or 2 = register eightbytes, SYSV_COUNT_MEMORY = memory
} Sysv_Type;

typedef enum Sysv_Arg_Kind {
    SYSV_ARG_REG = 0,          // GP (reg_class=SYSV_INTEGER, reg_index=0..5) or XMM (SYSV_SSE, 0..7)
    SYSV_ARG_STACK_SCALAR = 1, // 8-byte scalar slot at stack_offset
    SYSV_ARG_STACK_MEMORY = 2, // by-value aggregate of byte_size bytes at stack_offset (IR arg is address)
} Sysv_Arg_Kind;

typedef struct Sysv_Arg {
    u8 kind;
    u8 reg_class;
    u8 reg_index;
    u32 stack_offset;
    u32 byte_size;
} Sysv_Arg;

typedef enum Sysv_Param_Kind {
    SYSV_PARAM_SCALAR = 0,
    SYSV_PARAM_REG_AGGREGATE = 1,
    SYSV_PARAM_MEMORY = 2,
    SYSV_PARAM_EMPTY = 3,
} Sysv_Param_Kind;

typedef struct Sysv_Param {
    u32 ir_first;
    u8 ir_count;
    u8 kind;
    Sysv_Type info;
} Sysv_Param;

Sysv_Type sysv_classify_type(Types *types, u32 type);
Ir_Type sysv_eightbyte_ir_type(u8 cls, u8 size);
u32 sysv_plan_call(Types *types, u32 procedure_type, Sysv_Param *params, Sysv_Arg *args, u32 *stack_bytes_out);

// Lowers one procedure into the IR, in the arena.
// The data that the lowering of one procedure makes on a thread of the
// parallel phase: bytes in the arena of its worker from start, which the
// generator joins in rodata in the order of the procedures, and the
// pointers inside them. The errors wait in the piece, so the join reports
// them in the order of the procedures too.
#define DATA_PIECE_ERRORS 4

typedef struct Data_Piece {
    Arena *bytes;
    u64 start;
    Arena *lists;
    U32_Array pointers;   // three words each: place in the piece, section of the target, offset of the target
    u32 error_count;
    u32 error_nodes[DATA_PIECE_ERRORS];
    const char *error_messages[DATA_PIECE_ERRORS];
} Data_Piece;

// The IR of a procedure. With a piece, the lowering writes no shared state
// of the program, so procedures with no snapshot lower on many threads.
void lower(Arena *arena, Program *program, u32 procedure, Ir *ir, Data_Piece *piece);
void lower_run(Arena *arena, Program *program, u32 expression, Ir *ir);
// The operands through the removed phis, and those phis out of their blocks.
void ir_resolve_operands(Ir *ir);
// The passes of the release mode, in place.
void optimize(Ir *ir);
// Lightweight algebraic/branch fold after value numbering and load forwarding.
void optimize_fold(Ir *ir);
// The same, with no if-conversion: the pass before inlining.
void optimize_before_inlining(Ir *ir);
// Direct and associative-accumulator self-tail-recursion into a loop.
bool tail_calls_eliminate(Ir *ir, u32 procedure);
// The vectors of 16 bytes as values: the vector operations in value form,
// and the slots that only vectors use ready for scalar replacement.
void vectors_promote(Ir *ir);
// The constants that cost more than an immediate (a float other than 0, an
// integer past 32 bits) and that a loop reads: one copy in the entry, which
// the loop reads from a register. After the last folding, which would undo it.
void constants_hoist(Ir *ir);
// Value numbering over the dominator tree, and the motion of the pure
// instructions of a loop that read nothing of the loop to its preheader.
u8 *pure_loads_find(Ir *ir, Program *program, Arena *arena);
void values_number(Ir *ir, Program *program);
bool values_number_with(Ir *ir, Program *program, const Ir_Cfg *cfg, const u8 *pure_loads);
void invariants_hoist(Ir *ir, Program *program);
void invariants_hoist_with(Ir *ir, Program *program, const Ir_Cfg *cfg, const u8 *pure_loads);
// A comparison that only one select of its block reads moves just before it.
void compares_sink(Ir *ir);
// The additions of a constant to the address of a load or a store become its
// displacement, which the backend writes in the instruction.
void rotations_fold(Ir *ir);
void dead_values_remove(Ir *ir);
void phi_blocks_collapse(Ir *ir);
void ranges_analyze_with(Ir *ir, const Ir_Cfg *cfg);
void ivs_strength_reduce_with(Ir *ir, const Ir_Cfg *cfg);
void addresses_fold(Ir *ir, bool no_simd);
// A load takes the value of an earlier load or store of the same address
// that dominates it, when nothing on a path between may write the address.
void loads_forward(Ir *ir, Program *program);
void loads_forward_with(Ir *ir, Program *program, const Ir_Cfg *cfg);
// The counted loops whose body works element by element on arrays get a
// loop of SSE2 vectors before the scalar loop, which runs the rest.
void loops_vectorize(Ir *ir);
// Two f64 chains of a block, seeded by stores 8 bytes apart or by the sum of
// two like operations, become one chain of SSE2 vectors of two lanes.
void values_pair(Ir *ir);
// The calls of small procedures, replaced by copies of their IR.
void inline_calls(Ir *ir, Program *program, u32 procedure, Arena *arena, Data_Piece *piece);
// The release mode: Program.procedure_call_counts, before the first inlining.
void call_counts_compute(Program *program, Arena *arena);
// Each pass of the release mode, in its order: the backend and "formula ir" see the same IR.
void optimize_release(Ir *ir, Program *program, u32 procedure, Arena *arena, Data_Piece *piece);

#endif
