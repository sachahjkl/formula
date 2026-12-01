// Instruction selection, register allocation and encoding for x86-64.
// This layer has one block for each procedure, so the linear scan is one
// walk over the instructions: a value takes a register at its definition and
// gives it back after its last use.
#include "ir.h"

enum {
    RAX = 0, RCX = 1, RDX = 2, RBX = 3, RSP = 4, RBP = 5, RSI = 6, RDI = 7,
    R8 = 8, R9 = 9, R10 = 10, R11 = 11, R12 = 12, R13 = 13, R14 = 14, R15 = 15,
    NO_REGISTER = 0xFF,
};

static const u8 parameter_registers[PARAMETER_MOST] = {RDI, RSI, RDX, RCX, R8, R9};

// The registers that a procedure with no call can use with no save: the
// caller-saved registers of System V.
static const u8 free_order[] = {RAX, RCX, RDX, RSI, RDI, R8, R9, R10, R11};

typedef struct Emitter {
    u8 *bytes;
    u32 count;
    u32 capacity;
} Emitter;

static void emit(Emitter *e, u8 byte) {
    ASSERT(e->count < e->capacity);
    e->bytes[e->count++] = byte;
}

static void emit_u32(Emitter *e, u32 value) {
    for (u32 i = 0; i < 4; i++) emit(e, (u8)(value >> (8 * i)));
}

static void emit_u64(Emitter *e, u64 value) {
    for (u32 i = 0; i < 8; i++) emit(e, (u8)(value >> (8 * i)));
}

// An instruction "op r/m64, r64" with both operands registers.
static void emit_register_register(Emitter *e, u8 opcode, u8 destination, u8 source) {
    emit(e, (u8)(0x48 | ((source >> 3) << 2) | (destination >> 3)));
    emit(e, opcode);
    emit(e, (u8)(0xC0 | ((source & 7) << 3) | (destination & 7)));
}

static void emit_move(Emitter *e, u8 destination, u8 source) {
    if (destination != source) emit_register_register(e, 0x89, destination, source);
}

static void emit_move_constant(Emitter *e, u8 destination, i64 value) {
    if (value >= 0 && value <= 0xFFFFFFFF) {
        // mov r32, imm32 clears the high half: the shortest form.
        if (destination >= 8) emit(e, 0x41);
        emit(e, (u8)(0xB8 + (destination & 7)));
        emit_u32(e, (u32)value);
    } else if (value >= -0x80000000L && value < 0) {
        emit(e, (u8)(0x48 | (destination >> 3)));
        emit(e, 0xC7);
        emit(e, (u8)(0xC0 | (destination & 7)));
        emit_u32(e, (u32)value);
    } else {
        emit(e, (u8)(0x48 | (destination >> 3)));
        emit(e, (u8)(0xB8 + (destination & 7)));
        emit_u64(e, (u64)value);
    }
}

static void emit_multiply(Emitter *e, u8 destination, u8 source) {
    emit(e, (u8)(0x48 | ((destination >> 3) << 2) | (source >> 3)));
    emit(e, 0x0F);
    emit(e, 0xAF);
    emit(e, (u8)(0xC0 | ((destination & 7) << 3) | (source & 7)));
}

static void emit_negate(Emitter *e, u8 destination) {
    emit(e, (u8)(0x48 | (destination >> 3)));
    emit(e, 0xF7);
    emit(e, (u8)(0xC0 | (3 << 3) | (destination & 7)));
}

typedef struct Allocator {
    u8 *register_of;   // for each value
    u32 *last_use;     // for each value
    u32 holder[16];    // for each register: the value, or IR_NO_VALUE
} Allocator;

static u8 register_take(Allocator *a, u32 value) {
    for (u32 i = 0; i < COUNT_OF(free_order); i++) {
        u8 r = free_order[i];
        if (a->holder[r] == IR_NO_VALUE) {
            a->holder[r] = value;
            a->register_of[value] = r;
            return r;
        }
    }
    return NO_REGISTER;
}

static void release_if_last(Allocator *a, u32 value, u32 at) {
    if (value != IR_NO_VALUE && a->last_use[value] == at && a->register_of[value] != NO_REGISTER) {
        a->holder[a->register_of[value]] = IR_NO_VALUE;
    }
}

static bool generate_procedure(Arena *scratch, Program *program, u32 procedure, Emitter *e) {
    Ir ir;
    lower(scratch, program, procedure, &ir);

    Allocator a;
    a.register_of = ARENA_PUSH_ARRAY(scratch, u8, ir.count);
    a.last_use = ARENA_PUSH_ARRAY(scratch, u32, ir.count);
    for (u32 r = 0; r < 16; r++) a.holder[r] = IR_NO_VALUE;
    for (u32 v = 0; v < ir.count; v++) {
        a.register_of[v] = NO_REGISTER;
        a.last_use[v] = IR_NO_VALUE;
    }
    for (u32 i = 0; i < ir.count; i++) {
        if (ir.ops[i] == IR_PARAMETER || ir.ops[i] == IR_CONSTANT) continue;
        if (ir.a[i] != IR_NO_VALUE) a.last_use[ir.a[i]] = i;
        if (ir.b[i] != IR_NO_VALUE) a.last_use[ir.b[i]] = i;
    }

    for (u32 i = 0; i < ir.count; i++) {
        Ir_Op op = (Ir_Op)ir.ops[i];
        u32 x = ir.a[i];
        u32 y = ir.b[i];
        switch (op) {
        case IR_PARAMETER: {
            // A parameter arrives in its register of System V.
            u8 r = parameter_registers[x];
            if (a.last_use[i] != IR_NO_VALUE) {
                a.holder[r] = i;
                a.register_of[i] = r;
            }
            break;
        }
        case IR_CONSTANT: {
            if (a.last_use[i] == IR_NO_VALUE) break;
            u8 r = register_take(&a, i);
            if (r == NO_REGISTER) return false;
            emit_move_constant(e, r, ir.constants[i]);
            break;
        }
        case IR_ADD:
        case IR_SUBTRACT:
        case IR_MULTIPLY: {
            // Two-address form: the result takes the register of an operand
            // that dies here, or a new one with a copy of the left operand.
            bool commutes = op != IR_SUBTRACT;
            if (commutes && a.last_use[y] == i && a.last_use[x] != i) {
                u32 swap = x;
                x = y;
                y = swap;
            }
            u8 left = a.register_of[x];
            u8 right = a.register_of[y];
            u8 r;
            if (a.last_use[x] == i && x != y) {
                r = left;
                a.holder[r] = i;
                a.register_of[i] = r;
            } else {
                r = register_take(&a, i);
                if (r == NO_REGISTER) return false;
                emit_move(e, r, left);
            }
            if (op == IR_ADD) emit_register_register(e, 0x01, r, right);
            if (op == IR_SUBTRACT) emit_register_register(e, 0x29, r, right);
            if (op == IR_MULTIPLY) emit_multiply(e, r, right);
            if (y != x) release_if_last(&a, y, i);
            if (a.last_use[i] == IR_NO_VALUE) a.holder[r] = IR_NO_VALUE;
            if (x == y && a.last_use[x] == i && a.register_of[x] != r) a.holder[a.register_of[x]] = IR_NO_VALUE;
            break;
        }
        case IR_NEGATE: {
            u8 operand = a.register_of[x];
            u8 r;
            if (a.last_use[x] == i) {
                r = operand;
                a.holder[r] = i;
                a.register_of[i] = r;
            } else {
                r = register_take(&a, i);
                if (r == NO_REGISTER) return false;
                emit_move(e, r, operand);
            }
            emit_negate(e, r);
            break;
        }
        case IR_RETURN:
            if (x != IR_NO_VALUE) emit_move(e, RAX, a.register_of[x]);
            emit(e, 0xC3);
            break;
        }
    }
    return true;
}

bool generate(Arena *arena, Arena *scratch, Program *program) {
    Source *s = &program->source;
    // No instruction of this layer is longer than 10 bytes, and each node
    // gives two at most.
    Emitter e = {0};
    e.capacity = (s->node_count + PARAMETER_MOST + 2) * 2 * 10 + 16;
    e.bytes = ARENA_PUSH_ARRAY(arena, u8, e.capacity);
    program->code_starts = ARENA_PUSH_ARRAY(arena, u32, program->procedure_count);
    program->code_ends = ARENA_PUSH_ARRAY(arena, u32, program->procedure_count);
    for (u32 i = 0; i < program->procedure_count; i++) {
        program->code_starts[i] = e.count;
        u64 mark = scratch->used;
        bool done = generate_procedure(scratch, program, i, &e);
        scratch->used = mark;
        if (!done) {
            source_error(s, s->token_starts[s->node_tokens[program->procedure_nodes[i]]],
                         "this procedure needs more than 9 registers at once: this layer of the compiler does not spill");
            return false;
        }
        program->code_ends[i] = e.count;
    }
    program->code = e.bytes;
    program->code_size = e.count;
    return true;
}
