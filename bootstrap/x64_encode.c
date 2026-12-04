// Pure x86-64 instruction encoder: REX, ModRM/SIB, integer/SSE/vector
// encodings, short jumps, alignment NOPs, and byte copies.
#include "x64_internal.h"

u8 *x64_code_at(Emitter *e, u32 offset) {
    return e->code->base + offset;
}

u32 x64_code_offset(Emitter *e) {
    return (u32)e->code->used;
}

void x64_emit(Emitter *e, u8 byte) {
    u8 *p = arena_push_uninitialized(e->code, 1, 1);
    *p = byte;
}

void x64_emit_u32(Emitter *e, u32 value) {
    u8 *p = arena_push_uninitialized(e->code, 4, 1);
    p[0] = (u8)(value);
    p[1] = (u8)(value >> 8);
    p[2] = (u8)(value >> 16);
    p[3] = (u8)(value >> 24);
}

void x64_emit_u64(Emitter *e, u64 value) {
    u8 *p = arena_push_uninitialized(e->code, 8, 1);
    p[0] = (u8)(value);
    p[1] = (u8)(value >> 8);
    p[2] = (u8)(value >> 16);
    p[3] = (u8)(value >> 24);
    p[4] = (u8)(value >> 32);
    p[5] = (u8)(value >> 40);
    p[6] = (u8)(value >> 48);
    p[7] = (u8)(value >> 56);
}

void x64_write_u32_at(u8 *bytes, u32 value) {
    for (u32 b = 0; b < 4; b++) bytes[b] = (u8)(value >> (8 * b));
}

void x64_rex(Emitter *e, bool wide, u8 reg, u8 index, u8 base, bool force) {
    u8 value = (u8)(0x40 | (wide ? 8 : 0) | ((reg >> 3) << 2) | ((index >> 3) << 1) | (base >> 3));
    if (value != 0x40 || force) x64_emit(e, value);
}

// ModRM with a memory operand [base + displacement].
void x64_memory_operand(Emitter *e, u8 reg, u8 base, i32 displacement) {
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
        x64_emit_u32(e, (u32)displacement);
    }
}

// op r/m64, r64 with two registers.
// wide: the 64-bit form (REX.W); the 32-bit form zero-extends its result.
void x64_register_register_sized(Emitter *e, bool wide, u8 opcode, u8 destination, u8 source) {
    u8 rex = (u8)(0x40 | (wide ? 8 : 0) | ((source >> 3) << 2) | (destination >> 3));
    u8 modrm = (u8)(0xC0 | ((source & 7) << 3) | (destination & 7));
    if (rex != 0x40) {
        u8 *p = arena_push_uninitialized(e->code, 3, 1);
        p[0] = rex;
        p[1] = opcode;
        p[2] = modrm;
    } else {
        u8 *p = arena_push_uninitialized(e->code, 2, 1);
        p[0] = opcode;
        p[1] = modrm;
    }
}

void x64_register_register(Emitter *e, u8 opcode, u8 destination, u8 source) {
    x64_register_register_sized(e, true, opcode, destination, source);
}

// The group of 81 and 83 on a register: add 0, or 1, and 4, sub 5, xor 6, cmp 7.
void x64_register_immediate_sized(Emitter *e, bool wide, u8 extension, u8 reg, i32 immediate) {
    bool small = immediate >= -128 && immediate <= 127;
    x64_rex(e, wide, 0, 0, reg, false);
    x64_emit(e, small ? 0x83 : 0x81);
    x64_emit(e, (u8)(0xC0 | (extension << 3) | (reg & 7)));
    if (small) x64_emit(e, (u8)immediate);
    else x64_emit_u32(e, (u32)immediate);
}

void x64_register_immediate(Emitter *e, u8 extension, u8 reg, i32 immediate) {
    x64_register_immediate_sized(e, true, extension, reg, immediate);
}

// A move between two registers of either class: mov, movq to or from xmm, movaps.
void x64_move(Emitter *e, u8 destination, u8 source) {
    if (destination == source) {
        // Nothing to move.
    } else if (!x64_is_xmm(destination) && !x64_is_xmm(source)) {
        x64_register_register(e, 0x89, destination, source);
    } else if (x64_is_xmm(destination) && x64_is_xmm(source)) {
        u8 to = (u8)(destination - XMM0);
        u8 from = (u8)(source - XMM0);
        x64_rex(e, false, to, 0, from, false);
        x64_emit(e, 0x0F);
        x64_emit(e, 0x28); // movaps
        x64_emit(e, (u8)(0xC0 | ((to & 7) << 3) | (from & 7)));
    } else {
        // movq xmm, r64 (66 REX.W 0F 6E) or movq r64, xmm (66 REX.W 0F 7E).
        bool into = x64_is_xmm(destination);
        u8 xmm = (u8)((into ? destination : source) - XMM0);
        u8 general = into ? source : destination;
        x64_emit(e, 0x66);
        x64_rex(e, true, xmm, 0, general, false);
        x64_emit(e, 0x0F);
        x64_emit(e, into ? 0x6E : 0x7E);
        x64_emit(e, (u8)(0xC0 | ((xmm & 7) << 3) | (general & 7)));
    }
}

void x64_move_constant(Emitter *e, u8 destination, i64 value) {
    if (value == 0) {
        x64_rex(e, false, destination, 0, destination, false);
        x64_emit(e, 0x31);
        x64_emit(e, (u8)(0xC0 | ((destination & 7) << 3) | (destination & 7)));
    } else if (value > 0 && value <= 0xFFFFFFFF) {
        x64_rex(e, false, 0, 0, destination, false);
        x64_emit(e, (u8)(0xB8 + (destination & 7)));
        x64_emit_u32(e, (u32)value);
    } else if (value >= (i64)-2147483647 - 1 && value < 0) {
        x64_rex(e, true, 0, 0, destination, false);
        x64_emit(e, 0xC7);
        x64_emit(e, (u8)(0xC0 | (destination & 7)));
        x64_emit_u32(e, (u32)value);
    } else {
        x64_rex(e, true, 0, 0, destination, false);
        x64_emit(e, (u8)(0xB8 + (destination & 7)));
        x64_emit_u64(e, (u64)value);
    }
}

void x64_load_frame(Emitter *e, u8 destination, i32 offset) {
    x64_rex(e, true, destination, 0, RBP, false);
    x64_emit(e, 0x8B);
    x64_memory_operand(e, destination, RBP, offset);
}

void x64_store_frame(Emitter *e, i32 offset, u8 source) {
    x64_rex(e, true, source, 0, RBP, false);
    x64_emit(e, 0x89);
    x64_memory_operand(e, source, RBP, offset);
}

void x64_lea_frame(Emitter *e, u8 destination, i32 offset) {
    x64_rex(e, true, destination, 0, RBP, false);
    x64_emit(e, 0x8D);
    x64_memory_operand(e, destination, RBP, offset);
}

// A value in a register is extended to 64 bits by its type.
void x64_canonical(Emitter *e, u8 reg, Ir_Type type) {
    switch (type) {
    case IR_S8: x64_rex(e, true, reg, 0, reg, false); x64_emit(e, 0x0F); x64_emit(e, 0xBE); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    case IR_U8: x64_rex(e, false, reg, 0, reg, reg >= 4); x64_emit(e, 0x0F); x64_emit(e, 0xB6); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    case IR_S16: x64_rex(e, true, reg, 0, reg, false); x64_emit(e, 0x0F); x64_emit(e, 0xBF); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    case IR_U16: x64_rex(e, false, reg, 0, reg, false); x64_emit(e, 0x0F); x64_emit(e, 0xB7); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    case IR_S32: x64_rex(e, true, reg, 0, reg, false); x64_emit(e, 0x63); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    case IR_U32: x64_rex(e, false, reg, 0, reg, false); x64_emit(e, 0x89); x64_emit(e, (u8)(0xC0 | ((reg & 7) << 3) | (reg & 7))); break;
    default: break;
    }
}

void x64_push(Emitter *e, u8 reg) {
    x64_rex(e, false, 0, 0, reg, false);
    x64_emit(e, (u8)(0x50 + (reg & 7)));
}

void x64_pop(Emitter *e, u8 reg) {
    x64_rex(e, false, 0, 0, reg, false);
    x64_emit(e, (u8)(0x58 + (reg & 7)));
}

// The SSE forms on xmm0 to xmm15: a prefix, 0F, an opcode, then the operand.
void x64_sse_frame(Emitter *e, u8 prefix, u8 opcode, u8 xmm, i32 offset) {
    x64_emit(e, prefix);
    x64_rex(e, false, xmm, 0, RBP, false);
    x64_emit(e, 0x0F);
    x64_emit(e, opcode);
    x64_memory_operand(e, xmm, RBP, offset);
}

// An SSE form with a memory operand [base + displacement]: movdqu loads (6F)
// and stores (7F).
void x64_sse_memory_at(Emitter *e, u8 prefix, u8 opcode, u8 xmm, u8 base, i32 displacement) {
    x64_emit(e, prefix);
    x64_rex(e, false, xmm, 0, base, false);
    x64_emit(e, 0x0F);
    x64_emit(e, opcode);
    x64_memory_operand(e, xmm, base, displacement);
}

void x64_sse_memory(Emitter *e, u8 prefix, u8 opcode, u8 xmm, u8 base) {
    x64_sse_memory_at(e, prefix, opcode, xmm, base, 0);
}

void x64_sse_registers(Emitter *e, u8 prefix, u8 opcode, u8 destination, u8 source) {
    if (prefix != 0) x64_emit(e, prefix);
    x64_rex(e, false, destination, 0, source, false);
    x64_emit(e, 0x0F);
    x64_emit(e, opcode);
    x64_emit(e, (u8)(0xC0 | ((destination & 7) << 3) | (source & 7)));
}

// movq xmm, gpr and movq gpr, xmm.
void x64_move_to_xmm(Emitter *e, u8 xmm, u8 reg) {
    x64_emit(e, 0x66);
    x64_rex(e, true, xmm, 0, reg, false);
    x64_emit(e, 0x0F);
    x64_emit(e, 0x6E);
    x64_emit(e, (u8)(0xC0 | ((xmm & 7) << 3) | (reg & 7)));
}

void x64_move_from_xmm(Emitter *e, u8 reg, u8 xmm) {
    x64_emit(e, 0x66);
    x64_rex(e, true, xmm, 0, reg, false);
    x64_emit(e, 0x0F);
    x64_emit(e, 0x7E);
    x64_emit(e, (u8)(0xC0 | ((xmm & 7) << 3) | (reg & 7)));
}

// The prefix and the opcode of SSE2 for a vector operation on lanes of a type.
u8 x64_vector_prefix(Ir_Type lane) {
    return lane == IR_F32 ? 0 : 0x66;
}

u8 x64_vector_opcode(Ir_Type lane, Vector_Op operation) {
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
        case VECTOR_EQUAL: result = 0x74; break; // pcmpeqb: lowering keeps it to 8-bit lanes
        default: break;
        }
    }
    return result;
}

// A short forward jump inside the code of one instruction: gives the place of its byte.
u32 x64_short_jump(Emitter *e, u8 opcode) {
    x64_emit(e, opcode);
    x64_emit(e, 0);
    return x64_code_offset(e) - 1;
}

void x64_short_land(Emitter *e, u32 at) {
    *x64_code_at(e, at) = (u8)(x64_code_offset(e) - (at + 1));
}

u8 x64_condition_of(Ir_Op op, bool is_signed) {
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
void x64_memory_move(Emitter *e, bool load, u32 width, u8 reg, u8 base, i32 displacement) {
    if (width == 2) x64_emit(e, 0x66);
    x64_rex(e, width == 8, reg, 0, base, width == 1 && reg >= 4);
    if (width == 1) x64_emit(e, load ? 0x8A : 0x88);
    else x64_emit(e, load ? 0x8B : 0x89);
    x64_memory_operand(e, reg, base, displacement);
}

// Copies or zeroes a count of bytes from [rcx] to [rax], through r11.
void x64_copy_bytes(Emitter *e, u32 count, bool zero) {
    u32 offset = 0;
    if (zero) x64_move_constant(e, R11, 0);
    // A copy of 16-byte pieces up to 128 bytes: movdqu, so a vector that one
    // store of 16 bytes wrote reads back whole (store forwarding).
    if (!zero && !e->no_simd && count <= 128) {
        while (count >= 16) {
            x64_sse_memory_at(e, 0xF3, 0x6F, 0, RCX, (i32)offset);
            x64_sse_memory_at(e, 0xF3, 0x7F, 0, RAX, (i32)offset);
            offset += 16;
            count -= 16;
        }
    }
    if (count > 128) {
        // A loop over words: rdx counts them.
        u32 words = count / 8;
        x64_move_constant(e, RDX, words);
        u32 top = x64_code_offset(e);
        if (!zero) x64_memory_move(e, true, 8, R11, RCX, 0);
        x64_memory_move(e, false, 8, R11, RAX, 0);
        // add rax, 8; add rcx, 8; dec rdx; jnz top
        x64_rex(e, true, 0, 0, RAX, false); x64_emit(e, 0x83); x64_emit(e, (u8)(0xC0 | (RAX & 7))); x64_emit(e, 8);
        if (!zero) { x64_rex(e, true, 0, 0, RCX, false); x64_emit(e, 0x83); x64_emit(e, (u8)(0xC0 | (RCX & 7))); x64_emit(e, 8); }
        x64_rex(e, true, 0, 0, RDX, false); x64_emit(e, 0xFF); x64_emit(e, (u8)(0xC8 | (RDX & 7)));
        x64_emit(e, 0x75);
        x64_emit(e, (u8)(top - (x64_code_offset(e) + 1)));
        count -= words * 8;
    }
    while (count > 0) {
        u32 width = count >= 8 ? 8 : count >= 4 ? 4 : count >= 2 ? 2 : 1;
        if (!zero) x64_memory_move(e, true, width, R11, RCX, (i32)offset);
        x64_memory_move(e, false, width, R11, RAX, (i32)offset);
        offset += width;
        count -= width;
    }
}

// An instruction on the memory at r10 with a register, of the width of the
// type: 66 for 16 bits, REX.W for 64; the opcode of 8 bits, plus 1 for the others.
void x64_atomic_memory(Emitter *e, Ir_Type type, bool lock, bool two_byte, u8 opcode, u8 reg) {
    u32 size = (u32)ir_size(type);
    if (lock) x64_emit(e, 0xF0);
    if (size == 2) x64_emit(e, 0x66);
    x64_rex(e, size == 8, reg, 0, R10, size == 1 && reg >= 4);
    if (two_byte) x64_emit(e, 0x0F);
    x64_emit(e, size == 1 ? opcode : (u8)(opcode + 1));
    x64_memory_operand(e, reg, R10, 0);
}

// The REX prefix of an instruction with a memory operand; force for the byte
// registers sil and dil.
void x64_memory_rex(Emitter *e, bool wide, u8 reg, Memory m, bool force) {
    x64_rex(e, wide, reg, m.index == NO_REGISTER ? 0 : m.index, m.base, force);
}

// ModRM, SIB and displacement of a memory operand.
void x64_memory_at(Emitter *e, u8 reg, Memory m) {
    if (m.index == NO_REGISTER) {
        x64_memory_operand(e, reg, m.base, m.displacement);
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
            x64_emit_u32(e, (u32)m.displacement);
        }
    }
}

// An SSE form (movss, movsd) between an xmm register and memory.
void x64_sse_memory_operand(Emitter *e, u8 prefix, u8 opcode, u8 xmm, Memory m) {
    x64_emit(e, prefix);
    x64_memory_rex(e, false, xmm, m, false);
    x64_emit(e, 0x0F);
    x64_emit(e, opcode);
    x64_memory_at(e, xmm, m);
}

// One multi-byte NOP up to the next LOOP_ALIGN bytes from the start of the
// procedure: the forms that Intel and AMD give up to 9 bytes.
void x64_nops_align(Emitter *e, u32 procedure_start) {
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
    u32 pad = (LOOP_ALIGN - (x64_code_offset(e) - procedure_start) % LOOP_ALIGN) % LOOP_ALIGN;
    if (pad > 9) {
        for (u32 k = 0; k < pad - 9; k++) x64_emit(e, 0x66);
        x64_emit(e, 0x2E);
        for (u32 k = 0; k < 8; k++) x64_emit(e, forms[7][k]);
    } else if (pad > 0) {
        for (u32 k = 0; k < pad; k++) x64_emit(e, forms[pad - 1][k]);
    }
}
