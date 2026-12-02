// The backend for x86-64 of the debug mode: liveness on the SSA IR, a linear
// scan over one interval for each value with no splitting, then the code of
// each instruction through the scratch registers.
//
// The registers: rbx, r12 to r15 are callee-saved and rsi, rdi, r8, r9 are
// caller-saved; these nine hold values. rax, rcx, rdx, r10 and r11 are the
// scratch registers of the code of each instruction, so no value lives in
// them and a division, a shift or a parallel move needs no care.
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

static bool is_xmm(u8 reg) {
    return reg >= XMM0 && reg != NO_REGISTER;
}

#define NO_BLOCK 0xFFFFFFFFu

// The words of a hole of a split value (Generator.holes).
enum { HOLE_START = 0, HOLE_END = 1, HOLE_NEXT = 2, HOLE_LOOP = 3 };
// The bound of the bits of the loops of a procedure (Loops.reads), in words of
// 64 bits: past it, a procedure splits no value at its loops.
#define LOOP_READS_MOST ((u64)1 << 20)

static const u8 argument_registers[6] = {RDI, RSI, RDX, RCX, R8, R9};
static const u8 caller_saved[4] = {RSI, RDI, R8, R9};
static const u8 callee_saved[5] = {RBX, R12, R13, R14, R15};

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
} Emitter;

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
    // The call form "win64" (the Microsoft x64 convention): the parameters by
    // position in rcx, rdx, r8, r9 or xmm0 to xmm3, then the stack after 32
    // bytes of shadow space; rsi, rdi and xmm6 to xmm15 are callee-saved, so
    // the procedure saves them: rsi and rdi with the others, the xmm
    // registers in 160 bytes of the frame at xmm_save below rbp.
    bool win64;
    i32 xmm_save;
    bool release;        // the selection and the allocation of the release mode
    // The release mode: for each call (by its value), the values in
    // caller-saved registers that live across it, saved to their slots
    // before it and loaded after it.
    u32 *crossing_first;
    u32 *crossing_count;
    U32_Array crossing;
    // The release mode: the holes of the values split at loops. A value with
    // holes keeps its register outside them; its definition stores it to its
    // slot, and the blocks after each hole load it back (hole_loads).
    u32 *hole_firsts;    // for each value, its first hole, or IR_NO_VALUE
    U32_Array holes;     // four words each (HOLE_START to HOLE_LOOP): the start and end positions, the next hole of the value, the loop
    u32 *hole_load_firsts; // for each block, its first load in hole_loads
    u32 *hole_load_counts;
    U32_Array hole_loads;  // values
    u32 following;       // the instruction after the one emitted, in its block
    // The release mode: a load that only the comparison after it reads is the
    // memory operand of that cmp, and writes no register; NULL in debug.
    u8 *folded_loads;
    // The release mode: the values whose register another value shares
    // (register_shared, registers_coalesce); NULL in debug.
    u8 *lenders;
    // The jump tables of the release mode: for each block that heads a dense
    // switch, its place in switches, else IR_NO_VALUE. At the place: the
    // value, the least case (two words), the span, the default block, then
    // the block of each case from the least.
    u32 *switch_places;
    U32_Array switches;
    u8 *switch_links;  // the links of a switch after its head: no code reaches them
    u32 procedure_start; // the offset of the procedure in the code
    // The blocks that the end of the block being emitted falls into: the next
    // one, then each silent block after it (a jump to the block after it,
    // with no byte to emit), as positions in the order; and the position of
    // each block. In debug, the next block only.
    u32 fall_first;
    u32 fall_last;
    u32 *order_index;
    // The release mode: for each block, the block that a jump to it reaches
    // first with code: itself, or the target of an empty edge block (a jump
    // and nothing to move), which emits no byte. NULL in debug.
    u32 *forward;
    u32 fused;           // a comparison whose flags the next branch reads
    U32_Array failures;  // pairs: the place of the rel32 of a jae, the bounds check
    u8 fused_condition;
    u32 fused_select;    // a select that the comparison before it already made
    i32 vector_scratch;  // 16 bytes of the frame for the lanes of a vector, or 0

    u32 *block_offsets;  // in the code
    Patch *patches;
    u32 patch_count;
    u32 patch_capacity;
} Generator;

// The encoder.
static u8 *code_at(Emitter *e, u32 offset) {
    return e->code->base + offset;
}

static u32 code_offset(Emitter *e) {
    return (u32)e->code->used;
}

static void x64_emit(Emitter *e, u8 byte) {
    u8 *p = arena_push(e->code, 1, 1);
    *p = byte;
}

static void emit_u32(Emitter *e, u32 value) {
    for (u32 i = 0; i < 4; i++) x64_emit(e, (u8)(value >> (8 * i)));
}

static void emit_u64(Emitter *e, u64 value) {
    for (u32 i = 0; i < 8; i++) x64_emit(e, (u8)(value >> (8 * i)));
}

static void rex(Emitter *e, bool wide, u8 reg, u8 index, u8 base, bool force) {
    u8 value = (u8)(0x40 | (wide ? 8 : 0) | ((reg >> 3) << 2) | ((index >> 3) << 1) | (base >> 3));
    if (value != 0x40 || force) x64_emit(e, value);
}

// ModRM with a memory operand [base + displacement].
static void memory_operand(Emitter *e, u8 reg, u8 base, i32 displacement) {
    u8 low = base & 7;
    if (displacement == 0 && low != 5) {
        x64_emit(e, (u8)(((reg & 7) << 3) | low));
        if (low == 4) x64_emit(e, 0x24);
    } else if (displacement >= -128 && displacement <= 127) {
        x64_emit(e, (u8)(0x40 | ((reg & 7) << 3) | low));
        if (low == 4) x64_emit(e, 0x24);
        x64_emit(e, (u8)displacement);
    } else {
        x64_emit(e, (u8)(0x80 | ((reg & 7) << 3) | low));
        if (low == 4) x64_emit(e, 0x24);
        emit_u32(e, (u32)displacement);
    }
}

// op r/m64, r64 with two registers.
// wide: the 64-bit form (REX.W); the 32-bit form zero-extends its result.
static void register_register_sized(Emitter *e, bool wide, u8 opcode, u8 destination, u8 source) {
    rex(e, wide, source, 0, destination, false);
    x64_emit(e, opcode);
    x64_emit(e, (u8)(0xC0 | ((source & 7) << 3) | (destination & 7)));
}

static void register_register(Emitter *e, u8 opcode, u8 destination, u8 source) {
    register_register_sized(e, true, opcode, destination, source);
}

// A move between two registers of either class: mov, movq to or from xmm, movaps.
static void move(Emitter *e, u8 destination, u8 source) {
    if (destination == source) {
        // Nothing to move.
    } else if (!is_xmm(destination) && !is_xmm(source)) {
        register_register(e, 0x89, destination, source);
    } else if (is_xmm(destination) && is_xmm(source)) {
        u8 to = (u8)(destination - XMM0);
        u8 from = (u8)(source - XMM0);
        rex(e, false, to, 0, from, false);
        x64_emit(e, 0x0F);
        x64_emit(e, 0x28); // movaps
        x64_emit(e, (u8)(0xC0 | ((to & 7) << 3) | (from & 7)));
    } else {
        // movq xmm, r64 (66 REX.W 0F 6E) or movq r64, xmm (66 REX.W 0F 7E).
        bool into = is_xmm(destination);
        u8 xmm = (u8)((into ? destination : source) - XMM0);
        u8 general = into ? source : destination;
        x64_emit(e, 0x66);
        rex(e, true, xmm, 0, general, false);
        x64_emit(e, 0x0F);
        x64_emit(e, into ? 0x6E : 0x7E);
        x64_emit(e, (u8)(0xC0 | ((xmm & 7) << 3) | (general & 7)));
    }
}

static void move_constant(Emitter *e, u8 destination, i64 value) {
    if (value == 0) {
        rex(e, false, destination, 0, destination, false);
        x64_emit(e, 0x31);
        x64_emit(e, (u8)(0xC0 | ((destination & 7) << 3) | (destination & 7)));
    } else if (value > 0 && value <= 0xFFFFFFFF) {
        rex(e, false, 0, 0, destination, false);
        x64_emit(e, (u8)(0xB8 + (destination & 7)));
        emit_u32(e, (u32)value);
    } else if (value >= -0x80000000L && value < 0) {
        rex(e, true, 0, 0, destination, false);
        x64_emit(e, 0xC7);
        x64_emit(e, (u8)(0xC0 | (destination & 7)));
        emit_u32(e, (u32)value);
    } else {
        rex(e, true, 0, 0, destination, false);
        x64_emit(e, (u8)(0xB8 + (destination & 7)));
        emit_u64(e, (u64)value);
    }
}

static void load_frame(Emitter *e, u8 destination, i32 offset) {
    rex(e, true, destination, 0, RBP, false);
    x64_emit(e, 0x8B);
    memory_operand(e, destination, RBP, offset);
}

static void store_frame(Emitter *e, i32 offset, u8 source) {
    rex(e, true, source, 0, RBP, false);
    x64_emit(e, 0x89);
    memory_operand(e, source, RBP, offset);
}

static void lea_frame(Emitter *e, u8 destination, i32 offset) {
    rex(e, true, destination, 0, RBP, false);
    x64_emit(e, 0x8D);
    memory_operand(e, destination, RBP, offset);
}

// A value in a register is extended to 64 bits by its type.
static void x64_canonical(Emitter *e, u8 reg, Ir_Type type) {
    switch (type) {
    case IR_S8: rex(e, true, reg, 0, reg, false); x64_emit(e, 0x0F); x64_emit(e, 0xBE); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    case IR_U8: rex(e, false, reg, 0, reg, reg >= 4); x64_emit(e, 0x0F); x64_emit(e, 0xB6); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    case IR_S16: rex(e, true, reg, 0, reg, false); x64_emit(e, 0x0F); x64_emit(e, 0xBF); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    case IR_U16: rex(e, false, reg, 0, reg, false); x64_emit(e, 0x0F); x64_emit(e, 0xB7); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    case IR_S32: rex(e, true, reg, 0, reg, false); x64_emit(e, 0x63); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    case IR_U32: rex(e, false, reg, 0, reg, false); x64_emit(e, 0x89); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    default: break;
    }
}

static void push(Emitter *e, u8 reg) {
    rex(e, false, 0, 0, reg, false);
    x64_emit(e, (u8)(0x50 + (reg & 7)));
}

static void pop(Emitter *e, u8 reg) {
    rex(e, false, 0, 0, reg, false);
    x64_emit(e, (u8)(0x58 + (reg & 7)));
}

// Gives the value in the register.
static void load_value(Generator *g, u8 reg, u32 value) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Ir_Op op = (Ir_Op)ir->ops[value];
    if (op == IR_CONSTANT) {
        move_constant(e, reg, ir->constants[value]);
    } else if (op == IR_SLOT) {
        lea_frame(e, reg, g->locations[value].offset);
    } else if (op == IR_PROCEDURE) {
        // lea reg, [rip + displacement] to the start of the procedure, resolved as a call.
        rex(e, true, reg, 0, 0, false);
        x64_emit(e, 0x8D);
        x64_emit(e, (u8)(0x05 | ((reg & 7) << 3)));
        u32_array_push(e->arena, &e->call_offsets, code_offset(e));
        u32_array_push(e->arena, &e->call_offsets, ir->a[value]);
        emit_u32(e, 0);
    } else if (op == IR_DATA) {
        // lea reg, [rip + displacement]: the image resolves the displacement.
        rex(e, true, reg, 0, 0, false);
        x64_emit(e, 0x8D);
        x64_emit(e, (u8)(0x05 | ((reg & 7) << 3)));
        Program *program = g->program;
        (void)program;
        u32_array_push(e->arena, &e->references, code_offset(e));
        u32_array_push(e->arena, &e->references, ir->a[value]);
        u32_array_push(e->arena, &e->references, ir->b[value]);
        emit_u32(e, 0);
    } else if (g->locations[value].reg != NO_REGISTER) {
        move(e, reg, g->locations[value].reg);
    } else {
        load_frame(e, reg, g->locations[value].offset);
    }
}

// The SSE forms on xmm0 to xmm7: a prefix, 0F, an opcode, then the operand.
static void sse_frame(Emitter *e, u8 prefix, u8 opcode, u8 xmm, i32 offset) {
    x64_emit(e, prefix);
    rex(e, false, xmm, 0, RBP, false);
    x64_emit(e, 0x0F);
    x64_emit(e, opcode);
    memory_operand(e, xmm, RBP, offset);
}

// An SSE form with a memory operand [base + displacement]: movdqu loads (6F)
// and stores (7F).
static void sse_memory_at(Emitter *e, u8 prefix, u8 opcode, u8 xmm, u8 base, i32 displacement) {
    x64_emit(e, prefix);
    rex(e, false, xmm, 0, base, false);
    x64_emit(e, 0x0F);
    x64_emit(e, opcode);
    memory_operand(e, xmm, base, displacement);
}

static void sse_memory(Emitter *e, u8 prefix, u8 opcode, u8 xmm, u8 base) {
    sse_memory_at(e, prefix, opcode, xmm, base, 0);
}

// A vector of 16 bytes into xmm n, from its place: its register, 16 bytes of
// the frame, or the constant 0 (pxor).
static void sse_registers(Emitter *e, u8 prefix, u8 opcode, u8 destination, u8 source);

static u64 ir_type_size(Ir_Type type) {
    return type == IR_S8 || type == IR_U8 ? 1 : type == IR_S16 || type == IR_U16 ? 2 : type == IR_S32 || type == IR_U32 || type == IR_F32 ? 4 : type == IR_V128 ? 16 : 8;
}

// The prefix and the opcode of SSE2 for a vector operation on lanes of a type.
static u8 vector_prefix(Ir_Type lane) {
    return lane == IR_F32 ? 0 : 0x66;
}

static u8 vector_opcode(Ir_Type lane, Vector_Op operation) {
    u8 result = 0;
    if (lane == IR_F32 || lane == IR_F64) {
        static const u8 float_opcodes[] = {0x58, 0x5C, 0x59, 0x5E};
        result = float_opcodes[operation];
    } else {
        u32 size = lane == IR_S8 || lane == IR_U8 ? 0 : lane == IR_S16 || lane == IR_U16 ? 1 : lane == IR_S32 || lane == IR_U32 ? 2 : 3;
        static const u8 add_opcodes[] = {0xFC, 0xFD, 0xFE, 0xD4};
        static const u8 subtract_opcodes[] = {0xF8, 0xF9, 0xFA, 0xFB};
        switch (operation) {
        case VECTOR_ADD: result = add_opcodes[size]; break;
        case VECTOR_SUBTRACT: result = subtract_opcodes[size]; break;
        case VECTOR_MULTIPLY: result = 0xD5; break; // pmullw: the lowering keeps it to 16-bit lanes
        case VECTOR_AND: result = 0xDB; break;
        case VECTOR_OR: result = 0xEB; break;
        case VECTOR_XOR: result = 0xEF; break;
        case VECTOR_AND_NOT: result = 0xDF; break;
        default: break;
        }
    }
    return result;
}

static void vector_from(Generator *g, u8 xmm, Location location, bool zero) {
    Emitter *e = g->e;
    if (zero) {
        sse_registers(e, 0x66, 0xEF, xmm, xmm);
    } else if (is_xmm(location.reg)) {
        if (location.reg - XMM0 != xmm) {
            rex(e, false, xmm, 0, (u8)(location.reg - XMM0), false);
            x64_emit(e, 0x0F);
            x64_emit(e, 0x28); // movaps
            x64_emit(e, (u8)(0xC0 | ((xmm & 7) << 3) | ((location.reg - XMM0) & 7)));
        }
    } else {
        sse_memory_at(e, 0xF3, 0x6F, xmm, RBP, location.offset); // movdqu
    }
}

static void vector_to(Generator *g, Location location, u8 xmm) {
    Emitter *e = g->e;
    if (is_xmm(location.reg)) {
        if (location.reg - XMM0 != xmm) {
            rex(e, false, (u8)(location.reg - XMM0), 0, xmm, false);
            x64_emit(e, 0x0F);
            x64_emit(e, 0x28);
            x64_emit(e, (u8)(0xC0 | (((location.reg - XMM0) & 7) << 3) | (xmm & 7)));
        }
    } else if (location.offset != 0) {
        sse_memory_at(e, 0xF3, 0x7F, xmm, RBP, location.offset);
    }
}

static void vector_load(Generator *g, u8 xmm, u32 value) {
    vector_from(g, xmm, g->locations[value], g->ir->ops[value] == IR_CONSTANT);
}

// The xmm register of a vector operand: its own, or xmm n loaded with it.
static u8 vector_operand(Generator *g, u32 value, u8 xmm) {
    u8 result = xmm;
    Location location = g->locations[value];
    if (g->ir->ops[value] != IR_CONSTANT && is_xmm(location.reg)) result = (u8)(location.reg - XMM0);
    else vector_load(g, xmm, value);
    return result;
}

static void sse_registers(Emitter *e, u8 prefix, u8 opcode, u8 destination, u8 source) {
    if (prefix != 0) x64_emit(e, prefix);
    rex(e, false, destination, 0, source, false);
    x64_emit(e, 0x0F);
    x64_emit(e, opcode);
    x64_emit(e, (u8)(0xC0 | ((destination & 7) << 3) | (source & 7)));
}

// movq xmm, gpr and movq gpr, xmm.
static void move_to_xmm(Emitter *e, u8 xmm, u8 reg) {
    x64_emit(e, 0x66);
    rex(e, true, xmm, 0, reg, false);
    x64_emit(e, 0x0F);
    x64_emit(e, 0x6E);
    x64_emit(e, (u8)(0xC0 | ((xmm & 7) << 3) | (reg & 7)));
}

static void move_from_xmm(Emitter *e, u8 reg, u8 xmm) {
    x64_emit(e, 0x66);
    rex(e, true, xmm, 0, reg, false);
    x64_emit(e, 0x0F);
    x64_emit(e, 0x7E);
    x64_emit(e, (u8)(0xC0 | ((xmm & 7) << 3) | (reg & 7)));
}

static void store_value(Generator *g, u32 value, u8 reg);

// A float value in an xmm register: its bits through r11 or from its slot.
static void load_float(Generator *g, u8 xmm, u32 value) {
    Ir *ir = g->ir;
    if (ir->ops[value] != IR_CONSTANT && is_xmm(g->locations[value].reg)) {
        move(g->e, (u8)(XMM0 + xmm), g->locations[value].reg);
    } else if (ir->ops[value] == IR_CONSTANT || g->locations[value].reg != NO_REGISTER) {
        load_value(g, R11, value);
        move_to_xmm(g->e, xmm, R11);
    } else {
        sse_frame(g->e, ir->types[value] == IR_F32 ? 0xF3 : 0xF2, 0x10, xmm, g->locations[value].offset);
    }
}

// The xmm register of a float operand: its own, or the scratch loaded with it.
static u8 float_operand(Generator *g, u32 value, u8 scratch) {
    u8 result = scratch;
    if (g->ir->ops[value] != IR_CONSTANT && is_xmm(g->locations[value].reg)) result = (u8)(g->locations[value].reg - XMM0);
    else load_float(g, scratch, value);
    return result;
}

static void store_float(Generator *g, u32 value, u8 xmm) {
    if (is_xmm(g->locations[value].reg)) {
        move(g->e, g->locations[value].reg, (u8)(XMM0 + xmm));
    } else {
        move_from_xmm(g->e, R11, xmm);
        store_value(g, value, R11);
    }
}

static void store_value(Generator *g, u32 value, u8 reg) {
    Location location = g->locations[value];
    if (location.reg != NO_REGISTER) move(g->e, location.reg, reg);
    else if (location.offset != 0) store_frame(g->e, location.offset, reg);
}

// load_value with no write of the flags: 0 is a mov of an immediate, not an xor.
static void load_keeping_flags(Generator *g, u8 reg, u32 value) {
    Emitter *e = g->e;
    if (g->ir->ops[value] == IR_CONSTANT && g->ir->constants[value] == 0) {
        rex(e, false, 0, 0, reg, false);
        x64_emit(e, (u8)(0xB8 + (reg & 7)));
        emit_u32(e, 0);
    } else {
        load_value(g, reg, value);
    }
}

// The register that holds a value, or NO_REGISTER: a constant, an address,
// or a value in the frame.
static u8 register_of(Generator *g, u32 value) {
    Ir_Op op = (Ir_Op)g->ir->ops[value];
    bool placed = op != IR_CONSTANT && op != IR_SLOT && op != IR_PROCEDURE && op != IR_DATA && !is_xmm(g->locations[value].reg);
    return placed ? g->locations[value].reg : NO_REGISTER;
}

// The register where an instruction writes its value: the register of the
// value, or rax for a value in the frame, which store_value writes after.
static u8 result_register(Generator *g, u32 value) {
    u8 result = register_of(g, value);
    return result == NO_REGISTER ? RAX : result;
}

// The register of the value, or the scratch register loaded with it.
static u8 operand_register(Generator *g, u32 value, u8 scratch) {
    u8 result = register_of(g, value);
    if (result == NO_REGISTER) {
        load_value(g, scratch, value);
        result = scratch;
    }
    return result;
}

// A constant that an instruction holds as a sign-extended 32-bit immediate.
static bool immediate_of(Ir *ir, u32 value, i32 *immediate) {
    i64 constant = ir->constants[value];
    bool result = ir->ops[value] == IR_CONSTANT && constant >= (i64)-2147483647 - 1 && constant <= (i64)2147483647;
    if (result) *immediate = (i32)constant;
    return result;
}

// The group of 81 and 83 on a register: add 0, or 1, and 4, sub 5, xor 6, cmp 7.
static void register_immediate_sized(Emitter *e, bool wide, u8 extension, u8 reg, i32 immediate) {
    bool small = immediate >= -128 && immediate <= 127;
    rex(e, wide, 0, 0, reg, false);
    x64_emit(e, small ? 0x83 : 0x81);
    x64_emit(e, (u8)(0xC0 | (extension << 3) | (reg & 7)));
    if (small) x64_emit(e, (u8)immediate);
    else emit_u32(e, (u32)immediate);
}

static void register_immediate(Emitter *e, u8 extension, u8 reg, i32 immediate) {
    register_immediate_sized(e, true, extension, reg, immediate);
}

// A parallel move: each destination takes the value that its source held
// before any of the moves. A source is a value; a destination is a register
// or a slot. A cycle of registers breaks through r11.
typedef struct Move {
    Location destination;
    u32 value;     // the source value
    u8 from_reg;   // the register of the source, or NO_REGISTER
    bool done;
} Move;

static bool location_equal(Location a, Location b) {
    return a.reg == b.reg && (a.reg != NO_REGISTER || a.offset == b.offset);
}

static void move_to(Generator *g, Location destination, u8 source_reg) {
    if (destination.reg != NO_REGISTER) move(g->e, destination.reg, source_reg);
    else if (is_xmm(source_reg)) sse_frame(g->e, 0x66, 0xD6, (u8)(source_reg - XMM0), destination.offset); // movq [frame], xmm
    else store_frame(g->e, destination.offset, source_reg);
}

// A scratch register that no pending move reads or writes. The release mode
// keeps values in r10 and rdx, so neither is a scratch there.
static u8 free_temporary(Move *moves, u32 count, bool release) {
    static const u8 candidates[5] = {R11, R10, RAX, RCX, RDX};
    u8 result = NO_REGISTER;
    for (u32 c = 0; c < 5 && result == NO_REGISTER; c++) {
        if (release && (candidates[c] == R10 || candidates[c] == RDX)) continue;
        bool busy = false;
        for (u32 j = 0; j < count && !busy; j++) {
            if (moves[j].done) continue;
            if (moves[j].from_reg == candidates[c] || moves[j].destination.reg == candidates[c]) busy = true;
        }
        if (!busy) result = candidates[c];
    }
    ASSERT(result != NO_REGISTER);
    return result;
}

static void parallel_move(Generator *g, Move *moves, u32 count) {
    Emitter *e = g->e;
    u32 remaining = 0;
    for (u32 i = 0; i < count; i++) {
        moves[i].done = false;
        Location source = {moves[i].from_reg, 0};
        Ir_Op source_op = (Ir_Op)g->ir->ops[moves[i].value];
        if (moves[i].from_reg == NO_REGISTER && source_op != IR_CONSTANT && source_op != IR_SLOT && source_op != IR_DATA && source_op != IR_PROCEDURE) {
            source = g->locations[moves[i].value];
            if (source.reg != NO_REGISTER) moves[i].from_reg = source.reg;
        }
        if (moves[i].from_reg != NO_REGISTER && location_equal(moves[i].destination, (Location){moves[i].from_reg, 0})) moves[i].done = true;
        else if (moves[i].from_reg == NO_REGISTER && source.reg == NO_REGISTER && source.offset != 0 && location_equal(moves[i].destination, source)) moves[i].done = true;
        if (!moves[i].done) remaining++;
    }
    while (remaining > 0) {
        bool progress = false;
        for (u32 i = 0; i < count; i++) {
            if (moves[i].done) continue;
            // A destination that another pending move still reads must wait.
            bool blocked = false;
            for (u32 j = 0; j < count && !blocked; j++) {
                if (j == i || moves[j].done) continue;
                if (moves[i].destination.reg != NO_REGISTER && moves[j].from_reg == moves[i].destination.reg) blocked = true;
                if (moves[i].destination.reg == NO_REGISTER && moves[j].from_reg == NO_REGISTER) {
                    Location other = g->locations[moves[j].value];
                    Ir_Op other_op = (Ir_Op)g->ir->ops[moves[j].value];
                    bool is_frame = other_op != IR_CONSTANT && other_op != IR_SLOT && other_op != IR_DATA && other_op != IR_PROCEDURE && other.reg == NO_REGISTER;
                    if (is_frame && other.offset == moves[i].destination.offset) blocked = true;
                }
            }
            if (!blocked) {
                if (moves[i].from_reg != NO_REGISTER) {
                    move_to(g, moves[i].destination, moves[i].from_reg);
                } else if (moves[i].destination.reg != NO_REGISTER && !is_xmm(moves[i].destination.reg)) {
                    load_value(g, moves[i].destination.reg, moves[i].value);
                } else {
                    // To the frame, or to an xmm register: through a free general register.
                    moves[i].done = true;
                    u8 temporary = free_temporary(moves, count, g->release);
                    moves[i].done = false;
                    load_value(g, temporary, moves[i].value);
                    move_to(g, moves[i].destination, temporary);
                }
                moves[i].done = true;
                remaining--;
                progress = true;
            }
        }
        if (!progress) {
            // A cycle: the source of the first pending move goes to a scratch
            // register, and each move that reads it reads the copy.
            u32 i = 0;
            while (moves[i].done) i++;
            u8 temporary = free_temporary(moves, count, g->release);
            if (moves[i].from_reg != NO_REGISTER) {
                u8 held = moves[i].from_reg;
                move(e, temporary, held);
                for (u32 j = 0; j < count; j++) {
                    if (!moves[j].done && moves[j].from_reg == held) moves[j].from_reg = temporary;
                }
            } else {
                u32 value = moves[i].value;
                load_value(g, temporary, value);
                for (u32 j = 0; j < count; j++) {
                    if (!moves[j].done && moves[j].from_reg == NO_REGISTER && moves[j].value == value) moves[j].from_reg = temporary;
                }
            }
        }
    }
}

static u32 block_forward(Generator *g, u32 block) {
    return g->forward != NULL && block < g->ir->block_count ? g->forward[block] : block;
}

static void patch_based(Generator *g, u32 at, u32 target, u32 base) {
    if (g->patch_count == g->patch_capacity) fault_stop(__FILE__, __LINE__, "the jumps of a procedure passed their bound");
    g->patches[g->patch_count].at = at;
    g->patches[g->patch_count].target = block_forward(g, target);
    g->patches[g->patch_count].base = base;
    g->patch_count++;
}

static void patch_add(Generator *g, u32 at, u32 target) {
    patch_based(g, at, target, at + 4);
}

static void jump_to(Generator *g, u32 block) {
    x64_emit(g->e, 0xE9);
    patch_add(g, code_offset(g->e), block);
    emit_u32(g->e, 0);
}

static void jump_if(Generator *g, u8 condition, u32 block) {
    x64_emit(g->e, 0x0F);
    x64_emit(g->e, (u8)(0x80 | condition));
    patch_add(g, code_offset(g->e), block);
    emit_u32(g->e, 0);
}

// A short forward jump inside the code of one instruction: gives the place of its byte.
static u32 short_jump(Emitter *e, u8 opcode) {
    x64_emit(e, opcode);
    x64_emit(e, 0);
    return code_offset(e) - 1;
}

static void short_land(Emitter *e, u32 at) {
    *code_at(e, at) = (u8)(code_offset(e) - (at + 1));
}

enum {
    CONDITION_BELOW = 0x2, CONDITION_ABOVE_EQUAL = 0x3, CONDITION_EQUAL = 0x4, CONDITION_NOT_EQUAL = 0x5,
    CONDITION_BELOW_EQUAL = 0x6, CONDITION_ABOVE = 0x7, CONDITION_LESS = 0xC, CONDITION_GREATER_EQUAL = 0xD,
    CONDITION_LESS_EQUAL = 0xE, CONDITION_GREATER = 0xF,
};

static u8 condition_of(Ir_Op op, bool is_signed) {
    u8 result = CONDITION_EQUAL;
    switch (op) {
    case IR_EQUAL: result = CONDITION_EQUAL; break;
    case IR_NOT_EQUAL: result = CONDITION_NOT_EQUAL; break;
    case IR_LESS: result = is_signed ? CONDITION_LESS : CONDITION_BELOW; break;
    case IR_LESS_EQUAL: result = is_signed ? CONDITION_LESS_EQUAL : CONDITION_BELOW_EQUAL; break;
    case IR_GREATER: result = is_signed ? CONDITION_GREATER : CONDITION_ABOVE; break;
    case IR_GREATER_EQUAL: result = is_signed ? CONDITION_GREATER_EQUAL : CONDITION_ABOVE_EQUAL; break;
    default: break;
    }
    return result;
}

// mov of a width between a register and [base + displacement]: load or store.
static void memory_move(Emitter *e, bool load, u32 width, u8 reg, u8 base, i32 displacement) {
    if (width == 2) x64_emit(e, 0x66);
    rex(e, width == 8, reg, 0, base, width == 1 && reg >= 4);
    if (width == 1) x64_emit(e, load ? 0x8A : 0x88);
    else x64_emit(e, load ? 0x8B : 0x89);
    memory_operand(e, reg, base, displacement);
}

// Copies or zeroes a count of bytes from [rcx] to [rax], through r11.
static void sse_memory_at(Emitter *e, u8 prefix, u8 opcode, u8 xmm, u8 base, i32 displacement);

static void copy_bytes(Emitter *e, u32 count, bool zero) {
    u32 offset = 0;
    if (zero) move_constant(e, R11, 0);
    // A copy of 16-byte pieces up to 128 bytes: movdqu, so a vector that one
    // store of 16 bytes wrote reads back whole (store forwarding).
    if (!zero && count <= 128) {
        while (count >= 16) {
            sse_memory_at(e, 0xF3, 0x6F, 0, RCX, (i32)offset);
            sse_memory_at(e, 0xF3, 0x7F, 0, RAX, (i32)offset);
            offset += 16;
            count -= 16;
        }
    }
    if (count > 128) {
        // A loop over words: rdx counts them.
        u32 words = count / 8;
        move_constant(e, RDX, words);
        u32 top = code_offset(e);
        if (!zero) memory_move(e, true, 8, R11, RCX, 0);
        memory_move(e, false, 8, R11, RAX, 0);
        // add rax, 8; add rcx, 8; dec rdx; jnz top
        rex(e, true, 0, 0, RAX, false); x64_emit(e, 0x83); x64_emit(e, (u8)(0xC0 | (RAX & 7))); x64_emit(e, 8);
        if (!zero) { rex(e, true, 0, 0, RCX, false); x64_emit(e, 0x83); x64_emit(e, (u8)(0xC0 | (RCX & 7))); x64_emit(e, 8); }
        rex(e, true, 0, 0, RDX, false); x64_emit(e, 0xFF); x64_emit(e, (u8)(0xC8 | (RDX & 7)));
        x64_emit(e, 0x75);
        x64_emit(e, (u8)(top - (code_offset(e) + 1)));
        count -= words * 8;
    }
    while (count > 0) {
        u32 width = count >= 8 ? 8 : count >= 4 ? 4 : count >= 2 ? 2 : 1;
        if (!zero) memory_move(e, true, width, R11, RCX, (i32)offset);
        memory_move(e, false, width, R11, RAX, (i32)offset);
        offset += width;
        count -= width;
    }
}

static void epilogue(Generator *g) {
    Emitter *e = g->e;
    // movdqu xmm6 to xmm15 back from the frame.
    for (u32 k = 0; k < 10 && g->win64; k++) sse_memory_at(e, 0xF3, 0x6F, (u8)(6 + k), RBP, g->xmm_save + (i32)(16 * k));
    if (g->saved_count > 0) {
        // rsp back to the saved registers: lea rsp, [rbp - 8 * count]
        rex(e, true, RSP, 0, RBP, false);
        x64_emit(e, 0x8D);
        memory_operand(e, RSP, RBP, -(i32)(8 * g->saved_count));
        for (u32 i = g->saved_count; i > 0; i--) pop(e, g->saved[i - 1]);
    } else {
        move(e, RSP, RBP);
    }
    pop(e, RBP);
    x64_emit(e, 0xC3);
}

// The instructions on floats: the operands in xmm0 and xmm1, the result in
// its slot. Ordered comparisons are false for NaN, == is false and != true.
static void emit_float(Generator *g, u32 v) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Ir_Op op = (Ir_Op)ir->ops[v];
    Ir_Type type = (Ir_Type)ir->types[v];
    u32 a = ir->a[v];
    Ir_Type operand_type = (Ir_Type)ir->types[a];
    u8 prefix = operand_type == IR_F32 ? 0xF3 : 0xF2;
    switch (op) {
    case IR_ADD:
    case IR_SUBTRACT:
    case IR_MULTIPLY:
    case IR_DIVIDE: {
        u8 opcode = op == IR_ADD ? 0x58 : op == IR_SUBTRACT ? 0x5C : op == IR_MULTIPLY ? 0x59 : 0x5E;
        u32 b = ir->b[v];
        u8 d = is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : NO_REGISTER;
        bool commutes = op == IR_ADD || op == IR_MULTIPLY;
        // The release mode works in the register of the result: d = a, then
        // d op= b, with a and b swapped when b holds d and the operation commutes.
        if (g->release && d != NO_REGISTER && commutes && a != b && ir->ops[b] != IR_CONSTANT && g->locations[b].reg == XMM0 + d) {
            u32 swapped = a;
            a = b;
            b = swapped;
        }
        bool b_in_d = ir->ops[b] != IR_CONSTANT && g->locations[b].reg == XMM0 + d && a != b;
        if (g->release && d != NO_REGISTER && !b_in_d) {
            u8 source = float_operand(g, b, 1);
            load_float(g, d, a);
            sse_registers(e, prefix, opcode, d, source);
        } else {
            load_float(g, 0, a);
            sse_registers(e, prefix, opcode, 0, float_operand(g, b, 1));
            store_float(g, v, 0);
        }
        break;
    }
    case IR_NEGATE: {
        // The sign bit flips.
        load_value(g, RAX, a);
        move_constant(e, RCX, operand_type == IR_F32 ? (i64)0x80000000 : (i64)((u64)1 << 63));
        register_register(e, 0x31, RAX, RCX);
        store_value(g, v, RAX);
        break;
    }
    case IR_EQUAL:
    case IR_NOT_EQUAL:
    case IR_LESS:
    case IR_LESS_EQUAL:
    case IR_GREATER:
    case IR_GREATER_EQUAL: {
        // a < b is b > a: "above" after ucomis of b with a, false when unordered.
        // The release mode reads the first operand in its register, and
        // leaves the flags to a branch that alone reads the result: ja or jae
        // is false when unordered too.
        bool swap = op == IR_LESS || op == IR_LESS_EQUAL;
        u32 first = swap ? ir->b[v] : a;
        u8 first_register = 0;
        if (g->release) first_register = float_operand(g, first, 0);
        else load_float(g, 0, first);
        sse_registers(e, operand_type == IR_F64 ? 0x66 : 0, 0x2E, first_register, float_operand(g, swap ? a : ir->b[v], 1));
        u32 next = g->following;
        bool ordered = op != IR_EQUAL && op != IR_NOT_EQUAL;
        if (g->release && ordered && next != IR_NO_VALUE && ir->ops[next] == IR_BRANCH && ir->a[next] == v && g->interval_ends[v] <= g->positions[next]) {
            g->fused = v;
            g->fused_condition = (op == IR_LESS || op == IR_GREATER) ? CONDITION_ABOVE : CONDITION_ABOVE_EQUAL;
            break;
        }
        if (op == IR_EQUAL || op == IR_NOT_EQUAL) {
            // sete/setne al, setnp/setp cl, then and/or.
            x64_emit(e, 0x0F); x64_emit(e, op == IR_EQUAL ? 0x94 : 0x95); x64_emit(e, 0xC0);
            x64_emit(e, 0x0F); x64_emit(e, op == IR_EQUAL ? 0x9B : 0x9A); x64_emit(e, 0xC1);
            x64_emit(e, op == IR_EQUAL ? 0x20 : 0x08); x64_emit(e, 0xC8);
        } else {
            u8 condition = (op == IR_LESS || op == IR_GREATER) ? 0x97 : 0x93;
            x64_emit(e, 0x0F); x64_emit(e, condition); x64_emit(e, 0xC0);
        }
        x64_canonical(e, RAX, IR_U8);
        store_value(g, v, RAX);
        break;
    }
    case IR_CONVERT: {
        bool from_float = ir_type_is_float(operand_type);
        bool to_float = ir_type_is_float(type);
        bool source_signed = (ir->b2[v] & 1) != 0;
        bool target_signed = (ir->b2[v] & 2) != 0;
        if (from_float && to_float) {
            load_float(g, 0, a);
            if (operand_type != type) sse_registers(e, operand_type == IR_F32 ? 0xF3 : 0xF2, 0x5A, 0, 0);
            store_float(g, v, 0);
        } else if (to_float) {
            // An integer to a float. An unsigned 64-bit value with its top bit
            // set halves, keeps its low bit, converts, then doubles.
            u8 to_prefix = type == IR_F32 ? 0xF3 : 0xF2;
            bool unsigned_wide = !source_signed && operand_type == IR_64;
            if (g->release && !unsigned_wide && is_xmm(g->locations[v].reg)) {
                // The release mode reads the register of the operand and
                // writes the register of the result. cvtsi2sd writes the low
                // lane only and keeps the rest of its register: without the
                // xorps, it waits for the last write of that register, a
                // divide of the turn before in a loop.
                u8 d = (u8)(g->locations[v].reg - XMM0);
                u8 source = operand_register(g, a, RAX);
                sse_registers(e, 0, 0x57, d, d);
                x64_emit(e, to_prefix); rex(e, true, d, 0, source, false); x64_emit(e, 0x0F); x64_emit(e, 0x2A);
                x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (source & 7)));
                break;
            }
            load_value(g, RAX, a);
            // As above: no wait for the last write of xmm0.
            sse_registers(e, 0, 0x57, 0, 0);
            if (unsigned_wide) {
                register_register(e, 0x85, RAX, RAX);
                u32 negative = short_jump(e, 0x78);
                x64_emit(e, to_prefix); rex(e, true, 0, 0, RAX, false); x64_emit(e, 0x0F); x64_emit(e, 0x2A); x64_emit(e, 0xC0);
                u32 done = short_jump(e, 0xEB);
                short_land(e, negative);
                move(e, RCX, RAX);
                rex(e, true, 0, 0, RCX, false); x64_emit(e, 0xD1); x64_emit(e, (u8)(0xE8 | (RCX & 7))); // shr rcx, 1
                rex(e, false, 0, 0, RAX, false); x64_emit(e, 0x83); x64_emit(e, (u8)(0xE0 | (RAX & 7))); x64_emit(e, 1); // and eax, 1
                register_register(e, 0x09, RCX, RAX);
                x64_emit(e, to_prefix); rex(e, true, 0, 0, RCX, false); x64_emit(e, 0x0F); x64_emit(e, 0x2A); x64_emit(e, (u8)(0xC0 | (RCX & 7)));
                sse_registers(e, to_prefix, 0x58, 0, 0);
                short_land(e, done);
            } else {
                x64_emit(e, to_prefix); rex(e, true, 0, 0, RAX, false); x64_emit(e, 0x0F); x64_emit(e, 0x2A); x64_emit(e, 0xC0);
            }
            store_float(g, v, 0);
        } else {
            // A float to an integer, toward zero. An unsigned 64-bit target
            // takes the values from 2^63 by a subtraction first.
            u8 from_prefix = operand_type == IR_F32 ? 0xF3 : 0xF2;
            load_float(g, 0, a);
            if (!target_signed && type == IR_64) {
                double limit = 9223372036854775808.0;
                float limit_narrow = 9223372036854775808.0f;
                i64 bits = 0;
                if (operand_type == IR_F32) {
                    u32 narrow_bits;
                    memcpy(&narrow_bits, &limit_narrow, 4);
                    bits = narrow_bits;
                } else {
                    memcpy(&bits, &limit, 8);
                }
                move_constant(e, R11, bits);
                move_to_xmm(e, 1, R11);
                sse_registers(e, operand_type == IR_F64 ? 0x66 : 0, 0x2E, 0, 1);
                u32 large = short_jump(e, 0x73); // jae
                x64_emit(e, from_prefix); rex(e, true, 0, 0, 0, false); x64_emit(e, 0x0F); x64_emit(e, 0x2C); x64_emit(e, 0xC0);
                u32 done = short_jump(e, 0xEB);
                short_land(e, large);
                sse_registers(e, from_prefix, 0x5C, 0, 1);
                x64_emit(e, from_prefix); rex(e, true, 0, 0, 0, false); x64_emit(e, 0x0F); x64_emit(e, 0x2C); x64_emit(e, 0xC0);
                move_constant(e, RCX, (i64)((u64)1 << 63));
                register_register(e, 0x31, RAX, RCX);
                short_land(e, done);
            } else {
                x64_emit(e, from_prefix); rex(e, true, 0, 0, 0, false); x64_emit(e, 0x0F); x64_emit(e, 0x2C); x64_emit(e, 0xC0);
            }
            x64_canonical(e, RAX, type);
            store_value(g, v, RAX);
        }
        break;
    }
    default:
        break;
    }
}

// An instruction on the memory at r10 with a register, of the width of the
// type: 66 for 16 bits, REX.W for 64; the opcode of 8 bits, plus 1 for the others.
static void atomic_memory(Emitter *e, Ir_Type type, bool lock, bool two_byte, u8 opcode, u8 reg) {
    u32 size = type == IR_S8 || type == IR_U8 ? 1 : type == IR_S16 || type == IR_U16 ? 2 : type == IR_S32 || type == IR_U32 ? 4 : 8;
    if (lock) x64_emit(e, 0xF0);
    if (size == 2) x64_emit(e, 0x66);
    rex(e, size == 8, reg, 0, R10, size == 1 && reg >= 4);
    if (two_byte) x64_emit(e, 0x0F);
    x64_emit(e, size == 1 ? opcode : (u8)(opcode + 1));
    memory_operand(e, reg, R10, 0);
}

static void emit_atomic(Generator *g, u32 v) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Ir_Type type = (Ir_Type)ir->types[v];
    u32 kind = ir->b2[v] & 15;
    u32 order = ir->b2[v] >> 4;
    load_value(g, R10, ir->a[v]);
    if (kind == ATOMIC_CAS) {
        // lock cmpxchg: rax holds the expected value and gets the old one; dl the success.
        load_value(g, RAX, ir->b[v]);
        load_value(g, RCX, ir->c[v]);
        atomic_memory(e, type, true, true, 0xB0, RCX);
        x64_emit(e, 0x0F); x64_emit(e, 0x94); x64_emit(e, 0xC2); // sete dl
        x64_emit(e, 0x0F); x64_emit(e, 0xB6); x64_emit(e, 0xD2); // movzx edx, dl
        x64_canonical(e, RAX, type);
        store_value(g, v, RAX);
    } else {
        load_value(g, R11, ir->b[v]);
        move(e, RCX, R11);
        switch (kind) {
        case ATOMIC_STORE:
            // A store of sequential order is an xchg; the others are a plain store.
            if (order == ORDER_SEQUENTIAL) atomic_memory(e, type, false, false, 0x86, RCX);
            else atomic_memory(e, type, false, false, 0x88, RCX);
            break;
        case ATOMIC_ADD:
        case ATOMIC_SUBTRACT:
            if (kind == ATOMIC_SUBTRACT) {
                rex(e, true, 0, 0, RCX, false);
                x64_emit(e, 0xF7);
                x64_emit(e, (u8)(0xC0 | (3 << 3) | (RCX & 7))); // neg rcx
            }
            atomic_memory(e, type, true, true, 0xC0, RCX);
            x64_canonical(e, RCX, type);
            store_value(g, v, RCX);
            break;
        case ATOMIC_EXCHANGE:
            atomic_memory(e, type, false, false, 0x86, RCX);
            x64_canonical(e, RCX, type);
            store_value(g, v, RCX);
            break;
        default: {
            // and, or, xor, nand: a loop of lock cmpxchg from the value in memory.
            atomic_memory(e, type, false, false, 0x8A, RAX);
            u32 retry = code_offset(e);
            move(e, RCX, RAX);
            u8 opcode = kind == ATOMIC_OR ? 0x09 : kind == ATOMIC_XOR ? 0x31 : 0x21;
            register_register(e, opcode, RCX, R11);
            if (kind == ATOMIC_NAND) {
                rex(e, true, 0, 0, RCX, false);
                x64_emit(e, 0xF7);
                x64_emit(e, (u8)(0xC0 | (2 << 3) | (RCX & 7))); // not rcx
            }
            atomic_memory(e, type, true, true, 0xB0, RCX);
            x64_emit(e, 0x75);
            x64_emit(e, (u8)(retry - (code_offset(e) + 1)));
            x64_canonical(e, RAX, type);
            store_value(g, v, RAX);
            break;
        }
        }
    }
}

// The moves of the vector phis of a target, all at once: a move waits while
// another one still reads its destination; a cycle breaks through xmm1.
// Vectors never meet the general registers, so these moves come before the
// others and touch none of their places.
static void vector_moves(Generator *g, U32_Array *instructions, u32 index) {
    Ir *ir = g->ir;
    u32 capacity = 0;
    for (u32 i = 0; i < instructions->count && ir->ops[instructions->items[i]] == IR_PHI; i++) {
        u32 phi = instructions->items[i];
        if (ir->types[phi] == IR_V128 && (g->locations[phi].reg != NO_REGISTER || g->locations[phi].offset != 0)) capacity++;
    }
    if (capacity > 0) {
        Temp scratch = scratch_begin(&g->arena, 1);
        Location *destinations = ARENA_PUSH_ARRAY(scratch.arena, Location, capacity);
        Location *sources = ARENA_PUSH_ARRAY(scratch.arena, Location, capacity);
        bool *zeros = ARENA_PUSH_ARRAY(scratch.arena, bool, capacity);
        bool *done = ARENA_PUSH_ARRAY(scratch.arena, bool, capacity);
        u32 count = 0;
        for (u32 i = 0; i < instructions->count && ir->ops[instructions->items[i]] == IR_PHI; i++) {
            u32 phi = instructions->items[i];
            if (ir->types[phi] != IR_V128 || (g->locations[phi].reg == NO_REGISTER && g->locations[phi].offset == 0)) continue;
            u32 value = ir->extra.items[ir->c[phi] + 1 + index];
            destinations[count] = g->locations[phi];
            sources[count] = g->locations[value];
            zeros[count] = ir->ops[value] == IR_CONSTANT;
            done[count] = !zeros[count] && location_equal(destinations[count], sources[count]);
            count++;
        }
        u32 remaining = 0;
        for (u32 i = 0; i < count; i++) remaining += done[i] ? 0 : 1;
        while (remaining > 0) {
            bool progress = false;
            for (u32 i = 0; i < count; i++) {
                if (done[i]) continue;
                bool blocked = false;
                for (u32 j = 0; j < count && !blocked; j++) {
                    if (j != i && !done[j] && !zeros[j] && location_equal(sources[j], destinations[i])) blocked = true;
                }
                if (!blocked) {
                    vector_from(g, 0, sources[i], zeros[i]);
                    vector_to(g, destinations[i], 0);
                    done[i] = true;
                    remaining--;
                    progress = true;
                }
            }
            if (!progress) {
                u32 i = 0;
                while (done[i]) i++;
                Location held = sources[i];
                vector_from(g, 1, held, false);
                for (u32 j = 0; j < count; j++) {
                    if (!done[j] && !zeros[j] && location_equal(sources[j], held)) sources[j] = (Location){XMM0 + 1, 0};
                }
            }
        }
        scratch_end(scratch);
    }
}

// The instructions of a kernel (IR_X86). Each operand goes to the register
// of the instruction through the scratch registers rax, rcx, rdx and r11, so
// no value is in the way; rep movsb saves rsi and rdi, which hold values. The
// results 1 and 2 stay in rdx and rcx for IR_RESULT.
static void emit_x86(Generator *g, u32 v) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Builtin builtin = (Builtin)(BUILTIN_X86_FIRST + ir->b2[v]);
    u8 number = (u8)ir->constants[v];
    // The ModRM of mov between rax and a control or debug register; cr8 takes REX.R.
    u8 register_modrm = (u8)(0xC0 | ((number & 7) << 3));
    switch (builtin) {
    case BUILTIN_X86_IN_8:
    case BUILTIN_X86_IN_16:
    case BUILTIN_X86_IN_32:
        load_value(g, RDX, ir->a[v]);
        if (builtin == BUILTIN_X86_IN_16) x64_emit(e, 0x66);
        x64_emit(e, builtin == BUILTIN_X86_IN_8 ? 0xEC : 0xED);          // in al, dx / in ax, dx / in eax, dx
        x64_canonical(e, RAX, (Ir_Type)ir->types[v]);
        store_value(g, v, RAX);
        break;
    case BUILTIN_X86_OUT_8:
    case BUILTIN_X86_OUT_16:
    case BUILTIN_X86_OUT_32:
        load_value(g, RDX, ir->a[v]);
        load_value(g, RAX, ir->b[v]);
        if (builtin == BUILTIN_X86_OUT_16) x64_emit(e, 0x66);
        x64_emit(e, builtin == BUILTIN_X86_OUT_8 ? 0xEE : 0xEF);         // out dx, al / out dx, ax / out dx, eax
        break;
    case BUILTIN_X86_RDMSR:
        // rdmsr clears the high halves of rax and rdx.
        load_value(g, RCX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0x32);                                // rdmsr
        store_value(g, v, RAX);
        break;
    case BUILTIN_X86_WRMSR:
    case BUILTIN_X86_XSETBV:
        load_value(g, RCX, ir->a[v]);
        load_value(g, RAX, ir->b[v]);
        load_value(g, RDX, ir->c[v]);
        if (builtin == BUILTIN_X86_WRMSR) {
            x64_emit(e, 0x0F); x64_emit(e, 0x30);                            // wrmsr
        } else {
            x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xD1);             // xsetbv
        }
        break;
    case BUILTIN_X86_READ_CR:
    case BUILTIN_X86_READ_DR:
        if (number >= 8) x64_emit(e, 0x44);                              // REX.R: cr8
        x64_emit(e, 0x0F); x64_emit(e, builtin == BUILTIN_X86_READ_CR ? 0x20 : 0x21); x64_emit(e, register_modrm); // mov rax, crN / drN
        store_value(g, v, RAX);
        break;
    case BUILTIN_X86_WRITE_CR:
    case BUILTIN_X86_WRITE_DR:
        load_value(g, RAX, ir->a[v]);
        if (number >= 8) x64_emit(e, 0x44);
        x64_emit(e, 0x0F); x64_emit(e, builtin == BUILTIN_X86_WRITE_CR ? 0x22 : 0x23); x64_emit(e, register_modrm); // mov crN / drN, rax
        break;
    case BUILTIN_X86_CLI: x64_emit(e, 0xFA); break;                      // cli
    case BUILTIN_X86_STI: x64_emit(e, 0xFB); break;                      // sti
    case BUILTIN_X86_STAC: x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xCB); break; // stac
    case BUILTIN_X86_CLAC: x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xCA); break; // clac
    case BUILTIN_X86_INVLPG:
        load_value(g, RAX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0x38);                 // invlpg [rax]
        break;
    case BUILTIN_X86_CLFLUSH:
        load_value(g, RAX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0xAE); x64_emit(e, 0x38);                 // clflush [rax]
        break;
    case BUILTIN_X86_LIDT:
        load_value(g, RAX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0x18);                 // lidt [rax]
        break;
    case BUILTIN_X86_LTR:
        load_value(g, RAX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0x00); x64_emit(e, 0xD8);                 // ltr ax
        break;
    case BUILTIN_X86_GS_LOAD:
        load_value(g, RAX, ir->a[v]);
        x64_emit(e, 0x65); x64_emit(e, 0x48); x64_emit(e, 0x8B); x64_emit(e, 0x00);  // mov rax, gs:[rax]
        store_value(g, v, RAX);
        break;
    case BUILTIN_X86_DIV:
        // The quotient in rax, the remainder in rdx. The processor faults when
        // the divisor is 0 or the quotient passes 64 bits.
        load_value(g, RAX, ir->a[v]);
        load_value(g, RDX, ir->b[v]);
        load_value(g, R11, ir->c[v]);
        x64_emit(e, 0x49); x64_emit(e, 0xF7); x64_emit(e, 0xF3);                 // div r11
        store_value(g, v, RAX);
        break;
    case BUILTIN_X86_REP_MOVSB:
        // The operands through rax, rdx and r11 first, before rdi, rsi or rcx
        // is written. The ends of rdi and rsi go to rax and rdx.
        load_value(g, RAX, ir->a[v]);
        load_value(g, RDX, ir->b[v]);
        load_value(g, R11, ir->c[v]);
        push(e, RSI);
        push(e, RDI);
        move(e, RDI, RAX);
        move(e, RSI, RDX);
        move(e, RCX, R11);
        x64_emit(e, 0xFC);                                               // cld
        x64_emit(e, 0xF3); x64_emit(e, 0xA4);                                // rep movsb
        move(e, RAX, RDI);
        move(e, RDX, RSI);
        pop(e, RDI);
        pop(e, RSI);
        store_value(g, v, RAX);
        break;
    default:
        break;
    }
}

// The memory operand of a load or a store of the release mode:
// [base + index * scale + displacement].
typedef struct Memory {
    u8 base;
    u8 index;   // NO_REGISTER when none
    u8 scale;   // the power of 2
    i32 displacement;
} Memory;

// The register of an operand of an address: its own, or the scratch loaded with it.
static u8 address_register(Generator *g, u32 value, u8 scratch) {
    u8 result = register_of(g, value);
    if (result == NO_REGISTER) {
        load_value(g, scratch, value);
        result = scratch;
    }
    return result;
}

// A slot is rbp plus its offset; any other base and the index are their
// registers, or the scratch registers rax and rdx loaded with them.
static Memory memory_of(Generator *g, u32 v) {
    Ir *ir = g->ir;
    u32 address = ir->a[v];
    Memory result = {RAX, NO_REGISTER, 0, (i32)ir->constants[v]};
    if (ir->ops[address] == IR_SLOT) {
        result.base = RBP;
        result.displacement += g->locations[address].offset;
    } else {
        result.base = address_register(g, address, RAX);
    }
    if (ir->c[v] != IR_NO_VALUE) {
        // The release mode leaves rdx to the values (rdx_writes): an index
        // with no register goes to r11.
        result.index = address_register(g, ir->c[v], g->release ? R11 : RDX);
        result.scale = (u8)(ir->b2[v] >> ADDRESS_SCALE_SHIFT);
    }
    return result;
}

// The REX prefix of an instruction with a memory operand; force for the byte
// registers sil and dil.
static void memory_rex(Emitter *e, bool wide, u8 reg, Memory m, bool force) {
    rex(e, wide, reg, m.index == NO_REGISTER ? 0 : m.index, m.base, force);
}

// ModRM, SIB and displacement of a memory operand.
static void x64_memory_at(Emitter *e, u8 reg, Memory m) {
    if (m.index == NO_REGISTER) {
        memory_operand(e, reg, m.base, m.displacement);
    } else {
        u8 sib = (u8)((m.scale << 6) | ((m.index & 7) << 3) | (m.base & 7));
        if (m.displacement == 0 && (m.base & 7) != 5) {
            x64_emit(e, (u8)(((reg & 7) << 3) | 4));
            x64_emit(e, sib);
        } else if (m.displacement >= -128 && m.displacement <= 127) {
            x64_emit(e, (u8)(0x40 | ((reg & 7) << 3) | 4));
            x64_emit(e, sib);
            x64_emit(e, (u8)m.displacement);
        } else {
            x64_emit(e, (u8)(0x80 | ((reg & 7) << 3) | 4));
            x64_emit(e, sib);
            emit_u32(e, (u32)m.displacement);
        }
    }
}

// An SSE form (movss, movsd) between an xmm register and memory.
static void sse_memory_operand(Emitter *e, u8 prefix, u8 opcode, u8 xmm, Memory m) {
    x64_emit(e, prefix);
    memory_rex(e, false, xmm, m, false);
    x64_emit(e, 0x0F);
    x64_emit(e, opcode);
    x64_memory_at(e, xmm, m);
}

// A load of the release mode: straight into the register of the value, an
// xmm register for a float, with its displacement.
static void emit_load(Generator *g, u32 v) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Ir_Type type = (Ir_Type)ir->types[v];
    Memory m = memory_of(g, v);
    if (ir_type_is_float(type) && is_xmm(g->locations[v].reg)) {
        sse_memory_operand(e, type == IR_F32 ? 0xF3 : 0xF2, 0x10, (u8)(g->locations[v].reg - XMM0), m); // movss or movsd
    } else {
        u8 d = result_register(g, v);
        switch (type) {
        case IR_S8: memory_rex(e, true, d, m, false); x64_emit(e, 0x0F); x64_emit(e, 0xBE); break;
        case IR_U8: memory_rex(e, false, d, m, false); x64_emit(e, 0x0F); x64_emit(e, 0xB6); break;
        case IR_S16: memory_rex(e, true, d, m, false); x64_emit(e, 0x0F); x64_emit(e, 0xBF); break;
        case IR_U16: memory_rex(e, false, d, m, false); x64_emit(e, 0x0F); x64_emit(e, 0xB7); break;
        case IR_S32: memory_rex(e, true, d, m, false); x64_emit(e, 0x63); break;
        case IR_U32: case IR_F32: memory_rex(e, false, d, m, false); x64_emit(e, 0x8B); break;
        default: memory_rex(e, true, d, m, false); x64_emit(e, 0x8B); break;
        }
        x64_memory_at(e, d, m);
        store_value(g, v, d);
    }
}

// A store of the release mode: a float from its xmm register, a constant of
// 32 bits as an immediate, any other value from its register.
static void emit_store(Generator *g, u32 v) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    u32 value = ir->b[v];
    Ir_Type stored = (Ir_Type)ir->types[value];
    u32 width = (u32)ir_type_size(stored);
    Memory m = memory_of(g, v);
    i32 immediate;
    if (ir_type_is_float(stored) && ir->ops[value] != IR_CONSTANT && is_xmm(g->locations[value].reg)) {
        sse_memory_operand(e, stored == IR_F32 ? 0xF3 : 0xF2, 0x11, (u8)(g->locations[value].reg - XMM0), m); // movss or movsd
    } else if (immediate_of(ir, value, &immediate)) {
        // mov [memory], imm of the width: C6 for a byte, C7 for the others.
        if (width == 2) x64_emit(e, 0x66);
        memory_rex(e, width == 8, 0, m, false);
        x64_emit(e, width == 1 ? 0xC6 : 0xC7);
        x64_memory_at(e, 0, m);
        if (width == 1) x64_emit(e, (u8)immediate);
        else if (width == 2) { x64_emit(e, (u8)immediate); x64_emit(e, (u8)(immediate >> 8)); }
        else emit_u32(e, (u32)immediate);
    } else {
        u8 source = address_register(g, value, RCX);
        // mov [memory], source of the width.
        if (width == 2) x64_emit(e, 0x66);
        memory_rex(e, width == 8, source, m, width == 1 && source >= 4);
        x64_emit(e, width == 1 ? 0x88 : 0x89);
        x64_memory_at(e, source, m);
    }
}

static void crossing_save(Generator *g, u32 call, bool load);

// Whether a result of the call in its block reads its fourth result.
static bool fourth_result_read(Ir *ir, u32 call) {
    U32_Array *list = &ir->block_instructions[ir->blocks[call]];
    bool result = false;
    for (u32 k = 0; k < list->count && !result; k++) {
        u32 w = list->items[k];
        result = ir->ops[w] == IR_RESULT && ir->a[w] == call && ir->b[w] == 3;
    }
    return result;
}

// A call of the form "win64" (the Microsoft x64 convention): each argument by
// its position, in rcx, rdx, r8 and r9 or xmm0 to xmm3, then on the stack
// above 32 bytes of shadow space that the caller reserves; rsp on 16 bytes at
// the call. The one result comes in rax or xmm0, with any bits above its
// type: they are cleared here.
static void call_win64(Generator *g, u32 v) {
    static const u8 registers[4] = {RCX, RDX, R8, R9};
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Ir_Type type = (Ir_Type)ir->types[v];
    u32 list = ir->c[v];
    u32 count = ir->extra.items[list];
    u32 stack_bytes = (32 + 8 * (count > 4 ? count - 4 : 0) + 15) & ~(u32)15;
    rex(e, true, 0, 0, RSP, false);
    x64_emit(e, 0x81);
    x64_emit(e, (u8)(0xE8 | (RSP & 7)));
    emit_u32(e, stack_bytes);
    // The stack first: a float goes through xmm0, which the floats below write after.
    for (u32 i = 4; i < count; i++) {
        u32 argument = ir->extra.items[list + 1 + i];
        i32 place = (i32)(32 + 8 * (i - 4));
        if (ir_type_is_float((Ir_Type)ir->types[argument])) {
            load_float(g, 0, argument);
            sse_memory_at(e, ir->types[argument] == IR_F32 ? 0xF3 : 0xF2, 0x11, 0, RSP, place);
        } else {
            load_value(g, R11, argument);
            memory_move(e, false, 8, R11, RSP, place);
        }
    }
    // The floats next: their loads use r11, which the moves below may hold.
    for (u32 i = 0; i < count && i < 4; i++) {
        u32 argument = ir->extra.items[list + 1 + i];
        if (ir_type_is_float((Ir_Type)ir->types[argument])) load_float(g, (u8)i, argument);
    }
    Move moves[5];
    u32 move_count = 0;
    for (u32 i = 0; i < count && i < 4; i++) {
        u32 argument = ir->extra.items[list + 1 + i];
        if (ir_type_is_float((Ir_Type)ir->types[argument])) continue;
        moves[move_count].destination = (Location){registers[i], 0};
        moves[move_count].value = argument;
        moves[move_count].from_reg = NO_REGISTER;
        move_count++;
    }
    if (ir->ops[v] == IR_CALL_INDIRECT) {
        // The address of the procedure goes to r10 with the arguments, so no move breaks it.
        moves[move_count].destination = (Location){R10, 0};
        moves[move_count].value = ir->a[v];
        moves[move_count].from_reg = NO_REGISTER;
        move_count++;
    }
    parallel_move(g, moves, move_count);
    if (ir->ops[v] == IR_CALL_INDIRECT) {
        // call r10
        x64_emit(e, 0x41);
        x64_emit(e, 0xFF);
        x64_emit(e, (u8)(0xD0 | (R10 & 7)));
    } else {
        x64_emit(e, 0xE8);
        u32_array_push(e->arena, &e->call_offsets, code_offset(e));
        u32_array_push(e->arena, &e->call_offsets, ir->a[v]);
        emit_u32(e, 0);
    }
    rex(e, true, 0, 0, RSP, false);
    x64_emit(e, 0x81);
    x64_emit(e, (u8)(0xC0 | (RSP & 7)));
    emit_u32(e, stack_bytes);
    if (ir_type_is_float(type)) {
        store_float(g, v, 0);
    } else {
        x64_canonical(e, RAX, type);
        store_value(g, v, RAX);
    }
}

static u32 terminator_of(Ir *ir, u32 block);

// Whether the block is only a test after its phis: a branch, after an
// integer comparison or alone, and no load or store of a split value at its
// start. A jump to it can run the test in its own place. A load that the
// comparison reads may come first (*load), when its address is a phi of the
// block or a value from before it, and the comparison reads it from memory,
// or its interval holds the jump: then no other value holds its register
// there, and the load writes the value that the block would.
static bool test_block(Generator *g, u32 block, u32 *compare, u32 *load_out, u32 jump) {
    Ir *ir = g->ir;
    U32_Array *list = &ir->block_instructions[block];
    u32 first = 0;
    bool result = block != g->order[0] && g->hole_load_counts[block] == 0 &&
                  (g->switch_places == NULL || g->switch_places[block] == IR_NO_VALUE);
    while (first < list->count && ir->ops[list->items[first]] == IR_PHI) {
        if (g->hole_firsts[list->items[first]] != IR_NO_VALUE) result = false;
        first++;
    }
    u32 rest = list->count - first;
    u32 branch = terminator_of(ir, block);
    *load_out = IR_NO_VALUE;
    u32 load = rest == 3 ? list->items[first] : IR_NO_VALUE;
    if (result && load != IR_NO_VALUE && ir->ops[load] == IR_LOAD && !(ir->b2[load] & LOAD_VOLATILE) && g->folded_loads != NULL) {
        u32 base = ir->a[load];
        u32 index = ir->c[load];
        bool base_before = ir->ops[base] == IR_PHI || ir->blocks[base] != block;
        bool index_before = index == IR_NO_VALUE || ir->ops[index] == IR_PHI || ir->blocks[index] != block;
        bool held = g->folded_loads[load] ||
                    (jump != IR_NO_VALUE && g->hole_firsts[load] == IR_NO_VALUE && g->interval_starts[load] != 0xFFFFFFFFu &&
                     (g->lenders == NULL || !g->lenders[load]) &&
                     g->interval_starts[load] <= g->positions[jump] && g->interval_ends[load] >= g->positions[jump]);
        if (base_before && index_before && held) {
            *load_out = load;
            first++;
            rest--;
        }
    }
    result = result && (rest == 1 || rest == 2) && branch != IR_NO_VALUE && ir->ops[branch] == IR_BRANCH;
    *compare = IR_NO_VALUE;
    if (result && rest == 2) {
        u32 c = list->items[first];
        Ir_Op op = (Ir_Op)ir->ops[c];
        bool comparison = op == IR_EQUAL || op == IR_NOT_EQUAL || op == IR_LESS || op == IR_LESS_EQUAL || op == IR_GREATER || op == IR_GREATER_EQUAL;
        result = comparison && ir->a[branch] == c && !ir_type_is_float((Ir_Type)ir->types[ir->a[c]]) && ir->types[ir->a[c]] != IR_V128 &&
                 g->interval_ends[c] <= g->positions[branch];
        if (result) *compare = c;
    }
    return result;
}

// Whether the block emits no byte on its way to the target: only a jump to
// the target, no load at its start, and each phi of
// the target already in the place of its operand from this block. A jump to
// it, or to the target, from the block before it falls through both: the
// empty block of a split edge between them costs no jump to the next
// instruction.
static bool edge_block_empty(Generator *g, u32 block, u32 target) {
    Ir *ir = g->ir;
    bool result = block != NO_BLOCK && block < ir->block_count;
    U32_Array *list = result ? &ir->block_instructions[block] : NULL;
    result = result && list->count == 1 && ir->ops[list->items[0]] == IR_JUMP && ir->a[list->items[0]] == target &&
             g->hole_load_counts[block] == 0;
    if (result) {
        U32_Array *predecessors = &ir->block_predecessors[target];
        u32 index = 0;
        while (index < predecessors->count && predecessors->items[index] != block) index++;
        U32_Array *phis = &ir->block_instructions[target];
        result = index < predecessors->count;
        for (u32 k = 0; k < phis->count && ir->ops[phis->items[k]] == IR_PHI && result; k++) {
            u32 phi = phis->items[k];
            if (g->locations[phi].reg == NO_REGISTER && g->locations[phi].offset == 0) continue;
            u32 value = ir->extra.items[ir->c[phi] + 1 + index];
            Ir_Op op = (Ir_Op)ir->ops[value];
            bool placed = op != IR_CONSTANT && op != IR_SLOT && op != IR_DATA && op != IR_PROCEDURE;
            result = placed && location_equal(g->locations[phi], g->locations[value]);
            if (result && g->hole_firsts[phi] != IR_NO_VALUE) result = false;
        }
    }
    return result;
}

// The test of a link of a switch: the block ends with an equality of a value
// and a constant that only its branch reads. Gives the value, the constant,
// the block of the case and the block of the next test.
static bool switch_link(Generator *g, u32 block, const u32 *use_counts, u32 *value, i64 *constant, u32 *taken, u32 *next) {
    Ir *ir = g->ir;
    U32_Array *list = &ir->block_instructions[block];
    bool result = list->count >= 2;
    u32 branch = result ? list->items[list->count - 1] : IR_NO_VALUE;
    u32 test = result ? list->items[list->count - 2] : IR_NO_VALUE;
    result = result && ir->ops[branch] == IR_BRANCH && ir->a[branch] == test && (ir->ops[test] == IR_EQUAL || ir->ops[test] == IR_NOT_EQUAL) &&
             use_counts[test] == 1;
    u32 a = result ? ir->a[test] : IR_NO_VALUE;
    u32 b = result ? ir->b[test] : IR_NO_VALUE;
    if (result && ir->ops[a] == IR_CONSTANT) {
        u32 swapped = a;
        a = b;
        b = swapped;
    }
    result = result && ir->ops[b] == IR_CONSTANT && ir->ops[a] != IR_CONSTANT && !ir_type_is_float((Ir_Type)ir->types[a]) &&
             ir->types[a] != IR_V128 && !g->folded_loads[a];
    if (result) {
        bool equal = ir->ops[test] == IR_EQUAL;
        *value = a;
        *constant = ir->constants[b];
        *taken = equal ? ir->b[branch] : ir->c[branch];
        *next = equal ? ir->c[branch] : ir->b[branch];
    }
    return result;
}

// The dense switches (release): a chain of at least 4 links on one value, each
// link after the first a block of its test alone, with the link before it as
// its one predecessor, through the false edge; the cases span at most 3 times
// their count. The first case of a constant wins, as in the chain. The
// links after the head emit no code: only the link before each one reached it.
static void switches_find(Generator *g, const u32 *use_counts, Arena *arena) {
    Ir *ir = g->ir;
    g->switch_places = ARENA_PUSH_ARRAY(arena, u32, ir->block_count + 1);
    g->switch_links = ARENA_PUSH_ARRAY(arena, u8, ir->block_count + 1);
    g->switches = (U32_Array){0};
    u32 cases[64];
    i64 constants[64];
    for (u32 b = 0; b < ir->block_count; b++) g->switch_places[b] = IR_NO_VALUE;
    for (u32 i = 0; i < g->order_count; i++) {
        u32 head = g->order[i];
        u32 value;
        i64 constant;
        u32 taken;
        u32 next;
        if (!switch_link(g, head, use_counts, &value, &constant, &taken, &next)) continue;
        // A link whose predecessor is a link on the same value is no head.
        U32_Array *predecessors = &ir->block_predecessors[head];
        bool inner = false;
        if (predecessors->count == 1 && ir->block_instructions[head].count == 2) {
            u32 other_value;
            i64 other_constant;
            u32 other_taken;
            u32 other_next;
            inner = switch_link(g, predecessors->items[0], use_counts, &other_value, &other_constant, &other_taken, &other_next) &&
                    other_value == value && other_next == head;
        }
        if (inner) continue;
        u32 count = 0;
        u32 links[64];
        bool more = true;
        while (more) {
            links[count] = next;
            cases[count] = taken;
            constants[count] = constant;
            count++;
            u32 link_value;
            i64 link_constant;
            u32 link_taken;
            u32 link_next;
            more = count < 64 && ir->block_instructions[next].count == 2 && ir->block_predecessors[next].count == 1 && g->hole_load_counts[next] == 0 &&
                   switch_link(g, next, use_counts, &link_value, &link_constant, &link_taken, &link_next) && link_value == value;
            if (more) {
                constant = link_constant;
                taken = link_taken;
                next = link_next;
            }
        }
        i64 least = constants[0];
        i64 most = constants[0];
        for (u32 c = 1; c < count; c++) {
            if (constants[c] < least) least = constants[c];
            if (constants[c] > most) most = constants[c];
        }
        u64 span = (u64)most - (u64)least + 1;
        bool dense = count >= 4 && span <= 3 * (u64)count && least >= -0x7FFFFFFF && least <= 0x7FFFFFFF;
        if (!dense) continue;
        // links[c] is the block after the test c: the last one is the default.
        for (u32 c = 0; c + 1 < count; c++) g->switch_links[links[c]] = 1;
        g->switch_places[head] = g->switches.count;
        u32_array_push(arena, &g->switches, value);
        u32_array_push(arena, &g->switches, (u32)(u64)least);
        u32_array_push(arena, &g->switches, (u32)((u64)least >> 32));
        u32_array_push(arena, &g->switches, (u32)span);
        u32_array_push(arena, &g->switches, next);
        u32 first = g->switches.count;
        for (u64 s = 0; s < span; s++) u32_array_push(arena, &g->switches, next);
        // From the last case to the first, so the first case of a constant wins.
        for (u32 c = count; c-- > 0;) g->switches.items[first + (u32)((u64)constants[c] - (u64)least)] = cases[c];
    }
}

// The dispatch of a dense switch: the value less the least case, the default
// above the span, then a jump through a table of 32-bit offsets from the
// table, which follows in the code.
static void switch_emit(Generator *g, u32 place) {
    Emitter *e = g->e;
    u32 value = g->switches.items[place];
    i64 least = (i64)((u64)g->switches.items[place + 1] | ((u64)g->switches.items[place + 2] << 32));
    u32 span = g->switches.items[place + 3];
    u32 fallback = g->switches.items[place + 4];
    load_value(g, RAX, value);
    if (least != 0) register_immediate(e, 5, RAX, (i32)least);       // sub rax, least
    register_immediate(e, 7, RAX, (i32)(span - 1));                   // cmp rax, span - 1
    jump_if(g, CONDITION_ABOVE, fallback);
    rex(e, true, R11, 0, 0, false);                                    // lea r11, [rip + table]
    x64_emit(e, 0x8D);
    x64_emit(e, (u8)(0x05 | ((R11 & 7) << 3)));
    u32 lea_at = code_offset(e);
    emit_u32(e, 0);
    x64_emit(e, 0x49); x64_emit(e, 0x63); x64_emit(e, 0x04); x64_emit(e, 0x83); // movsxd rax, dword [r11 + rax * 4]
    register_register(e, 0x01, RAX, R11);                              // add rax, r11
    x64_emit(e, 0xFF); x64_emit(e, 0xE0);                              // jmp rax
    // On 4 bytes from the start of the procedure: the offset in the emitter
    // depends on the procedures before it in the batch.
    while ((code_offset(e) - g->procedure_start) % 4 != 0) x64_emit(e, 0xCC);
    u32 table = code_offset(e);
    u8 *bytes = code_at(e, lea_at);
    u32 distance = table - (lea_at + 4);
    for (u32 b = 0; b < 4; b++) bytes[b] = (u8)(distance >> (8 * b));
    for (u32 s = 0; s < span; s++) {
        patch_based(g, code_offset(e), g->switches.items[place + 5 + s], table);
        emit_u32(e, 0);
    }
}

// Whether the end of the block being emitted reaches the block with no jump:
// the next block, or a silent block after it, or the block after those.
static bool falls_to(Generator *g, u32 block) {
    block = block_forward(g, block);
    u32 at = block < g->ir->block_count ? g->order_index[block] : NO_BLOCK;
    return at != NO_BLOCK && at >= g->fall_first && at <= g->fall_last;
}

static void emit_instruction(Generator *g, u32 v, u32 next_block) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Ir_Op op = (Ir_Op)ir->ops[v];
    Ir_Type type = (Ir_Type)ir->types[v];
    bool is_signed = ir->b2[v] != 0;
    bool float_operands = (op >= IR_ADD && op <= IR_GREATER_EQUAL) && ir->a[v] != IR_NO_VALUE && ir_type_is_float((Ir_Type)ir->types[ir->a[v]]);
    if (float_operands || (op == IR_CONVERT && (ir_type_is_float(type) || ir_type_is_float((Ir_Type)ir->types[ir->a[v]])))) {
        emit_float(g, v);
        op = IR_NOP;
    }
    switch (op) {
    case IR_PARAMETER:
    case IR_PHI:
    case IR_NOP:
    case IR_CONSTANT:
    case IR_SLOT:
    case IR_DATA:
    case IR_PROCEDURE:
        // Placed by the entry, by the moves of the edges, or where used.
        break;
    case IR_CONTEXT:
        store_value(g, v, R15);
        break;
    case IR_ATOMIC:
        emit_atomic(g, v);
        break;
    case IR_FENCE:
        if (ir->b2[v] == ORDER_SEQUENTIAL) {
            x64_emit(e, 0x0F); x64_emit(e, 0xAE); x64_emit(e, 0xF0); // mfence
        }
        break;
    case IR_CYCLES:
        x64_emit(e, 0x0F); x64_emit(e, 0x31);                              // rdtsc
        x64_emit(e, 0x48); x64_emit(e, 0xC1); x64_emit(e, 0xE2); x64_emit(e, 32);  // shl rdx, 32
        register_register(e, 0x09, RAX, RDX);
        store_value(g, v, RAX);
        break;
    case IR_XGETBV:
        // The results eax and edx, the registers that IR_RESULT reads first.
        load_value(g, RCX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xD0);    // xgetbv
        x64_canonical(e, RAX, IR_U32);
        store_value(g, v, RAX);
        break;
    case IR_RDRAND:
    case IR_RDSEED:
        // The value in rax, the carry in rdx: 1 when the processor gave a value.
        x64_emit(e, 0x48); x64_emit(e, 0x0F); x64_emit(e, 0xC7); x64_emit(e, op == IR_RDRAND ? 0xF0 : 0xF8); // rdrand or rdseed rax
        x64_emit(e, 0x0F); x64_emit(e, 0x92); x64_emit(e, 0xC2);    // setc dl
        x64_emit(e, 0x0F); x64_emit(e, 0xB6); x64_emit(e, 0xD2);    // movzx edx, dl
        store_value(g, v, RAX);
        break;
    case IR_CPUID:
        // rbx holds values: cpuid writes it, so it is saved. The results go to
        // rax, rdx, rcx and r10, the registers that IR_RESULT reads.
        load_value(g, RAX, ir->a[v]);
        load_value(g, RCX, ir->b[v]);
        x64_emit(e, 0x53);                                  // push rbx
        x64_emit(e, 0x0F); x64_emit(e, 0xA2);                   // cpuid
        x64_emit(e, 0x41); x64_emit(e, 0x89); x64_emit(e, 0xD2);    // mov r10d, edx
        x64_emit(e, 0x89); x64_emit(e, 0xDA);                   // mov edx, ebx
        x64_emit(e, 0x5B);                                  // pop rbx
        x64_canonical(e, RAX, IR_U32);
        store_value(g, v, RAX);
        break;
    case IR_BREAKPOINT:
        x64_emit(e, 0xCC);
        break;
    case IR_HOST:
        // A procedure of base:compiler in a program: it exists at compile time only.
        x64_emit(e, 0x0F);
        x64_emit(e, 0x0B);
        break;
    case IR_SYSCALL: {
        // Each value is read from its place before any register of the call
        // is written: through the stack, then into rax, rdi, rsi, rdx, r10,
        // r8 and r9. The kernel writes rax, rcx and r11, which hold no value.
        static const u8 registers[7] = {RAX, RDI, RSI, RDX, R10, R8, R9};
        u32 list = ir->c[v];
        u32 count = ir->extra.items[list];
        if (g->release) crossing_save(g, v, false);
        for (u32 i = 0; i < count; i++) {
            load_value(g, R11, ir->extra.items[list + 1 + i]);
            x64_emit(e, 0x41);
            x64_emit(e, 0x53); // push r11
        }
        for (u32 i = count; i > 0; i--) {
            u8 reg = registers[i - 1];
            if (reg >= 8) x64_emit(e, 0x41);
            x64_emit(e, (u8)(0x58 | (reg & 7))); // pop
        }
        x64_emit(e, 0x0F);
        x64_emit(e, 0x05); // syscall
        store_value(g, v, RAX);
        if (g->release) crossing_save(g, v, true);
        break;
    }
    case IR_SET_CONTEXT:
        load_value(g, R15, ir->a[v]);
        break;
    case IR_ADD:
    case IR_SUBTRACT:
    case IR_AND:
    case IR_OR:
    case IR_XOR:
    case IR_MULTIPLY: {
        // Two-operand form in the register of the result: d = a, then d op= b.
        u32 a = ir->a[v];
        u32 b = ir->b[v];
        u8 d = result_register(g, v);
        i32 immediate;
        bool commutes = op != IR_SUBTRACT;
        if (commutes && ((register_of(g, b) == d && register_of(g, a) != d) || (immediate_of(ir, a, &immediate) && !immediate_of(ir, b, &immediate)))) {
            u32 swapped = a;
            a = b;
            b = swapped;
        }
        bool b_immediate = immediate_of(ir, b, &immediate);
        u8 rb = NO_REGISTER;
        // The release mode reads b in the frame as the memory operand: op d,
        // [rbp + offset], one instruction for the load and the operation. A
        // slot keeps the whole 64-bit register of its value.
        Ir_Op b_op = (Ir_Op)ir->ops[b];
        bool b_in_frame = g->release && !b_immediate && register_of(g, b) == NO_REGISTER && g->locations[b].offset != 0 &&
                          b_op != IR_CONSTANT && b_op != IR_SLOT && b_op != IR_DATA && b_op != IR_PROCEDURE;
        if (!b_immediate && !b_in_frame) {
            rb = register_of(g, b);
            // b in the register of d would be lost when d takes a.
            if (rb == NO_REGISTER || (rb == d && a != b)) {
                load_value(g, RCX, b);
                rb = RCX;
            }
        }
        load_value(g, d, a);
        // The release mode computes a u32 with the 32-bit form, which
        // zero-extends its result: no mov r32, r32 after it.
        bool wide = !(g->release && type == IR_U32);
        if (b_in_frame) {
            rex(e, wide, d, 0, RBP, false);
            if (op == IR_MULTIPLY) {
                x64_emit(e, 0x0F);
                x64_emit(e, 0xAF);
            } else {
                x64_emit(e, op == IR_ADD ? 0x03 : op == IR_SUBTRACT ? 0x2B : op == IR_AND ? 0x23 : op == IR_OR ? 0x0B : 0x33);
            }
            memory_operand(e, d, RBP, g->locations[b].offset);
        } else if (g->release && op == IR_MULTIPLY && b_immediate && immediate > 0 && (immediate & (immediate - 1)) == 0) {
            // The release mode: a power of two is shl by its exponent (one cycle, where imul takes
            // three), and nothing for 1. The flags of imul are no result.
            u8 exponent = 0;
            while (((i32)1 << exponent) != immediate) exponent++;
            if (exponent > 0) {
                rex(e, wide, 0, 0, d, false);
                x64_emit(e, 0xC1);
                x64_emit(e, (u8)(0xE0 | (d & 7)));
                x64_emit(e, exponent);
            }
        } else if (op == IR_MULTIPLY && b_immediate) {
            rex(e, wide, d, 0, d, false);
            x64_emit(e, 0x69);
            x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (d & 7)));
            emit_u32(e, (u32)immediate);
        } else if (op == IR_MULTIPLY) {
            rex(e, wide, d, 0, rb, false);
            x64_emit(e, 0x0F);
            x64_emit(e, 0xAF);
            x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (rb & 7)));
        } else if (b_immediate) {
            u8 extension = op == IR_ADD ? 0 : op == IR_SUBTRACT ? 5 : op == IR_AND ? 4 : op == IR_OR ? 1 : 6;
            register_immediate_sized(e, wide, extension, d, immediate);
        } else {
            u8 opcode = op == IR_ADD ? 0x01 : op == IR_SUBTRACT ? 0x29 : op == IR_AND ? 0x21 : op == IR_OR ? 0x09 : 0x31;
            register_register_sized(e, wide, opcode, d, rb);
        }
        if (wide) x64_canonical(e, d, type);
        store_value(g, v, d);
        break;
    }
    case IR_VECTOR_LOAD:
        if (g->release) {
            // The form of the loop vectorisation: movdqu straight from
            // [base + index * scale + displacement] into the register of the value.
            Memory m = memory_of(g, v);
            u8 d = is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : 0;
            sse_memory_operand(e, 0xF3, 0x6F, d, m);
            vector_to(g, g->locations[v], d);
        } else {
            load_value(g, RAX, ir->a[v]);
            sse_memory(e, 0xF3, 0x6F, 0, RAX);
            vector_to(g, g->locations[v], 0);
        }
        break;
    case IR_VECTOR_STORE:
        if (g->release) {
            u8 source = vector_operand(g, ir->b[v], 0);
            Memory m = memory_of(g, v);
            sse_memory_operand(e, 0xF3, 0x7F, source, m);
        } else {
            load_value(g, RAX, ir->a[v]);
            sse_memory(e, 0xF3, 0x7F, vector_operand(g, ir->b[v], 0), RAX);
        }
        break;
    case IR_VECTOR_VALUE: {
        // xmm0 = a, then the operation with b; pandn gives ~xmm0 & b: a &~ b
        // loads b into xmm0. The release mode works in the register of the
        // result, as the floats do: d = a, then d op= b, with a and b
        // swapped when b holds d and the operation commutes.
        Vector_Op operation = (Vector_Op)ir->b2[v];
        bool swap = operation == VECTOR_AND_NOT;
        u32 a = ir->a[v];
        u32 b = ir->b[v];
        u8 d = g->release && is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : NO_REGISTER;
        bool commutes = operation == VECTOR_ADD || operation == VECTOR_MULTIPLY || operation == VECTOR_AND || operation == VECTOR_OR || operation == VECTOR_XOR;
        bool b_in_d = d != NO_REGISTER && ir->ops[b] != IR_CONSTANT && g->locations[b].reg == XMM0 + d && a != b;
        if (b_in_d && commutes) {
            a = ir->b[v];
            b = ir->a[v];
            b_in_d = false;
        }
        if (d != NO_REGISTER && !swap && !b_in_d) {
            u8 source = vector_operand(g, b, 1);
            vector_load(g, d, a);
            sse_registers(e, vector_prefix((Ir_Type)ir->c[v]), vector_opcode((Ir_Type)ir->c[v], operation), d, source);
        } else {
            vector_load(g, 0, swap ? ir->b[v] : ir->a[v]);
            u8 source = vector_operand(g, swap ? ir->a[v] : ir->b[v], 1);
            sse_registers(e, vector_prefix((Ir_Type)ir->c[v]), vector_opcode((Ir_Type)ir->c[v], operation), 0, source);
            vector_to(g, g->locations[v], 0);
        }
        break;
    }
    case IR_VECTOR_PAIR: {
        // d = a, then unpcklpd d, b: a in lane 0 and b in lane 1; through
        // xmm0 when b holds the register of the result.
        u8 d = is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : 0;
        bool b_in_d = ir->ops[ir->b[v]] != IR_CONSTANT && g->locations[ir->b[v]].reg == XMM0 + d && ir->a[v] != ir->b[v];
        if (b_in_d) d = 0;
        u8 source = float_operand(g, ir->b[v], 1);
        load_float(g, d, ir->a[v]);
        sse_registers(e, 0x66, 0x14, d, source);
        vector_to(g, g->locations[v], d);
        break;
    }
    case IR_VECTOR_BROADCAST: {
        // The scalar into the low lane, then a shuffle: unpcklpd for f64,
        // shufps 0 for f32, pshufd 0x44 or 0 for integer lanes.
        Ir_Type lane = (Ir_Type)ir->c[v];
        u8 d = is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : 0;
        if (ir_type_is_float(lane)) {
            u8 source = float_operand(g, ir->a[v], 1);
            if (source != d) move(e, (u8)(XMM0 + d), (u8)(XMM0 + source));
            if (lane == IR_F64) {
                sse_registers(e, 0x66, 0x14, d, d);
            } else {
                sse_registers(e, 0, 0xC6, d, d);
                x64_emit(e, 0);
            }
        } else {
            load_value(g, RAX, ir->a[v]);
            move_to_xmm(e, d, RAX);
            sse_registers(e, 0x66, 0x70, d, d);
            x64_emit(e, lane == IR_64 ? 0x44 : 0x00);
        }
        vector_to(g, g->locations[v], d);
        break;
    }
    case IR_VECTOR_EXTRACT: {
        if (g->release && type == IR_F64) {
            // A lane of f64 in an xmm register: lane 0 is the low 8 bytes, a
            // float as the scalar code keeps it; lane 1 comes down by unpckhpd.
            u8 d = is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : 0;
            u8 source = vector_operand(g, ir->a[v], 1);
            if (source != d) move(e, (u8)(XMM0 + d), (u8)(XMM0 + source));
            if (ir->c[v] == 1) sse_registers(e, 0x66, 0x15, d, d);
            if (!is_xmm(g->locations[v].reg)) store_float(g, v, d);
            break;
        }
        // Through 16 bytes of the frame: SSE2 has no extract of each width.
        u64 size = ir_type_size(type);
        sse_memory_at(e, 0xF3, 0x7F, vector_operand(g, ir->a[v], 0), RBP, g->vector_scratch);
        memory_move(e, true, (u32)size, RAX, RBP, g->vector_scratch + (i32)(ir->c[v] * size));
        x64_canonical(e, RAX, size == 1 ? (type == IR_S8 ? IR_S8 : IR_U8) : size == 2 ? (type == IR_S16 ? IR_S16 : IR_U16) : type);
        store_value(g, v, RAX);
        break;
    }
    case IR_VECTOR_INSERT: {
        Ir_Type lane_type = (Ir_Type)ir->types[ir->b[v]];
        u64 size = ir_type_size(lane_type);
        sse_memory_at(e, 0xF3, 0x7F, vector_operand(g, ir->a[v], 0), RBP, g->vector_scratch);
        load_value(g, RAX, ir->b[v]);
        memory_move(e, false, (u32)size, RAX, RBP, g->vector_scratch + (i32)(ir->c[v] * size));
        sse_memory_at(e, 0xF3, 0x6F, 0, RBP, g->vector_scratch);
        vector_to(g, g->locations[v], 0);
        break;
    }
    case IR_VECTOR: {
        // movdqu xmm0, [b]; movdqu xmm1, [c]; the operation; movdqu [a], xmm0.
        // pandn gives ~xmm0 & xmm1: a &~ b loads b first.
        Vector_Op operation = (Vector_Op)ir->b2[v];
        bool swap = operation == VECTOR_AND_NOT;
        load_value(g, RAX, swap ? ir->c[v] : ir->b[v]);
        load_value(g, RCX, swap ? ir->b[v] : ir->c[v]);
        sse_memory(e, 0xF3, 0x6F, 0, RAX);
        sse_memory(e, 0xF3, 0x6F, 1, RCX);
        u8 prefix = vector_prefix(type);
        u8 opcode = vector_opcode(type, operation);
        sse_registers(e, prefix, opcode, 0, 1);
        load_value(g, RAX, ir->a[v]);
        sse_memory(e, 0xF3, 0x7F, 0, RAX);
        break;
    }
    case IR_MULTIPLY_HIGH: {
        // mul: rdx:rax = rax * b, unsigned; rax and rdx hold no value.
        load_value(g, RAX, ir->a[v]);
        u8 rb = operand_register(g, ir->b[v], RCX);
        rex(e, true, 0, 0, rb, false);
        x64_emit(e, 0xF7);
        x64_emit(e, (u8)(0xE0 | (rb & 7)));
        store_value(g, v, RDX);
        break;
    }
    case IR_DIVIDE:
    case IR_REMAINDER: {
        load_value(g, RAX, ir->a[v]);
        load_value(g, RCX, ir->b[v]);
        if (is_signed) {
            // x / -1 wraps instead of the fault of idiv: -x, and the remainder 0.
            rex(e, true, 0, 0, RCX, false);
            x64_emit(e, 0x83);
            x64_emit(e, (u8)(0xF8 | (RCX & 7)));
            x64_emit(e, 0xFF);
            u32 general = short_jump(e, 0x75);
            if (op == IR_DIVIDE) register_register(e, 0xF7, RAX, (u8)3); // neg rax
            else move_constant(e, RDX, 0);
            u32 done = short_jump(e, 0xEB);
            short_land(e, general);
            rex(e, true, 0, 0, 0, false);
            x64_emit(e, 0x99); // cqo
            rex(e, true, 0, 0, RCX, false);
            x64_emit(e, 0xF7);
            x64_emit(e, (u8)(0xC0 | (7 << 3) | (RCX & 7))); // idiv rcx
            short_land(e, done);
        } else {
            move_constant(e, RDX, 0);
            rex(e, true, 0, 0, RCX, false);
            x64_emit(e, 0xF7);
            x64_emit(e, (u8)(0xC0 | (6 << 3) | (RCX & 7))); // div rcx
        }
        u8 result = op == IR_DIVIDE ? RAX : RDX;
        x64_canonical(e, result, type);
        store_value(g, v, result);
        break;
    }
    case IR_SHIFT_LEFT:
    case IR_SHIFT_RIGHT: {
        i32 count;
        if (immediate_of(ir, ir->b[v], &count) && count >= 0 && (u32)count < ir->c[v]) {
            // A constant count under the width: shl, sar or shr by an immediate.
            // A u32 in the release mode: the 32-bit form, as above.
            u8 d = result_register(g, v);
            bool wide = !(g->release && type == IR_U32);
            load_value(g, d, ir->a[v]);
            rex(e, wide, 0, 0, d, false);
            x64_emit(e, 0xC1);
            x64_emit(e, (u8)(0xC0 | ((op == IR_SHIFT_LEFT ? 4 : is_signed ? 7 : 5) << 3) | (d & 7)));
            x64_emit(e, (u8)count);
            if (wide) x64_canonical(e, d, type);
            store_value(g, v, d);
            break;
        }
        // A count of the width or more gives 0, or the sign for an arithmetic right shift.
        load_value(g, RAX, ir->a[v]);
        load_value(g, RCX, ir->b[v]);
        u32 width = ir->c[v];
        rex(e, true, 0, 0, RCX, false);
        x64_emit(e, 0x81);
        x64_emit(e, (u8)(0xF8 | (RCX & 7)));
        emit_u32(e, width);
        u32 in_range = short_jump(e, 0x72);
        // Past the width: rax becomes 0, or rcx becomes 63, which shifts in the sign.
        if (op == IR_SHIFT_RIGHT && is_signed) move_constant(e, RCX, 63);
        else move_constant(e, RAX, 0);
        short_land(e, in_range);
        u8 extension = op == IR_SHIFT_LEFT ? 4 : is_signed ? 7 : 5;
        rex(e, true, 0, 0, RAX, false);
        x64_emit(e, 0xD3);
        x64_emit(e, (u8)(0xC0 | (extension << 3) | (RAX & 7)));
        x64_canonical(e, RAX, type);
        store_value(g, v, RAX);
        break;
    }
    case IR_ROTATE: {
        // ror by an immediate, in the form of the width: the 32-bit form
        // zero-extends its result.
        i32 count = 0;
        immediate_of(ir, ir->b[v], &count);
        u8 d = result_register(g, v);
        load_value(g, d, ir->a[v]);
        rex(e, ir->c[v] == 64, 0, 0, d, false);
        x64_emit(e, 0xC1);
        x64_emit(e, (u8)(0xC0 | (1 << 3) | (d & 7)));
        x64_emit(e, (u8)count);
        store_value(g, v, d);
        break;
    }
    case IR_NEGATE:
    case IR_NOT: {
        // A u32 in the release mode: the 32-bit form, which zero-extends.
        u8 d = result_register(g, v);
        bool wide = !(g->release && type == IR_U32);
        load_value(g, d, ir->a[v]);
        rex(e, wide, 0, 0, d, false);
        x64_emit(e, 0xF7);
        x64_emit(e, (u8)(0xC0 | ((op == IR_NEGATE ? 3 : 2) << 3) | (d & 7)));
        if (wide) x64_canonical(e, d, type);
        store_value(g, v, d);
        break;
    }
    case IR_EQUAL:
    case IR_NOT_EQUAL:
    case IR_LESS:
    case IR_LESS_EQUAL:
    case IR_GREATER:
    case IR_GREATER_EQUAL: {
        // A select that only reads this comparison takes its flags: cmp, then
        // its values with moves that keep the flags, then a cmov on the
        // opposite condition. The operands of cmp are dead by then.
        u32 next = g->following;
        bool select_fused = next != IR_NO_VALUE && ir->ops[next] == IR_SELECT && ir->a[next] == v &&
                            g->interval_ends[v] <= g->positions[next] && !ir_type_is_float((Ir_Type)ir->types[next]);
        i32 immediate;
        bool a_folded = g->folded_loads != NULL && g->folded_loads[ir->a[v]];
        bool b_folded = g->folded_loads != NULL && g->folded_loads[ir->b[v]];
        if (a_folded || b_folded) {
            // cmp [memory], b or cmp a, [memory], of the width of the load.
            u32 load = a_folded ? ir->a[v] : ir->b[v];
            u32 other = a_folded ? ir->b[v] : ir->a[v];
            Memory m = memory_of(g, load);
            u32 width = (u32)ir_type_size((Ir_Type)ir->types[load]);
            if (a_folded && immediate_of(ir, other, &immediate) && (width != 4 || ir->types[load] != IR_U32 || immediate >= 0)) {
                bool small = immediate >= -128 && immediate <= 127;
                if (width == 2) x64_emit(e, 0x66);
                memory_rex(e, width == 8, 0, m, false);
                x64_emit(e, width == 1 ? 0x80 : small ? 0x83 : 0x81);
                x64_memory_at(e, 7, m);
                if (width == 1 || small) x64_emit(e, (u8)immediate);
                else if (width == 2) { x64_emit(e, (u8)immediate); x64_emit(e, (u8)(immediate >> 8)); }
                else emit_u32(e, (u32)immediate);
            } else {
                u8 r = operand_register(g, other, RCX);
                if (width == 2) x64_emit(e, 0x66);
                memory_rex(e, width == 8, r, m, width == 1 && r >= 4);
                x64_emit(e, width == 1 ? (a_folded ? 0x38 : 0x3A) : (a_folded ? 0x39 : 0x3B));
                x64_memory_at(e, r, m);
            }
        } else {
            u8 ra = operand_register(g, ir->a[v], RAX);
            if (immediate_of(ir, ir->b[v], &immediate)) {
                register_immediate(e, 7, ra, immediate);
            } else {
                u8 rb = operand_register(g, ir->b[v], RCX);
                register_register(e, 0x39, ra, rb); // cmp a, b
            }
        }
        u8 condition = condition_of(op, is_signed);
        if (select_fused) {
            u8 select_register = result_register(g, next);
            u8 select_other = register_of(g, ir->c[next]);
            if (select_other == NO_REGISTER || select_other == select_register) {
                load_keeping_flags(g, RDX, ir->c[next]);
                select_other = RDX;
            }
            load_keeping_flags(g, select_register, ir->b[next]);
            rex(e, true, select_register, 0, select_other, false);
            x64_emit(e, 0x0F);
            x64_emit(e, (u8)(0x40 | (condition ^ 1))); // cmov on the opposite condition
            x64_emit(e, (u8)(0xC0 | ((select_register & 7) << 3) | (select_other & 7)));
            store_value(g, next, select_register);
            g->fused_select = next;
        } else if (next != IR_NO_VALUE && ir->ops[next] == IR_BRANCH /* only the branch reads it: it takes the flags */ && ir->a[next] == v && g->interval_ends[v] <= g->positions[next]) {
            g->fused = v;
            g->fused_condition = condition;
        } else {
            u8 d = result_register(g, v);
            rex(e, false, 0, 0, d, d >= 4);
            x64_emit(e, 0x0F);
            x64_emit(e, (u8)(0x90 | condition));
            x64_emit(e, (u8)(0xC0 | (d & 7))); // setcc d
            x64_canonical(e, d, IR_U8);
            store_value(g, v, d);
        }
        break;
    }
    case IR_CONVERT: {
        u8 d = result_register(g, v);
        load_value(g, d, ir->a[v]);
        x64_canonical(e, d, type);
        store_value(g, v, d);
        break;
    }
    case IR_SELECT: {
        if (g->fused_select == v) {
            g->fused_select = IR_NO_VALUE;
            break;
        }
        // d = b, then cmovz d, c on the test of the condition; the condition
        // and c leave the register of d first. The test comes last: loading
        // a zero is an xor, which writes the flags.
        u8 d = result_register(g, v);
        u8 condition = register_of(g, ir->a[v]);
        if (condition == NO_REGISTER || condition == d) {
            load_value(g, RDX, ir->a[v]);
            condition = RDX;
        }
        // The release mode: when c already holds d, d keeps c and takes b on a
        // true condition (cmovnz d, b): no copy of c to rcx and back.
        bool keeps_c = g->release && ir->b[v] != ir->c[v] && ir->ops[ir->c[v]] != IR_CONSTANT && register_of(g, ir->c[v]) == d;
        u32 taken = keeps_c ? ir->b[v] : ir->c[v];
        u8 other = register_of(g, taken);
        if (other == NO_REGISTER || other == d) {
            load_value(g, RCX, taken);
            other = RCX;
        }
        if (!keeps_c) load_value(g, d, ir->b[v]);
        register_register(e, 0x85, condition, condition);
        rex(e, true, d, 0, other, false);
        x64_emit(e, 0x0F);
        x64_emit(e, keeps_c ? 0x45 : 0x44);
        x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (other & 7)));
        store_value(g, v, d);
        break;
    }
    case IR_LOAD: {
        if (g->release) {
            if (!g->folded_loads[v]) emit_load(g, v);
            break;
        }
        load_value(g, RAX, ir->a[v]);
        // From [rax] to rax, extended by the type.
        switch (type) {
        case IR_S8: rex(e, true, RAX, 0, RAX, false); x64_emit(e, 0x0F); x64_emit(e, 0xBE); break;
        case IR_U8: x64_emit(e, 0x0F); x64_emit(e, 0xB6); break;
        case IR_S16: rex(e, true, RAX, 0, RAX, false); x64_emit(e, 0x0F); x64_emit(e, 0xBF); break;
        case IR_U16: x64_emit(e, 0x0F); x64_emit(e, 0xB7); break;
        case IR_S32: rex(e, true, RAX, 0, RAX, false); x64_emit(e, 0x63); break;
        case IR_U32: case IR_F32: x64_emit(e, 0x8B); break;
        default: rex(e, true, RAX, 0, RAX, false); x64_emit(e, 0x8B); break;
        }
        memory_operand(e, RAX, RAX, 0);
        store_value(g, v, RAX);
        break;
    }
    case IR_STORE: {
        if (g->release) {
            emit_store(g, v);
            break;
        }
        load_value(g, RAX, ir->a[v]);
        load_value(g, RCX, ir->b[v]);
        Ir_Type stored = (Ir_Type)ir->types[ir->b[v]];
        switch (stored) {
        case IR_S8: case IR_U8: x64_emit(e, 0x88); break;
        case IR_S16: case IR_U16: x64_emit(e, 0x66); x64_emit(e, 0x89); break;
        case IR_S32: case IR_U32: case IR_F32: x64_emit(e, 0x89); break;
        default: rex(e, true, RCX, 0, RAX, false); x64_emit(e, 0x89); break;
        }
        memory_operand(e, RCX, RAX, 0);
        break;
    }
    case IR_CALL:
    case IR_CALL_INDIRECT: {
        if (g->release) crossing_save(g, v, false);
        if (ir->b2[v] & CALL_WIN64) {
            call_win64(g, v);
            if (g->release) crossing_save(g, v, true);
            break;
        }
        u32 list = ir->c[v];
        u32 count = ir->extra.items[list];
        // The arguments past the sixth go on the stack, one word each, with
        // rsp on 16 bytes at the call.
        // The integer arguments past the sixth go on the stack; floats go to xmm0 to xmm7.
        u32 integer_count = 0;
        u32 float_count = 0;
        for (u32 i = 0; i < count; i++) {
            if (ir_type_is_float((Ir_Type)ir->types[ir->extra.items[list + 1 + i]])) float_count++;
            else integer_count++;
        }
        if (float_count > 8) fault_stop(__FILE__, __LINE__, "more than 8 float arguments come with the stack floats");
        u32 stack_words = integer_count > 6 ? integer_count - 6 : 0;
        u32 stack_bytes = (stack_words * 8 + 15) & ~(u32)15;
        if (stack_bytes > 0) {
            rex(e, true, 0, 0, RSP, false);
            x64_emit(e, 0x81);
            x64_emit(e, (u8)(0xE8 | (RSP & 7)));
            emit_u32(e, stack_bytes);
            u32 seen = 0;
            u32 word = 0;
            for (u32 i = 0; i < count; i++) {
                u32 argument = ir->extra.items[list + 1 + i];
                if (ir_type_is_float((Ir_Type)ir->types[argument])) continue;
                if (seen++ < 6) continue;
                load_value(g, R11, argument);
                memory_move(e, false, 8, R11, RSP, (i32)(8 * word++));
            }
        }
        // The floats first: their loads use r11, which the moves below may hold.
        u32 xmm = 0;
        for (u32 i = 0; i < count; i++) {
            u32 argument = ir->extra.items[list + 1 + i];
            if (ir_type_is_float((Ir_Type)ir->types[argument])) load_float(g, (u8)xmm++, argument);
        }
        Move moves[7];
        u32 move_count = 0;
        u32 integer_index = 0;
        for (u32 i = 0; i < count && integer_index < 6; i++) {
            u32 argument = ir->extra.items[list + 1 + i];
            if (ir_type_is_float((Ir_Type)ir->types[argument])) continue;
            moves[move_count].destination = (Location){argument_registers[integer_index++], 0};
            moves[move_count].value = argument;
            moves[move_count].from_reg = NO_REGISTER;
            move_count++;
        }
        if (op == IR_CALL_INDIRECT) {
            // The address of the procedure goes to r10 with the arguments, so no
            // move breaks it.
            moves[move_count].destination = (Location){R10, 0};
            moves[move_count].value = ir->a[v];
            moves[move_count].from_reg = NO_REGISTER;
            move_count++;
        }
        parallel_move(g, moves, move_count);
        if (op == IR_CALL_INDIRECT) {
            // call r10
            x64_emit(e, 0x41);
            x64_emit(e, 0xFF);
            x64_emit(e, (u8)(0xD0 | (R10 & 7)));
        } else {
            x64_emit(e, 0xE8);
            u32_array_push(e->arena, &e->call_offsets, code_offset(e));
            u32_array_push(e->arena, &e->call_offsets, ir->a[v]);
            emit_u32(e, 0);
        }
        if (stack_bytes > 0) {
            rex(e, true, 0, 0, RSP, false);
            x64_emit(e, 0x81);
            x64_emit(e, (u8)(0xC0 | (RSP & 7)));
            emit_u32(e, stack_bytes);
        }
        // The fourth result comes in r8, which holds values: keep it in r10.
        // The release mode moves it only when a result reads it.
        if (!g->release || fourth_result_read(ir, v)) move(e, R10, R8);
        if (ir_type_is_float(type)) store_float(g, v, 0);
        else store_value(g, v, RAX);
        if (g->release) crossing_save(g, v, true);
        break;
    }
    case IR_RESULT: {
        static const u8 result_registers[4] = {RAX, RDX, RCX, R10};
        store_value(g, v, result_registers[ir->b[v]]);
        break;
    }
    case IR_JUMP: {
        // The moves of the phis of the target, then the jump.
        u32 target = ir->a[v];
        U32_Array *instructions = &ir->block_instructions[target];
        U32_Array *predecessors = &ir->block_predecessors[target];
        u32 index = 0;
        while (index < predecessors->count && predecessors->items[index] != ir->blocks[v]) index++;
        Temp scratch = scratch_begin(&g->arena, 1);
        Move *moves = ARENA_PUSH_ARRAY(scratch.arena, Move, instructions->count + 1);
        u32 count = 0;
        vector_moves(g, instructions, index);
        for (u32 i = 0; i < instructions->count && ir->ops[instructions->items[i]] == IR_PHI; i++) {
            u32 phi = instructions->items[i];
            if (g->locations[phi].reg == NO_REGISTER && g->locations[phi].offset == 0) continue;
            if (ir->types[phi] == IR_V128) continue;
            moves[count].destination = g->locations[phi];
            moves[count].value = ir->extra.items[ir->c[phi] + 1 + index];
            moves[count].from_reg = NO_REGISTER;
            count++;
        }
        parallel_move(g, moves, count);
        scratch_end(scratch);
        // An empty edge block after the moves of its own target adds none.
        target = block_forward(g, target);
        u32 compare = IR_NO_VALUE;
        u32 tested_load = IR_NO_VALUE;
        if (!falls_to(g, target) && g->release && test_block(g, target, &compare, &tested_load, v)) {
            // The jump runs the test of its target in place, from the state
            // that the target starts with: the turn of a loop whose header
            // only tests takes one branch, not a jump and a branch.
            u32 branch = terminator_of(ir, target);
            if (tested_load != IR_NO_VALUE) {
                g->following = compare;
                emit_instruction(g, tested_load, next_block);
            }
            if (compare != IR_NO_VALUE) {
                g->following = branch;
                emit_instruction(g, compare, next_block);
            }
            g->following = IR_NO_VALUE;
            emit_instruction(g, branch, next_block);
        } else if (!falls_to(g, target)) {
            jump_to(g, target);
        }
        break;
    }
    case IR_BRANCH:
    {
        // The edges of a branch have no phis: the critical edges are split.
        // The flags come from the comparison just before, or from a test.
        u8 condition = CONDITION_NOT_EQUAL;
        if (g->fused == ir->a[v]) {
            condition = g->fused_condition;
            g->fused = IR_NO_VALUE;
        } else {
            u8 r = operand_register(g, ir->a[v], RAX);
            register_register(e, 0x85, r, r);
        }
        // The opposite condition of x86 differs in the lowest bit.
        if (falls_to(g, ir->c[v])) {
            jump_if(g, condition, ir->b[v]);
        } else if (falls_to(g, ir->b[v])) {
            jump_if(g, (u8)(condition ^ 1), ir->c[v]);
        } else {
            jump_if(g, condition, ir->b[v]);
            jump_to(g, ir->c[v]);
        }
        break;
    }
    case IR_RETURN: {
        static const u8 result_registers[4] = {RAX, RDX, RCX, R8};
        u32 list = ir->c[v];
        u32 count = list == IR_NO_VALUE ? 0 : ir->extra.items[list];
        if (count > 4) fault_stop(__FILE__, __LINE__, "more than 4 results come with the stack results");
        Move moves[4];
        u32 move_count = 0;
        for (u32 i = 0; i < count; i++) {
            u32 value = ir->extra.items[list + 1 + i];
            if (ir_type_is_float((Ir_Type)ir->types[value])) {
                // One float result, in xmm0.
                load_float(g, 0, value);
                continue;
            }
            moves[move_count].destination = (Location){result_registers[i], 0};
            moves[move_count].value = value;
            moves[move_count].from_reg = NO_REGISTER;
            move_count++;
        }
        parallel_move(g, moves, move_count);
        epilogue(g);
        break;
    }
    case IR_TRAP:
        x64_emit(e, 0x0F);
        x64_emit(e, 0x0B);
        break;
    case IR_COPY:
        load_value(g, RAX, ir->a[v]);
        load_value(g, RCX, ir->b[v]);
        copy_bytes(e, ir->c[v], false);
        break;
    case IR_ZERO:
        load_value(g, RAX, ir->a[v]);
        copy_bytes(e, ir->c[v], true);
        break;
    case IR_MOVE: {
        // rep movsb needs rdi, rsi and rcx; rsi and rdi hold values, so they
        // are saved. The operands go through rax, rdx and r11 first, before
        // any of the three is written. A destination inside the source, past
        // its start, copies backward.
        load_value(g, RAX, ir->a[v]);
        load_value(g, RDX, ir->b[v]);
        load_value(g, R11, ir->c[v]);
        push(e, RSI);
        push(e, RDI);
        move(e, RDI, RAX);
        move(e, RSI, RDX);
        move(e, RCX, R11);
        register_register(e, 0x29, RAX, RDX);           // sub rax, rdx: destination - source
        register_register(e, 0x39, RAX, RCX);           // cmp rax, rcx
        u32 forward = short_jump(e, 0x73);              // jae: no overlap that a forward copy breaks
        rex(e, true, RSI, 0, RSI, false);               // lea rsi, [rsi + rcx - 1]
        x64_emit(e, 0x8D); x64_emit(e, 0x74); x64_emit(e, 0x0E); x64_emit(e, 0xFF);
        rex(e, true, RDI, 0, RDI, false);               // lea rdi, [rdi + rcx - 1]
        x64_emit(e, 0x8D); x64_emit(e, 0x7C); x64_emit(e, 0x0F); x64_emit(e, 0xFF);
        x64_emit(e, 0xFD);                                  // std
        x64_emit(e, 0xF3); x64_emit(e, 0xA4);                   // rep movsb
        x64_emit(e, 0xFC);                                  // cld
        u32 done = short_jump(e, 0xEB);
        short_land(e, forward);
        x64_emit(e, 0xF3); x64_emit(e, 0xA4);                   // rep movsb
        short_land(e, done);
        pop(e, RDI);
        pop(e, RSI);
        break;
    }
    case IR_FILL:
        // rep stosb with al = 0; rdi holds values, so it is saved.
        load_value(g, RDX, ir->a[v]);
        load_value(g, RCX, ir->b[v]);
        push(e, RDI);
        move(e, RDI, RDX);
        move_constant(e, RAX, 0);
        x64_emit(e, 0xF3); x64_emit(e, 0xAA);                   // rep stosb
        pop(e, RDI);
        break;
    case IR_PAUSE:
        x64_emit(e, 0xF3); x64_emit(e, 0x90);                   // pause
        break;
    case IR_X86:
        emit_x86(g, v);
        break;
    case IR_SQRT: {
        // sqrtss or sqrtsd xmm0, xmm0; the release mode reads the register
        // of the operand and writes the register of the result.
        if (g->release && is_xmm(g->locations[v].reg)) {
            u8 d = (u8)(g->locations[v].reg - XMM0);
            u8 source = float_operand(g, ir->a[v], 0);
            // sqrtsd keeps the high lane of d, so it waits for the last write
            // of d unless d is its operand; xorps breaks that wait.
            if (source != d) sse_registers(e, 0, 0x57, d, d);
            sse_registers(e, type == IR_F32 ? 0xF3 : 0xF2, 0x51, d, source);
        } else {
            load_float(g, 0, ir->a[v]);
            sse_registers(e, type == IR_F32 ? 0xF3 : 0xF2, 0x51, 0, 0);
            store_float(g, v, 0);
        }
        break;
    }
    case IR_BOUNDS: {
        u8 ra = operand_register(g, ir->a[v], RAX);
        i32 immediate;
        if (immediate_of(ir, ir->b[v], &immediate)) {
            register_immediate(e, 7, ra, immediate);
        } else {
            u8 rb = operand_register(g, ir->b[v], RCX);
            register_register(e, 0x39, ra, rb); // cmp index, limit
        }
        if (ir->c[v] == IR_NO_VALUE) {
            u32 inside = short_jump(e, 0x72); // jb
            x64_emit(e, 0x0F);
            x64_emit(e, 0x0B);
            short_land(e, inside);
        } else {
            // jae to the failure after the body, which the hot path never reaches.
            x64_emit(e, 0x0F);
            x64_emit(e, 0x83);
            u32_array_push(g->arena, &g->failures, code_offset(e));
            u32_array_push(g->arena, &g->failures, v);
            emit_u32(e, 0);
        }
        break;
    }
    }
}

// The values that need a place: each instruction with a result.
static bool has_location(Ir *ir, u32 v) {
    Ir_Op op = (Ir_Op)ir->ops[v];
    return op != IR_NOP && op != IR_CONSTANT && op != IR_SLOT && op != IR_DATA && op != IR_PROCEDURE && op != IR_STORE && op != IR_JUMP &&
           op != IR_BRANCH && op != IR_RETURN && op != IR_TRAP && op != IR_COPY && op != IR_ZERO && op != IR_BOUNDS && op != IR_SET_CONTEXT &&
           op != IR_FENCE && op != IR_BREAKPOINT && op != IR_VECTOR && op != IR_VECTOR_STORE && op != IR_MOVE && op != IR_FILL &&
           op != IR_PAUSE && !(op == IR_X86 && ir->types[v] == IR_VOID);
}

// Calls f for each value operand of the instruction.
#define FOR_EACH_OPERAND(ir, v, operand, body)                                                         \
    do {                                                                                               \
        Ir_Op op_ = (Ir_Op)(ir)->ops[v];                                                               \
        u32 operands_[3] = {IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE};                                    \
        u32 list_ = IR_NO_VALUE;                                                                       \
        switch (op_) {                                                                                 \
        case IR_ADD: case IR_SUBTRACT: case IR_MULTIPLY: case IR_DIVIDE: case IR_REMAINDER:            \
        case IR_AND: case IR_OR: case IR_XOR: case IR_SHIFT_LEFT: case IR_SHIFT_RIGHT: case IR_ROTATE: \
        case IR_EQUAL: case IR_NOT_EQUAL: case IR_LESS: case IR_LESS_EQUAL: case IR_GREATER:           \
        case IR_GREATER_EQUAL: case IR_COPY: case IR_BOUNDS: case IR_MULTIPLY_HIGH:                    \
            operands_[0] = (ir)->a[v]; operands_[1] = (ir)->b[v]; break;                               \
        case IR_STORE:                                                                                 \
            operands_[0] = (ir)->a[v]; operands_[1] = (ir)->b[v]; operands_[2] = (ir)->c[v]; break;    \
        case IR_LOAD:                                                                                  \
            operands_[0] = (ir)->a[v]; operands_[1] = (ir)->c[v]; break;                               \
        case IR_NEGATE: case IR_NOT: case IR_CONVERT: case IR_BRANCH: case IR_ZERO:                    \
        case IR_SET_CONTEXT:                                                                           \
            operands_[0] = (ir)->a[v]; break;                                                          \
        case IR_SELECT: case IR_ATOMIC: case IR_VECTOR: case IR_MOVE: case IR_X86:                     \
            operands_[0] = (ir)->a[v]; operands_[1] = (ir)->b[v]; operands_[2] = (ir)->c[v]; break;    \
        case IR_XGETBV: operands_[0] = (ir)->a[v]; break;                                             \
        case IR_CPUID: case IR_VECTOR_VALUE: case IR_VECTOR_INSERT: case IR_FILL: case IR_VECTOR_PAIR: \
            operands_[0] = (ir)->a[v]; operands_[1] = (ir)->b[v]; break;                               \
        case IR_VECTOR_STORE:                                                                          \
            operands_[0] = (ir)->a[v]; operands_[1] = (ir)->b[v]; operands_[2] = (ir)->c[v]; break;    \
        case IR_VECTOR_LOAD: operands_[0] = (ir)->a[v]; operands_[1] = (ir)->c[v]; break;              \
        case IR_VECTOR_EXTRACT: case IR_SQRT: case IR_VECTOR_BROADCAST: operands_[0] = (ir)->a[v]; break; \
        case IR_RESULT: operands_[0] = (ir)->a[v]; break;                                              \
        case IR_CALL: case IR_RETURN: case IR_SYSCALL: case IR_HOST: list_ = (ir)->c[v]; break;       \
        case IR_CALL_INDIRECT: operands_[0] = (ir)->a[v]; operands_[1] = (ir)->b[v]; list_ = (ir)->c[v]; break; \
        default: break;                                                                                \
        }                                                                                              \
        for (u32 k_ = 0; k_ < 3; k_++) {                                                               \
            u32 operand = operands_[k_];                                                               \
            if (operand != IR_NO_VALUE && has_location(ir, operand)) { body }                          \
        }                                                                                              \
        if (list_ != IR_NO_VALUE) {                                                                    \
            for (u32 k_ = 0; k_ < (ir)->extra.items[list_]; k_++) {                                    \
                u32 operand = (ir)->extra.items[list_ + 1 + k_];                                       \
                if (has_location(ir, operand)) { body }                                                \
            }                                                                                          \
        }                                                                                              \
    } while (0)

static u32 terminator_of(Ir *ir, u32 block) {
    U32_Array *list = &ir->block_instructions[block];
    return list->count > 0 ? list->items[list->count - 1] : IR_NO_VALUE;
}

// An edge from a block with two successors to a block with phis gets a block
// of its own, where the moves of the phis go.
static void split_critical_edges(Generator *g) {
    Ir *ir = g->ir;
    u32 original = ir->block_count;
    // Room for two edges for each block, and their jumps.
    u32 block_room = original * 3 + 1;
    U32_Array *instructions = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, U32_Array, block_room);
    U32_Array *predecessors_room = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, U32_Array, block_room);
    memcpy(instructions, ir->block_instructions, sizeof(U32_Array) * original);
    memcpy(predecessors_room, ir->block_predecessors, sizeof(U32_Array) * original);
    ir->block_instructions = instructions;
    ir->block_predecessors = predecessors_room;
    ir->block_capacity = block_room;
    u32 value_room = ir->count + original * 2 + 1;
    if (value_room > ir->capacity) {
        u8 *ops = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u8, value_room); memcpy(ops, ir->ops, ir->count); ir->ops = ops;
        u8 *types = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u8, value_room); memcpy(types, ir->types, ir->count); ir->types = types;
        u8 *b2 = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u8, value_room); memcpy(b2, ir->b2, ir->count); ir->b2 = b2;
        u32 *a = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, value_room); memcpy(a, ir->a, 4 * ir->count); ir->a = a;
        u32 *b = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, value_room); memcpy(b, ir->b, 4 * ir->count); ir->b = b;
        u32 *c = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, value_room); memcpy(c, ir->c, 4 * ir->count); ir->c = c;
        i64 *constants = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, i64, value_room); memcpy(constants, ir->constants, 8 * ir->count); ir->constants = constants;
        u32 *blocks = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, value_room); memcpy(blocks, ir->blocks, 4 * ir->count); ir->blocks = blocks;
        u32 *replacements = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, value_room); memcpy(replacements, ir->replacements, 4 * ir->count); ir->replacements = replacements;
        ir->capacity = value_room;
    }
    for (u32 b = 0; b < original; b++) {
        u32 terminator = terminator_of(ir, b);
        if (terminator == IR_NO_VALUE || ir->ops[terminator] != IR_BRANCH) continue;
        for (u32 side = 0; side < 2; side++) {
            u32 target = side == 0 ? ir->b[terminator] : ir->c[terminator];
            U32_Array *target_list = &ir->block_instructions[target];
            if (target_list->count == 0 || ir->ops[target_list->items[0]] != IR_PHI) continue;
            if (ir->block_count == ir->block_capacity) fault_stop(__FILE__, __LINE__, "the blocks of a procedure passed their bound");
            u32 edge = ir->block_count++;
            ir->block_instructions[edge] = (U32_Array){0};
            ir->block_predecessors[edge] = (U32_Array){0};
            u32_array_push(g->arena, &ir->block_predecessors[edge], b);
            if (ir->count == ir->capacity) fault_stop(__FILE__, __LINE__, "the IR of a procedure passed its bound");
            u32 jump = ir->count++;
            // The arrays of the values are not zeroed: the jump sets each field.
            ir->ops[jump] = IR_JUMP;
            ir->types[jump] = IR_VOID;
            ir->b2[jump] = 0;
            ir->constants[jump] = 0;
            ir->replacements[jump] = IR_NO_VALUE;
            ir->a[jump] = target;
            ir->b[jump] = IR_NO_VALUE;
            ir->c[jump] = IR_NO_VALUE;
            ir->blocks[jump] = edge;
            u32_array_push(g->arena, &ir->block_instructions[edge], jump);
            // The edge takes the place of the block among the predecessors, so
            // the operands of the phis keep their order.
            U32_Array *predecessors = &ir->block_predecessors[target];
            for (u32 i = 0; i < predecessors->count; i++) {
                if (predecessors->items[i] == b) {
                    predecessors->items[i] = edge;
                    break;
                }
            }
            if (side == 0) ir->b[terminator] = edge;
            else ir->c[terminator] = edge;
        }
    }
}

static void successors(Ir *ir, u32 block, u32 *out, u32 *count) {
    u32 terminator = terminator_of(ir, block);
    *count = 0;
    if (terminator != IR_NO_VALUE) {
        if (ir->ops[terminator] == IR_JUMP) {
            out[(*count)++] = ir->a[terminator];
        } else if (ir->ops[terminator] == IR_BRANCH) {
            out[(*count)++] = ir->b[terminator];
            out[(*count)++] = ir->c[terminator];
        }
    }
}

// The innermost loop of each block, for the order of the release mode: a
// first walk finds the back edges (to a block on the stack of the walk),
// then the natural loop of each header is the blocks that reach one of its
// back edges without passing it. A block takes the header of the smallest
// loop that holds it, or IR_NO_VALUE.
static u32 *innermost_loops(Generator *g, Arena *arena, u32 **outer_loops) {
    Ir *ir = g->ir;
    u32 blocks = ir->block_count;
    u32 *result = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    u32 *sizes = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    u8 *state = ARENA_PUSH_ARRAY(arena, u8, blocks + 1);   // 1 on the stack, 2 done
    u8 *header = ARENA_PUSH_ARRAY(arena, u8, blocks + 1);
    u32 *stack = ARENA_PUSH_ARRAY(arena, u32, blocks * 2 + 2);
    u32 *stamp = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    u32 *work = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    u32 *outer = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    // The back edges, as lists by header: first edge + 1, next edge + 1, tail.
    u32 *first_edge = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    u32 *next_edge = ARENA_PUSH_ARRAY(arena, u32, 2 * blocks + 1);
    u32 *edge_tails = ARENA_PUSH_ARRAY(arena, u32, 2 * blocks + 1);
    u32 edge_count = 0;
    for (u32 b = 0; b < blocks; b++) {
        result[b] = IR_NO_VALUE;
        outer[b] = IR_NO_VALUE;
    }
    u32 depth = 1;
    stack[0] = 0;
    stack[1] = 0;
    state[0] = 1;
    while (depth > 0) {
        u32 block = stack[(depth - 1) * 2];
        u32 next = stack[(depth - 1) * 2 + 1];
        u32 targets[2];
        u32 count;
        successors(ir, block, targets, &count);
        if (next < count) {
            stack[(depth - 1) * 2 + 1] = next + 1;
            u32 target = targets[next];
            if (state[target] == 1) {
                header[target] = 1;
                edge_tails[edge_count] = block;
                next_edge[edge_count] = first_edge[target];
                first_edge[target] = edge_count + 1;
                edge_count++;
            }
            if (state[target] == 0) {
                state[target] = 1;
                stack[depth * 2] = target;
                stack[depth * 2 + 1] = 0;
                depth++;
            }
        } else {
            state[block] = 2;
            depth--;
        }
    }
    // Each loop by its body; a block keeps the smallest loop that holds it.
    for (u32 h = 0; h < blocks; h++) {
        if (!header[h]) continue;
        u32 count = 0;
        u32 size = 1;
        stamp[h] = h + 1;
        for (u32 edge = first_edge[h]; edge != 0; edge = next_edge[edge - 1]) {
            u32 from = edge_tails[edge - 1];
            if (stamp[from] != h + 1) {
                stamp[from] = h + 1;
                work[count++] = from;
            }
        }
        // The size first, then the marks: two walks over the body.
        u32 at = 0;
        while (at < count) {
            u32 block = work[at++];
            size++;
            U32_Array *from = &ir->block_predecessors[block];
            for (u32 p = 0; p < from->count; p++) {
                u32 b = from->items[p];
                if (state[b] == 2 && stamp[b] != h + 1) {
                    stamp[b] = h + 1;
                    work[count++] = b;
                }
            }
        }
        sizes[h] = size;
        for (u32 i = 0; i < count; i++) {
            u32 block = work[i];
            if (result[block] == IR_NO_VALUE || sizes[result[block]] > size) result[block] = h;
            if (header[block] && (outer[block] == IR_NO_VALUE || sizes[outer[block]] > size)) outer[block] = h;
        }
        if (result[h] == IR_NO_VALUE || sizes[result[h]] > size) result[h] = h;
    }
    *outer_loops = outer;
    return result;
}

// Whether the block is in the natural loop of the header, from the
// innermost loops: its own loop, or a loop inside, has the header in its own.
static bool loop_holds(const u32 *innermost, const u32 *outer, u32 header, u32 block) {
    bool result = false;
    u32 at = innermost[block];
    u32 steps = 0;
    while (at != IR_NO_VALUE && !result && steps < 64) {
        if (at == header) result = true;
        at = outer[at];
        steps++;
    }
    return result;
}

static void order_blocks(Generator *g) {
    Ir *ir = g->ir;
    Temp scratch = scratch_begin(&g->arena, 1);
    u8 *visited = ARENA_PUSH_ARRAY(scratch.arena, u8, ir->block_count);
    u32 *stack = ARENA_PUSH_ARRAY(scratch.arena, u32, ir->block_count * 2 + 2);
    u32 *postorder = ARENA_PUSH_ARRAY(scratch.arena, u32, ir->block_count);
    u32 post_count = 0;
    u32 depth = 0;
    u32 *outer = NULL;
    u32 *innermost = g->release ? innermost_loops(g, scratch.arena, &outer) : NULL;
    // An iterative depth-first walk: a block and the index of its next successor.
    stack[0] = 0;
    stack[1] = 0;
    depth = 1;
    visited[0] = 1;
    while (depth > 0) {
        u32 block = stack[(depth - 1) * 2];
        u32 next = stack[(depth - 1) * 2 + 1];
        u32 targets[2];
        u32 count;
        successors(ir, block, targets, &count);
        if (next < count) {
            stack[(depth - 1) * 2 + 1] = next + 1;
            // The release mode visits the false side first, so the true side
            // (the body of a loop) comes right after its branch in the
            // order: a turn of a loop takes one jump, not two. A side that
            // leaves the innermost loop of the block goes first in any case,
            // so the blocks of the loop follow each other: the values of the
            // loop then end before its exits, not after them.
            u32 first = 1;
            if (g->release && count == 2 && innermost[block] != IR_NO_VALUE) {
                bool inside_true = loop_holds(innermost, outer, innermost[block], targets[0]);
                bool inside_false = loop_holds(innermost, outer, innermost[block], targets[1]);
                if (inside_true != inside_false) first = inside_true ? 1 : 0;
            }
            u32 target = g->release && count == 2 ? targets[next == 0 ? first : 1 - first] : targets[next];
            if (!visited[target]) {
                visited[target] = 1;
                stack[depth * 2] = target;
                stack[depth * 2 + 1] = 0;
                depth++;
            }
        } else {
            postorder[post_count++] = block;
            depth--;
        }
    }
    g->order = ARENA_PUSH_ARRAY(g->arena, u32, post_count);
    for (u32 i = 0; i < post_count; i++) g->order[i] = postorder[post_count - 1 - i];
    g->order_count = post_count;
    scratch_end(scratch);
}

static void bit_set(u64 *bits, u32 index) {
    bits[index >> 6] |= (u64)1 << (index & 63);
}

static bool bit_get(const u64 *bits, u32 index) {
    return (bits[index >> 6] >> (index & 63)) & 1;
}

// The weight of each value for the release mode: its definition and each of
// its uses, each one 8 times heavier for each loop around it. A loop is the
// natural loop of a header: the blocks that reach one of its back edges (an
// edge from a block that is not earlier in the order) without passing the
// header. The blocks that the order puts between, the exits of an inner
// loop, are not in it. A value that the weights send to the frame costs a
// store and its loads, so the lightest one goes.
static u32 *loop_depths(Generator *g, Arena *arena) {
    Ir *ir = g->ir;
    u32 blocks = ir->block_count;
    u32 *index = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    u8 *ordered = ARENA_PUSH_ARRAY(arena, u8, blocks + 1);
    u32 *result = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    u32 *stamp = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    u32 *stack = ARENA_PUSH_ARRAY(arena, u32, blocks + 1);
    for (u32 i = 0; i < g->order_count; i++) {
        index[g->order[i]] = i;
        ordered[g->order[i]] = 1;
    }
    for (u32 i = 0; i < g->order_count; i++) {
        u32 header = g->order[i];
        U32_Array *predecessors = &ir->block_predecessors[header];
        u32 depth = 0;
        for (u32 p = 0; p < predecessors->count; p++) {
            u32 from = predecessors->items[p];
            if (ordered[from] && index[from] >= i && from != header && stamp[from] != i + 1) {
                stamp[from] = i + 1;
                stack[depth++] = from;
            }
        }
        bool self = false;
        for (u32 p = 0; p < predecessors->count; p++) self = self || predecessors->items[p] == header;
        if (depth == 0 && !self) continue;
        stamp[header] = i + 1;
        result[header]++;
        while (depth > 0) {
            u32 block = stack[--depth];
            result[block]++;
            U32_Array *from = &ir->block_predecessors[block];
            for (u32 p = 0; p < from->count; p++) {
                u32 b = from->items[p];
                if (ordered[b] && stamp[b] != i + 1) {
                    stamp[b] = i + 1;
                    stack[depth++] = b;
                }
            }
        }
    }
    return result;
}

static u64 depth_weight(u32 depth) {
    u32 level = depth < 10 ? depth : 10;
    return (u64)1 << (3 * level);
}

static u64 *spill_weights(Generator *g, const u32 *depth, Arena *arena) {
    Ir *ir = g->ir;
    u32 n = ir->count;
    u64 *result = ARENA_PUSH_ARRAY(arena, u64, n + 1);
    for (u32 i = 0; i < g->order_count; i++) {
        u32 b = g->order[i];
        u64 weight = depth_weight(depth[b]);
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            result[v] += weight;
            if (ir->ops[v] != IR_PHI) FOR_EACH_OPERAND(ir, v, operand, { result[operand] += weight; });
        }
        // The operands of the phis of the targets are read at the end of this block.
        u32 targets[2];
        u32 count;
        successors(ir, b, targets, &count);
        for (u32 t = 0; t < count; t++) {
            U32_Array *predecessors = &ir->block_predecessors[targets[t]];
            u32 at = 0;
            while (at < predecessors->count && predecessors->items[at] != b) at++;
            U32_Array *phis = &ir->block_instructions[targets[t]];
            for (u32 k = 0; k < phis->count && ir->ops[phis->items[k]] == IR_PHI && at < predecessors->count; k++) {
                u32 operand = ir->extra.items[ir->c[phis->items[k]] + 1 + at];
                if (has_location(ir, operand)) result[operand] += weight;
            }
        }
    }
    return result;
}

static bool is_call(Ir_Op op) {
    return op == IR_CALL || op == IR_CALL_INDIRECT || op == IR_SYSCALL;
}

// The values that live across each call, exactly: the live set after the
// call, from the liveness of the blocks walked backward. Each one costs a
// store and a load at each call it crosses when it keeps a caller-saved
// register (costs), so the release mode splits its interval around the call
// instead of moving the whole of it to the frame.
static void calls_crossed(Generator *g, const u64 *live_out, u32 words, const u32 *depth, u64 *costs, Arena *scratch) {
    Ir *ir = g->ir;
    u32 n = ir->count;
    g->crossing_first = ARENA_PUSH_ARRAY(g->arena, u32, n + 1);
    g->crossing_count = ARENA_PUSH_ARRAY(g->arena, u32, n + 1);
    g->crossing = (U32_Array){0};
    u64 *live = ARENA_PUSH_ARRAY(scratch, u64, words + 1);
    for (u32 i = 0; i < g->order_count; i++) {
        u32 b = g->order[i];
        bool has_call = false;
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count && !has_call; k++) has_call = is_call((Ir_Op)ir->ops[list->items[k]]);
        if (!has_call) continue;
        const u64 *out = live_out + (u64)words * b;
        for (u32 w = 0; w < words; w++) live[w] = out[w];
        u64 weight = 2 * depth_weight(depth[b]);
        for (u32 k = list->count; k > 0; k--) {
            u32 v = list->items[k - 1];
            live[v >> 6] &= ~((u64)1 << (v & 63));
            if (is_call((Ir_Op)ir->ops[v])) {
                g->crossing_first[v] = g->crossing.count;
                for (u32 w = 0; w < words; w++) {
                    u64 bits = live[w];
                    for (u32 bit = 0; bit < 64 && bits != 0; bit++) {
                        if (!((bits >> bit) & 1)) continue;
                        u32 x = w * 64 + bit;
                        u32_array_push(g->arena, &g->crossing, x);
                        costs[x] += weight;
                    }
                }
                g->crossing_count[v] = g->crossing.count - g->crossing_first[v];
            }
            if (ir->ops[v] != IR_PHI) FOR_EACH_OPERAND(ir, v, operand, { bit_set(live, operand); });
        }
    }
}

// Loads the register of a value from its slot, or stores it there.
static void slot_move(Generator *g, u32 x, bool load) {
    Location location = g->locations[x];
    if (is_xmm(location.reg)) sse_frame(g->e, 0xF2, load ? 0x10 : 0x11, (u8)(location.reg - XMM0), location.offset); // movsd
    else if (load) load_frame(g->e, location.reg, location.offset);
    else store_frame(g->e, location.offset, location.reg);
}

// Whether the position is in a hole of the value.
static bool in_hole(Generator *g, u32 x, u32 position) {
    bool result = false;
    for (u32 h = g->hole_firsts != NULL ? g->hole_firsts[x] : IR_NO_VALUE; h != IR_NO_VALUE && !result; h = g->holes.items[h + HOLE_NEXT]) {
        result = position >= g->holes.items[h + HOLE_START] && position <= g->holes.items[h + HOLE_END];
    }
    return result;
}

// Stores (before a call) or loads (after it) the values in caller-saved
// registers that live across the call: rsi, rdi, r8, r9 and the xmm registers.
static void crossing_save(Generator *g, u32 call, bool load) {
    for (u32 i = 0; i < g->crossing_count[call]; i++) {
        u32 x = g->crossing.items[g->crossing_first[call] + i];
        Location location = g->locations[x];
        bool caller_saved_register = location.reg == RSI || location.reg == RDI || location.reg == R8 || location.reg == R9 || is_xmm(location.reg);
        // In a hole of the value, its register holds another value.
        if (!caller_saved_register || location.offset == 0 || in_hole(g, x, g->positions[call])) continue;
        slot_move(g, x, load);
    }
}

// For each value, a phi that reads it, or IR_NO_VALUE: the last one in the
// order of the blocks.
static u32 *phi_users_find(Generator *g, Arena *arena) {
    Ir *ir = g->ir;
    u32 *result = ARENA_PUSH_ARRAY(arena, u32, ir->count + 1);
    for (u32 v = 0; v < ir->count; v++) result[v] = IR_NO_VALUE;
    for (u32 i = 0; i < g->order_count; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k < list->count && ir->ops[list->items[k]] == IR_PHI; k++) {
            u32 phi = list->items[k];
            for (u32 o = 0; o < ir->extra.items[ir->c[phi]]; o++) {
                u32 operand = ir->extra.items[ir->c[phi] + 1 + o];
                if (has_location(ir, operand)) result[operand] = phi;
            }
        }
    }
    return result;
}

// Whether the selection of the instruction may write rdx: the ones below
// never do, whatever the places of their operands (an index with no
// register goes to r11 in the release mode). A comparison that a select
// follows emits the select, which takes rdx as its scratch.
static bool rdx_writes_at(Ir *ir, u32 w, u32 next) {
    Ir_Op op = (Ir_Op)ir->ops[w];
    bool result = true;
    switch (op) {
    case IR_CONSTANT: case IR_PARAMETER: case IR_PHI: case IR_SLOT: case IR_DATA: case IR_PROCEDURE: case IR_CONTEXT:
    case IR_ADD: case IR_SUBTRACT: case IR_MULTIPLY: case IR_AND: case IR_OR: case IR_XOR:
    case IR_SHIFT_LEFT: case IR_SHIFT_RIGHT: case IR_ROTATE: case IR_NEGATE: case IR_NOT: case IR_CONVERT:
    case IR_LOAD: case IR_STORE: case IR_VECTOR_LOAD: case IR_VECTOR_STORE: case IR_VECTOR_VALUE: case IR_VECTOR_EXTRACT:
    case IR_VECTOR_INSERT: case IR_VECTOR_BROADCAST: case IR_VECTOR_PAIR: case IR_JUMP: case IR_BRANCH: case IR_BOUNDS: case IR_SQRT:
        result = false;
        break;
    case IR_DIVIDE: case IR_REMAINDER:
        result = !ir_type_is_float((Ir_Type)ir->types[w]);
        break;
    case IR_EQUAL: case IR_NOT_EQUAL: case IR_LESS: case IR_LESS_EQUAL: case IR_GREATER: case IR_GREATER_EQUAL:
        result = next != IR_NO_VALUE && ir->ops[next] == IR_SELECT;
        break;
    default:
        break;
    }
    return result;
}

// Whether a position of the sorted list lies from start to end.
static bool writes_between(const u32 *writes, u32 count, u32 start, u32 end) {
    u32 low = 0;
    u32 high = count;
    while (low < high) {
        u32 middle = low + (high - low) / 2;
        if (writes[middle] < start) low = middle + 1;
        else high = middle;
    }
    return low < count && writes[low] <= end;
}

// The register that saves a move when the value takes it, or NO_REGISTER:
// the register of the phi that reads the value, so the move of the edge
// goes; the register of an operand of a phi; or the register of the first
// operand of a two-operand instruction when the value ends there, so d = a goes.
static u8 register_hint(Generator *g, u32 v, const u32 *phi_users) {
    Ir *ir = g->ir;
    Ir_Op op = (Ir_Op)ir->ops[v];
    u8 result = NO_REGISTER;
    u32 phi = phi_users[v];
    if (phi != IR_NO_VALUE && g->locations[phi].reg != NO_REGISTER) result = g->locations[phi].reg;
    if (result == NO_REGISTER && op == IR_PHI) {
        for (u32 o = 0; o < ir->extra.items[ir->c[v]] && result == NO_REGISTER; o++) {
            u32 operand = ir->extra.items[ir->c[v] + 1 + o];
            if (has_location(ir, operand) && operand < v) result = g->locations[operand].reg;
        }
    }
    bool two_operand = op == IR_ADD || op == IR_SUBTRACT || op == IR_AND || op == IR_OR || op == IR_XOR || op == IR_MULTIPLY ||
                       op == IR_DIVIDE || op == IR_NEGATE || op == IR_NOT || op == IR_CONVERT || op == IR_SHIFT_LEFT || op == IR_SHIFT_RIGHT ||
                       op == IR_ROTATE;
    if (result == NO_REGISTER && two_operand) {
        u32 a = ir->a[v];
        if (a != IR_NO_VALUE && has_location(ir, a) && g->interval_ends[a] <= g->positions[v]) result = g->locations[a].reg;
        // In the release mode the register of a while a holds it too: the
        // caller takes it when a is dead from here to the end of the block
        // and not live out of it (register_shared). The step before the
        // increment of a loop counter ((i + 1) & mask) then works in the
        // register of the phi, as the increment does.
        if (result == NO_REGISTER && g->release && a != IR_NO_VALUE && has_location(ir, a) && a < v && ir->ops[a] == IR_PHI) {
            result = g->locations[a].reg;
        }
    }
    return result;
}

// Whether a value can share the register of its holder: the value lives in
// one block, where the holder is dead from the start of the value to the end
// of the block, and the holder is not live out of it. The single interval of
// the holder covers this hole: the increment of a loop counter, read by the
// phi of the counter, then takes the register of the phi and needs no move.
static bool register_shared(Generator *g, u32 v, u32 holder, u8 reg, const u64 *live_out, u32 words, const u64 *call_costs) {
    Ir *ir = g->ir;
    u32 b = ir->blocks[v];
    u32 start = g->interval_starts[v];
    bool caller_saved = reg == RSI || reg == RDI || reg == R8 || reg == R9 || reg == R10 || reg == RDX || is_xmm(reg);
    bool result = b < ir->block_count && start >= g->block_starts[b] && g->interval_ends[v] <= g->block_ends[b] &&
                  g->hole_firsts[holder] == IR_NO_VALUE && ir->ops[holder] != IR_PARAMETER &&
                  (!caller_saved || (call_costs[holder] == 0 && call_costs[v] == 0)) &&
                  !bit_get(live_out + (u64)words * b, holder) && (ir->blocks[holder] != b || g->positions[holder] <= start);
    U32_Array *list = result ? &ir->block_instructions[b] : NULL;
    for (u32 k = 0; result && k < list->count; k++) {
        u32 w = list->items[k];
        if (ir->ops[w] == IR_PHI || g->positions[w] <= start) continue;
        FOR_EACH_OPERAND(ir, w, operand, { if (operand == holder) result = false; });
    }
    return result;
}

#define SHARERS_MOST 8

// Whether x is live just after the definition of v, by the liveness of the
// blocks: at the start of the block of a phi, or after v in its block. A phi
// of the same block counts as live: the phis of a block take their values
// together.
static bool live_after_definition(Generator *g, u32 x, u32 v, const u64 *live_in, const u64 *live_out, u32 words) {
    Ir *ir = g->ir;
    u32 b = ir->blocks[v];
    bool result = false;
    if (ir->ops[v] == IR_PHI) {
        result = bit_get(live_in + (u64)words * b, x) || (ir->ops[x] == IR_PHI && ir->blocks[x] == b && x != v);
    } else {
        result = bit_get(live_out + (u64)words * b, x);
        U32_Array *list = &ir->block_instructions[b];
        bool after = false;
        for (u32 k = 0; k < list->count && !result; k++) {
            u32 w = list->items[k];
            if (after) FOR_EACH_OPERAND(ir, w, operand, { if (operand == x) result = true; });
            if (w == v) after = true;
        }
    }
    return result;
}

// Whether two values may hold one register: neither is live at the
// definition of the other (in SSA, two live ranges meet only there), by the
// liveness of the blocks, not by the single intervals of the linear scan,
// which cover the blocks that the order puts between (the exit of a loop
// after its body). The holder has no hole, and in a register that a call
// writes neither value crosses a call (the saves around calls).
static bool registers_coalesce(Generator *g, u32 v, u32 holder, u8 reg, const u64 *live_in, const u64 *live_out, u32 words, const u64 *call_costs) {
    Ir *ir = g->ir;
    bool caller_saved = reg == RSI || reg == RDI || reg == R8 || reg == R9 || reg == R10 || reg == RDX || is_xmm(reg);
    bool result = ir->blocks[v] < ir->block_count && ir->blocks[holder] < ir->block_count && g->hole_firsts[holder] == IR_NO_VALUE &&
                  (!caller_saved || (call_costs[holder] == 0 && call_costs[v] == 0)) && ir->ops[holder] != IR_PARAMETER;
    if (result) result = !live_after_definition(g, holder, v, live_in, live_out, words) && !live_after_definition(g, v, holder, live_in, live_out, words);
    return result;
}

// The loops of the release mode, as loop_depths sees them: for each header,
// the range of the order from the header to its last back edge. With each
// one, the values that the range reads, and its exits: the blocks out of the
// range with a predecessor in it.
typedef struct Loops {
    u32 count;
    u32 *starts;      // positions
    u32 *ends;
    u64 *reads;       // words bits for each loop
    u32 *exit_firsts; // into exits
    u32 *exit_counts;
    U32_Array exits;  // blocks
} Loops;

// The loops go to *out: a struct of more than 16 bytes is no return value
// (bootstrap.md, "The C of the compiler").
static void loops_find(Generator *g, u32 words, Arena *arena, Loops *out) {
    Ir *ir = g->ir;
    Loops result = {0};
    u32 *index = ARENA_PUSH_ARRAY(arena, u32, ir->block_count + 1);
    u32 *last = ARENA_PUSH_ARRAY(arena, u32, g->order_count + 1);
    for (u32 b = 0; b < ir->block_count; b++) index[b] = NO_BLOCK;
    for (u32 i = 0; i < g->order_count; i++) {
        index[g->order[i]] = i;
        last[i] = NO_BLOCK;
    }
    for (u32 i = 0; i < g->order_count; i++) {
        u32 targets[2];
        u32 count;
        successors(ir, g->order[i], targets, &count);
        for (u32 t = 0; t < count; t++) {
            u32 header = index[targets[t]];
            if (header <= i) last[header] = i;
        }
    }
    u32 count = 0;
    for (u32 i = 0; i < g->order_count; i++) count += last[i] != NO_BLOCK;
    if ((u64)count * words > LOOP_READS_MOST) count = 0;
    result.starts = ARENA_PUSH_ARRAY(arena, u32, count + 1);
    result.ends = ARENA_PUSH_ARRAY(arena, u32, count + 1);
    result.reads = ARENA_PUSH_ARRAY(arena, u64, (u64)count * words + 1);
    result.exit_firsts = ARENA_PUSH_ARRAY(arena, u32, count + 1);
    result.exit_counts = ARENA_PUSH_ARRAY(arena, u32, count + 1);
    for (u32 i = 0; i < g->order_count && count > 0; i++) {
        if (last[i] == NO_BLOCK) continue;
        u32 k = result.count++;
        result.starts[k] = g->block_starts[g->order[i]];
        result.ends[k] = g->block_ends[g->order[last[i]]];
        u64 *reads = result.reads + (u64)words * k;
        result.exit_firsts[k] = result.exits.count;
        for (u32 j = i; j <= last[i]; j++) {
            u32 b = g->order[j];
            U32_Array *list = &ir->block_instructions[b];
            for (u32 m = 0; m < list->count; m++) {
                u32 v = list->items[m];
                if (ir->ops[v] != IR_PHI) FOR_EACH_OPERAND(ir, v, operand, { bit_set(reads, operand); });
            }
            u32 targets[2];
            u32 target_count;
            successors(ir, b, targets, &target_count);
            for (u32 t = 0; t < target_count; t++) {
                // The moves of the phis of a target read their operands at the end of this block.
                U32_Array *predecessors = &ir->block_predecessors[targets[t]];
                u32 at = 0;
                while (at < predecessors->count && predecessors->items[at] != b) at++;
                U32_Array *phis = &ir->block_instructions[targets[t]];
                for (u32 m = 0; m < phis->count && ir->ops[phis->items[m]] == IR_PHI && at < predecessors->count; m++) {
                    u32 operand = ir->extra.items[ir->c[phis->items[m]] + 1 + at];
                    if (has_location(ir, operand)) bit_set(reads, operand);
                }
                u32 place = index[targets[t]];
                if (place >= i && place <= last[i]) continue;
                bool known = false;
                for (u32 e = result.exit_firsts[k]; e < result.exits.count && !known; e++) known = result.exits.items[e] == targets[t];
                if (!known) u32_array_push(arena, &result.exits, targets[t]);
            }
        }
        result.exit_counts[k] = result.exits.count - result.exit_firsts[k];
    }
    *out = result;
}

// The outermost loop around the interval from start to end where the value
// can leave its register: the value comes before the loop and the loop does
// not read it. IR_NO_VALUE if none. The loops come by their starts, so the
// walk stops at the first loop that starts after the interval.
static u32 hole_loop_find(Generator *g, const Loops *loops, u32 words, u32 x, u32 start, u32 end) {
    u32 result = IR_NO_VALUE;
    for (u32 k = 0; k < loops->count && result == IR_NO_VALUE && loops->starts[k] <= start; k++) {
        bool around = loops->starts[k] <= start && end <= loops->ends[k];
        if (around && g->interval_starts[x] < loops->starts[k] && !bit_get(loops->reads + (u64)words * k, x)) result = k;
    }
    return result;
}

// The hole of the value at the loop, or IR_NO_VALUE.
static u32 hole_of(Generator *g, u32 x, u32 loop) {
    u32 result = IR_NO_VALUE;
    for (u32 h = g->hole_firsts[x]; h != IR_NO_VALUE && result == IR_NO_VALUE; h = g->holes.items[h + HOLE_NEXT]) {
        if (g->holes.items[h + HOLE_LOOP] == loop) result = h;
    }
    return result;
}

// What a new hole costs: the store at the definition, the first time, and a
// load at each exit of the loop where the value is live, each by its depth.
static u64 hole_cost(Generator *g, const Loops *loops, u32 loop, u32 x, const u64 *live_in, u32 words, const u32 *depth) {
    u64 result = 0;
    if (hole_of(g, x, loop) == IR_NO_VALUE) {
        if (g->hole_firsts[x] == IR_NO_VALUE) result += depth_weight(depth[g->ir->blocks[x]]);
        for (u32 e = 0; e < loops->exit_counts[loop]; e++) {
            u32 exit = loops->exits.items[loops->exit_firsts[loop] + e];
            if (bit_get(live_in + (u64)words * exit, x)) result += depth_weight(depth[exit]);
        }
    }
    return result;
}

static void allocate(Generator *g) {
    Ir *ir = g->ir;
    u32 n = ir->count;
    u32 words = (n + 63) / 64;
    g->positions = ARENA_PUSH_ARRAY(g->arena, u32, n);
    g->block_starts = ARENA_PUSH_ARRAY(g->arena, u32, ir->block_count);
    g->block_ends = ARENA_PUSH_ARRAY(g->arena, u32, ir->block_count);
    g->interval_starts = ARENA_PUSH_ARRAY(g->arena, u32, n);
    g->interval_ends = ARENA_PUSH_ARRAY(g->arena, u32, n);
    g->locations = ARENA_PUSH_ARRAY(g->arena, Location, n);
    for (u32 v = 0; v < n; v++) g->locations[v].reg = NO_REGISTER;

    // Positions: two for each instruction, in the order of the blocks.
    u32 position = 2;
    for (u32 i = 0; i < g->order_count; i++) {
        u32 b = g->order[i];
        g->block_starts[b] = position;
        // The phis take the start of the block; the first instruction comes
        // after them, so a value whose last use is that instruction overlaps them.
        position += 2;
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            g->positions[v] = ir->ops[v] == IR_PHI ? g->block_starts[b] : position;
            if (ir->ops[v] != IR_PHI) position += 2;
        }
        g->block_ends[b] = position;
        position += 2;
    }

    // Liveness by blocks, to a fixed point.
    Temp scratch = scratch_begin(&g->arena, 1);
    u64 *live_in = ARENA_PUSH_ARRAY(scratch.arena, u64, (u64)words * ir->block_count);
    u64 *live_out = ARENA_PUSH_ARRAY(scratch.arena, u64, (u64)words * ir->block_count);
    u64 *live = ARENA_PUSH_ARRAY(scratch.arena, u64, words + 1);
    bool changed = true;
    while (changed) {
        changed = false;
        for (u32 i = g->order_count; i > 0; i--) {
            u32 b = g->order[i - 1];
            u64 *out = live_out + (u64)words * b;
            u32 targets[2];
            u32 count;
            successors(ir, b, targets, &count);
            for (u32 t = 0; t < count; t++) {
                u32 target = targets[t];
                u64 *in = live_in + (u64)words * target;
                for (u32 w = 0; w < words; w++) out[w] |= in[w];
                // The operands of the phis of the target that come from this block.
                U32_Array *predecessors = &ir->block_predecessors[target];
                u32 index = 0;
                while (index < predecessors->count && predecessors->items[index] != b) index++;
                U32_Array *list = &ir->block_instructions[target];
                for (u32 k = 0; k < list->count && ir->ops[list->items[k]] == IR_PHI; k++) {
                    u32 operand = ir->extra.items[ir->c[list->items[k]] + 1 + index];
                    if (has_location(ir, operand)) bit_set(out, operand);
                }
            }
            for (u32 w = 0; w < words; w++) live[w] = out[w];
            U32_Array *list = &ir->block_instructions[b];
            for (u32 k = list->count; k > 0; k--) {
                u32 v = list->items[k - 1];
                live[v >> 6] &= ~((u64)1 << (v & 63));
                if (ir->ops[v] != IR_PHI) FOR_EACH_OPERAND(ir, v, operand, { bit_set(live, operand); });
            }
            u64 *in = live_in + (u64)words * b;
            for (u32 w = 0; w < words; w++) {
                if (in[w] != live[w]) {
                    in[w] = live[w];
                    changed = true;
                }
            }
        }
    }

    // One interval for each value: from its definition to its last use, and
    // over each block where it is live in or live out.
    for (u32 v = 0; v < n; v++) {
        g->interval_starts[v] = 0xFFFFFFFFu;
        g->interval_ends[v] = 0;
    }
    for (u32 i = 0; i < g->order_count; i++) {
        u32 b = g->order[i];
        U32_Array *list = &ir->block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            if (has_location(ir, v)) {
                if (g->positions[v] < g->interval_starts[v]) g->interval_starts[v] = g->positions[v];
                if (g->positions[v] + 1 > g->interval_ends[v]) g->interval_ends[v] = g->positions[v] + 1;
            }
            if (ir->ops[v] != IR_PHI) {
                u32 at = g->positions[v];
                FOR_EACH_OPERAND(ir, v, operand, {
                    if (at > g->interval_ends[operand]) g->interval_ends[operand] = at;
                });
            }
        }
        u64 *in = live_in + (u64)words * b;
        u64 *out = live_out + (u64)words * b;
        for (u32 v = 0; v < n; v++) {
            if (bit_get(in, v) && g->block_starts[b] < g->interval_starts[v]) g->interval_starts[v] = g->block_starts[b];
            if (bit_get(out, v) && g->block_ends[b] > g->interval_ends[v]) g->interval_ends[v] = g->block_ends[b];
        }
    }

    // The prologue moves each parameter from its register at once, before
    // the first instruction: each interval starts there, so no instruction
    // before a parameter (a copy of a parameter in memory) frees a register
    // that a later parameter still arrives in.
    U32_Array *entry_list = &ir->block_instructions[g->order[0]];
    for (u32 k = 0; k < entry_list->count; k++) {
        u32 v = entry_list->items[k];
        if (ir->ops[v] == IR_PARAMETER && g->interval_starts[v] != 0xFFFFFFFFu) g->interval_starts[v] = g->block_starts[g->order[0]];
    }

    // The calls: a value whose interval holds one lives in a callee-saved
    // register or in the frame. A system call is one too: its arguments go
    // into rdi, rsi, r8 and r9, which hold values between calls.
    u32 call_count = 0;
    u32 *calls = ARENA_PUSH_ARRAY(scratch.arena, u32, n + 1);
    for (u32 i = 0; i < g->order_count; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k < list->count; k++) {
            u32 op = ir->ops[list->items[k]];
            if (op == IR_CALL || op == IR_CALL_INDIRECT || op == IR_SYSCALL) calls[call_count++] = g->positions[list->items[k]];
        }
    }
    // The release mode keeps a value in r10 when no instruction of its
    // interval writes r10: a call (its fourth result, and the address of an
    // indirect call), the result of a call that reads it, a system call (its
    // fourth argument), an atomic (its address) and cpuid (its edx).
    u32 r10_write_count = 0;
    u32 *r10_writes = ARENA_PUSH_ARRAY(scratch.arena, u32, n + 1);
    for (u32 i = 0; i < g->order_count && g->release; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k < list->count; k++) {
            u32 op = ir->ops[list->items[k]];
            if (is_call((Ir_Op)op) || op == IR_RESULT || op == IR_ATOMIC || op == IR_CPUID) r10_writes[r10_write_count++] = g->positions[list->items[k]];
        }
    }
    // The same for rdx, which the selection writes as a scratch register or
    // by the instruction itself: each instruction that is not among those
    // that never write it, whatever the places of their operands.
    u32 rdx_write_count = 0;
    u32 *rdx_writes = ARENA_PUSH_ARRAY(scratch.arena, u32, n + 1);
    for (u32 i = 0; i < g->order_count && g->release; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k < list->count; k++) {
            u32 w = list->items[k];
            u32 next = k + 1 < list->count ? list->items[k + 1] : IR_NO_VALUE;
            if (rdx_writes_at(ir, w, next)) rdx_writes[rdx_write_count++] = g->positions[w];
        }
    }

    // The release mode knows the values that live across each call, and
    // weighs each value by its uses, each one by the depth of the loops
    // around it, then gives a register to the heavier value.
    u64 *weights = NULL;
    u64 *call_costs = NULL;
    u32 *phi_users = NULL;
    u32 *depth = NULL;
    Loops loops = {0};
    if (g->release) {
        depth = loop_depths(g, scratch.arena);
        call_costs = ARENA_PUSH_ARRAY(scratch.arena, u64, n + 1);
        calls_crossed(g, live_out, words, depth, call_costs, scratch.arena);
        weights = spill_weights(g, depth, scratch.arena);
        // A copy of a constant that constants_hoist moved to the entry weighs
        // the least: in the frame each use is one load, as the constant in the
        // instruction (movabs) was; any other value there costs a store and
        // its loads. So under pressure the copies go first.
        for (u32 v = 0; v < n; v++) {
            u32 a = ir->a[v];
            if (ir->ops[v] == IR_CONVERT && a < n && ir->ops[a] == IR_CONSTANT && ir->types[a] == ir->types[v]) weights[v] = 1;
        }
        phi_users = phi_users_find(g, scratch.arena);
        loops_find(g, words, scratch.arena, &loops);
        g->hole_firsts = ARENA_PUSH_ARRAY(g->arena, u32, n + 1);
        g->lenders = ARENA_PUSH_ARRAY(g->arena, u8, n + 1);
        for (u32 v = 0; v < n; v++) g->hole_firsts[v] = IR_NO_VALUE;
        g->holes = (U32_Array){0};
    }

    // The linear scan: the values in the order of their starts. The release
    // mode gives no place to a value that nothing reads (a call whose result
    // is not used): its instruction writes a scratch register.
    u8 *used = ARENA_PUSH_ARRAY(scratch.arena, u8, n + 1);
    for (u32 i = 0; i < g->order_count && g->release; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            if (ir->ops[v] == IR_PHI) {
                for (u32 o = 0; o < ir->extra.items[ir->c[v]]; o++) {
                    u32 operand = ir->extra.items[ir->c[v] + 1 + o];
                    if (operand < n) used[operand] = 1;
                }
            } else {
                FOR_EACH_OPERAND(ir, v, operand, { used[operand] = 1; });
            }
        }
    }
    // Nor to a comparison whose flags the next instruction takes, a branch or
    // (for integers) a select, as the selection does: it writes no register.
    for (u32 i = 0; i < g->order_count && g->release; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k + 1 < list->count; k++) {
            u32 v = list->items[k];
            u32 next = list->items[k + 1];
            Ir_Op op = (Ir_Op)ir->ops[v];
            bool comparison = op == IR_EQUAL || op == IR_NOT_EQUAL || op == IR_LESS || op == IR_LESS_EQUAL || op == IR_GREATER || op == IR_GREATER_EQUAL;
            if (!comparison || ir->types[ir->a[v]] == IR_V128) continue;
            bool is_float_cmp = ir_type_is_float((Ir_Type)ir->types[ir->a[v]]);
            bool ordered = op != IR_EQUAL && op != IR_NOT_EQUAL;
            bool takes = is_float_cmp ? (ordered && ir->ops[next] == IR_BRANCH && ir->a[next] == v) :
                         ((ir->ops[next] == IR_BRANCH || (ir->ops[next] == IR_SELECT && !ir_type_is_float((Ir_Type)ir->types[next]))) && ir->a[next] == v);
            if (takes && g->interval_ends[v] <= g->positions[next]) used[v] = 0;
        }
    }
    // Nor to a load that only the comparison after it reads: the cmp reads
    // the memory. A narrow load needs the signedness of its type in the
    // comparison, since cmp of 8, 16 or 32 bits sees no extension.
    if (g->release) g->folded_loads = ARENA_PUSH_ARRAY(g->arena, u8, n + 1);
    for (u32 i = 0; i < g->order_count && g->release; i++) {
        U32_Array *list = &ir->block_instructions[g->order[i]];
        for (u32 k = 0; k + 1 < list->count; k++) {
            u32 v = list->items[k];
            u32 next = list->items[k + 1];
            if (ir->ops[v] != IR_LOAD || (ir->b2[v] & LOAD_VOLATILE)) continue;
            Ir_Type type = (Ir_Type)ir->types[v];
            if (ir_type_is_float(type) || type == IR_V128) continue;
            Ir_Op op = (Ir_Op)ir->ops[next];
            bool comparison = op == IR_EQUAL || op == IR_NOT_EQUAL || op == IR_LESS || op == IR_LESS_EQUAL || op == IR_GREATER || op == IR_GREATER_EQUAL;
            if (!comparison || (ir->a[next] == v) == (ir->b[next] == v)) continue;
            bool is_signed = ir->b2[next] != 0;
            bool signed_type = type == IR_S8 || type == IR_S16 || type == IR_S32;
            bool agrees = type == IR_64 || op == IR_EQUAL || op == IR_NOT_EQUAL || signed_type == is_signed;
            if (agrees && g->interval_ends[v] <= g->positions[next]) {
                g->folded_loads[v] = 1;
                used[v] = 0;
            }
        }
    }
    u32 *sorted = ARENA_PUSH_ARRAY(scratch.arena, u32, n + 1);
    u32 sorted_count = 0;
    for (u32 v = 0; v < n; v++) {
        bool unused = g->release && !used[v];
        if (has_location(ir, v) && g->interval_starts[v] != 0xFFFFFFFFu && !unused) sorted[sorted_count++] = v;
    }
    // Insertion sort by start, then by index: the same order at each build.
    for (u32 i = 1; i < sorted_count; i++) {
        u32 key = sorted[i];
        u32 j = i;
        while (j > 0 && (g->interval_starts[sorted[j - 1]] > g->interval_starts[key] ||
                         (g->interval_starts[sorted[j - 1]] == g->interval_starts[key] && sorted[j - 1] > key))) {
            sorted[j] = sorted[j - 1];
            j--;
        }
        sorted[j] = key;
    }
    u32 holder[32];
    for (u32 r = 0; r < 32; r++) holder[r] = IR_NO_VALUE;
    // The release mode: the end of a value that shares the register of its
    // holder, inside a hole of the holder (register_shared). No other value
    // takes the register before it.
    u32 shared_end[32];
    for (u32 r = 0; r < 32; r++) shared_end[r] = 0;
    // The values that share each register with its holder (registers_coalesce,
    // register_shared): a new value fits each one that still lives.
    u32 sharers[32][SHARERS_MOST];
    u32 sharer_counts[32];
    for (u32 r = 0; r < 32; r++) sharer_counts[r] = 0;
    bool used_callee[5] = {false, false, false, false, false};
    // A procedure that keeps the context keeps r15, the last callee-saved register.
    u32 callee_limit = g->keeps_context ? 4 : 5;
    u32 spill_offset = 0;
    // The slots of the address-taken variables first.
    for (u32 v = 0; v < n; v++) {
        if (ir->ops[v] == IR_SLOT) {
            u32 size = ir->a[v] < 8 ? 8 : ir->a[v];
            spill_offset = (spill_offset + size + 7) & ~(u32)7;
            g->locations[v].offset = -(i32)spill_offset;
        }
    }
    for (u32 i = 0; i < sorted_count; i++) {
        u32 v = sorted[i];
        u32 start = g->interval_starts[v];
        u32 end = g->interval_ends[v];
        // Free the registers whose values ended, and drop expired sharers.
        for (u32 r = 0; r < 32; r++) {
            if (holder[r] != IR_NO_VALUE && g->interval_ends[holder[r]] <= start) holder[r] = IR_NO_VALUE;
            u32 kept = 0;
            for (u32 s = 0; s < sharer_counts[r]; s++) {
                if (g->interval_ends[sharers[r][s]] > start) sharers[r][kept++] = sharers[r][s];
            }
            sharer_counts[r] = kept;
        }
        bool crosses = false;
        for (u32 k = 0; k < call_count && !crosses && !g->release; k++) {
            if (calls[k] > start && calls[k] < end) crosses = true;
        }
        // The release mode: a value that a call crosses may keep a
        // caller-saved register, saved around each call, when the saves
        // weigh less than its uses.
        bool saved_across = false;
        if (g->release) {
            crosses = call_costs[v] > 0;
            saved_across = crosses && call_costs[v] < weights[v] && ir->types[v] != IR_V128;
        }
        // The registers that the value may take, in the order of preference.
        u8 allowed[32];
        u32 allowed_count = 0;
        // A float that no call crosses takes xmm8 to xmm15: no argument goes
        // there, so the moves of a call never write over a source. Each xmm
        // register is caller-saved, so a float that a call crosses lives in the frame.
        // A vector of 16 bytes goes where a float goes, or to 16 bytes of the frame.
        bool is_vector = ir->types[v] == IR_V128;
        bool is_float = ir_type_is_float((Ir_Type)ir->types[v]) || is_vector;
        if (is_float && (!crosses || saved_across)) {
            for (u8 k = 8; k < 16; k++) allowed[allowed_count++] = (u8)(XMM0 + k);
        }
        // xmm2 to xmm7 too, for a float that no call touches at all, not even
        // as an argument, and that is no parameter (they arrive in xmm0 to
        // xmm7). The code of a float operation uses only xmm0 and xmm1.
        bool touched = false;
        for (u32 k = 0; k < call_count && !touched; k++) {
            if (calls[k] >= start && calls[k] <= end) touched = true;
        }
        if (is_float && !touched && ir->ops[v] != IR_PARAMETER) {
            for (u8 k = 2; k < 8; k++) allowed[allowed_count++] = (u8)(XMM0 + k);
        }
        if (is_float) crosses = true;
        if (!crosses) {
            for (u32 k = 0; k < 4; k++) allowed[allowed_count++] = caller_saved[k];
        }
        // The writes of r10 come in the order of the positions: the first
        // one at the start or after it, by halves, must come after the end.
        bool r10_free = g->release && !crosses;
        if (r10_free) {
            u32 low = 0;
            u32 high = r10_write_count;
            while (low < high) {
                u32 middle = low + (high - low) / 2;
                if (r10_writes[middle] < start) low = middle + 1;
                else high = middle;
            }
            r10_free = low == r10_write_count || r10_writes[low] > end;
        }
        if (r10_free) allowed[allowed_count++] = R10;
        bool rdx_free = g->release && !crosses && !is_float && !writes_between(rdx_writes, rdx_write_count, start, end);
        if (rdx_free) allowed[allowed_count++] = RDX;
        for (u32 k = 0; k < callee_limit && !is_float; k++) allowed[allowed_count++] = callee_saved[k];
        if (crosses && saved_across && !is_float) {
            for (u32 k = 0; k < 4; k++) allowed[allowed_count++] = caller_saved[k];
        }
        u8 chosen = NO_REGISTER;
        bool shares = false;
        if (g->release) {
            u8 hint = register_hint(g, v, phi_users);
            for (u32 k = 0; k < allowed_count && chosen == NO_REGISTER; k++) {
                if (allowed[k] != hint) continue;
                // The sharers of the register that still live: v must fit each one.
                bool fits = true;
                for (u32 s = 0; s < sharer_counts[hint] && fits; s++) {
                    u32 sharer = sharers[hint][s];
                    if (g->interval_ends[sharer] > start) fits = registers_coalesce(g, v, sharer, hint, live_in, live_out, words, call_costs);
                }
                if (!fits) continue;
                if (holder[hint] == IR_NO_VALUE) {
                    chosen = hint;
                } else if (sharer_counts[hint] < SHARERS_MOST && (register_shared(g, v, holder[hint], hint, live_out, words, call_costs) ||
                           registers_coalesce(g, v, holder[hint], hint, live_in, live_out, words, call_costs))) {
                    chosen = hint;
                    shares = true;
                    g->lenders[holder[hint]] = 1;
                    g->lenders[v] = 1;
                }
                if (chosen != NO_REGISTER && sharer_counts[hint] > 0) {
                    for (u32 s = 0; s < sharer_counts[hint]; s++) g->lenders[sharers[hint][s]] = 1;
                    g->lenders[v] = 1;
                }
            }
        }
        // d = a, then d op= b: a subtraction or a division whose result takes
        // the register of b must copy through a scratch register. Another
        // free register comes first.
        u8 avoided = NO_REGISTER;
        if (g->release && (ir->ops[v] == IR_SUBTRACT || ir->ops[v] == IR_DIVIDE) && ir->b[v] != IR_NO_VALUE && has_location(ir, ir->b[v]) &&
            ir->a[v] != ir->b[v]) {
            avoided = g->locations[ir->b[v]].reg;
        }
        for (u32 k = 0; k < allowed_count && chosen == NO_REGISTER; k++) {
            if (holder[allowed[k]] == IR_NO_VALUE && shared_end[allowed[k]] <= start && allowed[k] != avoided) chosen = allowed[k];
        }
        for (u32 k = 0; k < allowed_count && chosen == NO_REGISTER; k++) {
            if (holder[allowed[k]] == IR_NO_VALUE && shared_end[allowed[k]] <= start) chosen = allowed[k];
        }
        if (chosen == NO_REGISTER && g->release) {
            // Each register is taken: the lightest value that holds one the
            // value may take goes to the frame for its whole interval, when
            // it weighs less than the value. Ties: the one that ends later,
            // then the higher index, so the choice is the same at each build.
            u32 victim = IR_NO_VALUE;
            u8 victim_register = NO_REGISTER;
            for (u32 k = 0; k < allowed_count; k++) {
                u32 h = holder[allowed[k]];
                if (h == IR_NO_VALUE || shared_end[allowed[k]] > start) continue;
                bool lighter = victim == IR_NO_VALUE || weights[h] < weights[victim] ||
                               (weights[h] == weights[victim] && (g->interval_ends[h] > g->interval_ends[victim] ||
                                                                 (g->interval_ends[h] == g->interval_ends[victim] && h > victim)));
                if (lighter) {
                    victim = h;
                    victim_register = allowed[k];
                }
            }
            // A hole: a holder that the loop around the value does not read
            // leaves its register for the loop, and keeps it outside, when
            // its store and its loads weigh less than the value and the victim.
            u32 hole_holder = IR_NO_VALUE;
            u32 hole_loop = IR_NO_VALUE;
            u8 hole_register = NO_REGISTER;
            u64 hole_best = 0;
            for (u32 k = 0; k < allowed_count && loops.count > 0; k++) {
                u32 h = holder[allowed[k]];
                if (h == IR_NO_VALUE || shared_end[allowed[k]] > start || ir->types[h] == IR_V128) continue;
                u32 loop = hole_loop_find(g, &loops, words, h, start, end);
                if (loop == IR_NO_VALUE) continue;
                u64 cost = hole_cost(g, &loops, loop, h, live_in, words, depth);
                if (hole_holder == IR_NO_VALUE || cost < hole_best) {
                    hole_holder = h;
                    hole_loop = loop;
                    hole_register = allowed[k];
                    hole_best = cost;
                }
            }
            bool evicts = victim != IR_NO_VALUE && weights[victim] < weights[v];
            if (hole_holder != IR_NO_VALUE && hole_best < weights[v] && (!evicts || hole_best <= weights[victim])) {
                if (hole_of(g, hole_holder, hole_loop) == IR_NO_VALUE) {
                    u32 hole = g->holes.count;
                    u32_array_push(g->arena, &g->holes, loops.starts[hole_loop]);
                    u32_array_push(g->arena, &g->holes, loops.ends[hole_loop]);
                    u32_array_push(g->arena, &g->holes, g->hole_firsts[hole_holder]);
                    u32_array_push(g->arena, &g->holes, hole_loop);
                    g->hole_firsts[hole_holder] = hole;
                }
                chosen = hole_register;
                shares = true;
            } else if (evicts) {
                bool victim_vector = ir->types[victim] == IR_V128;
                g->locations[victim].reg = NO_REGISTER;
                spill_offset += victim_vector ? 16 : 8;
                g->locations[victim].offset = -(i32)spill_offset;
                holder[victim_register] = IR_NO_VALUE;
                chosen = victim_register;
            }
        }
        if (chosen != NO_REGISTER) {
            if (shares) {
                if (end > shared_end[chosen]) shared_end[chosen] = end;
                // The sharers that ended leave the list; v joins it.
                u32 kept = 0;
                for (u32 s = 0; s < sharer_counts[chosen]; s++) {
                    if (g->interval_ends[sharers[chosen][s]] > start) sharers[chosen][kept++] = sharers[chosen][s];
                }
                sharer_counts[chosen] = kept;
                if (kept < SHARERS_MOST) sharers[chosen][sharer_counts[chosen]++] = v;
            }
            else holder[chosen] = v;
            g->locations[v].reg = chosen;
            for (u32 k = 0; k < 5; k++) {
                if (callee_saved[k] == chosen) used_callee[k] = true;
            }
        } else {
            // No register: the value lives in the frame.
            spill_offset += is_vector ? 16 : 8;
            g->locations[v].offset = -(i32)spill_offset;
        }
    }
    g->saved_count = 0;
    for (u32 k = 0; k < 5; k++) {
        if (used_callee[k]) g->saved[g->saved_count++] = callee_saved[k];
    }
    // The call form "win64": rsi and rdi are callee-saved there and hold
    // values here; r15 is callee-saved there too, and a push_context writes it.
    if (g->win64) {
        g->saved[g->saved_count++] = RSI;
        g->saved[g->saved_count++] = RDI;
        if (g->keeps_context) g->saved[g->saved_count++] = R15;
    }
    // The slot where a value in a caller-saved register waits across a call.
    // A value with holes waits there in its slot too.
    for (u32 v = 0; v < n && g->release; v++) {
        u8 reg = g->locations[v].reg;
        bool caller_saved_register = reg == RSI || reg == RDI || reg == R8 || reg == R9 || is_xmm(reg);
        bool split = reg != NO_REGISTER && g->hole_firsts[v] != IR_NO_VALUE;
        if ((caller_saved_register && call_costs[v] > 0) || split) {
            spill_offset += 8;
            g->locations[v].offset = -(i32)spill_offset;
        }
    }
    // The slots sit below the saved registers.
    for (u32 v = 0; v < n; v++) {
        if (g->locations[v].offset != 0) g->locations[v].offset -= (i32)(8 * g->saved_count);
    }
    // The scratch of the lanes of the vectors.
    g->vector_scratch = 0;
    for (u32 v = 0; v < n && g->vector_scratch == 0; v++) {
        if (ir->types[v] == IR_V128) {
            spill_offset += 16;
            g->vector_scratch = -(i32)(spill_offset + 8 * g->saved_count);
        }
    }
    // The 160 bytes where a procedure of "win64" keeps xmm6 to xmm15.
    if (g->win64) {
        spill_offset += 160;
        g->xmm_save = -(i32)(spill_offset + 8 * g->saved_count);
    }
    // The loads of the values with holes: at the start of each exit of a hole
    // where the value is live, unless the exit is in another hole of it.
    // A value that a later value sent to the frame has no register to load.
    if (g->release) {
        u32 blocks = ir->block_count;
        g->hole_load_firsts = ARENA_PUSH_ARRAY(g->arena, u32, blocks + 1);
        g->hole_load_counts = ARENA_PUSH_ARRAY(g->arena, u32, blocks + 1);
        U32_Array pairs = {0};
        for (u32 v = 0; v < n; v++) {
            if (g->locations[v].reg == NO_REGISTER) continue;
            for (u32 h = g->hole_firsts[v]; h != IR_NO_VALUE; h = g->holes.items[h + HOLE_NEXT]) {
                u32 loop = g->holes.items[h + HOLE_LOOP];
                for (u32 e = 0; e < loops.exit_counts[loop]; e++) {
                    u32 exit = loops.exits.items[loops.exit_firsts[loop] + e];
                    if (!bit_get(live_in + (u64)words * exit, v) || in_hole(g, v, g->block_starts[exit])) continue;
                    u32_array_push(scratch.arena, &pairs, exit);
                    u32_array_push(scratch.arena, &pairs, v);
                    g->hole_load_counts[exit]++;
                }
            }
        }
        u32 at = 0;
        for (u32 b = 0; b < blocks; b++) {
            g->hole_load_firsts[b] = at;
            at += g->hole_load_counts[b];
        }
        g->hole_loads = (U32_Array){0};
        for (u32 i = 0; i < at; i++) u32_array_push(g->arena, &g->hole_loads, 0);
        u32 *fill = ARENA_PUSH_ARRAY(scratch.arena, u32, blocks + 1);
        for (u32 i = 0; i + 1 < pairs.count; i += 2) {
            u32 exit = pairs.items[i];
            g->hole_loads.items[g->hole_load_firsts[exit] + fill[exit]++] = pairs.items[i + 1];
        }
    }
    // The frame keeps rsp on 16 bytes at each call.
    u32 frame = spill_offset;
    if ((frame + 8 * g->saved_count) % 16 != 0) frame += 8;
    g->frame_size = frame;
    scratch_end(scratch);
}

// The IR of a procedure, lowered and optimised, with its data in its piece.
static void procedure_lower(Arena *arena, Program *program, u32 procedure, Ir *ir, Data_Piece *piece) {
    lower(arena, program, procedure, ir, piece);
    const Compile_Options *options = program->source.options;
    if (piece->error_count == 0 && options != NULL && options->release) {
        optimize_release(ir, program, procedure, arena, piece);
    }
}

// The code of a procedure from its IR: it reads the program and writes
// only the IR, the arena of the generator and its emitter, so procedures
// run on many threads at once.
// The release mode starts each loop on LOOP_ALIGN bytes from the start of
// its procedure, which itself starts on PROCEDURE_ALIGN bytes. A loop head
// is a block that a jump from itself or from a later block reaches, or a
// target of the test that such a jump runs in its place.
#define LOOP_ALIGN 16
#define PROCEDURE_ALIGN 32

static u8 *loop_heads_find(Generator *g, Arena *arena) {
    Ir *ir = g->ir;
    u8 *result = ARENA_PUSH_ARRAY(arena, u8, ir->block_count + 1);
    u32 *index = ARENA_PUSH_ARRAY(arena, u32, ir->block_count + 1);
    for (u32 b = 0; b < ir->block_count; b++) index[b] = NO_BLOCK;
    for (u32 i = 0; i < g->order_count; i++) index[g->order[i]] = i;
    for (u32 i = 0; i < g->order_count; i++) {
        u32 targets[2];
        u32 count;
        successors(ir, g->order[i], targets, &count);
        u32 last = terminator_of(ir, g->order[i]);
        for (u32 t = 0; t < count; t++) {
            if (index[targets[t]] == NO_BLOCK || index[targets[t]] > i) continue;
            // A jump to a test runs the test in its place (emit_instruction):
            // the loop then turns at the targets of the test, not at the test.
            u32 compare;
            u32 tested_load;
            bool runs_test = ir->ops[last] == IR_JUMP && test_block(g, targets[t], &compare, &tested_load, last);
            if (!runs_test) result[targets[t]] = 1;
            if (runs_test) {
                u32 tested[2];
                u32 tested_count;
                successors(ir, targets[t], tested, &tested_count);
                for (u32 u = 0; u < tested_count; u++) {
                    if (index[tested[u]] != NO_BLOCK && index[tested[u]] <= i) result[tested[u]] = 1;
                }
            }
        }
    }
    return result;
}

// One multi-byte NOP up to the next LOOP_ALIGN bytes from the start of the
// procedure: the forms that Intel and AMD give up to 9 bytes.
static void nops_align(Emitter *e, u32 procedure_start) {
    static const u8 forms[9][9] = {
        {0x90},
        {0x66, 0x90},
        {0x0F, 0x1F, 0x00},
        {0x0F, 0x1F, 0x40, 0x00},
        {0x0F, 0x1F, 0x44, 0x00, 0x00},
        {0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00},
        {0x0F, 0x1F, 0x80, 0x00, 0x00, 0x00, 0x00},
        {0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
        {0x66, 0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00},
    };
    // Past 9 bytes one NOP still: operand-size prefixes before cs and the
    // 8-byte form (66 ... 66 2e 0f 1f 84 00 00 00 00 00), as LLVM writes it.
    u32 pad = (LOOP_ALIGN - (code_offset(e) - procedure_start) % LOOP_ALIGN) % LOOP_ALIGN;
    if (pad > 9) {
        for (u32 k = 0; k < pad - 9; k++) x64_emit(e, 0x66);
        x64_emit(e, 0x2E);
        for (u32 k = 0; k < 8; k++) x64_emit(e, forms[7][k]);
    } else if (pad > 0) {
        for (u32 k = 0; k < pad; k++) x64_emit(e, forms[pad - 1][k]);
    }
}

static void generate_procedure(Generator *g, u32 procedure) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    g->fused = IR_NO_VALUE;
    g->fused_select = IR_NO_VALUE;
    g->folded_loads = NULL;
    g->lenders = NULL;
    (void)procedure;
    {
        u32 procedure_start = code_offset(e);
        g->procedure_start = procedure_start;
        split_critical_edges(g);
        order_blocks(g);
        allocate(g);
        g->block_offsets = ARENA_PUSH_ARRAY(g->arena, u32, ir->block_count);
        g->order_index = ARENA_PUSH_ARRAY(g->arena, u32, ir->block_count + 1);
        for (u32 b = 0; b < ir->block_count; b++) g->order_index[b] = NO_BLOCK;
        for (u32 i = 0; i < g->order_count; i++) g->order_index[g->order[i]] = i;
        g->forward = NULL;
        g->switch_places = NULL;
        g->switch_links = NULL;
        if (g->release) {
            Temp scratch = scratch_begin(&g->arena, 1);
            u32 *use_counts = ARENA_PUSH_ARRAY(scratch.arena, u32, ir->count + 1);
            for (u32 b = 0; b < ir->block_count; b++) {
                U32_Array *list = &ir->block_instructions[b];
                for (u32 k = 0; k < list->count; k++) {
                    u32 v = list->items[k];
                    FOR_EACH_OPERAND(ir, v, operand, { use_counts[operand]++; });
                }
            }
            switches_find(g, use_counts, g->arena);
            scratch_end(scratch);
        }
        u8 *loop_heads = g->release ? loop_heads_find(g, g->arena) : NULL;
        // The silent blocks of the release mode emit no byte and take no
        // alignment: an empty edge block (only a jump, nothing to move to the
        // phis of its target), whose jumps go to its target (forward), and a
        // link of a switch after its head, which nothing reaches. A chain of
        // empty blocks forwards to its end; past 16 blocks (a loop of empty
        // blocks has a head, so it never forwards) the block keeps its jump.
        // reach[i] is the last position that the code at position i falls
        // into: i, or the reach of the next position when the block at i is
        // silent.
        u32 *reach = NULL;
        if (g->release && g->order_count > 0) {
            g->forward = ARENA_PUSH_ARRAY(g->arena, u32, ir->block_count + 1);
            for (u32 b = 0; b < ir->block_count; b++) {
                U32_Array *list = &ir->block_instructions[b];
                u32 target = list->count == 1 && ir->ops[list->items[0]] == IR_JUMP ? ir->a[list->items[0]] : NO_BLOCK;
                bool empty = b != g->order[0] && target != NO_BLOCK && target != b && g->order_index[b] != NO_BLOCK && !loop_heads[b] && edge_block_empty(g, b, target);
                g->forward[b] = empty ? target : b;
            }
            for (u32 b = 0; b < ir->block_count; b++) {
                u32 end = b;
                u32 steps = 0;
                while (g->forward[end] != end && steps < 16) {
                    end = g->forward[end];
                    steps++;
                }
                if (g->forward[end] != end) end = b;
                g->forward[b] = end;
            }
            reach = ARENA_PUSH_ARRAY(g->arena, u32, g->order_count);
            reach[g->order_count - 1] = g->order_count - 1;
            for (u32 i = g->order_count - 1; i-- > 0;) {
                u32 b = g->order[i];
                bool silent = g->forward[b] != b || g->switch_links[b];
                reach[i] = silent ? reach[i + 1] : i;
            }
        }
        g->patch_capacity = ir->count * 2 + 16 + (g->release ? g->switches.count : 0);
        g->patches = ARENA_PUSH_ARRAY(g->arena, Patch, g->patch_capacity);
        g->patch_count = 0;

        // The prologue: the frame pointer, the callee-saved registers, the frame.
        push(e, RBP);
        move(e, RBP, RSP);
        for (u32 i = 0; i < g->saved_count; i++) push(e, g->saved[i]);
        if (g->frame_size > 0) {
            rex(e, true, 0, 0, RSP, false);
            x64_emit(e, 0x81);
            x64_emit(e, (u8)(0xE8 | (RSP & 7)));
            emit_u32(e, g->frame_size);
        }
        // movdqu xmm6 to xmm15 to the frame.
        for (u32 k = 0; k < 10 && g->win64; k++) sse_memory_at(e, 0xF3, 0x7F, (u8)(6 + k), RBP, g->xmm_save + (i32)(16 * k));
        // The parameters from their registers to their places, extended by
        // their types. Each class counts its registers: integers in rdi to
        // r9 then the stack, floats in xmm0 to xmm7. The call form "win64"
        // counts the places: rcx, rdx, r8 and r9 or xmm0 to xmm3, then the
        // stack above the 32 bytes of shadow space.
        static const u8 win64_registers[4] = {RCX, RDX, R8, R9};
        u32 entry = g->order[0];
        U32_Array *entry_list = &ir->block_instructions[entry];
        Program *program = g->program;
        Types *types = &program->types;
        u32 procedure_type = program->procedure_types[procedure];
        u32 shift = results_in_memory(types, procedure_type) ? 1 : 0;
        u32 total = types->field_counts[procedure_type] + shift;
        Temp param_scratch = scratch_begin(&g->arena, 1);
        u8 *arrivals = ARENA_PUSH_ARRAY(param_scratch.arena, u8, total + 1);   // the register where each parameter arrives, or NO_REGISTER: the stack
        i32 *stack_places = ARENA_PUSH_ARRAY(param_scratch.arena, i32, total + 1);
        u32 integer_next = 0;
        u32 float_next = 0;
        for (u32 i = 0; i < total; i++) {
            bool is_float = i >= shift && types->kinds[types->field_types[types->field_firsts[procedure_type] + i - shift]] == KIND_FLOAT;
            arrivals[i] = NO_REGISTER;
            stack_places[i] = 0;
            if (g->win64 && i < 4) arrivals[i] = is_float ? (u8)(XMM0 + i) : win64_registers[i];
            else if (g->win64) stack_places[i] = (i32)(16 + 32 + 8 * (i - 4));
            else if (is_float) {
                if (float_next >= 8) fault_stop(__FILE__, __LINE__, "more than 8 float parameters come with the stack floats");
                arrivals[i] = (u8)(XMM0 + float_next++);
            } else if (integer_next < 6) arrivals[i] = argument_registers[integer_next++];
            else stack_places[i] = (i32)(16 + 8 * (integer_next++ - 6));
        }
        Move moves[6];
        u32 count = 0;
        for (u32 k = 0; k < entry_list->count; k++) {
            u32 v = entry_list->items[k];
            if (ir->ops[v] != IR_PARAMETER || (g->locations[v].reg == NO_REGISTER && g->locations[v].offset == 0)) continue;
            u8 arrival = arrivals[ir->a[v]];
            if (is_xmm(arrival)) {
                // A float: from its xmm register to its place, before any code uses xmm.
                if (is_xmm(g->locations[v].reg)) move(e, g->locations[v].reg, arrival);
                else sse_frame(e, ir->types[v] == IR_F32 ? 0xF3 : 0xF2, 0x11, (u8)(arrival - XMM0), g->locations[v].offset);
            } else if (arrival != NO_REGISTER) {
                moves[count].destination = g->locations[v];
                moves[count].value = v;
                moves[count].from_reg = arrival;
                count++;
            }
        }
        for (u32 i = 0; i < count; i++) x64_canonical(e, moves[i].from_reg, (Ir_Type)ir->types[moves[i].value]);
        parallel_move(g, moves, count);
        // The parameters on the stack: above the return address and the saved
        // rbp. A float of "win64" goes through xmm0, which the floats above left.
        for (u32 k = 0; k < entry_list->count; k++) {
            u32 v = entry_list->items[k];
            if (ir->ops[v] != IR_PARAMETER || arrivals[ir->a[v]] != NO_REGISTER) continue;
            if (g->locations[v].reg == NO_REGISTER && g->locations[v].offset == 0) continue;
            if (ir_type_is_float((Ir_Type)ir->types[v])) {
                sse_frame(e, ir->types[v] == IR_F32 ? 0xF3 : 0xF2, 0x10, 0, stack_places[ir->a[v]]);
                store_float(g, v, 0);
            } else {
                load_frame(e, R11, stack_places[ir->a[v]]);
                x64_canonical(e, R11, (Ir_Type)ir->types[v]);
                store_value(g, v, R11);
            }
        }
        scratch_end(param_scratch);

        for (u32 i = 0; i < g->order_count; i++) {
            u32 b = g->order[i];
            u32 next = i + 1 < g->order_count ? g->order[i + 1] : NO_BLOCK;
            g->fall_first = i + 1;
            g->fall_last = reach != NULL && i + 1 < g->order_count ? reach[i + 1] : i + 1;
            if (g->release && (g->switch_links[b] || g->forward[b] != b)) {
                g->block_offsets[b] = code_offset(e);
                continue;
            }
            if (loop_heads != NULL && loop_heads[b]) nops_align(e, procedure_start);
            g->block_offsets[b] = code_offset(e);
            U32_Array *list = &ir->block_instructions[b];
            if (g->release) {
                // A phi with holes goes to its slot once the moves of the edges wrote
                // it; a value whose hole ends here comes back from its slot.
                for (u32 k = 0; k < list->count && ir->ops[list->items[k]] == IR_PHI; k++) {
                    u32 phi = list->items[k];
                    if (g->hole_firsts[phi] != IR_NO_VALUE && g->locations[phi].reg != NO_REGISTER) slot_move(g, phi, false);
                }
                for (u32 k = 0; k < g->hole_load_counts[b]; k++) slot_move(g, g->hole_loads.items[g->hole_load_firsts[b] + k], true);
            }
            u32 switch_place = g->release ? g->switch_places[b] : IR_NO_VALUE;
            for (u32 k = 0; k < list->count; k++) {
                u32 v = list->items[k];
                g->following = k + 1 < list->count ? list->items[k + 1] : IR_NO_VALUE;
                // A head of a switch: its test and its branch are the dispatch.
                if (switch_place != IR_NO_VALUE && k + 2 >= list->count) {
                    if (k + 1 == list->count) switch_emit(g, switch_place);
                    continue;
                }
                emit_instruction(g, v, next);
                // A value with holes goes to its slot at its definition.
                if (g->release && ir->ops[v] != IR_PHI && g->hole_firsts[v] != IR_NO_VALUE && g->locations[v].reg != NO_REGISTER) slot_move(g, v, false);
            }
        }
        // The failures of the bounds checks: the registers hold what they held at
        // the check, so the index and the limit load as there. bounds_failed
        // does not come back to the code; ud2 traps when it returns.
        for (u32 f = 0; f + 1 < g->failures.count; f += 2) {
            u32 at = g->failures.items[f];
            u32 check = g->failures.items[f + 1];
            i32 relative = (i32)(code_offset(e) - (at + 4));
            u8 *bytes = code_at(e, at);
            for (u32 b = 0; b < 4; b++) bytes[b] = (u8)((u32)relative >> (8 * b));
            load_value(g, RAX, ir->a[check]);
            load_value(g, RCX, ir->b[check]);
            move(e, RDI, RAX);
            move(e, RSI, RCX);
            move_constant(e, RDX, ir->b2[check] & 1);
            // lea rcx, [rip + place]
            rex(e, true, RCX, 0, 0, false);
            x64_emit(e, 0x8D);
            x64_emit(e, (u8)(0x05 | ((RCX & 7) << 3)));
            Program *program = g->program;
            u32_array_push(e->arena, &e->references, code_offset(e));
            u32_array_push(e->arena, &e->references, (ir->b2[check] & 2) ? SECTION_PIECE : SECTION_RODATA);
            u32_array_push(e->arena, &e->references, ir->c[check]);
            emit_u32(e, 0);
            x64_emit(e, 0xE8);
            u32_array_push(e->arena, &e->call_offsets, code_offset(e));
            u32_array_push(e->arena, &e->call_offsets, program->bounds_failed_procedure);
            emit_u32(e, 0);
            x64_emit(e, 0x0F);
            x64_emit(e, 0x0B);
        }
        for (u32 p = 0; p < g->patch_count; p++) {
            u32 at = g->patches[p].at;
            i32 relative = (i32)(g->block_offsets[g->patches[p].target] - g->patches[p].base);
            u8 *bytes = code_at(e, at);
            for (u32 b = 0; b < 4; b++) bytes[b] = (u8)((u32)relative >> (8 * b));
        }
    }
}

// The procedures go in batches. Each job lowers its procedure, with its data
// in a piece of its worker, then encodes it into the emitter of its worker.
// Then the pieces go to rodata and the code is joined, both in the order of
// the procedures, so the bytes do not depend on the threads or the schedule.
// An instance of a polymorphic procedure lowers before the jobs, on this
// thread: its lowering writes its snapshot into the facts of the nodes that
// all of its instances share.
#define GENERATE_BATCH 4096

typedef struct Generation {
    Program *program;
    u32 first;                       // the first procedure of the batch
    Ir *irs;                         // the IR of each instance of the batch, lowered before the jobs
    bool *lowered;
    Emitter emitters[JOB_THREADS_MOST];
    Arena codes[JOB_THREADS_MOST];
    Arena lists[JOB_THREADS_MOST];
    Arena piece_bytes[JOB_THREADS_MOST];
    Data_Piece pieces[GENERATE_BATCH];
    u64 piece_ends[GENERATE_BATCH];
    // For each procedure of the batch: its worker and its ranges in the
    // code, the calls and the references of that worker.
    u32 workers[GENERATE_BATCH];
    u32 code_starts[GENERATE_BATCH];
    u32 code_ends[GENERATE_BATCH];
    u32 call_firsts[GENERATE_BATCH];
    u32 call_ends[GENERATE_BATCH];
    u32 reference_firsts[GENERATE_BATCH];
    u32 reference_ends[GENERATE_BATCH];
} Generation;

static void piece_begin(Generation *generation, u32 worker, u32 index) {
    Data_Piece *piece = &generation->pieces[index];
    Arena *bytes = &generation->piece_bytes[worker];
    // Each piece starts on 16 bytes, so its alignments hold in rodata.
    bytes->used = (bytes->used + 15) & ~(u64)15;
    piece->bytes = bytes;
    piece->start = bytes->used;
    piece->lists = &generation->lists[worker];
    piece->pointers = (U32_Array){0};
    piece->error_count = 0;
}

static void generate_job(void *argument, u32 worker, u32 index) {
    Generation *generation = (Generation *)argument;
    Program *program = generation->program;
    u32 procedure = generation->first + index;
    Emitter *e = &generation->emitters[worker];
    Temp scratch = scratch_begin(NULL, 0);
    Data_Piece *piece = &generation->pieces[index];
    Ir local;
    Ir *ir = &local;
    if (generation->lowered[index]) {
        ir = &generation->irs[index];
    } else {
        piece_begin(generation, worker, index);
        procedure_lower(scratch.arena, program, procedure, ir, piece);
        generation->piece_ends[index] = piece->bytes->used;
    }
    // The IR grows in the arena of this thread from here.
    ir->arena = scratch.arena;
    generation->workers[index] = worker;
    generation->code_starts[index] = code_offset(e);
    generation->call_firsts[index] = e->call_offsets.count;
    generation->reference_firsts[index] = e->references.count;
    if (piece->error_count == 0) {
        Generator generator = {0};
        generator.program = program;
        generator.ir = ir;
        generator.arena = scratch.arena;
        generator.e = e;
        generator.keeps_context = program->procedure_context_uses[procedure] != 0 || program->procedure_context_pushes[procedure] != 0;
        generator.win64 = program->types.call_forms[program->procedure_types[procedure]] == CALL_FORM_WIN64;
        generator.release = program->source.options != NULL && program->source.options->release;
        generate_procedure(&generator, procedure);
    }
    generation->code_ends[index] = code_offset(e);
    generation->call_ends[index] = e->call_offsets.count;
    generation->reference_ends[index] = e->references.count;
    scratch_end(scratch);
}

static void write_u32_at(u8 *bytes, u32 value) {
    for (u32 b = 0; b < 4; b++) bytes[b] = (u8)(value >> (8 * b));
}

// The places of the globals that the lowering may read, before the jobs: the
// variables of the files, and the constants in memory, in the order of the entities.
static void globals_place(Program *program) {
    Entities *e = &program->entities;
    Types *types = &program->types;
    Source *s = &program->source;
    for (u32 entity = 0; entity < e->count; entity++) {
        u32 type = e->types[entity];
        bool typed = type != TYPE_INVALID && e->nodes[entity] != 0 && s->node_kinds[e->nodes[entity]] == NODE_DECLARATION;
        bool variable = e->kinds[entity] == ENTITY_VARIABLE && (e->flags[entity] & ENTITY_GLOBAL) && !(e->flags[entity] & ENTITY_ALIAS);
        bool constant = e->kinds[entity] == ENTITY_CONSTANT && type_in_memory(types, type);
        if (typed && (variable || constant)) data_global(program, entity);
    }
    program->data_frozen = true;
}

bool generate(Arena *arena, Program *program) {
    Arena code;
    Arena irs;
    bool result = arena_create(&code, (u64)1 << 32) && arena_create(&irs, (u64)1 << 38);
    const Compile_Options *options = program->source.options;
    u32 threads = jobs_thread_count(options != NULL ? options->threads : 1);
    u64 seed = options != NULL ? options->schedule_seed : 0;
    bool release = options != NULL && options->release;
    Generation *generation = ARENA_PUSH_ARRAY(arena, Generation, 1);
    generation->program = program;
    for (u32 t = 0; t < threads && result; t++) {
        result = arena_create(&generation->codes[t], (u64)1 << 32) && arena_create(&generation->lists[t], (u64)1 << 32) &&
                 arena_create(&generation->piece_bytes[t], (u64)1 << 32);
        generation->emitters[t].code = &generation->codes[t];
        generation->emitters[t].arena = &generation->lists[t];
    }
    globals_place(program);
    if (release) call_counts_compute(program, arena);
    U32_Array calls = {0};
    u64 *piece_places = ARENA_PUSH_ARRAY(arena, u64, GENERATE_BATCH);
    program->code_starts = ARENA_PUSH_ARRAY(arena, u32, program->procedure_count + 1);
    program->code_ends = ARENA_PUSH_ARRAY(arena, u32, program->procedure_count + 1);
    for (u32 first = 0; first < program->procedure_count && result; first += GENERATE_BATCH) {
        u32 count = program->procedure_count - first < GENERATE_BATCH ? program->procedure_count - first : GENERATE_BATCH;
        arena_reset(&irs);
        for (u32 t = 0; t < threads; t++) {
            arena_reset(&generation->codes[t]);
            arena_reset(&generation->lists[t]);
            arena_reset(&generation->piece_bytes[t]);
            generation->emitters[t].call_offsets = (U32_Array){0};
            generation->emitters[t].references = (U32_Array){0};
        }
        generation->first = first;
        generation->irs = ARENA_PUSH_ARRAY(&irs, Ir, count);
        generation->lowered = ARENA_PUSH_ARRAY(&irs, bool, count);
        // The instances, on this thread, with their pieces in the arena of worker 0.
        for (u32 i = 0; i < count; i++) {
            if (program->procedure_snapshots[first + i] == NULL) continue;
            piece_begin(generation, 0, i);
            procedure_lower(&irs, program, first + i, &generation->irs[i], &generation->pieces[i]);
            generation->piece_ends[i] = generation->piece_bytes[0].used;
            generation->lowered[i] = true;
        }
        jobs_run(arena, threads, seed, count, generate_job, generation);
        // The pieces to rodata, and the errors, in the order of the procedures.
        for (u32 i = 0; i < count; i++) {
            Data_Piece *piece = &generation->pieces[i];
            for (u32 k = 0; k < piece->error_count && k < DATA_PIECE_ERRORS; k++) {
                u32 node = piece->error_nodes[k];
                source_error(&program->source, program->source.token_starts[program->source.node_tokens[node]], piece->error_messages[k]);
            }
            if (piece->error_count != 0) result = false;
            u64 size = generation->piece_ends[i] - piece->start;
            u64 place = 0;
            if (size > 0) {
                place = data_reserve(program, SECTION_RODATA, size, 16);
                memcpy(program->rodata.base + place, piece->bytes->base + piece->start, size);
            }
            piece_places[i] = place;
            for (u32 k = 0; k + 2 < piece->pointers.count; k += 3) {
                Section target = (Section)piece->pointers.items[k + 1];
                u64 target_offset = piece->pointers.items[k + 2];
                if (target == SECTION_PIECE) {
                    target = SECTION_RODATA;
                    target_offset += place;
                }
                data_pointer(program, SECTION_RODATA, place + piece->pointers.items[k], target, target_offset);
            }
        }
        if (!result) break;
        // The code of the batch, in the order of the procedures.
        for (u32 i = 0; i < count; i++) {
            u32 worker = generation->workers[i];
            Emitter *e = &generation->emitters[worker];
            u32 start = generation->code_starts[i];
            u32 size = generation->code_ends[i] - start;
            // The release mode starts each procedure on PROCEDURE_ALIGN bytes,
            // so the loops that it aligns from its start are aligned in the code.
            if (program->source.options != NULL && program->source.options->release) {
                while (code.used % PROCEDURE_ALIGN != 0) *(u8 *)arena_push_uninitialized(&code, 1, 1) = 0xCC;
            }
            u32 placed = (u32)code.used;
            if (size > 0) {
                u8 *to = arena_push_uninitialized(&code, size, 1);
                memcpy(to, e->code->base + start, size);
            }
            program->code_starts[first + i] = placed;
            program->code_ends[first + i] = placed + size;
            for (u32 k = generation->call_firsts[i]; k + 1 < generation->call_ends[i]; k += 2) {
                u32_array_push(arena, &calls, e->call_offsets.items[k] - start + placed);
                u32_array_push(arena, &calls, e->call_offsets.items[k + 1]);
            }
            for (u32 k = generation->reference_firsts[i]; k + 2 < generation->reference_ends[i]; k += 3) {
                u32 section = e->references.items[k + 1];
                u32 offset = e->references.items[k + 2];
                if (section == SECTION_PIECE) {
                    section = SECTION_RODATA;
                    offset += (u32)piece_places[i];
                }
                u32_array_push(program->lists, &program->code_references, e->references.items[k] - start + placed);
                u32_array_push(program->lists, &program->code_references, section);
                u32_array_push(program->lists, &program->code_references, offset);
            }
        }
    }
    if (result) {
        for (u32 i = 0; i + 1 < calls.count; i += 2) {
            u32 at = calls.items[i];
            u32 target = calls.items[i + 1];
            write_u32_at(code.base + at, (u32)(i32)(program->code_starts[target] - (at + 4)));
        }
        program->code = code.base;
        program->code_size = (u32)code.used;
        result = data_image(arena, program);
    }
    program->data_frozen = false;
    for (u32 t = 0; t < threads; t++) {
        arena_destroy(&generation->codes[t]);
        arena_destroy(&generation->lists[t]);
        arena_destroy(&generation->piece_bytes[t]);
    }
    arena_destroy(&irs);
    return result;
}
