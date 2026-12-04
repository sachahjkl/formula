// Shared internal types, ABI descriptors, and cross-file declarations for the
// x86-64 backend (x64_encode.c, x64_abi.c, x64_regalloc.c, x64_select.c).
#ifndef X64_INTERNAL_H
#define X64_INTERNAL_H

#include "ir.h"
#include "data.h"
#include "jobs.h"

Ir_Type ir_type_of(Types *types, u32 type);

enum {
    RAX = 0, RCX = 1, RDX = 2, RBX = 3, RSP = 4, RBP = 5, RSI = 6, RDI = 7,
    R8 = 8, R9 = 9, R10 = 10, R11 = 11, R12 = 12, R13 = 13, R14 = 14, R15 = 15,
    NO_REGISTER = 0xFF,
    // A location of xmm n is XMM0 + n; the general registers are 0 to 15.
    XMM0 = 16,
};

enum {
    CONDITION_BELOW = 0x2, CONDITION_ABOVE_EQUAL = 0x3, CONDITION_EQUAL = 0x4, CONDITION_NOT_EQUAL = 0x5,
    CONDITION_BELOW_EQUAL = 0x6, CONDITION_ABOVE = 0x7, CONDITION_LESS = 0xC, CONDITION_GREATER_EQUAL = 0xD,
    CONDITION_LESS_EQUAL = 0xE, CONDITION_GREATER = 0xF,
};

#define NO_BLOCK 0xFFFFFFFFu

// The words of a hole of a split value (Generator.holes).
enum { HOLE_START = 0, HOLE_END = 1, HOLE_NEXT = 2, HOLE_LOOP = 3 };
// The bound of the bits of the loops of a procedure (Loops.reads), in words of
// 64 bits: past it, a procedure splits no value at its loops.
#define LOOP_READS_MOST ((u64)1 << 20)
#define SHARERS_MOST 8
#define LOOP_ALIGN 16
#define PROCEDURE_ALIGN 32

typedef struct X64_Abi {
    const u8 *int_args;
    u32 int_arg_count;
    u32 float_arg_count;
    bool positional_args;   // true on win64: rcx/rdx/r8/r9 share positions with xmm0..3
    u32 shadow_space;       // 32 on win64, 0 on sysv
    u32 xmm_callee_first;   // 6 on win64, 16 on sysv
    u32 xmm_callee_count;   // 10 on win64, 0 on sysv
} X64_Abi;

// The place of a value: a register, or a slot of the frame below rbp.
typedef struct Location {
    u8 reg;
    i32 offset;
} Location;

typedef struct Patch {
    u32 at;     // the offset of the rel32 in the code
    u32 target; // a block, or a procedure for a call
    u32 base;   // the offset that the rel32 counts from: the end of the rel32, or the start of a table of jumps
} Patch;

typedef struct Emitter {
    Arena *code;
    Arena *arena;              // for the list of calls, which outlives each procedure
    U32_Array call_offsets;    // pairs: offset of a rel32, procedure
    U32_Array references;      // three words each: offset in the code, section, offset
    bool no_simd;              // forbid implicit SSE/XMM instructions (e.g. movdqu copies)
} Emitter;

// The memory operand of a load or a store of the release mode:
// [base + index * scale + displacement].
typedef struct Memory {
    u8 base;
    u8 index;   // NO_REGISTER when none
    u8 scale;   // the power of 2
    i32 displacement;
} Memory;

// A parallel move: each destination takes the value that its source held
// before any of the moves. A source is a value; a destination is a register
// or a slot. A cycle of registers breaks through a free scratch register.
typedef struct Move {
    Location destination;
    u32 value;     // the source value
    u8 from_reg;   // the register of the source, or NO_REGISTER
    bool done;
} Move;

typedef struct Generator {
    Program *program;
    Ir *ir;
    Arena *arena;
    Emitter *e;

    u32 *order;          // the blocks in reverse postorder
    u32 order_count;
    u32 *block_starts;   // positions
    u32 *block_ends;
    u32 *positions;      // of each value
    u32 *interval_starts;
    u32 *interval_ends;
    Location *locations;
    u32 frame_size;      // below the saved registers
    u32 saved_count;
    u8 saved[8];
    bool keeps_context;  // r15 holds the context: no value takes it
    bool win64;          // the Microsoft x64 convention
    i32 xmm_save;
    bool release;        // the selection and the allocation of the release mode
    // The release mode: for each call (by its value), the values in
    // caller-saved registers that live across it, saved to their slots
    // before it and loaded after it.
    u32 *crossing_first;
    u32 *crossing_count;
    U32_Array crossing;
    // The release mode: the holes of the values split at loops.
    u32 *hole_firsts;    // for each value, its first hole, or IR_NO_VALUE
    U32_Array holes;     // four words each (HOLE_START to HOLE_LOOP)
    u8 *hole_def_store;  // 1 if value v needs its hole store at its definition
    u32 *hole_save_firsts;
    u32 *hole_save_counts;
    U32_Array hole_saves;
    u32 *hole_load_firsts;
    u32 *hole_load_counts;
    U32_Array hole_loads;
    u32 following;       // the instruction after the one emitted, in its block
    u8 *folded_loads;    // NULL in debug
    u8 *folded_shifts;   // NULL in debug: scale (1..3) of shift/mul folded into following add's lea
    u8 *folded_tests;    // NULL in debug: 1=and folded into test, 2=convert of folded and
    u8 *carry_fused;     // NULL in debug: 1=cmp skipped, 2=ext skipped, 3=adc 0, 4=setb, 5=hsum skipped, 6=adc b_hi, 7=add carry producer
    u8 *lenders;         // NULL in debug
    u32 *switch_places;
    U32_Array switches;
    u8 *switch_links;
    u32 procedure_start;
    u32 fall_first;
    u32 fall_last;
    u32 *order_index;
    u32 *forward;
    u32 fused;
    U32_Array failures;
    u8 fused_condition;
    u32 fused_select;
    u32 fused_mul_high;
    u32 rax_value;
    i32 vector_scratch;

    u32 *block_offsets;
    Patch *patches;
    u32 patch_count;
    u32 patch_capacity;

    // Optional native --impure #run bridge for IR_HOST calls into the compiler.
    void *host_trampoline;
    void *host_interpreter;
    u32 current_procedure;
} Generator;

static inline bool x64_is_xmm(u8 reg) {
    return reg >= XMM0 && reg != NO_REGISTER;
}

static inline bool x64_location_equal(Location a, Location b) {
    return a.reg == b.reg && (a.reg != NO_REGISTER || a.offset == b.offset);
}

// The values that need a place: each instruction with a result.
static inline bool x64_has_location(Ir *ir, u32 v) {
    Ir_Op op = (Ir_Op)ir->ops[v];
    return (ir_op_info[op].flags & IR_OP_HAS_RESULT) != 0 && !(op == IR_X86 && ir->types[v] == IR_VOID);
}

static inline bool x64_is_call(Ir_Op op) {
    return (ir_op_info[op].flags & IR_OP_CALL) != 0;
}

#define X64_FOR_EACH_OPERAND(ir, v, operand, body) \
    IR_FOR_EACH_OPERAND(ir, v, operand, { if (x64_has_location(ir, operand)) { body } })

// x64_encode.c
u8 *x64_code_at(Emitter *e, u32 offset);
u32 x64_code_offset(Emitter *e);
void x64_emit(Emitter *e, u8 byte);
void x64_emit_u32(Emitter *e, u32 value);
void x64_emit_u64(Emitter *e, u64 value);
void x64_write_u32_at(u8 *bytes, u32 value);
void x64_rex(Emitter *e, bool wide, u8 reg, u8 index, u8 base, bool force);
void x64_memory_operand(Emitter *e, u8 reg, u8 base, i32 displacement);
void x64_register_register_sized(Emitter *e, bool wide, u8 opcode, u8 destination, u8 source);
void x64_register_register(Emitter *e, u8 opcode, u8 destination, u8 source);
void x64_register_immediate_sized(Emitter *e, bool wide, u8 extension, u8 reg, i32 immediate);
void x64_register_immediate(Emitter *e, u8 extension, u8 reg, i32 immediate);
void x64_move(Emitter *e, u8 destination, u8 source);
void x64_move_constant(Emitter *e, u8 destination, i64 value);
void x64_load_frame(Emitter *e, u8 destination, i32 offset);
void x64_store_frame(Emitter *e, i32 offset, u8 source);
void x64_lea_frame(Emitter *e, u8 destination, i32 offset);
void x64_canonical(Emitter *e, u8 reg, Ir_Type type);
void x64_push(Emitter *e, u8 reg);
void x64_pop(Emitter *e, u8 reg);
void x64_sse_frame(Emitter *e, u8 prefix, u8 opcode, u8 xmm, i32 offset);
void x64_sse_memory_at(Emitter *e, u8 prefix, u8 opcode, u8 xmm, u8 base, i32 displacement);
void x64_sse_memory(Emitter *e, u8 prefix, u8 opcode, u8 xmm, u8 base);
void x64_sse_registers(Emitter *e, u8 prefix, u8 opcode, u8 destination, u8 source);
void x64_move_to_xmm(Emitter *e, u8 xmm, u8 reg);
void x64_move_from_xmm(Emitter *e, u8 reg, u8 xmm);
u8 x64_vector_prefix(Ir_Type lane);
u8 x64_vector_opcode(Ir_Type lane, Vector_Op operation);
u32 x64_short_jump(Emitter *e, u8 opcode);
void x64_short_land(Emitter *e, u32 at);
u8 x64_condition_of(Ir_Op op, bool is_signed);
void x64_memory_move(Emitter *e, bool load, u32 width, u8 reg, u8 base, i32 displacement);
void x64_copy_bytes(Emitter *e, u32 count, bool zero);
void x64_atomic_memory(Emitter *e, Ir_Type type, bool lock, bool two_byte, u8 opcode, u8 reg);
void x64_memory_rex(Emitter *e, bool wide, u8 reg, Memory m, bool force);
void x64_memory_at(Emitter *e, u8 reg, Memory m);
void x64_sse_memory_operand(Emitter *e, u8 prefix, u8 opcode, u8 xmm, Memory m);
void x64_nops_align(Emitter *e, u32 procedure_start);

// x64_abi.c
extern const u8 x64_caller_saved[4];
extern const u8 x64_callee_saved[5];
const X64_Abi *x64_abi_get(bool win64);
void x64_load_value(Generator *g, u8 reg, u32 value);
void x64_store_value(Generator *g, u32 value, u8 reg);
void x64_load_keeping_flags(Generator *g, u8 reg, u32 value);
void x64_load_float(Generator *g, u8 xmm, u32 value);
u8 x64_float_operand(Generator *g, u32 value, u8 scratch);
void x64_store_float(Generator *g, u32 value, u8 xmm);
void x64_vector_from(Generator *g, u8 xmm, Location location, bool zero);
void x64_vector_to(Generator *g, Location location, u8 xmm);
void x64_vector_load(Generator *g, u8 xmm, u32 value);
u8 x64_vector_operand(Generator *g, u32 value, u8 xmm);
u8 x64_register_of(Generator *g, u32 value);
u8 x64_result_register(Generator *g, u32 value);
u8 x64_operand_register(Generator *g, u32 value, u8 scratch);
bool x64_immediate_of(Ir *ir, u32 value, i32 *immediate);
u8 x64_address_register(Generator *g, u32 value, u8 scratch);
Memory x64_memory_of(Generator *g, u32 v);
void x64_emit_load(Generator *g, u32 v);
void x64_emit_store(Generator *g, u32 v);
void x64_parallel_move(Generator *g, Move *moves, u32 count);
void x64_vector_moves(Generator *g, U32_Array *instructions, u32 index);
void x64_slot_move(Generator *g, u32 x, bool load);
bool x64_in_hole(Generator *g, u32 x, u32 position);
void x64_crossing_save(Generator *g, u32 call, bool load);
bool x64_fourth_result_read(Ir *ir, u32 call);
void x64_call_win64(Generator *g, u32 v);
void x64_call_sysv(Generator *g, u32 v);
void x64_prologue(Generator *g, u32 procedure);
void x64_epilogue(Generator *g);

// x64_regalloc.c
void x64_split_critical_edges(Generator *g);
void x64_order_blocks(Generator *g, const Ir_Cfg *cfg);
void x64_allocate(Generator *g, const Ir_Cfg *cfg);

// x64_select.c
void x64_generate_jit_ir(Arena *arena, Program *program, Ir *ir, u32 procedure, Emitter *emitter, void *host_trampoline, void *host_interpreter);

// x64_asm.c
void x64_emit_asm_procedure(Program *program, u32 procedure, Emitter *e);

#endif
