// x86-64 instruction selection, switch jump tables, loop-head alignment,
// procedure code generation, and parallel batch driver.
#include "x64_internal.h"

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
    patch_add(g, x64_code_offset(g->e), block);
    x64_emit_u32(g->e, 0);
}

static void jump_if(Generator *g, u8 condition, u32 block) {
    x64_emit(g->e, 0x0F);
    x64_emit(g->e, (u8)(0x80 | condition));
    patch_add(g, x64_code_offset(g->e), block);
    x64_emit_u32(g->e, 0);
}

static void x64_vector_shift(Generator *g, u8 d, Ir_Type lane, Vector_Op operation, u32 count) {
    Emitter *e = g->e;
    bool right = operation == VECTOR_SHIFT_RIGHT;
    bool is_signed = lane == IR_S16 || lane == IR_S32;
    u32 size = lane == IR_S16 || lane == IR_U16 ? 0 : lane == IR_S32 || lane == IR_U32 ? 1 : 2;
    if (g->ir->ops[count] == IR_CONSTANT) {
        u64 raw = (u64)g->ir->constants[count];
        u8 imm = raw >= 64 ? 64 : (u8)raw;
        static const u8 imm_opcodes[] = {0x71, 0x72, 0x73};
        u8 subcode = right ? (is_signed ? 4 : 2) : 6;
        x64_sse_registers(e, 0x66, imm_opcodes[size], subcode, d);
        x64_emit(e, imm);
    } else {
        static const u8 left_opcodes[] = {0xF1, 0xF2, 0xF3};
        static const u8 right_unsigned[] = {0xD1, 0xD2, 0xD3};
        static const u8 right_signed[] = {0xE1, 0xE2, 0xE2};
        u8 opcode = right ? (is_signed ? right_signed[size] : right_unsigned[size]) : left_opcodes[size];
        x64_load_value(g, RAX, count);
        x64_move_to_xmm(e, 1, RAX);
        x64_sse_registers(e, 0x66, opcode, d, 1);
    }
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
    case IR_DIVIDE:
    case IR_FLOAT_MIN:
    case IR_FLOAT_MAX: {
        u8 opcode = op == IR_ADD ? 0x58 : op == IR_SUBTRACT ? 0x5C : op == IR_MULTIPLY ? 0x59 : op == IR_DIVIDE ? 0x5E : op == IR_FLOAT_MIN ? 0x5D : 0x5F;
        u32 b = ir->b[v];
        u8 d = x64_is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : NO_REGISTER;
        bool commutes = op == IR_ADD || op == IR_MULTIPLY;
        if (g->release && d != NO_REGISTER && commutes && a != b && ir->ops[b] != IR_CONSTANT && g->locations[b].reg == XMM0 + d) {
            u32 swapped = a;
            a = b;
            b = swapped;
        }
        bool b_in_d = ir->ops[b] != IR_CONSTANT && g->locations[b].reg == XMM0 + d && a != b;
        if (g->release && d != NO_REGISTER && !b_in_d) {
            u8 source = x64_float_operand(g, b, 1);
            x64_load_float(g, d, a);
            x64_sse_registers(e, prefix, opcode, d, source);
        } else {
            x64_load_float(g, 0, a);
            x64_sse_registers(e, prefix, opcode, 0, x64_float_operand(g, b, 1));
            x64_store_float(g, v, 0);
        }
        break;
    }
    case IR_NEGATE: {
        // The sign bit flips.
        x64_load_value(g, RAX, a);
        x64_move_constant(e, RCX, operand_type == IR_F32 ? (i64)0x80000000 : (i64)((u64)1 << 63));
        x64_register_register(e, 0x31, RAX, RCX);
        x64_store_value(g, v, RAX);
        break;
    }
    case IR_EQUAL:
    case IR_NOT_EQUAL:
    case IR_LESS:
    case IR_LESS_EQUAL:
    case IR_GREATER:
    case IR_GREATER_EQUAL: {
        // a < b is b > a: "above" after ucomis of b with a, false when unordered.
        bool swap = op == IR_LESS || op == IR_LESS_EQUAL;
        u32 first = swap ? ir->b[v] : a;
        u8 first_register = 0;
        if (g->release) first_register = x64_float_operand(g, first, 0);
        else x64_load_float(g, 0, first);
        x64_sse_registers(e, operand_type == IR_F64 ? 0x66 : 0, 0x2E, first_register, x64_float_operand(g, swap ? a : ir->b[v], 1));
        u32 next = g->following;
        bool ordered = op != IR_EQUAL && op != IR_NOT_EQUAL;
        if (g->release && ordered && next != IR_NO_VALUE && ir->ops[next] == IR_BRANCH && ir->a[next] == v && g->interval_ends[v] <= g->positions[next]) {
            g->fused = v;
            g->fused_condition = (op == IR_LESS || op == IR_GREATER) ? CONDITION_ABOVE : CONDITION_ABOVE_EQUAL;
            break;
        }
        if (op == IR_EQUAL || op == IR_NOT_EQUAL) {
            x64_emit(e, 0x0F); x64_emit(e, op == IR_EQUAL ? 0x94 : 0x95); x64_emit(e, 0xC0);
            x64_emit(e, 0x0F); x64_emit(e, op == IR_EQUAL ? 0x9B : 0x9A); x64_emit(e, 0xC1);
            x64_emit(e, op == IR_EQUAL ? 0x20 : 0x08); x64_emit(e, 0xC8);
        } else {
            u8 condition = (op == IR_LESS || op == IR_GREATER) ? 0x97 : 0x93;
            x64_emit(e, 0x0F); x64_emit(e, condition); x64_emit(e, 0xC0);
        }
        x64_canonical(e, RAX, IR_U8);
        x64_store_value(g, v, RAX);
        break;
    }
    case IR_CONVERT: {
        bool from_float = ir_type_is_float(operand_type);
        bool to_float = ir_type_is_float(type);
        bool source_signed = (ir->b2[v] & 1) != 0;
        bool target_signed = (ir->b2[v] & 2) != 0;
        if (from_float && to_float) {
            x64_load_float(g, 0, a);
            if (operand_type != type) x64_sse_registers(e, operand_type == IR_F32 ? 0xF3 : 0xF2, 0x5A, 0, 0);
            x64_store_float(g, v, 0);
        } else if (to_float) {
            u8 to_prefix = type == IR_F32 ? 0xF3 : 0xF2;
            bool unsigned_wide = !source_signed && operand_type == IR_64;
            if (g->release && !unsigned_wide && x64_is_xmm(g->locations[v].reg)) {
                u8 d = (u8)(g->locations[v].reg - XMM0);
                u8 source = x64_operand_register(g, a, RAX);
                x64_sse_registers(e, 0, 0x57, d, d);
                x64_emit(e, to_prefix); x64_rex(e, true, d, 0, source, false); x64_emit(e, 0x0F); x64_emit(e, 0x2A);
                x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (source & 7)));
                break;
            }
            x64_load_value(g, RAX, a);
            x64_sse_registers(e, 0, 0x57, 0, 0);
            if (unsigned_wide) {
                x64_register_register(e, 0x85, RAX, RAX);
                u32 negative = x64_short_jump(e, 0x78);
                x64_emit(e, to_prefix); x64_rex(e, true, 0, 0, RAX, false); x64_emit(e, 0x0F); x64_emit(e, 0x2A); x64_emit(e, 0xC0);
                u32 done = x64_short_jump(e, 0xEB);
                x64_short_land(e, negative);
                x64_move(e, RCX, RAX);
                x64_rex(e, true, 0, 0, RCX, false); x64_emit(e, 0xD1); x64_emit(e, (u8)(0xE8 | (RCX & 7)));
                x64_rex(e, false, 0, 0, RAX, false); x64_emit(e, 0x83); x64_emit(e, (u8)(0xE0 | (RAX & 7))); x64_emit(e, 1);
                x64_register_register(e, 0x09, RCX, RAX);
                x64_emit(e, to_prefix); x64_rex(e, true, 0, 0, RCX, false); x64_emit(e, 0x0F); x64_emit(e, 0x2A); x64_emit(e, (u8)(0xC0 | (RCX & 7)));
                x64_sse_registers(e, to_prefix, 0x58, 0, 0);
                x64_short_land(e, done);
            } else {
                x64_emit(e, to_prefix); x64_rex(e, true, 0, 0, RAX, false); x64_emit(e, 0x0F); x64_emit(e, 0x2A); x64_emit(e, 0xC0);
            }
            x64_store_float(g, v, 0);
        } else {
            u8 from_prefix = operand_type == IR_F32 ? 0xF3 : 0xF2;
            x64_load_float(g, 0, a);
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
                x64_move_constant(e, R11, bits);
                x64_move_to_xmm(e, 1, R11);
                x64_sse_registers(e, operand_type == IR_F64 ? 0x66 : 0, 0x2E, 0, 1);
                u32 large = x64_short_jump(e, 0x73); // jae
                x64_emit(e, from_prefix); x64_rex(e, true, 0, 0, 0, false); x64_emit(e, 0x0F); x64_emit(e, 0x2C); x64_emit(e, 0xC0);
                u32 done = x64_short_jump(e, 0xEB);
                x64_short_land(e, large);
                x64_sse_registers(e, from_prefix, 0x5C, 0, 1);
                x64_emit(e, from_prefix); x64_rex(e, true, 0, 0, 0, false); x64_emit(e, 0x0F); x64_emit(e, 0x2C); x64_emit(e, 0xC0);
                x64_move_constant(e, RCX, (i64)((u64)1 << 63));
                x64_register_register(e, 0x31, RAX, RCX);
                x64_short_land(e, done);
            } else {
                x64_emit(e, from_prefix); x64_rex(e, true, 0, 0, 0, false); x64_emit(e, 0x0F); x64_emit(e, 0x2C); x64_emit(e, 0xC0);
            }
            x64_canonical(e, RAX, type);
            x64_store_value(g, v, RAX);
        }
        break;
    }
    default:
        break;
    }
}

static void emit_atomic(Generator *g, u32 v) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Ir_Type type = (Ir_Type)ir->types[v];
    u32 kind = ir->b2[v] & 15;
    u32 order = ir->b2[v] >> 4;
    x64_load_value(g, R10, ir->a[v]);
    if (kind == ATOMIC_CAS) {
        x64_load_value(g, RAX, ir->b[v]);
        x64_load_value(g, RCX, ir->c[v]);
        x64_atomic_memory(e, type, true, true, 0xB0, RCX);
        x64_emit(e, 0x0F); x64_emit(e, 0x94); x64_emit(e, 0xC2); // sete dl
        x64_emit(e, 0x0F); x64_emit(e, 0xB6); x64_emit(e, 0xD2); // movzx edx, dl
        x64_canonical(e, RAX, type);
        x64_store_value(g, v, RAX);
    } else {
        x64_load_value(g, R11, ir->b[v]);
        x64_move(e, RCX, R11);
        switch (kind) {
        case ATOMIC_STORE:
            if (order == ORDER_SEQUENTIAL) x64_atomic_memory(e, type, false, false, 0x86, RCX);
            else x64_atomic_memory(e, type, false, false, 0x88, RCX);
            break;
        case ATOMIC_ADD:
        case ATOMIC_SUBTRACT:
            if (kind == ATOMIC_SUBTRACT) {
                x64_rex(e, true, 0, 0, RCX, false);
                x64_emit(e, 0xF7);
                x64_emit(e, (u8)(0xC0 | (3 << 3) | (RCX & 7))); // neg rcx
            }
            x64_atomic_memory(e, type, true, true, 0xC0, RCX);
            x64_canonical(e, RCX, type);
            x64_store_value(g, v, RCX);
            break;
        case ATOMIC_EXCHANGE:
            x64_atomic_memory(e, type, false, false, 0x86, RCX);
            x64_canonical(e, RCX, type);
            x64_store_value(g, v, RCX);
            break;
        default: {
            x64_atomic_memory(e, type, false, false, 0x8A, RAX);
            u32 retry = x64_code_offset(e);
            x64_move(e, RCX, RAX);
            u8 opcode = kind == ATOMIC_OR ? 0x09 : kind == ATOMIC_XOR ? 0x31 : 0x21;
            x64_register_register(e, opcode, RCX, R11);
            if (kind == ATOMIC_NAND) {
                x64_rex(e, true, 0, 0, RCX, false);
                x64_emit(e, 0xF7);
                x64_emit(e, (u8)(0xC0 | (2 << 3) | (RCX & 7))); // not rcx
            }
            x64_atomic_memory(e, type, true, true, 0xB0, RCX);
            x64_emit(e, 0x75);
            x64_emit(e, (u8)(retry - (x64_code_offset(e) + 1)));
            x64_canonical(e, RAX, type);
            x64_store_value(g, v, RAX);
            break;
        }
        }
    }
}

// The instructions of a kernel (IR_X86).
static void emit_x86(Generator *g, u32 v) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Builtin builtin = (Builtin)(BUILTIN_X86_FIRST + ir->b2[v]);
    u8 number = (u8)ir->constants[v];
    u8 register_modrm = (u8)(0xC0 | ((number & 7) << 3));
    switch (builtin) {
    case BUILTIN_X86_IN_8:
    case BUILTIN_X86_IN_16:
    case BUILTIN_X86_IN_32:
        x64_load_value(g, RDX, ir->a[v]);
        if (builtin == BUILTIN_X86_IN_16) x64_emit(e, 0x66);
        x64_emit(e, builtin == BUILTIN_X86_IN_8 ? 0xEC : 0xED);
        x64_canonical(e, RAX, (Ir_Type)ir->types[v]);
        x64_store_value(g, v, RAX);
        break;
    case BUILTIN_X86_OUT_8:
    case BUILTIN_X86_OUT_16:
    case BUILTIN_X86_OUT_32:
        x64_load_value(g, RDX, ir->a[v]);
        x64_load_value(g, RAX, ir->b[v]);
        if (builtin == BUILTIN_X86_OUT_16) x64_emit(e, 0x66);
        x64_emit(e, builtin == BUILTIN_X86_OUT_8 ? 0xEE : 0xEF);
        break;
    case BUILTIN_X86_RDMSR:
        x64_load_value(g, RCX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0x32);
        x64_store_value(g, v, RAX);
        break;
    case BUILTIN_X86_WRMSR:
    case BUILTIN_X86_XSETBV:
        x64_load_value(g, RCX, ir->a[v]);
        x64_load_value(g, RAX, ir->b[v]);
        x64_load_value(g, RDX, ir->c[v]);
        if (builtin == BUILTIN_X86_WRMSR) {
            x64_emit(e, 0x0F); x64_emit(e, 0x30);
        } else {
            x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xD1);
        }
        break;
    case BUILTIN_X86_READ_CR:
    case BUILTIN_X86_READ_DR:
        if (number >= 8) x64_emit(e, 0x44);
        x64_emit(e, 0x0F); x64_emit(e, builtin == BUILTIN_X86_READ_CR ? 0x20 : 0x21); x64_emit(e, register_modrm);
        x64_store_value(g, v, RAX);
        break;
    case BUILTIN_X86_WRITE_CR:
    case BUILTIN_X86_WRITE_DR:
        x64_load_value(g, RAX, ir->a[v]);
        if (number >= 8) x64_emit(e, 0x44);
        x64_emit(e, 0x0F); x64_emit(e, builtin == BUILTIN_X86_WRITE_CR ? 0x22 : 0x23); x64_emit(e, register_modrm);
        break;
    case BUILTIN_X86_CLI: x64_emit(e, 0xFA); break;
    case BUILTIN_X86_STI: x64_emit(e, 0xFB); break;
    case BUILTIN_X86_STAC: x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xCB); break;
    case BUILTIN_X86_CLAC: x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xCA); break;
    case BUILTIN_X86_INVLPG:
        x64_load_value(g, RAX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0x38);
        break;
    case BUILTIN_X86_CLFLUSH:
        x64_load_value(g, RAX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0xAE); x64_emit(e, 0x38);
        break;
    case BUILTIN_X86_LIDT:
        x64_load_value(g, RAX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0x18);
        break;
    case BUILTIN_X86_LTR:
        x64_load_value(g, RAX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0x00); x64_emit(e, 0xD8);
        break;
    case BUILTIN_X86_GS_LOAD:
        x64_load_value(g, RAX, ir->a[v]);
        x64_emit(e, 0x65); x64_emit(e, 0x48); x64_emit(e, 0x8B); x64_emit(e, 0x00);
        x64_store_value(g, v, RAX);
        break;
    case BUILTIN_X86_DIV:
        x64_load_value(g, RAX, ir->a[v]);
        x64_load_value(g, RDX, ir->b[v]);
        x64_load_value(g, R11, ir->c[v]);
        x64_emit(e, 0x49); x64_emit(e, 0xF7); x64_emit(e, 0xF3);
        x64_store_value(g, v, RAX);
        break;
    case BUILTIN_X86_REP_MOVSB:
        x64_load_value(g, RAX, ir->a[v]);
        x64_load_value(g, RDX, ir->b[v]);
        x64_load_value(g, R11, ir->c[v]);
        x64_push(e, RSI);
        x64_push(e, RDI);
        x64_move(e, RDI, RAX);
        x64_move(e, RSI, RDX);
        x64_move(e, RCX, R11);
        x64_emit(e, 0xFC);
        x64_emit(e, 0xF3); x64_emit(e, 0xA4);
        x64_move(e, RAX, RDI);
        x64_move(e, RDX, RSI);
        x64_pop(e, RDI);
        x64_pop(e, RSI);
        x64_store_value(g, v, RAX);
        break;
    default:
        break;
    }
}

// Whether the block is only a test after its phis: a branch, after an
// integer comparison or alone, and no load or store of a split value at its
// start. A jump to it can run the test in its own place.
static bool test_block(Generator *g, u32 block, u32 *compare, u32 *load_out, u32 jump) {
    Ir *ir = g->ir;
    U32_Array *list = &ir->block_instructions[block];
    u32 first = 0;
    bool result = block != g->order[0] && (g->hole_load_counts == NULL || g->hole_load_counts[block] == 0) &&
                  (g->switch_places == NULL || g->switch_places[block] == IR_NO_VALUE);
    while (first < list->count && ir->ops[list->items[first]] == IR_PHI) {
        if (g->hole_def_store != NULL && g->hole_def_store[list->items[first]] != 0) result = false;
        first++;
    }
    u32 rest = list->count - first;
    u32 branch = ir_terminator(ir, block);
    *load_out = IR_NO_VALUE;
    u32 load = rest == 3 ? list->items[first] : IR_NO_VALUE;
    if (result && load != IR_NO_VALUE && ir->ops[load] == IR_LOAD && !(ir->b2[load] & LOAD_VOLATILE) && g->folded_loads != NULL) {
        u32 base = ir->a[load];
        u32 index = ir->c[load];
        bool base_before = ir->ops[base] == IR_PHI || ir->blocks[base] != block;
        bool index_before = index == IR_NO_VALUE || ir->ops[index] == IR_PHI || ir->blocks[index] != block;
        bool held = g->folded_loads[load] ||
                    (jump != IR_NO_VALUE && (g->hole_firsts == NULL || g->hole_firsts[load] == IR_NO_VALUE) && g->interval_starts[load] != 0xFFFFFFFFu &&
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

// Whether the block emits no byte on its way to the target: only phis with
// no hole stores, followed by a single jump to target, and no phi moves on
// the edge block -> target.
static bool edge_block_empty(Generator *g, u32 block, u32 target) {
    Ir *ir = g->ir;
    bool result = block != NO_BLOCK && block < ir->block_count && (g->hole_load_counts == NULL || g->hole_load_counts[block] == 0) &&
                  (g->hole_save_counts == NULL || g->hole_save_counts[block] == 0);
    U32_Array *list = result ? &ir->block_instructions[block] : NULL;
    result = result && list->count >= 1 && ir->ops[list->items[list->count - 1]] == IR_JUMP && ir->a[list->items[list->count - 1]] == target;
    for (u32 k = 0; result && k + 1 < list->count; k++) {
        u32 phi = list->items[k];
        if (ir->ops[phi] == IR_SLOT_END) continue;
        if (ir->ops[phi] != IR_PHI || (g->hole_def_store != NULL && g->hole_def_store[phi] != 0)) result = false;
    }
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
            result = placed && x64_location_equal(g->locations[phi], g->locations[value]);
            if (result && g->hole_def_store != NULL && g->hole_def_store[phi] != 0) result = false;
        }
    }
    return result;
}

typedef struct {
    u32 value;
    u32 taken;
    u32 next;
    u32 aux_block;
    u32 tail_start;
    u32 or_def;     // IR_OR value defined in this block (if any)
    u32 or_used;    // IR_OR value consumed by this link (may be in this or an earlier block)
    u32 const_count;
    i64 constants[64];
} Switch_Link;

static bool switch_const_u64(Ir *ir, u32 v, u64 *out) {
    bool result = false;
    if (v != IR_NO_VALUE && v < ir->count) {
        if (ir->ops[v] == IR_CONSTANT) {
            *out = (u64)ir->constants[v];
            result = true;
        } else if (ir->ops[v] == IR_CONVERT && ir->types[v] == IR_64 &&
                   ir->a[v] < ir->count && ir->ops[ir->a[v]] == IR_CONSTANT) {
            *out = (u64)ir->constants[ir->a[v]];
            result = true;
        }
    }
    return result;
}

static u32 switch_block_tail(Ir *ir, u32 block, u32 *tail, u32 *tail_indices, u32 cap, u32 *total_non_nop, bool *has_phi) {
    U32_Array *list = &ir->block_instructions[block];
    u32 count = 0;
    bool phi = false;
    for (u32 k = 0; k < list->count; k++) {
        u32 v = list->items[k];
        if (ir->ops[v] == IR_NOP) continue;
        if (ir->ops[v] == IR_PHI) phi = true;
        count++;
    }
    *total_non_nop = count;
    *has_phi = phi;
    u32 keep = count < cap ? count : cap;
    u32 skip = count - keep;
    u32 seen = 0;
    u32 got = 0;
    for (u32 k = 0; k < list->count; k++) {
        u32 v = list->items[k];
        if (ir->ops[v] == IR_NOP) continue;
        if (seen >= skip) {
            tail[got] = v;
            tail_indices[got] = k;
            got++;
        }
        seen++;
    }
    return got;
}

static bool switch_value_ok(Generator *g, u32 v) {
    Ir *ir = g->ir;
    return v != IR_NO_VALUE && v < ir->count && ir->ops[v] != IR_CONSTANT &&
           !ir_type_is_float((Ir_Type)ir->types[v]) && ir->types[v] != IR_V128 &&
           (g->folded_loads == NULL || !g->folded_loads[v]);
}

// Parse one link of a switch dispatch chain:
// 1. Equality (`x == c`, `x != c`) or 1-bit-diff OR-mask pair (`(x | diff) == merged`).
// 2. Contiguous range (`x >= lo && x <= hi` / `x < hi`).
// 3. Folded unsigned range (`u64(x - base) <= span`) or 2-block bitmask test.
static bool switch_link_parse(Generator *g, u32 block, const u32 *use_counts, bool whole_block, Switch_Link *out) {
    Ir *ir = g->ir;
    bool result = false;
    u32 tail[8];
    u32 tail_indices[8];
    u32 total_non_nop = 0;
    bool has_phi = false;
    u32 got = switch_block_tail(ir, block, tail, tail_indices, 8, &total_non_nop, &has_phi);
    if (whole_block && has_phi) got = 0;
    if (got >= 2) {
        u32 br = tail[got - 1];
        u32 cond = tail[got - 2];
        if (ir->ops[br] == IR_BRANCH && ir->b[br] != ir->c[br] && ir->a[br] == cond && use_counts[cond] == 1) {
            u32 t = ir->b[br];
            u32 f = ir->c[br];
            Ir_Op cop = (Ir_Op)ir->ops[cond];
            if (cop == IR_EQUAL || cop == IR_NOT_EQUAL) {
                bool equal = cop == IR_EQUAL;
                u32 a = ir->a[cond];
                u32 b = ir->b[cond];
                if (ir->ops[a] == IR_CONSTANT) {
                    u32 swapped = a;
                    a = b;
                    b = swapped;
                }
                if (ir->ops[b] == IR_CONSTANT && switch_value_ok(g, a)) {
                    // Check for 1-bit-diff OR-mask pair `(x | diff) == merged` (including CSE'd IR_OR).
                    bool matched_or = false;
                    if (ir->ops[a] == IR_OR) {
                        bool defined_here = got >= 3 && a == tail[got - 3];
                        u32 oa = ir->a[a];
                        u32 ob = ir->b[a];
                        if (ir->ops[oa] == IR_CONSTANT) {
                            u32 swapped = oa;
                            oa = ob;
                            ob = swapped;
                        }
                        if (ir->ops[ob] == IR_CONSTANT && switch_value_ok(g, oa)) {
                            u64 diff = (u64)ir->constants[ob];
                            u64 merged = (u64)ir->constants[b];
                            Ir_Type xt = (Ir_Type)ir->types[oa];
                            bool sign_safe = true;
                            if (xt == IR_S8 && diff >= 0x80ULL) sign_safe = false;
                            else if (xt == IR_S16 && diff >= 0x8000ULL) sign_safe = false;
                            else if (xt == IR_S32 && diff >= 0x80000000ULL) sign_safe = false;
                            u32 needed_ins = defined_here ? 3u : 2u;
                            if (sign_safe && diff != 0 && (diff & (diff - 1)) == 0 && (merged & diff) == diff &&
                                (!whole_block || total_non_nop == needed_ins)) {
                                out->value = oa;
                                out->taken = equal ? t : f;
                                out->next = equal ? f : t;
                                out->aux_block = NO_BLOCK;
                                out->tail_start = tail_indices[got - needed_ins];
                                out->or_def = defined_here ? a : IR_NO_VALUE;
                                out->or_used = a;
                                out->const_count = 2;
                                out->constants[0] = (i64)(merged & ~diff);
                                out->constants[1] = (i64)merged;
                                matched_or = true;
                                result = true;
                            }
                        }
                    }
                    if (!matched_or && (!whole_block || total_non_nop == 2)) {
                        out->value = a;
                        out->taken = equal ? t : f;
                        out->next = equal ? f : t;
                        out->aux_block = NO_BLOCK;
                        out->tail_start = tail_indices[got - 2];
                        out->or_def = IR_NO_VALUE;
                        out->or_used = IR_NO_VALUE;
                        out->const_count = 1;
                        out->constants[0] = ir->constants[b];
                        result = true;
                    }
                }
            } else if (cop == IR_AND && got >= 4 && (!whole_block || total_non_nop == 4)) {
                u32 c1 = tail[got - 4];
                u32 c2 = tail[got - 3];
                if (((ir->a[cond] == c1 && ir->b[cond] == c2) || (ir->a[cond] == c2 && ir->b[cond] == c1)) &&
                    use_counts[c1] == 1 && use_counts[c2] == 1) {
                    if (ir->ops[c2] == IR_GREATER_EQUAL && (ir->ops[c1] == IR_LESS_EQUAL || ir->ops[c1] == IR_LESS)) {
                        u32 swapped = c1;
                        c1 = c2;
                        c2 = swapped;
                    }
                    if (ir->ops[c1] == IR_GREATER_EQUAL && (ir->ops[c2] == IR_LESS_EQUAL || ir->ops[c2] == IR_LESS) &&
                        ir->a[c1] == ir->a[c2] && ir->ops[ir->b[c1]] == IR_CONSTANT && ir->ops[ir->b[c2]] == IR_CONSTANT &&
                        (ir->b2[c1] & 1) == (ir->b2[c2] & 1) && switch_value_ok(g, ir->a[c1])) {
                        bool is_signed = (ir->b2[c1] & 1) != 0;
                        i64 lo = ir->constants[ir->b[c1]];
                        i64 hi = ir->constants[ir->b[c2]];
                        bool valid_range = true;
                        if (ir->ops[c2] == IR_LESS) {
                            if (is_signed ? hi == (-9223372036854775807LL - 1) : (u64)hi == 0) valid_range = false;
                            else hi = (i64)((u64)hi - 1);
                        }
                        if (valid_range && (is_signed ? lo <= hi : (u64)lo <= (u64)hi)) {
                            u64 range_diff = (u64)hi - (u64)lo;
                            if (range_diff < 64) {
                                u32 cnt = (u32)(range_diff + 1);
                                out->value = ir->a[c1];
                                out->taken = t;
                                out->next = f;
                                out->aux_block = NO_BLOCK;
                                out->tail_start = tail_indices[got - 4];
                                out->or_def = IR_NO_VALUE;
                                out->or_used = IR_NO_VALUE;
                                out->const_count = cnt;
                                for (u32 k = 0; k < cnt; k++) out->constants[k] = (i64)((u64)lo + k);
                                result = true;
                            }
                        }
                    }
                }
            } else if (cop == IR_LESS_EQUAL && (ir->b2[cond] & 1) == 0 && ir->ops[ir->b[cond]] == IR_CONSTANT) {
                u64 span_val = (u64)ir->constants[ir->b[cond]];
                if (span_val < 64) {
                    u32 shifted = ir->a[cond];
                    u32 cur_val = shifted;
                    i64 base = 0;
                    u32 used_tail = 2;
                    u32 sub_val = IR_NO_VALUE;
                    u32 conv_val = IR_NO_VALUE;
                    if (got >= used_tail + 1 && cur_val == tail[got - 1 - used_tail] &&
                        ir->ops[cur_val] == IR_SUBTRACT && ir->ops[ir->b[cur_val]] == IR_CONSTANT) {
                        sub_val = cur_val;
                        base = ir->constants[ir->b[cur_val]];
                        cur_val = ir->a[cur_val];
                        used_tail++;
                    }
                    if (got >= used_tail + 1 && cur_val == tail[got - 1 - used_tail] &&
                        ir->ops[cur_val] == IR_CONVERT && ir->types[cur_val] == IR_64) {
                        conv_val = cur_val;
                        cur_val = ir->a[cur_val];
                        used_tail++;
                    }
                    if (switch_value_ok(g, cur_val) && (!whole_block || total_non_nop == used_tail)) {
                        // First check 2-block bitmask pattern from branches_fold_tests.
                        bool matched_mask = false;
                        if (t < ir->block_count && ir->block_predecessors[t].count == 1 &&
                            ir->block_predecessors[t].items[0] == block &&
                            (g->hole_load_counts == NULL || g->hole_load_counts[t] == 0)) {
                            u32 mtail[6];
                            u32 mtail_idx[6];
                            u32 mtotal = 0;
                            bool mphi = false;
                            u32 mgot = switch_block_tail(ir, t, mtail, mtail_idx, 6, &mtotal, &mphi);
                            if (!mphi && (mtotal == 4 || mtotal == 5) && mgot == mtotal) {
                                u32 mbr = mtail[mgot - 1];
                                u32 mcond = mtail[mgot - 2];
                                u32 mbit = mtail[mgot - 3];
                                u32 msh = mtail[mgot - 4];
                                u64 mask = 0;
                                bool shape_ok = ir->ops[mbr] == IR_BRANCH && ir->c[mbr] == f && ir->b[mbr] != f &&
                                                ir->a[mbr] == mcond && use_counts[mcond] == 1 &&
                                                ir->ops[mcond] == IR_NOT_EQUAL && ir->a[mcond] == mbit &&
                                                ir->ops[ir->b[mcond]] == IR_CONSTANT && ir->constants[ir->b[mcond]] == 0 &&
                                                use_counts[mbit] == 1 && ir->ops[mbit] == IR_AND && ir->a[mbit] == msh &&
                                                ir->ops[ir->b[mbit]] == IR_CONSTANT && ir->constants[ir->b[mbit]] == 1 &&
                                                use_counts[msh] == 1 && ir->ops[msh] == IR_SHIFT_RIGHT &&
                                                switch_const_u64(ir, ir->a[msh], &mask);
                                if (shape_ok) {
                                    u32 shift_amt = ir->b[msh];
                                    bool amt_ok = false;
                                    if (mtotal == 4 && shift_amt == shifted) {
                                        amt_ok = true;
                                    } else if (mtotal == 5 && shift_amt == mtail[0] && ir->ops[shift_amt] == IR_CONVERT &&
                                               ir->types[shift_amt] == IR_64 && ir->a[shift_amt] == shifted &&
                                               use_counts[shift_amt] == 1) {
                                        amt_ok = true;
                                    }
                                    bool uses_ok = (sub_val == IR_NO_VALUE || use_counts[sub_val] == 2) &&
                                                   (conv_val == IR_NO_VALUE || use_counts[conv_val] == (sub_val != IR_NO_VALUE ? 1u : 2u));
                                    if (amt_ok && uses_ok) {
                                        u32 cnt = 0;
                                        for (u64 k = 0; k <= span_val; k++) {
                                            if (((mask >> k) & 1ULL) != 0) {
                                                out->constants[cnt++] = (i64)((u64)base + k);
                                            }
                                        }
                                        if (cnt > 0) {
                                            out->value = cur_val;
                                            out->taken = ir->b[mbr];
                                            out->next = f;
                                            out->aux_block = t;
                                            out->tail_start = tail_indices[got - used_tail];
                                            out->or_def = IR_NO_VALUE;
                                            out->or_used = IR_NO_VALUE;
                                            out->const_count = cnt;
                                            matched_mask = true;
                                            result = true;
                                        }
                                    }
                                }
                            }
                        }
                        // Otherwise plain folded unsigned range `u64(x - base) <= span`.
                        if (!matched_mask &&
                            (sub_val == IR_NO_VALUE || use_counts[sub_val] == 1) &&
                            (conv_val == IR_NO_VALUE || use_counts[conv_val] == 1)) {
                            u32 cnt = (u32)(span_val + 1);
                            out->value = cur_val;
                            out->taken = t;
                            out->next = f;
                            out->aux_block = NO_BLOCK;
                            out->tail_start = tail_indices[got - used_tail];
                            out->or_def = IR_NO_VALUE;
                            out->or_used = IR_NO_VALUE;
                            out->const_count = cnt;
                            for (u32 k = 0; k < cnt; k++) out->constants[k] = (i64)((u64)base + k);
                            result = true;
                        }
                    }
                }
            }
        }
    }
    return result;
}

static bool switch_next_predecessors_match(Ir *ir, u32 next_block, u32 cur_block, u32 aux_block) {
    U32_Array *preds = &ir->block_predecessors[next_block];
    bool result = false;
    if (aux_block == NO_BLOCK) {
        result = preds->count == 1 && preds->items[0] == cur_block;
    } else {
        result = preds->count == 2 &&
                 ((preds->items[0] == cur_block && preds->items[1] == aux_block) ||
                  (preds->items[0] == aux_block && preds->items[1] == cur_block));
    }
    return result;
}

// The dense switches (release): a chain of at least 4 constant cases and at least
// 2 distinct case targets on one integer/enum value, whose constants span at most
// 3 times their count (up to 4096 table slots).
static void switches_find(Generator *g, const u32 *use_counts, Arena *arena) {
    Ir *ir = g->ir;
    g->switch_places = ARENA_PUSH_ARRAY(arena, u32, ir->block_count + 1);
    g->switch_links = ARENA_PUSH_ARRAY(arena, u8, ir->block_count + 1);
    g->switches = (U32_Array){0};
    for (u32 b = 0; b < ir->block_count; b++) g->switch_places[b] = IR_NO_VALUE;
    Temp scratch = scratch_begin(&arena, 1);
    u32 max_entries = 4096;
    u32 *cases = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, max_entries);
    i64 *constants = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, i64, max_entries);
    u32 *consumed = ARENA_PUSH_ARRAY_UNINITIALIZED(scratch.arena, u32, ir->block_count + 1);
    u8 *in_chain = ARENA_PUSH_ARRAY(scratch.arena, u8, ir->block_count + 1);
    for (u32 i = 0; i < g->order_count; i++) {
        u32 head = g->order[i];
        if (g->switch_links[head]) continue;
        Switch_Link head_link;
        if (!switch_link_parse(g, head, use_counts, false, &head_link)) continue;
        u32 value = head_link.value;
        // Skip blocks that are continuations of an earlier switch link on the same value.
        bool inner = false;
        U32_Array *predecessors = &ir->block_predecessors[head];
        Switch_Link probe_head;
        if ((g->hole_load_counts == NULL || g->hole_load_counts[head] == 0) &&
            switch_link_parse(g, head, use_counts, true, &probe_head) && probe_head.value == value) {
            if (predecessors->count == 1) {
                Switch_Link prev_link;
                if (switch_link_parse(g, predecessors->items[0], use_counts, false, &prev_link) &&
                    prev_link.value == value && prev_link.aux_block == NO_BLOCK && prev_link.next == head) {
                    inner = true;
                }
            } else if (predecessors->count == 2) {
                for (u32 p = 0; p < 2 && !inner; p++) {
                    u32 p_blk = predecessors->items[p];
                    u32 other_blk = predecessors->items[1 - p];
                    Switch_Link prev_link;
                    if (switch_link_parse(g, p_blk, use_counts, false, &prev_link) &&
                        prev_link.value == value && prev_link.aux_block == other_blk && prev_link.next == head) {
                        inner = true;
                    }
                }
            }
        }
        if (inner) continue;

        u32 count = 0;
        u32 consumed_count = 0;
        u32 cur_block = head;
        Switch_Link cur = head_link;
        u32 fallback = cur.next;
        u32 or_defs[64];
        u32 or_def_uses[64];
        u32 or_def_count = 0;
        bool or_overflow = false;
        in_chain[head] = 1;
        bool more = true;
        while (more) {
            for (u32 c = 0; c < cur.const_count && count < max_entries; c++) {
                cases[count] = cur.taken;
                constants[count] = cur.constants[c];
                count++;
            }
            if (cur.or_def != IR_NO_VALUE) {
                if (or_def_count < 64) {
                    or_defs[or_def_count] = cur.or_def;
                    or_def_uses[or_def_count] = 0;
                    or_def_count++;
                } else {
                    or_overflow = true;
                }
            }
            if (cur.or_used != IR_NO_VALUE) {
                for (u32 oi = 0; oi < or_def_count; oi++) {
                    if (or_defs[oi] == cur.or_used) or_def_uses[oi]++;
                }
            }
            if (cur.aux_block != NO_BLOCK) {
                consumed[consumed_count++] = cur.aux_block;
                in_chain[cur.aux_block] = 1;
            }
            fallback = cur.next;
            Switch_Link next_link;
            bool can_follow = !or_overflow && count < max_entries && cur.next < ir->block_count && !in_chain[cur.next] &&
                              !g->switch_links[cur.next] &&
                              switch_next_predecessors_match(ir, cur.next, cur_block, cur.aux_block) &&
                              (g->hole_load_counts == NULL || g->hole_load_counts[cur.next] == 0) &&
                              switch_link_parse(g, cur.next, use_counts, true, &next_link) &&
                              next_link.value == value && count + next_link.const_count <= max_entries;
            if (can_follow) {
                consumed[consumed_count++] = cur.next;
                in_chain[cur.next] = 1;
                cur_block = cur.next;
                cur = next_link;
            } else {
                more = false;
            }
        }
        in_chain[head] = 0;
        for (u32 k = 0; k < consumed_count; k++) in_chain[consumed[k]] = 0;

        // Every IR_OR defined inside a consumed block must have all its uses inside this switch.
        bool or_escapes = or_overflow;
        u32 head_tail_start = head_link.tail_start;
        for (u32 oi = 0; oi < or_def_count && !or_escapes; oi++) {
            if (or_def_uses[oi] < use_counts[or_defs[oi]]) {
                if (or_defs[oi] == head_link.or_def) {
                    // Keep the IR_OR emitted in head if an outside block reads it.
                    head_tail_start++;
                } else {
                    or_escapes = true;
                }
            }
        }
        if (or_escapes) continue;

        bool has_two_targets = false;
        for (u32 c = 1; c < count && !has_two_targets; c++) {
            if (cases[c] != cases[0]) has_two_targets = true;
        }
        if (!has_two_targets || count < 4) continue;

        // Compute tightest span (signed range first, unsigned fallback for u64 crossing 2^63).
        i64 s_least = constants[0];
        i64 s_most = constants[0];
        u64 u_least = (u64)constants[0];
        u64 u_most = (u64)constants[0];
        for (u32 c = 1; c < count; c++) {
            if (constants[c] < s_least) s_least = constants[c];
            if (constants[c] > s_most) s_most = constants[c];
            if ((u64)constants[c] < u_least) u_least = (u64)constants[c];
            if ((u64)constants[c] > u_most) u_most = (u64)constants[c];
        }
        u64 s_diff = (u64)s_most - (u64)s_least;
        u64 u_diff = u_most - u_least;
        i64 least = s_diff <= u_diff ? s_least : (i64)u_least;
        u64 diff = s_diff <= u_diff ? s_diff : u_diff;
        if (diff >= max_entries) continue;
        u64 span = diff + 1;
        bool dense = span <= 3 * (u64)count;
        if (!dense) continue;

        for (u32 k = 0; k < consumed_count; k++) g->switch_links[consumed[k]] = 1;
        g->switch_places[head] = g->switches.count;
        u32_array_push(arena, &g->switches, value);
        u32_array_push(arena, &g->switches, (u32)(u64)least);
        u32_array_push(arena, &g->switches, (u32)((u64)least >> 32));
        u32_array_push(arena, &g->switches, (u32)span);
        u32_array_push(arena, &g->switches, fallback);
        u32_array_push(arena, &g->switches, head_tail_start);
        u32 first = g->switches.count;
        for (u64 s = 0; s < span; s++) u32_array_push(arena, &g->switches, fallback);
        for (u32 c = count; c-- > 0;) g->switches.items[first + (u32)((u64)constants[c] - (u64)least)] = cases[c];
    }
    scratch_end(scratch);
}

// The dispatch of a dense switch.
static void switch_emit(Generator *g, u32 place) {
    Emitter *e = g->e;
    u32 value = g->switches.items[place];
    i64 least = (i64)((u64)g->switches.items[place + 1] | ((u64)g->switches.items[place + 2] << 32));
    u32 span = g->switches.items[place + 3];
    u32 fallback = g->switches.items[place + 4];
    u8 idx = RAX;
    if (least == 0) {
        u8 r = x64_register_of(g, value);
        if (r != NO_REGISTER && r != RCX && r != RSP) idx = r;
    }
    if (idx == RAX) {
        x64_load_value(g, RAX, value);
        if (least != 0) {
            if (least >= (-2147483647LL - 1) && least <= 2147483647LL) {
                x64_register_immediate(e, 5, RAX, (i32)least);           // sub rax, least
            } else {
                x64_move_constant(e, RCX, least);
                x64_register_register(e, 0x29, RAX, RCX);               // sub rax, rcx
            }
        }
    }
    x64_register_immediate(e, 7, idx, (i32)(span - 1));                 // cmp idx, span - 1
    jump_if(g, CONDITION_ABOVE, fallback);
    x64_rex(e, true, RCX, 0, 0, false);                                 // lea rcx, [rip + table]
    x64_emit(e, 0x8D);
    x64_emit(e, (u8)(0x05 | ((RCX & 7) << 3)));
    u32 lea_at = x64_code_offset(e);
    x64_emit_u32(e, 0);
    // movsxd rax, dword [rcx + idx * 4]
    x64_rex(e, true, RAX, idx, RCX, false);
    x64_emit(e, 0x63);
    x64_emit(e, 0x04);
    x64_emit(e, (u8)(0x80 | ((idx & 7) << 3) | (RCX & 7)));
    x64_register_register(e, 0x01, RAX, RCX);                           // add rax, rcx
    x64_emit(e, 0xFF); x64_emit(e, 0xE0);                               // jmp rax
    while ((x64_code_offset(e) - g->procedure_start) % 4 != 0) x64_emit(e, 0xCC);
    u32 table = x64_code_offset(e);
    x64_write_u32_at(x64_code_at(e, lea_at), table - (lea_at + 4));
    for (u32 s = 0; s < span; s++) {
        patch_based(g, x64_code_offset(e), g->switches.items[place + 6 + s], table);
        x64_emit_u32(e, 0);
    }
}

// Whether the end of the block being emitted reaches the block with no jump.
static bool falls_to(Generator *g, u32 block) {
    block = block_forward(g, block);
    u32 at = block < g->ir->block_count ? g->order_index[block] : NO_BLOCK;
    return at != NO_BLOCK && at >= g->fall_first && at <= g->fall_last;
}

// Emit fused 64-bit carry-chain operations (adc 0, setb without cmp, adc b_hi).
static void emit_carry_fused(Generator *g, u32 v, u8 kind) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    if (kind == 4) {
        u8 d = x64_result_register(g, v);
        x64_rex(e, false, 0, 0, d, d >= 4);
        x64_emit(e, 0x0F);
        x64_emit(e, 0x92);
        x64_emit(e, (u8)(0xC0 | (d & 7)));
        x64_canonical(e, d, IR_U8);
        x64_store_value(g, v, d);
    } else if (kind == 3) {
        u32 other = g->carry_fused[ir->a[v]] == 2 ? ir->b[v] : ir->a[v];
        u8 d = x64_result_register(g, v);
        x64_load_keeping_flags(g, d, other);
        x64_register_immediate(e, 2, d, 0); // adc d, 0
        x64_store_value(g, v, d);
    } else if (kind == 6) {
        u32 hsum = g->carry_fused[ir->a[v]] == 5 ? ir->a[v] : ir->b[v];
        u32 ha = ir->a[hsum];
        u32 hb = ir->b[hsum];
        u8 d = x64_result_register(g, v);
        i32 imm;
        if ((x64_register_of(g, hb) == d && x64_register_of(g, ha) != d) ||
            (x64_immediate_of(ir, ha, &imm) && !x64_immediate_of(ir, hb, &imm))) {
            u32 swapped = ha;
            ha = hb;
            hb = swapped;
        }
        bool hb_imm = x64_immediate_of(ir, hb, &imm);
        Ir_Op hb_op = (Ir_Op)ir->ops[hb];
        bool hb_frame = !hb_imm && x64_register_of(g, hb) == NO_REGISTER && g->locations[hb].offset != 0 &&
                        hb_op != IR_CONSTANT && hb_op != IR_SLOT && hb_op != IR_DATA && hb_op != IR_PROCEDURE;
        u8 rb = NO_REGISTER;
        if (hb_frame && g->rax_value == hb && d != RAX) {
            hb_frame = false;
            rb = RAX;
        }
        if (!hb_imm && !hb_frame && rb == NO_REGISTER) {
            rb = x64_register_of(g, hb);
            if (rb == NO_REGISTER || (rb == d && ha != hb)) {
                x64_load_keeping_flags(g, RCX, hb);
                rb = RCX;
            }
        }
        x64_load_keeping_flags(g, d, ha);
        if (hb_frame) {
            x64_rex(e, true, d, 0, RBP, false);
            x64_emit(e, 0x13); // adc d, [rbp + off]
            x64_memory_operand(e, d, RBP, g->locations[hb].offset);
        } else if (hb_imm) {
            x64_register_immediate(e, 2, d, imm); // adc d, imm
        } else {
            x64_register_register(e, 0x11, d, rb); // adc d, rb
        }
        x64_store_value(g, v, d);
    }
}

static void emit_instruction(Generator *g, u32 v, u32 next_block) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Ir_Op op = (Ir_Op)ir->ops[v];
    Ir_Type type = (Ir_Type)ir->types[v];
    bool is_signed = (ir->b2[v] & 1) != 0;
    if (g->carry_fused != NULL && g->carry_fused[v] >= 1 && g->carry_fused[v] <= 6) {
        emit_carry_fused(g, v, g->carry_fused[v]);
        op = IR_NOP;
    }
    bool float_operands = ((op >= IR_ADD && op <= IR_GREATER_EQUAL) || op == IR_FLOAT_MIN || op == IR_FLOAT_MAX) &&
                          ir->a[v] != IR_NO_VALUE && ir_type_is_float((Ir_Type)ir->types[ir->a[v]]);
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
    case IR_SLOT_END:
    case IR_DATA:
    case IR_PROCEDURE:
    case IR_FLOAT_MIN:
    case IR_FLOAT_MAX:
        break;
    case IR_CONTEXT:
        x64_store_value(g, v, R15);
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
        x64_emit(e, 0x0F); x64_emit(e, 0x31);
        x64_emit(e, 0x48); x64_emit(e, 0xC1); x64_emit(e, 0xE2); x64_emit(e, 32);
        x64_register_register(e, 0x09, RAX, RDX);
        x64_store_value(g, v, RAX);
        break;
    case IR_XGETBV:
        x64_load_value(g, RCX, ir->a[v]);
        x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xD0);
        x64_canonical(e, RAX, IR_U32);
        x64_store_value(g, v, RAX);
        break;
    case IR_RDRAND:
    case IR_RDSEED:
        x64_emit(e, 0x48); x64_emit(e, 0x0F); x64_emit(e, 0xC7); x64_emit(e, op == IR_RDRAND ? 0xF0 : 0xF8);
        x64_emit(e, 0x0F); x64_emit(e, 0x92); x64_emit(e, 0xC2);
        x64_emit(e, 0x0F); x64_emit(e, 0xB6); x64_emit(e, 0xD2);
        x64_store_value(g, v, RAX);
        break;
    case IR_CPUID:
        x64_load_value(g, RAX, ir->a[v]);
        x64_load_value(g, RCX, ir->b[v]);
        x64_emit(e, 0x53);
        x64_emit(e, 0x0F); x64_emit(e, 0xA2);
        x64_emit(e, 0x41); x64_emit(e, 0x89); x64_emit(e, 0xD2);
        x64_emit(e, 0x89); x64_emit(e, 0xDA);
        x64_emit(e, 0x5B);
        x64_canonical(e, RAX, IR_U32);
        x64_store_value(g, v, RAX);
        break;
    case IR_BREAKPOINT:
        x64_emit(e, 0xCC);
        break;
    case IR_HOST: {
        if (g->host_trampoline == NULL) {
            x64_emit(e, 0x0F);
            x64_emit(e, 0x0B);
        } else {
            u32 list = ir->c[v];
            u32 count = list == IR_NO_VALUE ? 0 : ir->extra.items[list];
            if (g->release) x64_crossing_save(g, v, false);
            // 96 bytes (16-byte aligned): [rsp+0..31] Win64 shadow space,
            // [rsp+32..95] up to 8 i64 arguments for native_host_trampoline.
            x64_rex(e, true, 0, 0, RSP, false);
            x64_emit(e, 0x83);
            x64_emit(e, (u8)(0xE8 | (RSP & 7)));
            x64_emit(e, 96);
            for (u32 i = 0; i < count && i < 8; i++) {
                x64_load_value(g, R11, ir->extra.items[list + 1 + i]);
                x64_rex(e, true, R11, 0, RSP, false);
                x64_emit(e, 0x89);
                x64_memory_operand(e, R11, RSP, (i32)(32 + i * 8));
            }
#if defined(_WIN32)
            x64_move_constant(e, RCX, (i64)(u64)g->host_interpreter);
            x64_move_constant(e, RDX, (i64)(u64)ir->a[v]);
            x64_rex(e, true, R8, 0, RSP, false);
            x64_emit(e, 0x8D);
            x64_memory_operand(e, R8, RSP, 32);
            x64_move_constant(e, R9, (i64)(u64)g->current_procedure);
#else
            x64_move_constant(e, RDI, (i64)(u64)g->host_interpreter);
            x64_move_constant(e, RSI, (i64)(u64)ir->a[v]);
            x64_rex(e, true, RDX, 0, RSP, false);
            x64_emit(e, 0x8D);
            x64_memory_operand(e, RDX, RSP, 32);
            x64_move_constant(e, RCX, (i64)(u64)g->current_procedure);
#endif
            x64_move_constant(e, RAX, (i64)(u64)g->host_trampoline);
            x64_emit(e, 0xFF);
            x64_emit(e, 0xD0); // call rax
            x64_rex(e, true, 0, 0, RSP, false);
            x64_emit(e, 0x83);
            x64_emit(e, (u8)(0xC0 | (RSP & 7)));
            x64_emit(e, 96);
            x64_store_value(g, v, RAX);
            if (g->release) x64_crossing_save(g, v, true);
        }
        break;
    }
    case IR_SYSCALL: {
        static const u8 registers[7] = {RAX, RDI, RSI, RDX, R10, R8, R9};
        u32 list = ir->c[v];
        u32 count = ir->extra.items[list];
        if (g->release) x64_crossing_save(g, v, false);
        for (u32 i = 0; i < count; i++) {
            x64_load_value(g, R11, ir->extra.items[list + 1 + i]);
            x64_emit(e, 0x41);
            x64_emit(e, 0x53);
        }
        for (u32 i = count; i > 0; i--) {
            u8 reg = registers[i - 1];
            if (reg >= 8) x64_emit(e, 0x41);
            x64_emit(e, (u8)(0x58 | (reg & 7)));
        }
        x64_emit(e, 0x0F);
        x64_emit(e, 0x05);
        x64_store_value(g, v, RAX);
        if (g->release) x64_crossing_save(g, v, true);
        break;
    }
    case IR_SET_CONTEXT:
        x64_load_value(g, R15, ir->a[v]);
        break;
    case IR_ADD:
    case IR_SUBTRACT:
    case IR_AND:
    case IR_OR:
    case IR_XOR:
    case IR_MULTIPLY: {
        if (op == IR_AND && g->folded_tests != NULL && g->folded_tests[v] != 0) break;
        if (op == IR_MULTIPLY && g->folded_shifts != NULL && g->folded_shifts[v] != 0) break;
        // Fuse adjacent 64-bit multiply + multiply_high on identical operands into one mul.
        u32 next = g->following;
        if (op == IR_MULTIPLY && g->release && type == IR_64 && next != IR_NO_VALUE && ir->ops[next] == IR_MULTIPLY_HIGH &&
            ((ir->a[next] == ir->a[v] && ir->b[next] == ir->b[v]) || (ir->a[next] == ir->b[v] && ir->b[next] == ir->a[v])) &&
            x64_register_of(g, v) != RDX) {
            u32 ma = ir->a[v];
            u32 mb = ir->b[v];
            bool ma_folded = g->folded_loads != NULL && g->folded_loads[ma];
            bool mb_folded = g->folded_loads != NULL && g->folded_loads[mb];
            if (ma_folded && !mb_folded) {
                u32 swapped = ma;
                ma = mb;
                mb = swapped;
                mb_folded = true;
            }
            if (mb_folded) {
                Memory m = x64_memory_of(g, mb);
                if (m.base == RAX) {
                    x64_move(e, RCX, RAX);
                    m.base = RCX;
                }
                x64_load_value(g, RAX, ma);
                x64_memory_rex(e, true, 4, m, false);
                x64_emit(e, 0xF7);
                x64_memory_at(e, 4, m);
            } else {
                x64_load_value(g, RAX, ma);
                u8 rb = x64_operand_register(g, mb, RCX);
                x64_rex(e, true, 0, 0, rb, false);
                x64_emit(e, 0xF7);
                x64_emit(e, (u8)(0xE0 | (rb & 7)));
            }
            x64_store_value(g, v, RAX);
            x64_store_value(g, next, RDX);
            g->fused_mul_high = next;
            break;
        }
        u32 a = ir->a[v];
        u32 b = ir->b[v];
        u8 d = x64_result_register(g, v);
        bool wide = !(g->release && type == IR_U32);
        // Folded shift/mul + add -> 3-address lea (or 2-lea for factored scales 6/10/12/18/20/24/36/40/72).
        if (op == IR_ADD && g->folded_shifts != NULL && (g->folded_shifts[a] != 0 || g->folded_shifts[b] != 0)) {
            u32 sh = g->folded_shifts[a] != 0 ? a : b;
            u32 other = g->folded_shifts[a] != 0 ? b : a;
            u32 idx = ir->a[sh];
            u8 ri = x64_register_of(g, idx);
            u8 rb = x64_register_of(g, other);
            if (ri == NO_REGISTER) {
                x64_load_value(g, RCX, idx);
                ri = RCX;
            }
            if (rb == NO_REGISTER) {
                x64_load_value(g, RAX, other);
                rb = RAX;
            }
            u8 code = g->folded_shifts[sh];
            u8 a_scale = code >> 4;
            u8 b_scale = code & 0xF;
            if (a_scale != 0) {
                u8 tmp = rb != RCX ? RCX : RAX;
                Memory m1 = {ri, ri, a_scale, 0};
                x64_memory_rex(e, wide, tmp, m1, false);
                x64_emit(e, 0x8D);
                x64_memory_at(e, tmp, m1);
                ri = tmp;
            }
            Memory m = {rb, ri, b_scale, 0};
            x64_memory_rex(e, wide, d, m, false);
            x64_emit(e, 0x8D);
            x64_memory_at(e, d, m);
            x64_store_value(g, v, d);
            break;
        }
        i32 immediate;
        bool commutes = op != IR_SUBTRACT;
        bool a_folded = g->folded_loads != NULL && g->folded_loads[a];
        bool b_folded = g->folded_loads != NULL && g->folded_loads[b];
        if (commutes && a_folded && !b_folded) {
            u32 swapped = a;
            a = b;
            b = swapped;
            a_folded = false;
            b_folded = true;
        }
        if (b_folded) {
            Memory m = x64_memory_of(g, b);
            u8 target = (d == RAX || d == m.base || d == m.index) ? RCX : d;
            x64_load_value(g, target, a);
            x64_memory_rex(e, wide, target, m, false);
            if (op == IR_MULTIPLY) {
                x64_emit(e, 0x0F);
                x64_emit(e, 0xAF);
            } else {
                x64_emit(e, op == IR_ADD ? 0x03 : op == IR_SUBTRACT ? 0x2B : op == IR_AND ? 0x23 : op == IR_OR ? 0x0B : 0x33);
            }
            x64_memory_at(e, target, m);
            if (target != d) x64_move(e, d, target);
            if (wide) x64_canonical(e, d, type);
            x64_store_value(g, v, d);
            break;
        }
        if (commutes && ((x64_register_of(g, b) == d && x64_register_of(g, a) != d) || (x64_immediate_of(ir, a, &immediate) && !x64_immediate_of(ir, b, &immediate)))) {
            u32 swapped = a;
            a = b;
            b = swapped;
        }
        bool b_immediate = x64_immediate_of(ir, b, &immediate);
        bool can_lea = g->release && (type == IR_64 || type == IR_U32) && (g->carry_fused == NULL || g->carry_fused[v] == 0);
        if (can_lea && op == IR_MULTIPLY && b_immediate && (immediate == 3 || immediate == 5 || immediate == 9)) {
            u8 ra = x64_operand_register(g, a, d);
            Memory m = {ra, ra, (u8)(immediate == 3 ? 1 : immediate == 5 ? 2 : 3), 0};
            x64_memory_rex(e, wide, d, m, false);
            x64_emit(e, 0x8D);
            x64_memory_at(e, d, m);
            x64_store_value(g, v, d);
            break;
        }
        if (can_lea && op == IR_MULTIPLY && b_immediate && (immediate == 6 || immediate == 10)) {
            u8 ra = x64_operand_register(g, a, d);
            Memory m = {ra, ra, (u8)(immediate == 6 ? 1 : 2), 0};
            x64_memory_rex(e, wide, d, m, false);
            x64_emit(e, 0x8D);
            x64_memory_at(e, d, m);
            x64_rex(e, wide, d, 0, d, false);
            x64_emit(e, 0x01);
            x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (d & 7)));
            x64_store_value(g, v, d);
            break;
        }
        if (can_lea && (op == IR_ADD || op == IR_SUBTRACT) && b_immediate && (op == IR_ADD || immediate != (-2147483647 - 1))) {
            u8 ra = x64_register_of(g, a);
            if (ra != NO_REGISTER && d != ra) {
                Memory m = {ra, NO_REGISTER, 0, op == IR_ADD ? immediate : -immediate};
                x64_memory_rex(e, wide, d, m, false);
                x64_emit(e, 0x8D);
                x64_memory_at(e, d, m);
                x64_store_value(g, v, d);
                break;
            }
        }
        if (can_lea && op == IR_ADD && !b_immediate) {
            u8 ra = x64_register_of(g, a);
            u8 rb_reg = x64_register_of(g, b);
            if (ra != NO_REGISTER && rb_reg != NO_REGISTER && d != ra && d != rb_reg) {
                Memory m = {ra, rb_reg, 0, 0};
                x64_memory_rex(e, wide, d, m, false);
                x64_emit(e, 0x8D);
                x64_memory_at(e, d, m);
                x64_store_value(g, v, d);
                break;
            }
        }
        u8 rb = NO_REGISTER;
        Ir_Op b_op = (Ir_Op)ir->ops[b];
        bool b_in_frame = g->release && !b_immediate && x64_register_of(g, b) == NO_REGISTER && g->locations[b].offset != 0 &&
                          b_op != IR_CONSTANT && b_op != IR_SLOT && b_op != IR_DATA && b_op != IR_PROCEDURE;
        if (b_in_frame && g->rax_value == b && d != RAX) {
            b_in_frame = false;
            rb = RAX;
        }
        if (!b_immediate && !b_in_frame && rb == NO_REGISTER) {
            rb = x64_register_of(g, b);
            if (rb == NO_REGISTER || (rb == d && a != b)) {
                x64_load_value(g, RCX, b);
                rb = RCX;
            }
        }
        x64_load_value(g, d, a);
        if (b_in_frame) {
            x64_rex(e, wide, d, 0, RBP, false);
            if (op == IR_MULTIPLY) {
                x64_emit(e, 0x0F);
                x64_emit(e, 0xAF);
            } else {
                x64_emit(e, op == IR_ADD ? 0x03 : op == IR_SUBTRACT ? 0x2B : op == IR_AND ? 0x23 : op == IR_OR ? 0x0B : 0x33);
            }
            x64_memory_operand(e, d, RBP, g->locations[b].offset);
        } else if (g->release && op == IR_MULTIPLY && b_immediate && immediate > 0 && (immediate & (immediate - 1)) == 0) {
            u8 exponent = 0;
            while (((i32)1 << exponent) != immediate) exponent++;
            if (exponent > 0) {
                x64_rex(e, wide, 0, 0, d, false);
                x64_emit(e, 0xC1);
                x64_emit(e, (u8)(0xE0 | (d & 7)));
                x64_emit(e, exponent);
            }
        } else if (op == IR_MULTIPLY && b_immediate) {
            x64_rex(e, wide, d, 0, d, false);
            x64_emit(e, 0x69);
            x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (d & 7)));
            x64_emit_u32(e, (u32)immediate);
        } else if (op == IR_MULTIPLY) {
            x64_rex(e, wide, d, 0, rb, false);
            x64_emit(e, 0x0F);
            x64_emit(e, 0xAF);
            x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (rb & 7)));
        } else if (b_immediate) {
            u8 extension = op == IR_ADD ? 0 : op == IR_SUBTRACT ? 5 : op == IR_AND ? 4 : op == IR_OR ? 1 : 6;
            x64_register_immediate_sized(e, wide, extension, d, immediate);
        } else {
            u8 opcode = op == IR_ADD ? 0x01 : op == IR_SUBTRACT ? 0x29 : op == IR_AND ? 0x21 : op == IR_OR ? 0x09 : 0x31;
            x64_register_register_sized(e, wide, opcode, d, rb);
        }
        bool narrow_bitwise_clean = false;
        if (g->release && (op == IR_AND || op == IR_OR || op == IR_XOR) && (type == IR_U8 || type == IR_U16)) {
            u64 limit = type == IR_U8 ? 0xFFULL : 0xFFFFULL;
            bool a_clean = ir->ops[a] == IR_CONSTANT ? (u64)ir->constants[a] <= limit : ir->types[a] == (u8)type;
            bool b_clean = ir->ops[b] == IR_CONSTANT ? (u64)ir->constants[b] <= limit : ir->types[b] == (u8)type;
            narrow_bitwise_clean = a_clean && b_clean;
        }
        if (wide && !narrow_bitwise_clean) x64_canonical(e, d, type);
        x64_store_value(g, v, d);
        break;
    }
    case IR_VECTOR_LOAD:
        if (g->release) {
            Memory m = x64_memory_of(g, v);
            u8 d = x64_is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : 0;
            x64_sse_memory_operand(e, 0xF3, 0x6F, d, m);
            x64_vector_to(g, g->locations[v], d);
        } else {
            x64_load_value(g, RAX, ir->a[v]);
            x64_sse_memory(e, 0xF3, 0x6F, 0, RAX);
            x64_vector_to(g, g->locations[v], 0);
        }
        break;
    case IR_VECTOR_STORE:
        if (g->release) {
            u8 source = x64_vector_operand(g, ir->b[v], 0);
            Memory m = x64_memory_of(g, v);
            x64_sse_memory_operand(e, 0xF3, 0x7F, source, m);
        } else {
            x64_load_value(g, RAX, ir->a[v]);
            x64_sse_memory(e, 0xF3, 0x7F, x64_vector_operand(g, ir->b[v], 0), RAX);
        }
        break;
    case IR_VECTOR_VALUE: {
        Vector_Op operation = (Vector_Op)ir->b2[v];
        bool shift = operation == VECTOR_SHIFT_LEFT || operation == VECTOR_SHIFT_RIGHT;
        bool swap = operation == VECTOR_AND_NOT;
        u32 a = ir->a[v];
        u32 b = ir->b[v];
        u8 d = g->release && x64_is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : NO_REGISTER;
        bool commutes = operation == VECTOR_ADD || operation == VECTOR_MULTIPLY || operation == VECTOR_AND || operation == VECTOR_OR || operation == VECTOR_XOR || operation == VECTOR_EQUAL;
        bool b_in_d = !shift && d != NO_REGISTER && ir->ops[b] != IR_CONSTANT && g->locations[b].reg == XMM0 + d && a != b;
        if (b_in_d && commutes) {
            a = ir->b[v];
            b = ir->a[v];
            b_in_d = false;
        }
        if (shift) {
            u8 target = d != NO_REGISTER ? d : 0;
            x64_vector_load(g, target, a);
            x64_vector_shift(g, target, (Ir_Type)ir->c[v], operation, b);
            if (d == NO_REGISTER) x64_vector_to(g, g->locations[v], 0);
        } else if (d != NO_REGISTER && !swap && !b_in_d) {
            u8 source = x64_vector_operand(g, b, 1);
            x64_vector_load(g, d, a);
            x64_sse_registers(e, x64_vector_prefix((Ir_Type)ir->c[v]), x64_vector_opcode((Ir_Type)ir->c[v], operation), d, source);
            if (operation == VECTOR_EQUAL) {
                // Convert pcmpeqb 0xFF/0x00 mask to canonical 0x01/0x00 bool lanes via 0 - mask.
                x64_sse_registers(e, 0x66, 0xEF, 1, 1);
                x64_sse_registers(e, 0x66, 0xF8, 1, d);
                x64_move(e, (u8)(XMM0 + d), (u8)(XMM0 + 1));
            }
        } else {
            x64_vector_load(g, 0, swap ? ir->b[v] : ir->a[v]);
            u8 source = x64_vector_operand(g, swap ? ir->a[v] : ir->b[v], 1);
            x64_sse_registers(e, x64_vector_prefix((Ir_Type)ir->c[v]), x64_vector_opcode((Ir_Type)ir->c[v], operation), 0, source);
            if (operation == VECTOR_EQUAL) {
                x64_sse_registers(e, 0x66, 0xEF, 1, 1);
                x64_sse_registers(e, 0x66, 0xF8, 1, 0);
                x64_vector_to(g, g->locations[v], 1);
            } else {
                x64_vector_to(g, g->locations[v], 0);
            }
        }
        break;
    }
    case IR_VECTOR_PAIR: {
        u8 d = x64_is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : 0;
        bool b_in_d = ir->ops[ir->b[v]] != IR_CONSTANT && g->locations[ir->b[v]].reg == XMM0 + d && ir->a[v] != ir->b[v];
        if (b_in_d) d = 0;
        u8 source = x64_float_operand(g, ir->b[v], 1);
        x64_load_float(g, d, ir->a[v]);
        x64_sse_registers(e, 0x66, 0x14, d, source);
        x64_vector_to(g, g->locations[v], d);
        break;
    }
    case IR_VECTOR_BROADCAST: {
        Ir_Type lane = (Ir_Type)ir->c[v];
        u8 d = x64_is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : 0;
        if (ir_type_is_float(lane)) {
            u8 source = x64_float_operand(g, ir->a[v], 1);
            if (source != d) x64_move(e, (u8)(XMM0 + d), (u8)(XMM0 + source));
            if (lane == IR_F64) {
                x64_sse_registers(e, 0x66, 0x14, d, d);
            } else {
                x64_sse_registers(e, 0, 0xC6, d, d);
                x64_emit(e, 0);
            }
        } else {
            x64_load_value(g, RAX, ir->a[v]);
            x64_move_to_xmm(e, d, RAX);
            x64_sse_registers(e, 0x66, 0x70, d, d);
            x64_emit(e, lane == IR_64 ? 0x44 : 0x00);
        }
        x64_vector_to(g, g->locations[v], d);
        break;
    }
    case IR_VECTOR_EXTRACT: {
        u64 size = ir_size(type);
        u32 lane = ir->c[v];
        if (g->release && type == IR_F64) {
            u8 d = x64_is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : 0;
            u8 source = x64_vector_operand(g, ir->a[v], 1);
            if (source != d) x64_move(e, (u8)(XMM0 + d), (u8)(XMM0 + source));
            if (lane == 1) x64_sse_registers(e, 0x66, 0x15, d, d);
            if (!x64_is_xmm(g->locations[v].reg)) x64_store_float(g, v, d);
            break;
        }
        if (g->release && type == IR_F32) {
            u8 d = x64_is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : 0;
            u8 source = x64_vector_operand(g, ir->a[v], 1);
            if (lane == 0) {
                if (source != d) x64_move(e, (u8)(XMM0 + d), (u8)(XMM0 + source));
            } else {
                x64_sse_registers(e, 0x66, 0x70, d, source);
                x64_emit(e, (u8)lane);
            }
            if (!x64_is_xmm(g->locations[v].reg)) x64_store_float(g, v, d);
            break;
        }
        // Keep lane extraction in SSE2 registers to avoid store-forwarding stalls.
        u8 source = x64_vector_operand(g, ir->a[v], 0);
        if (size == 1) {
            x64_sse_registers(e, 0x66, 0xC5, RAX, source); // pextrw eax, xmm, lane/2
            x64_emit(e, (u8)(lane >> 1));
            if ((lane & 1) != 0) { x64_emit(e, 0xC1); x64_emit(e, 0xE8); x64_emit(e, 8); } // shr eax, 8
            x64_canonical(e, RAX, type);
        } else if (size == 2) {
            x64_sse_registers(e, 0x66, 0xC5, RAX, source); // pextrw eax, xmm, lane
            x64_emit(e, (u8)lane);
            if (type == IR_S16) x64_canonical(e, RAX, IR_S16);
        } else if (size == 4) {
            if (lane != 0) {
                x64_sse_registers(e, 0x66, 0x70, 0, source); // pshufd xmm0, xmm, lane
                x64_emit(e, (u8)lane);
                source = 0;
            }
            x64_sse_registers(e, 0x66, 0x7E, source, RAX); // movd eax, xmm
            if (type == IR_S32) x64_canonical(e, RAX, IR_S32);
        } else {
            if (lane == 1) {
                x64_sse_registers(e, 0x66, 0x70, 0, source); // pshufd xmm0, xmm, 0xEE
                x64_emit(e, 0xEE);
                source = 0;
            }
            x64_move_from_xmm(e, RAX, source); // movq rax, xmm
        }
        x64_store_value(g, v, RAX);
        break;
    }
    case IR_VECTOR_INSERT: {
        Ir_Type lane_type = (Ir_Type)ir->types[ir->b[v]];
        u64 size = ir_size(lane_type);
        u32 lane = ir->c[v];
        if (size == 1) {
            x64_sse_memory_at(e, 0xF3, 0x7F, x64_vector_operand(g, ir->a[v], 0), RBP, g->vector_scratch);
            x64_load_value(g, RAX, ir->b[v]);
            x64_memory_move(e, false, 1, RAX, RBP, g->vector_scratch + (i32)lane);
            x64_sse_memory_at(e, 0xF3, 0x6F, 0, RBP, g->vector_scratch);
            x64_vector_to(g, g->locations[v], 0);
            break;
        }
        // Load the scalar before overwriting d so an allocated float lane cannot alias d.
        u8 d = x64_is_xmm(g->locations[v].reg) ? (u8)(g->locations[v].reg - XMM0) : 0;
        if (size == 2) {
            x64_load_value(g, RAX, ir->b[v]);
            x64_vector_load(g, d, ir->a[v]);
            x64_sse_registers(e, 0x66, 0xC4, d, RAX); // pinsrw xmm_d, eax, lane
            x64_emit(e, (u8)lane);
        } else if (size == 4) {
            if (lane_type == IR_F32) {
                x64_load_float(g, 1, ir->b[v]);
                x64_sse_registers(e, 0x66, 0x7E, 1, RAX); // movd eax, xmm1
            } else {
                x64_load_value(g, RAX, ir->b[v]);
            }
            x64_vector_load(g, d, ir->a[v]);
            x64_sse_registers(e, 0x66, 0xC4, d, RAX); // pinsrw xmm_d, eax, 2*lane
            x64_emit(e, (u8)(lane * 2));
            x64_emit(e, 0xC1); x64_emit(e, 0xE8); x64_emit(e, 16); // shr eax, 16
            x64_sse_registers(e, 0x66, 0xC4, d, RAX); // pinsrw xmm_d, eax, 2*lane+1
            x64_emit(e, (u8)(lane * 2 + 1));
        } else {
            if (lane_type == IR_F64) {
                x64_load_float(g, 1, ir->b[v]);
            } else {
                x64_load_value(g, RAX, ir->b[v]);
                x64_move_to_xmm(e, 1, RAX);
            }
            x64_vector_load(g, d, ir->a[v]);
            if (lane == 0) x64_sse_registers(e, 0xF2, 0x10, d, 1); // movsd xmm_d, xmm1
            else x64_sse_registers(e, 0, 0x16, d, 1);              // movlhps xmm_d, xmm1
        }
        x64_vector_to(g, g->locations[v], d);
        break;
    }
    case IR_VECTOR: {
        Vector_Op operation = (Vector_Op)ir->b2[v];
        if (operation == VECTOR_SHIFT_LEFT || operation == VECTOR_SHIFT_RIGHT) {
            x64_load_value(g, RAX, ir->b[v]);
            x64_sse_memory(e, 0xF3, 0x6F, 0, RAX);
            x64_vector_shift(g, 0, type, operation, ir->c[v]);
            x64_load_value(g, RAX, ir->a[v]);
            x64_sse_memory(e, 0xF3, 0x7F, 0, RAX);
        } else {
            bool swap = operation == VECTOR_AND_NOT;
            x64_load_value(g, RAX, swap ? ir->c[v] : ir->b[v]);
            x64_load_value(g, RCX, swap ? ir->b[v] : ir->c[v]);
            x64_sse_memory(e, 0xF3, 0x6F, 0, RAX);
            x64_sse_memory(e, 0xF3, 0x6F, 1, RCX);
            u8 prefix = x64_vector_prefix(type);
            u8 opcode = x64_vector_opcode(type, operation);
            x64_sse_registers(e, prefix, opcode, 0, 1);
            if (operation == VECTOR_EQUAL) {
                x64_sse_registers(e, 0x66, 0xEF, 1, 1);
                x64_sse_registers(e, 0x66, 0xF8, 1, 0);
                x64_move(e, XMM0, (u8)(XMM0 + 1));
            }
            x64_load_value(g, RAX, ir->a[v]);
            x64_sse_memory(e, 0xF3, 0x7F, 0, RAX);
        }
        break;
    }
    case IR_VECTOR_MASK: {
        u8 src;
        if (ir->b2[v] == 0) {
            x64_load_value(g, RAX, ir->a[v]);
            x64_sse_memory(e, 0xF3, 0x6F, 0, RAX);
            src = 0;
        } else {
            src = x64_vector_operand(g, ir->a[v], 0);
        }
        u8 d = x64_result_register(g, v);
        if (ir->c[v] != 0) {
            // Bool lanes: mark zero bytes with pcmpeqb against zero, then invert mask.
            x64_sse_registers(e, 0x66, 0xEF, 1, 1);
            x64_sse_registers(e, 0x66, 0x74, 1, src);
            x64_sse_registers(e, 0x66, 0xD7, d, 1);
            x64_register_immediate(e, 6, d, 0xFFFF);
        } else {
            x64_sse_registers(e, 0x66, 0xD7, d, src);
        }
        x64_store_value(g, v, d);
        break;
    }
    case IR_BYTE_SWAP: {
        u32 bits = ir->c[v];
        u8 d = x64_result_register(g, v);
        x64_load_value(g, d, ir->a[v]);
        if (bits == 64) {
            x64_rex(e, true, 0, 0, d, false);
            x64_emit(e, 0x0F);
            x64_emit(e, (u8)(0xC8 | (d & 7)));
        } else if (bits == 32) {
            x64_rex(e, false, 0, 0, d, false);
            x64_emit(e, 0x0F);
            x64_emit(e, (u8)(0xC8 | (d & 7)));
        } else if (bits == 16) {
            x64_emit(e, 0x66);
            x64_rex(e, false, 0, 0, d, false);
            x64_emit(e, 0xC1);
            x64_emit(e, (u8)(0xC0 | (d & 7)));
            x64_emit(e, 8);
            x64_canonical(e, d, IR_U16);
        } else {
            x64_canonical(e, d, IR_U8);
        }
        x64_store_value(g, v, d);
        break;
    }
    case IR_CTZ: {
        u32 bits = ir->c[v];
        u8 d = x64_result_register(g, v);
        u8 src = x64_operand_register(g, ir->a[v], RAX);
        x64_move_constant(e, RCX, (i64)bits);
        x64_rex(e, true, d, 0, src, false);
        x64_emit(e, 0x0F);
        x64_emit(e, 0xBC);
        x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (src & 7)));
        x64_rex(e, true, d, 0, RCX, false);
        x64_emit(e, 0x0F);
        x64_emit(e, 0x44);
        x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (RCX & 7)));
        x64_store_value(g, v, d);
        break;
    }
    case IR_CLZ: {
        u32 bits = ir->c[v];
        u8 d = x64_result_register(g, v);
        u8 src = x64_operand_register(g, ir->a[v], RAX);
        // If src == 0, cmove loads (2 * bits - 1) so xor (bits - 1) yields bits.
        x64_move_constant(e, RCX, (i64)(bits * 2 - 1));
        x64_rex(e, true, d, 0, src, false);
        x64_emit(e, 0x0F);
        x64_emit(e, 0xBD);
        x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (src & 7)));
        x64_rex(e, true, d, 0, RCX, false);
        x64_emit(e, 0x0F);
        x64_emit(e, 0x44);
        x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (RCX & 7)));
        x64_register_immediate(e, 6, d, (i32)(bits - 1));
        x64_store_value(g, v, d);
        break;
    }
    case IR_BITCAST: {
        u32 a = ir->a[v];
        Ir_Type src_type = (Ir_Type)ir->types[a];
        bool from_float = ir_type_is_float(src_type);
        bool to_float = ir_type_is_float(type);
        if (!from_float && to_float) {
            if (x64_is_xmm(g->locations[v].reg)) {
                u8 xd = (u8)(g->locations[v].reg - XMM0);
                if (ir->ops[a] != IR_CONSTANT && ir->ops[a] != IR_SLOT && ir->ops[a] != IR_DATA && ir->ops[a] != IR_PROCEDURE &&
                    g->locations[a].reg == NO_REGISTER && g->locations[a].offset != 0 && (!g->release || g->rax_value != a)) {
                    x64_sse_frame(e, type == IR_F32 ? 0xF3 : 0xF2, 0x10, xd, g->locations[a].offset);
                } else {
                    u8 src = x64_operand_register(g, a, RAX);
                    if (type == IR_F32) {
                        x64_emit(e, 0x66);
                        x64_rex(e, false, xd, 0, src, false);
                        x64_emit(e, 0x0F);
                        x64_emit(e, 0x6E);
                        x64_emit(e, (u8)(0xC0 | ((xd & 7) << 3) | (src & 7)));
                    } else {
                        x64_move_to_xmm(e, xd, src);
                    }
                }
            } else {
                x64_load_value(g, RAX, a);
                if (type == IR_F32) x64_canonical(e, RAX, IR_U32);
                x64_store_value(g, v, RAX);
            }
        } else if (from_float && !to_float) {
            u8 d = x64_result_register(g, v);
            if (ir->ops[a] != IR_CONSTANT && x64_is_xmm(g->locations[a].reg)) {
                u8 xs = (u8)(g->locations[a].reg - XMM0);
                if (src_type == IR_F32) {
                    x64_emit(e, 0x66);
                    x64_rex(e, false, xs, 0, d, false);
                    x64_emit(e, 0x0F);
                    x64_emit(e, 0x7E);
                    x64_emit(e, (u8)(0xC0 | ((xs & 7) << 3) | (d & 7)));
                } else {
                    x64_move_from_xmm(e, d, xs);
                }
            } else {
                x64_load_value(g, d, a);
            }
            x64_canonical(e, d, type);
            x64_store_value(g, v, d);
        } else if (from_float && to_float) {
            x64_load_float(g, 0, a);
            x64_store_float(g, v, 0);
        } else {
            u8 d = x64_result_register(g, v);
            x64_load_value(g, d, a);
            x64_canonical(e, d, type);
            x64_store_value(g, v, d);
        }
        break;
    }
    case IR_MULTIPLY_HIGH: {
        if (g->fused_mul_high == v) {
            g->fused_mul_high = IR_NO_VALUE;
            break;
        }
        x64_load_value(g, RAX, ir->a[v]);
        u8 rb = x64_operand_register(g, ir->b[v], RCX);
        x64_rex(e, true, 0, 0, rb, false);
        x64_emit(e, 0xF7);
        x64_emit(e, (u8)(0xE0 | (rb & 7)));
        x64_store_value(g, v, RDX);
        break;
    }
    case IR_DIVIDE:
    case IR_REMAINDER: {
        x64_load_value(g, RAX, ir->a[v]);
        x64_load_value(g, RCX, ir->b[v]);
        if (is_signed) {
            x64_rex(e, true, 0, 0, RCX, false);
            x64_emit(e, 0x83);
            x64_emit(e, (u8)(0xF8 | (RCX & 7)));
            x64_emit(e, 0xFF);
            u32 general = x64_short_jump(e, 0x75);
            if (op == IR_DIVIDE) x64_register_register(e, 0xF7, RAX, (u8)3);
            else x64_move_constant(e, RDX, 0);
            u32 done = x64_short_jump(e, 0xEB);
            x64_short_land(e, general);
            x64_rex(e, true, 0, 0, 0, false);
            x64_emit(e, 0x99);
            x64_rex(e, true, 0, 0, RCX, false);
            x64_emit(e, 0xF7);
            x64_emit(e, (u8)(0xC0 | (7 << 3) | (RCX & 7)));
            x64_short_land(e, done);
        } else {
            x64_move_constant(e, RDX, 0);
            x64_rex(e, true, 0, 0, RCX, false);
            x64_emit(e, 0xF7);
            x64_emit(e, (u8)(0xC0 | (6 << 3) | (RCX & 7)));
        }
        u8 result = op == IR_DIVIDE ? RAX : RDX;
        x64_canonical(e, result, type);
        x64_store_value(g, v, result);
        break;
    }
    case IR_SHIFT_LEFT:
    case IR_SHIFT_RIGHT: {
        if (op == IR_SHIFT_LEFT && g->folded_shifts != NULL && g->folded_shifts[v] != 0) break;
        i32 count;
        if (x64_immediate_of(ir, ir->b[v], &count) && count >= 0 && (u32)count < ir->c[v]) {
            u8 d = x64_result_register(g, v);
            bool wide = !(g->release && type == IR_U32);
            x64_load_value(g, d, ir->a[v]);
            x64_rex(e, wide, 0, 0, d, false);
            x64_emit(e, 0xC1);
            x64_emit(e, (u8)(0xC0 | ((op == IR_SHIFT_LEFT ? 4 : is_signed ? 7 : 5) << 3) | (d & 7)));
            x64_emit(e, (u8)count);
            if (wide) x64_canonical(e, d, type);
            x64_store_value(g, v, d);
            break;
        }
        u8 d = g->release ? x64_result_register(g, v) : RAX;
        if (d == RCX) d = RAX;
        if (x64_register_of(g, ir->a[v]) == RCX) {
            if (x64_register_of(g, ir->b[v]) == d) d = RAX;
            x64_load_value(g, d, ir->a[v]);
            x64_load_value(g, RCX, ir->b[v]);
        } else {
            x64_load_value(g, RCX, ir->b[v]);
            x64_load_value(g, d, ir->a[v]);
        }
        u32 width = ir->c[v];
        bool in_range_proven = g->release && (ir->b2[v] & 2) != 0;
        if (!in_range_proven) {
            x64_rex(e, true, 0, 0, RCX, false);
            x64_emit(e, 0x81);
            x64_emit(e, (u8)(0xF8 | (RCX & 7)));
            x64_emit_u32(e, width);
            u32 in_range = x64_short_jump(e, 0x72);
            if (op == IR_SHIFT_RIGHT && is_signed) x64_move_constant(e, RCX, 63);
            else x64_move_constant(e, d, 0);
            x64_short_land(e, in_range);
        }
        bool wide = !(g->release && type == IR_U32);
        u8 extension = op == IR_SHIFT_LEFT ? 4 : is_signed ? 7 : 5;
        x64_rex(e, wide, 0, 0, d, false);
        x64_emit(e, 0xD3);
        x64_emit(e, (u8)(0xC0 | (extension << 3) | (d & 7)));
        if (wide) x64_canonical(e, d, type);
        x64_store_value(g, v, d);
        break;
    }
    case IR_ROTATE: {
        i32 count = 0;
        x64_immediate_of(ir, ir->b[v], &count);
        u8 d = x64_result_register(g, v);
        x64_load_value(g, d, ir->a[v]);
        x64_rex(e, ir->c[v] == 64, 0, 0, d, false);
        x64_emit(e, 0xC1);
        x64_emit(e, (u8)(0xC0 | (1 << 3) | (d & 7)));
        x64_emit(e, (u8)count);
        x64_store_value(g, v, d);
        break;
    }
    case IR_NEGATE:
    case IR_NOT: {
        u8 d = x64_result_register(g, v);
        bool wide = !(g->release && type == IR_U32);
        x64_load_value(g, d, ir->a[v]);
        x64_rex(e, wide, 0, 0, d, false);
        x64_emit(e, 0xF7);
        x64_emit(e, (u8)(0xC0 | ((op == IR_NEGATE ? 3 : 2) << 3) | (d & 7)));
        if (wide) x64_canonical(e, d, type);
        x64_store_value(g, v, d);
        break;
    }
    case IR_EQUAL:
    case IR_NOT_EQUAL:
    case IR_LESS:
    case IR_LESS_EQUAL:
    case IR_GREATER:
    case IR_GREATER_EQUAL: {
        u32 next = g->following;
        bool select_fused = next != IR_NO_VALUE && ir->ops[next] == IR_SELECT && ir->a[next] == v &&
                            g->interval_ends[v] <= g->positions[next] && !ir_type_is_float((Ir_Type)ir->types[next]);
        i32 immediate;
        bool a_folded = g->folded_loads != NULL && g->folded_loads[ir->a[v]];
        bool b_folded = g->folded_loads != NULL && g->folded_loads[ir->b[v]];
        bool a_test = g->folded_tests != NULL && g->folded_tests[ir->a[v]] != 0;
        bool b_test = g->folded_tests != NULL && g->folded_tests[ir->b[v]] != 0;
        if (a_test || b_test) {
            u32 tv = a_test ? ir->a[v] : ir->b[v];
            u32 and_v = g->folded_tests[tv] == 2 ? ir->a[tv] : tv;
            u8 ra = x64_operand_register(g, ir->a[and_v], RAX);
            u32 tb = ir->b[and_v];
            if (ir->ops[tb] == IR_CONSTANT) {
                u64 mask = (u64)ir->constants[tb];
                bool wide_test = mask > 0xFFFFFFFFULL;
                x64_rex(e, wide_test, 0, 0, ra, false);
                x64_emit(e, 0xF7);
                x64_emit(e, (u8)(0xC0 | (ra & 7)));
                x64_emit_u32(e, (u32)mask);
            } else {
                u8 rb = x64_operand_register(g, tb, RCX);
                x64_register_register_sized(e, ir->types[and_v] != IR_U32, 0x85, ra, rb);
            }
        } else if (a_folded || b_folded) {
            u32 load = a_folded ? ir->a[v] : ir->b[v];
            u32 other = a_folded ? ir->b[v] : ir->a[v];
            Memory m = x64_memory_of(g, load);
            u32 width = (u32)ir_size((Ir_Type)ir->types[load]);
            if (a_folded && x64_immediate_of(ir, other, &immediate) && (width != 4 || ir->types[load] != IR_U32 || immediate >= 0)) {
                bool small = immediate >= -128 && immediate <= 127;
                if (width == 2) x64_emit(e, 0x66);
                x64_memory_rex(e, width == 8, 0, m, false);
                x64_emit(e, width == 1 ? 0x80 : small ? 0x83 : 0x81);
                x64_memory_at(e, 7, m);
                if (width == 1 || small) x64_emit(e, (u8)immediate);
                else if (width == 2) { x64_emit(e, (u8)immediate); x64_emit(e, (u8)(immediate >> 8)); }
                else x64_emit_u32(e, (u32)immediate);
            } else {
                u8 r = x64_operand_register(g, other, RCX);
                if (width == 2) x64_emit(e, 0x66);
                x64_memory_rex(e, width == 8, r, m, width == 1 && r >= 4);
                x64_emit(e, width == 1 ? (a_folded ? 0x38 : 0x3A) : (a_folded ? 0x39 : 0x3B));
                x64_memory_at(e, r, m);
            }
        } else {
            u8 ra = x64_operand_register(g, ir->a[v], RAX);
            if (x64_immediate_of(ir, ir->b[v], &immediate)) {
                x64_register_immediate(e, 7, ra, immediate);
            } else {
                u8 rb = x64_operand_register(g, ir->b[v], RCX);
                x64_register_register(e, 0x39, ra, rb);
            }
        }
        u8 condition = x64_condition_of(op, is_signed);
        if (select_fused) {
            u8 select_register = x64_result_register(g, next);
            bool keeps_c = g->release && ir->b[next] != ir->c[next] && ir->ops[ir->c[next]] != IR_CONSTANT &&
                           x64_register_of(g, ir->c[next]) == select_register;
            if (keeps_c) {
                u8 select_other = x64_register_of(g, ir->b[next]);
                if (select_other == NO_REGISTER || select_other == select_register) {
                    x64_load_keeping_flags(g, RCX, ir->b[next]);
                    select_other = RCX;
                }
                x64_rex(e, true, select_register, 0, select_other, false);
                x64_emit(e, 0x0F);
                x64_emit(e, (u8)(0x40 | condition));
                x64_emit(e, (u8)(0xC0 | ((select_register & 7) << 3) | (select_other & 7)));
            } else {
                u8 select_other = x64_register_of(g, ir->c[next]);
                if (select_other == NO_REGISTER || select_other == select_register) {
                    x64_load_keeping_flags(g, RCX, ir->c[next]);
                    select_other = RCX;
                }
                x64_load_keeping_flags(g, select_register, ir->b[next]);
                x64_rex(e, true, select_register, 0, select_other, false);
                x64_emit(e, 0x0F);
                x64_emit(e, (u8)(0x40 | (condition ^ 1)));
                x64_emit(e, (u8)(0xC0 | ((select_register & 7) << 3) | (select_other & 7)));
            }
            x64_store_value(g, next, select_register);
            g->fused_select = next;
        } else if (next != IR_NO_VALUE && ir->ops[next] == IR_BRANCH && ir->a[next] == v && g->interval_ends[v] <= g->positions[next]) {
            g->fused = v;
            g->fused_condition = condition;
        } else {
            u8 d = x64_result_register(g, v);
            x64_rex(e, false, 0, 0, d, d >= 4);
            x64_emit(e, 0x0F);
            x64_emit(e, (u8)(0x90 | condition));
            x64_emit(e, (u8)(0xC0 | (d & 7)));
            x64_canonical(e, d, IR_U8);
            x64_store_value(g, v, d);
            // setcc, movzx, and mov do not clobber flags: keep flags live for a following branch.
            if (g->release && next != IR_NO_VALUE && ir->ops[next] == IR_BRANCH && ir->a[next] == v) {
                g->fused = v;
                g->fused_condition = condition;
            }
        }
        break;
    }
    case IR_CONVERT: {
        if (g->folded_tests != NULL && g->folded_tests[v] != 0) break;
        u8 d = x64_result_register(g, v);
        u32 src = ir->a[v];
        Ir_Type src_type = (Ir_Type)ir->types[src];
        x64_load_value(g, d, src);
        bool src_unsigned = src_type == IR_U8 || src_type == IR_U16 || src_type == IR_U32;
        bool src_signed = src_type == IR_S8 || src_type == IR_S16 || src_type == IR_S32;
        bool dst_signed = type == IR_S8 || type == IR_S16 || type == IR_S32 || type == IR_64;
        bool masked_clean = false;
        if (g->release && (type == IR_U8 || type == IR_U16 || type == IR_U32) && ir->ops[src] == IR_AND && ir->ops[ir->b[src]] == IR_CONSTANT) {
            u64 limit = type == IR_U8 ? 0xFFULL : type == IR_U16 ? 0xFFFFULL : 0xFFFFFFFFULL;
            masked_clean = (u64)ir->constants[ir->b[src]] <= limit;
        }
        bool already_canonical = g->release && ir->ops[src] != IR_CONSTANT &&
                                 (src_type == type || masked_clean ||
                                  (src_unsigned && ir_size(type) > ir_size(src_type)) ||
                                  (src_signed && dst_signed && ir_size(type) > ir_size(src_type)));
        if (!already_canonical) x64_canonical(e, d, type);
        x64_store_value(g, v, d);
        break;
    }
    case IR_SELECT: {
        if (g->fused_select == v) {
            g->fused_select = IR_NO_VALUE;
            break;
        }
        u8 d = x64_result_register(g, v);
        u8 condition = x64_operand_register(g, ir->a[v], RAX);
        x64_register_register(e, 0x85, condition, condition);
        bool keeps_c = g->release && ir->b[v] != ir->c[v] && ir->ops[ir->c[v]] != IR_CONSTANT && x64_register_of(g, ir->c[v]) == d;
        u32 taken = keeps_c ? ir->b[v] : ir->c[v];
        u8 other = x64_register_of(g, taken);
        if (other == NO_REGISTER || other == d) {
            x64_load_keeping_flags(g, RCX, taken);
            other = RCX;
        }
        if (!keeps_c) x64_load_keeping_flags(g, d, ir->b[v]);
        x64_rex(e, true, d, 0, other, false);
        x64_emit(e, 0x0F);
        x64_emit(e, keeps_c ? 0x45 : 0x44);
        x64_emit(e, (u8)(0xC0 | ((d & 7) << 3) | (other & 7)));
        x64_store_value(g, v, d);
        break;
    }
    case IR_LOAD: {
        if (g->release) {
            if (g->folded_loads == NULL || !g->folded_loads[v]) x64_emit_load(g, v);
            break;
        }
        x64_load_value(g, RAX, ir->a[v]);
        switch (type) {
        case IR_S8: x64_rex(e, true, RAX, 0, RAX, false); x64_emit(e, 0x0F); x64_emit(e, 0xBE); break;
        case IR_U8: x64_emit(e, 0x0F); x64_emit(e, 0xB6); break;
        case IR_S16: x64_rex(e, true, RAX, 0, RAX, false); x64_emit(e, 0x0F); x64_emit(e, 0xBF); break;
        case IR_U16: x64_emit(e, 0x0F); x64_emit(e, 0xB7); break;
        case IR_S32: x64_rex(e, true, RAX, 0, RAX, false); x64_emit(e, 0x63); break;
        case IR_U32: case IR_F32: x64_emit(e, 0x8B); break;
        default: x64_rex(e, true, RAX, 0, RAX, false); x64_emit(e, 0x8B); break;
        }
        x64_memory_operand(e, RAX, RAX, 0);
        x64_store_value(g, v, RAX);
        break;
    }
    case IR_STORE: {
        if (g->release) {
            x64_emit_store(g, v);
            break;
        }
        x64_load_value(g, RAX, ir->a[v]);
        x64_load_value(g, RCX, ir->b[v]);
        Ir_Type stored = (Ir_Type)ir->types[ir->b[v]];
        switch (stored) {
        case IR_S8: case IR_U8: x64_emit(e, 0x88); break;
        case IR_S16: case IR_U16: x64_emit(e, 0x66); x64_emit(e, 0x89); break;
        case IR_S32: case IR_U32: case IR_F32: x64_emit(e, 0x89); break;
        default: x64_rex(e, true, RCX, 0, RAX, false); x64_emit(e, 0x89); break;
        }
        x64_memory_operand(e, RCX, RAX, 0);
        break;
    }
    case IR_CALL:
    case IR_CALL_INDIRECT: {
        if (g->release) x64_crossing_save(g, v, false);
        if (ir->b2[v] & CALL_WIN64) x64_call_win64(g, v);
        else x64_call_sysv(g, v);
        if (g->release) x64_crossing_save(g, v, true);
        break;
    }
    case IR_RESULT: {
        u32 call_v = ir->a[v];
        u32 idx = ir->b[v];
        bool is_call_op = ir->ops[call_v] == IR_CALL || ir->ops[call_v] == IR_CALL_INDIRECT;
        bool is_sysv_c = is_call_op && (ir->b2[call_v] & CALL_SYSV_C) != 0;
        if (ir_type_is_float(type)) {
            u8 xmm = ir_type_is_float((Ir_Type)ir->types[call_v]) ? 1 : 0;
            x64_store_float(g, v, xmm);
        } else if (idx == 1 && is_call_op && ir_type_is_float((Ir_Type)ir->types[call_v])) {
            if (is_sysv_c) x64_canonical(e, RAX, type);
            x64_store_value(g, v, RAX);
        } else {
            static const u8 result_registers[4] = {RAX, RDX, RCX, R10};
            u8 reg = result_registers[idx];
            if (is_sysv_c) x64_canonical(e, reg, type);
            x64_store_value(g, v, reg);
        }
        break;
    }
    case IR_JUMP: {
        u32 block = ir->blocks[v];
        if (g->release && g->hole_save_counts != NULL) {
            for (u32 k = 0; k < g->hole_save_counts[block]; k++) {
                x64_slot_move(g, g->hole_saves.items[g->hole_save_firsts[block] + k], false);
            }
        }
        u32 target = ir->a[v];
        U32_Array *instructions = &ir->block_instructions[target];
        U32_Array *predecessors = &ir->block_predecessors[target];
        u32 index = 0;
        while (index < predecessors->count && predecessors->items[index] != ir->blocks[v]) index++;
        Temp scratch = scratch_begin(&g->arena, 1);
        Move *moves = ARENA_PUSH_ARRAY(scratch.arena, Move, instructions->count + 1);
        u32 count = 0;
        x64_vector_moves(g, instructions, index);
        for (u32 i = 0; i < instructions->count && ir->ops[instructions->items[i]] == IR_PHI; i++) {
            u32 phi = instructions->items[i];
            if (g->locations[phi].reg == NO_REGISTER && g->locations[phi].offset == 0) continue;
            if (ir->types[phi] == IR_V128) continue;
            moves[count].destination = g->locations[phi];
            moves[count].value = ir->extra.items[ir->c[phi] + 1 + index];
            moves[count].from_reg = NO_REGISTER;
            count++;
        }
        x64_parallel_move(g, moves, count);
        g->rax_value = IR_NO_VALUE;
        scratch_end(scratch);
        target = block_forward(g, target);
        u32 compare = IR_NO_VALUE;
        u32 tested_load = IR_NO_VALUE;
        if (!falls_to(g, target) && g->release && test_block(g, target, &compare, &tested_load, v)) {
            u32 branch = ir_terminator(ir, target);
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
    case IR_BRANCH: {
        u8 condition = CONDITION_NOT_EQUAL;
        if (g->fused == ir->a[v]) {
            condition = g->fused_condition;
            g->fused = IR_NO_VALUE;
        } else {
            u8 r = x64_operand_register(g, ir->a[v], RAX);
            x64_register_register(e, 0x85, r, r);
        }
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
        u32 int_index = 0;
        u32 float_index = 0;
        for (u32 i = 0; i < count; i++) {
            u32 value = ir->extra.items[list + 1 + i];
            if (ir_type_is_float((Ir_Type)ir->types[value])) {
                // XMM0 and XMM1 are scratch registers never allocated by regalloc,
                // so loading float results directly cannot clobber another return operand.
                x64_load_float(g, (u8)float_index++, value);
                continue;
            }
            moves[move_count].destination = (Location){result_registers[int_index++], 0};
            moves[move_count].value = value;
            moves[move_count].from_reg = NO_REGISTER;
            move_count++;
        }
        x64_parallel_move(g, moves, move_count);
        x64_epilogue(g);
        break;
    }
    case IR_TRAP:
        x64_emit(e, 0x0F);
        x64_emit(e, 0x0B);
        break;
    case IR_COPY:
        x64_load_value(g, RAX, ir->a[v]);
        x64_load_value(g, RCX, ir->b[v]);
        x64_copy_bytes(e, ir->c[v], false);
        break;
    case IR_ZERO:
        x64_load_value(g, RAX, ir->a[v]);
        x64_copy_bytes(e, ir->c[v], true);
        break;
    case IR_MOVE: {
        x64_load_value(g, RAX, ir->a[v]);
        x64_load_value(g, RDX, ir->b[v]);
        x64_load_value(g, R11, ir->c[v]);
        x64_push(e, RSI);
        x64_push(e, RDI);
        x64_move(e, RDI, RAX);
        x64_move(e, RSI, RDX);
        x64_move(e, RCX, R11);
        x64_register_register(e, 0x29, RAX, RDX);
        x64_register_register(e, 0x39, RAX, RCX);
        u32 forward = x64_short_jump(e, 0x73);
        x64_rex(e, true, RSI, 0, RSI, false);
        x64_emit(e, 0x8D); x64_emit(e, 0x74); x64_emit(e, 0x0E); x64_emit(e, 0xFF);
        x64_rex(e, true, RDI, 0, RDI, false);
        x64_emit(e, 0x8D); x64_emit(e, 0x7C); x64_emit(e, 0x0F); x64_emit(e, 0xFF);
        x64_emit(e, 0xFD);
        x64_emit(e, 0xF3); x64_emit(e, 0xA4);
        x64_emit(e, 0xFC);
        u32 done = x64_short_jump(e, 0xEB);
        x64_short_land(e, forward);
        x64_emit(e, 0xF3); x64_emit(e, 0xA4);
        x64_short_land(e, done);
        x64_pop(e, RDI);
        x64_pop(e, RSI);
        break;
    }
    case IR_FILL:
        x64_load_value(g, RDX, ir->a[v]);
        x64_load_value(g, RCX, ir->b[v]);
        x64_push(e, RDI);
        x64_move(e, RDI, RDX);
        x64_move_constant(e, RAX, 0);
        x64_emit(e, 0xF3); x64_emit(e, 0xAA);
        x64_pop(e, RDI);
        break;
    case IR_PAUSE:
        x64_emit(e, 0xF3); x64_emit(e, 0x90);
        break;
    case IR_X86:
        emit_x86(g, v);
        break;
    case IR_SQRT: {
        if (g->release && x64_is_xmm(g->locations[v].reg)) {
            u8 d = (u8)(g->locations[v].reg - XMM0);
            u8 source = x64_float_operand(g, ir->a[v], 0);
            if (source != d) x64_sse_registers(e, 0, 0x57, d, d);
            x64_sse_registers(e, type == IR_F32 ? 0xF3 : 0xF2, 0x51, d, source);
        } else {
            x64_load_float(g, 0, ir->a[v]);
            x64_sse_registers(e, type == IR_F32 ? 0xF3 : 0xF2, 0x51, 0, 0);
            x64_store_float(g, v, 0);
        }
        break;
    }
    case IR_BOUNDS: {
        u8 ra = x64_operand_register(g, ir->a[v], RAX);
        i32 immediate;
        if (x64_immediate_of(ir, ir->b[v], &immediate)) {
            x64_register_immediate(e, 7, ra, immediate);
        } else {
            u8 rb = x64_operand_register(g, ir->b[v], RCX);
            x64_register_register(e, 0x39, ra, rb);
        }
        if (ir->c[v] == IR_NO_VALUE) {
            u32 inside = x64_short_jump(e, 0x72);
            x64_emit(e, 0x0F);
            x64_emit(e, 0x0B);
            x64_short_land(e, inside);
        } else {
            x64_emit(e, 0x0F);
            x64_emit(e, 0x83);
            u32_array_push(g->arena, &g->failures, x64_code_offset(e));
            u32_array_push(g->arena, &g->failures, v);
            x64_emit_u32(e, 0);
        }
        break;
    }
    }
}

// The IR of a procedure, lowered and optimised, with its data in its piece.
static void procedure_lower(Arena *arena, Program *program, u32 procedure, Ir *ir, Data_Piece *piece) {
    lower(arena, program, procedure, ir, piece);
    const Compile_Options *options = program->source.options;
    if (piece->error_count == 0 && options != NULL && options->release) {
        optimize_release(ir, program, procedure, arena, piece);
    }
}

static u8 *loop_heads_find(Generator *g, Arena *arena) {
    Ir *ir = g->ir;
    u8 *result = ARENA_PUSH_ARRAY(arena, u8, ir->block_count + 1);
    u32 *index = ARENA_PUSH_ARRAY(arena, u32, ir->block_count + 1);
    for (u32 b = 0; b < ir->block_count; b++) index[b] = NO_BLOCK;
    for (u32 i = 0; i < g->order_count; i++) index[g->order[i]] = i;
    for (u32 i = 0; i < g->order_count; i++) {
        u32 targets[2];
        u32 count = ir_successors(ir, g->order[i], targets);
        u32 last = ir_terminator(ir, g->order[i]);
        for (u32 t = 0; t < count; t++) {
            if (index[targets[t]] == NO_BLOCK || index[targets[t]] > i) continue;
            u32 compare;
            u32 tested_load;
            bool runs_test = last != IR_NO_VALUE && ir->ops[last] == IR_JUMP && test_block(g, targets[t], &compare, &tested_load, last);
            if (!runs_test) result[targets[t]] = 1;
            if (runs_test) {
                u32 tested[2];
                u32 tested_count = ir_successors(ir, targets[t], tested);
                for (u32 u = 0; u < tested_count; u++) {
                    if (index[tested[u]] != NO_BLOCK && index[tested[u]] <= i) result[tested[u]] = 1;
                }
            }
        }
    }
    return result;
}

// Update the cached spilled-value tracker for rax after emitting instruction v.
static u32 rax_value_next(Generator *g, u32 v, u32 prev_rax) {
    Ir *ir = g->ir;
    Ir_Op op = (Ir_Op)ir->ops[v];
    u32 result = IR_NO_VALUE;
    if (!g->release) {
        result = IR_NO_VALUE;
    } else if (op == IR_NOP || op == IR_CONSTANT || op == IR_SLOT || op == IR_SLOT_END || op == IR_DATA || op == IR_PROCEDURE ||
               (g->carry_fused != NULL && (g->carry_fused[v] == 1 || g->carry_fused[v] == 2 || g->carry_fused[v] == 5))) {
        result = prev_rax;
    } else if (g->locations[v].reg == NO_REGISTER && g->locations[v].offset != 0 &&
               ir->types[v] != IR_VOID && !ir_type_is_float((Ir_Type)ir->types[v]) && ir->types[v] != IR_V128 &&
               (g->folded_loads == NULL || !g->folded_loads[v]) && g->fused != v) {
        bool stores_rax = op == IR_ADD || op == IR_SUBTRACT || op == IR_MULTIPLY || op == IR_AND || op == IR_OR ||
                          op == IR_XOR || op == IR_SHIFT_LEFT || op == IR_SHIFT_RIGHT || op == IR_ROTATE ||
                          op == IR_NEGATE || op == IR_NOT || op == IR_BYTE_SWAP || op == IR_CLZ || op == IR_CTZ ||
                          op == IR_LOAD || (op == IR_CONVERT && !ir_type_is_float((Ir_Type)ir->types[ir->a[v]]));
        if (stores_rax) result = v;
    } else if (prev_rax != IR_NO_VALUE && op == IR_STORE) {
        u32 addr = ir->a[v];
        u32 idx = ir->c[v];
        bool base_ok = ir->ops[addr] == IR_SLOT || (x64_register_of(g, addr) != NO_REGISTER && x64_register_of(g, addr) != RAX);
        bool idx_ok = idx == IR_NO_VALUE || (x64_register_of(g, idx) != NO_REGISTER && x64_register_of(g, idx) != RAX);
        if (base_ok && idx_ok) result = prev_rax;
    } else if (prev_rax != IR_NO_VALUE && g->locations[v].reg != NO_REGISTER && g->locations[v].reg != RAX &&
               ir->types[v] != IR_VOID && !ir_type_is_float((Ir_Type)ir->types[v]) && ir->types[v] != IR_V128) {
        bool preserves_alu = (op == IR_ADD || op == IR_SUBTRACT || op == IR_AND || op == IR_OR || op == IR_XOR || op == IR_MULTIPLY) &&
                             g->fused_mul_high == IR_NO_VALUE &&
                             (g->folded_loads == NULL || (!g->folded_loads[ir->a[v]] && !g->folded_loads[ir->b[v]])) &&
                             (g->folded_shifts == NULL || (!g->folded_shifts[ir->a[v]] && !g->folded_shifts[ir->b[v]]));
        i32 shift_imm;
        bool preserves_shift = (op == IR_SHIFT_LEFT || op == IR_SHIFT_RIGHT) &&
                               x64_immediate_of(ir, ir->b[v], &shift_imm) && shift_imm >= 0 && (u32)shift_imm < ir->c[v];
        bool preserves_unary = op == IR_ROTATE || op == IR_NEGATE || op == IR_NOT || op == IR_BYTE_SWAP;
        if (preserves_alu || preserves_shift || preserves_unary) result = prev_rax;
    }
    return result;
}

static void generate_procedure(Generator *g, u32 procedure) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    g->fused = IR_NO_VALUE;
    g->fused_select = IR_NO_VALUE;
    g->fused_mul_high = IR_NO_VALUE;
    g->rax_value = IR_NO_VALUE;
    g->folded_loads = NULL;
    g->folded_shifts = NULL;
    g->folded_tests = NULL;
    g->carry_fused = NULL;
    g->lenders = NULL;
    g->hole_def_store = NULL;
    g->hole_save_firsts = NULL;
    g->hole_save_counts = NULL;
    g->hole_load_firsts = NULL;
    g->hole_load_counts = NULL;
    g->current_procedure = procedure;
    u32 procedure_start = x64_code_offset(e);
    g->procedure_start = procedure_start;
    x64_split_critical_edges(g);
    Ir_Cfg cfg = {0};
    const Ir_Cfg *cfg_ptr = NULL;
    if (g->release) {
        ir_cfg_compute(ir, g->arena, &cfg);
        cfg_ptr = &cfg;
    }
    x64_order_blocks(g, cfg_ptr);
    x64_allocate(g, cfg_ptr);
    g->block_offsets = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, ir->block_count);
    g->order_index = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, ir->block_count + 1);
    for (u32 b = 0; b < ir->block_count; b++) g->order_index[b] = NO_BLOCK;
    for (u32 i = 0; i < g->order_count; i++) g->order_index[g->order[i]] = i;
    g->forward = NULL;
    g->switch_places = NULL;
    g->switch_links = NULL;
    // Omit inline .text switch jump tables under --no-simd so linear kernel
    // disassemblers (e.g. llvm-objdump -d) never decode table data as x87/SIMD.
    if (g->release && !g->e->no_simd && ir->block_count >= 5) {
        Temp scratch = scratch_begin(&g->arena, 1);
        u32 *use_counts = ARENA_PUSH_ARRAY(scratch.arena, u32, ir->count + 1);
        for (u32 b = 0; b < ir->block_count; b++) {
            U32_Array *list = &ir->block_instructions[b];
            for (u32 k = 0; k < list->count; k++) {
                u32 v = list->items[k];
                X64_FOR_EACH_OPERAND(ir, v, operand, { use_counts[operand]++; });
            }
        }
        switches_find(g, use_counts, g->arena);
        scratch_end(scratch);
    }
    u32 single_targets[2];
    bool single_acyclic = g->order_count == 1 && ir_successors(ir, g->order[0], single_targets) == 0;
    u8 *loop_heads = (g->release && !single_acyclic) ? loop_heads_find(g, g->arena) : NULL;
    u32 *reach = NULL;
    if (g->release && g->order_count > 1) {
        g->forward = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, ir->block_count + 1);
        for (u32 b = 0; b < ir->block_count; b++) {
            U32_Array *list = &ir->block_instructions[b];
            u32 target = list->count >= 1 && ir->ops[list->items[list->count - 1]] == IR_JUMP ? ir->a[list->items[list->count - 1]] : NO_BLOCK;
            bool empty = b != g->order[0] && target != NO_BLOCK && target != b && g->order_index[b] != NO_BLOCK &&
                         (loop_heads == NULL || !loop_heads[b]) && edge_block_empty(g, b, target);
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
        reach = ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, u32, g->order_count);
        reach[g->order_count - 1] = g->order_count - 1;
        for (u32 i = g->order_count - 1; i-- > 0;) {
            u32 b = g->order[i];
            bool silent = g->forward[b] != b || (g->switch_links != NULL && g->switch_links[b]);
            reach[i] = silent ? reach[i + 1] : i;
        }
    }
    g->patch_capacity = single_acyclic ? 0 : (ir->count * 2 + 16 + (g->release ? g->switches.count : 0));
    g->patches = g->patch_capacity > 0 ? ARENA_PUSH_ARRAY_UNINITIALIZED(g->arena, Patch, g->patch_capacity) : NULL;
    g->patch_count = 0;

    x64_prologue(g, procedure);

    for (u32 i = 0; i < g->order_count; i++) {
        u32 b = g->order[i];
        u32 next = i + 1 < g->order_count ? g->order[i + 1] : NO_BLOCK;
        g->fall_first = i + 1;
        g->fall_last = reach != NULL && i + 1 < g->order_count ? reach[i + 1] : i + 1;
        if (g->release && ((g->switch_links != NULL && g->switch_links[b]) || (g->forward != NULL && g->forward[b] != b))) {
            g->block_offsets[b] = x64_code_offset(e);
            continue;
        }
        if (loop_heads != NULL && loop_heads[b]) x64_nops_align(e, procedure_start);
        g->block_offsets[b] = x64_code_offset(e);
        U32_Array *list = &ir->block_instructions[b];
        if (g->release) {
            if (g->hole_def_store != NULL) {
                for (u32 k = 0; k < list->count && ir->ops[list->items[k]] == IR_PHI; k++) {
                    u32 phi = list->items[k];
                    if (g->hole_def_store[phi] != 0 && g->locations[phi].reg != NO_REGISTER) x64_slot_move(g, phi, false);
                }
            }
            if (g->hole_load_counts != NULL) {
                for (u32 k = 0; k < g->hole_load_counts[b]; k++) x64_slot_move(g, g->hole_loads.items[g->hole_load_firsts[b] + k], true);
            }
        }
        u32 switch_place = g->switch_places != NULL ? g->switch_places[b] : IR_NO_VALUE;
        u32 switch_cut = switch_place != IR_NO_VALUE ? g->switches.items[switch_place + 5] : list->count;
        g->rax_value = IR_NO_VALUE;
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            g->following = k + 1 < list->count ? list->items[k + 1] : IR_NO_VALUE;
            if (k >= switch_cut) {
                if (k + 1 == list->count) {
                    g->rax_value = IR_NO_VALUE;
                    switch_emit(g, switch_place);
                }
                continue;
            }
            emit_instruction(g, v, next);
            g->rax_value = rax_value_next(g, v, g->rax_value);
            if (g->hole_def_store != NULL && ir->ops[v] != IR_PHI && g->hole_def_store[v] != 0 && g->locations[v].reg != NO_REGISTER) x64_slot_move(g, v, false);
        }
    }
    g->rax_value = IR_NO_VALUE;
    for (u32 f = 0; f + 1 < g->failures.count; f += 2) {
        u32 at = g->failures.items[f];
        u32 check = g->failures.items[f + 1];
        i32 relative = (i32)(x64_code_offset(e) - (at + 4));
        x64_write_u32_at(x64_code_at(e, at), (u32)relative);
        x64_load_value(g, RAX, ir->a[check]);
        x64_load_value(g, RCX, ir->b[check]);
        x64_move(e, RDI, RAX);
        x64_move(e, RSI, RCX);
        x64_move_constant(e, RDX, ir->b2[check] & 1);
        Program *program = g->program;
        u32 meta = ir->c[check];
        u32 file_off = ir->extra.items[meta + 1];
        u32 file_len = ir->extra.items[meta + 2];
        u32 line = ir->extra.items[meta + 3];
        u32 column = ir->extra.items[meta + 4];
        u32 proc_off = ir->extra.items[meta + 5];
        u32 proc_len = ir->extra.items[meta + 6];
        u32 section = (ir->b2[check] & 2) ? SECTION_PIECE : SECTION_RODATA;
        // Build Source_Place (40 bytes) on the stack with RIP-relative pointers to raw UTF-8 bytes.
        x64_register_immediate(e, 5, RSP, 48);
        x64_rex(e, true, RAX, 0, 0, false);
        x64_emit(e, 0x8D);
        x64_emit(e, (u8)(0x05 | ((RAX & 7) << 3)));
        u32_array_push(e->arena, &e->references, x64_code_offset(e));
        u32_array_push(e->arena, &e->references, section);
        u32_array_push(e->arena, &e->references, file_off);
        x64_emit_u32(e, 0);
        x64_memory_move(e, false, 8, RAX, RSP, 0);
        x64_move_constant(e, RAX, (i64)file_len);
        x64_memory_move(e, false, 8, RAX, RSP, 8);
        x64_move_constant(e, RAX, (i64)((u64)line | ((u64)column << 32)));
        x64_memory_move(e, false, 8, RAX, RSP, 16);
        x64_rex(e, true, RAX, 0, 0, false);
        x64_emit(e, 0x8D);
        x64_emit(e, (u8)(0x05 | ((RAX & 7) << 3)));
        u32_array_push(e->arena, &e->references, x64_code_offset(e));
        u32_array_push(e->arena, &e->references, section);
        u32_array_push(e->arena, &e->references, proc_off);
        x64_emit_u32(e, 0);
        x64_memory_move(e, false, 8, RAX, RSP, 24);
        x64_move_constant(e, RAX, (i64)proc_len);
        x64_memory_move(e, false, 8, RAX, RSP, 32);
        x64_move(e, RCX, RSP);
        x64_emit(e, 0xE8);
        u32_array_push(e->arena, &e->call_offsets, x64_code_offset(e));
        u32_array_push(e->arena, &e->call_offsets, program->bounds_failed_procedure);
        x64_emit_u32(e, 0);
        x64_emit(e, 0x0F);
        x64_emit(e, 0x0B);
    }
    for (u32 p = 0; p < g->patch_count; p++) {
        u32 at = g->patches[p].at;
        i32 relative = (i32)(g->block_offsets[g->patches[p].target] - g->patches[p].base);
        x64_write_u32_at(x64_code_at(e, at), (u32)relative);
    }
}

#define GENERATE_BATCH 16384

typedef struct Generation {
    Program *program;
    u32 first;
    Ir *irs;
    bool *lowered;
    Emitter emitters[JOB_THREADS_MOST];
    Arena codes[JOB_THREADS_MOST];
    Arena lists[JOB_THREADS_MOST];
    Arena piece_bytes[JOB_THREADS_MOST];
    Data_Piece pieces[GENERATE_BATCH];
    u64 piece_ends[GENERATE_BATCH];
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
    ir->arena = scratch.arena;
    generation->workers[index] = worker;
    generation->code_starts[index] = x64_code_offset(e);
    generation->call_firsts[index] = e->call_offsets.count;
    generation->reference_firsts[index] = e->references.count;
    if (piece->error_count == 0) {
        if (procedure_is_asm(program, procedure)) {
            x64_emit_asm_procedure(program, procedure, e);
        } else {
            Generator generator = {0};
            generator.program = program;
            generator.ir = ir;
            generator.arena = scratch.arena;
            generator.e = e;
            generator.keeps_context = program->procedure_context_uses[procedure] != 0 || program->procedure_context_pushes[procedure] != 0;
            generator.win64 = type_call_is_win64(&program->types, program->procedure_types[procedure]);
            generator.release = program->source.options != NULL && program->source.options->release;
            generate_procedure(&generator, procedure);
        }
    }
    generation->code_ends[index] = x64_code_offset(e);
    generation->call_ends[index] = e->call_offsets.count;
    generation->reference_ends[index] = e->references.count;
    scratch_end(scratch);
}

static void reach_mark_procedure(Program *program, u32 target, u8 *reachable, u8 *foreign_used, u32 *queue, u32 *q_tail) {
    if (target < program->procedure_count) {
        if (program->procedure_imports[target]) {
            foreign_used[target] = 1;
        } else if (!reachable[target]) {
            reachable[target] = 1;
            queue[(*q_tail)++] = target;
        }
    }
}

static void reach_mark_global(Program *program, u32 entity, u8 *global_used, u32 *glob_queue, u32 *g_tail) {
    if (entity < program->entities.count && !global_used[entity]) {
        global_used[entity] = 1;
        glob_queue[(*g_tail)++] = entity;
    }
}

bool generate(Arena *arena, Program *program) {
    Arena raw_code;
    Arena piece_pool;
    Arena irs;
    bool result = arena_create(&raw_code, (u64)1 << 32) && arena_create(&piece_pool, (u64)1 << 32) &&
                  arena_create(&irs, (u64)1 << 38);
    const Compile_Options *options = program->source.options;
    u32 threads = jobs_thread_count(options != NULL ? options->threads : 1);
    u64 seed = options != NULL ? options->schedule_seed : 0;
    bool release = options != NULL && options->release;
    bool no_simd = options != NULL && options->no_simd;
    Generation *generation = ARENA_PUSH_ARRAY(arena, Generation, 1);
    generation->program = program;
    for (u32 t = 0; t < threads && result; t++) {
        result = arena_create(&generation->codes[t], (u64)1 << 32) && arena_create(&generation->lists[t], (u64)1 << 32) &&
                 arena_create(&generation->piece_bytes[t], (u64)1 << 32);
        generation->emitters[t].code = &generation->codes[t];
        generation->emitters[t].arena = &generation->lists[t];
        generation->emitters[t].no_simd = no_simd;
    }
    program->data_frozen = true;
    if (release) call_counts_compute(program, arena);
    u32 proc_count = program->procedure_count;
    u64 old_context_offset = program->context_default_offset;
    u64 *raw_piece_starts = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u64, proc_count + 1);
    u64 *raw_piece_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u64, proc_count + 1);
    U32_Array raw_piece_pointers = {0};
    u32 *raw_piece_ptr_firsts = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, proc_count + 1);
    u32 *raw_piece_ptr_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, proc_count + 1);
    u32 *raw_code_starts = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, proc_count + 1);
    u32 *raw_code_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, proc_count + 1);
    U32_Array raw_calls = {0};
    u32 *raw_call_firsts = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, proc_count + 1);
    u32 *raw_call_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, proc_count + 1);
    U32_Array raw_refs = {0};
    u32 *raw_ref_firsts = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, proc_count + 1);
    u32 *raw_ref_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, proc_count + 1);
    for (u32 first = 0; first < proc_count && result; first += GENERATE_BATCH) {
        u32 count = proc_count - first < GENERATE_BATCH ? proc_count - first : GENERATE_BATCH;
        arena_reset(&irs);
        for (u32 t = 0; t < threads; t++) {
            arena_reset(&generation->codes[t]);
            arena_reset(&generation->lists[t]);
            arena_reset(&generation->piece_bytes[t]);
            generation->emitters[t].call_offsets = (U32_Array){0};
            generation->emitters[t].references = (U32_Array){0};
        }
        generation->first = first;
        generation->irs = ARENA_PUSH_ARRAY_UNINITIALIZED(&irs, Ir, count);
        generation->lowered = ARENA_PUSH_ARRAY(&irs, bool, count);
        for (u32 i = 0; i < count; i++) {
            if (program->procedure_snapshots[first + i] == NULL) continue;
            piece_begin(generation, 0, i);
            procedure_lower(&irs, program, first + i, &generation->irs[i], &generation->pieces[i]);
            generation->piece_ends[i] = generation->piece_bytes[0].used;
            generation->lowered[i] = true;
        }
        jobs_run(arena, threads, seed, count, generate_job, generation);
        for (u32 i = 0; i < count; i++) {
            u32 p = first + i;
            Data_Piece *piece = &generation->pieces[i];
            for (u32 k = 0; k < piece->error_count && k < DATA_PIECE_ERRORS; k++) {
                u32 node = piece->error_nodes[k];
                source_error(&program->source, program->source.token_starts[program->source.node_tokens[node]], piece->error_messages[k]);
            }
            if (piece->error_count != 0) result = false;
            u64 size = generation->piece_ends[i] - piece->start;
            u64 place = 0;
            if (size > 0) {
                u8 *to = arena_push_uninitialized(&piece_pool, size, 16);
                place = (u64)(to - piece_pool.base);
                memcpy(to, piece->bytes->base + piece->start, size);
            }
            raw_piece_starts[p] = place;
            raw_piece_ends[p] = place + size;
            raw_piece_ptr_firsts[p] = raw_piece_pointers.count;
            for (u32 k = 0; k + 2 < piece->pointers.count; k += 3) {
                u32_array_push(arena, &raw_piece_pointers, piece->pointers.items[k]);
                u32_array_push(arena, &raw_piece_pointers, piece->pointers.items[k + 1]);
                u32_array_push(arena, &raw_piece_pointers, piece->pointers.items[k + 2]);
            }
            raw_piece_ptr_ends[p] = raw_piece_pointers.count;
        }
        if (!result) break;
        for (u32 i = 0; i < count; i++) {
            u32 p = first + i;
            u32 worker = generation->workers[i];
            Emitter *e = &generation->emitters[worker];
            u32 start = generation->code_starts[i];
            u32 size = generation->code_ends[i] - start;
            if (release) {
                while (raw_code.used % PROCEDURE_ALIGN != 0) *(u8 *)arena_push_uninitialized(&raw_code, 1, 1) = 0xCC;
            }
            u32 placed = (u32)raw_code.used;
            if (size > 0) {
                u8 *to = arena_push_uninitialized(&raw_code, size, 1);
                memcpy(to, e->code->base + start, size);
            }
            raw_code_starts[p] = placed;
            raw_code_ends[p] = placed + size;
            raw_call_firsts[p] = raw_calls.count;
            for (u32 k = generation->call_firsts[i]; k + 1 < generation->call_ends[i]; k += 2) {
                u32_array_push(arena, &raw_calls, e->call_offsets.items[k] - start);
                u32_array_push(arena, &raw_calls, e->call_offsets.items[k + 1]);
            }
            raw_call_ends[p] = raw_calls.count;
            raw_ref_firsts[p] = raw_refs.count;
            for (u32 k = generation->reference_firsts[i]; k + 2 < generation->reference_ends[i]; k += 3) {
                u32_array_push(arena, &raw_refs, e->references.items[k] - start);
                u32_array_push(arena, &raw_refs, e->references.items[k + 1]);
                u32_array_push(arena, &raw_refs, e->references.items[k + 2]);
            }
            raw_ref_ends[p] = raw_refs.count;
        }
    }
    program->data_frozen = false;
    if (result) {
        // Reset section arenas to drop compile-time #run artifacts, then place
        // only reachable globals, pieces, and procedures in deterministic order.
        data_reset_for_generate(program);
        Entities *entities = &program->entities;
        Source *src = &program->source;
        u8 *reachable = ARENA_PUSH_ARRAY(arena, u8, proc_count + 1);
        u8 *foreign_used = ARENA_PUSH_ARRAY(arena, u8, proc_count + 1);
        u8 *global_used = ARENA_PUSH_ARRAY(arena, u8, entities->count + 1);
        u32 *proc_queue = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, proc_count + 1);
        u32 *glob_queue = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, entities->count + 1);
        u32 q_head = 0, q_tail = 0;
        u32 g_head = 0, g_tail = 0;

        bool single_module = src->module_count <= 1;
        u32 import_count = 0;
        for (u32 p = 0; p < proc_count; p++) {
            if (program->procedure_imports[p]) {
                import_count++;
                continue;
            }
            u32 node = program->procedure_nodes[p];
            u32 entity = program->procedure_entities[p];
            bool is_root = (node != 0 && (single_module || src->file_modules[file_of_node(src, node)] == 0)) ||
                           (entity != 0 && (entities->flags[entity] & ENTITY_EXPORT) != 0);
            if (is_root) reach_mark_procedure(program, p, reachable, foreign_used, proc_queue, &q_tail);
        }
        if (program->bounds_failed_procedure < proc_count && !program->procedure_imports[program->bounds_failed_procedure]) {
            reach_mark_procedure(program, program->bounds_failed_procedure, reachable, foreign_used, proc_queue, &q_tail);
        }
        for (u32 gi = 0; gi < program->global_variables.count; gi++) {
            u32 entity = program->global_variables.items[gi];
            u32 type = entities->types[entity];
            bool typed = type != TYPE_INVALID && entities->nodes[entity] != 0 && src->node_kinds[entities->nodes[entity]] == NODE_DECLARATION;
            bool variable = entities->kinds[entity] == ENTITY_VARIABLE && (entities->flags[entity] & ENTITY_GLOBAL) && !(entities->flags[entity] & ENTITY_ALIAS);
            if (!typed || !variable) continue;
            bool is_root_global = single_module || src->file_modules[file_of_node(src, entities->nodes[entity])] == 0 ||
                                  (entities->flags[entity] & ENTITY_EXPORT) != 0;
            if (is_root_global) reach_mark_global(program, entity, global_used, glob_queue, &g_tail);
        }
        for (u32 i = 0; i + 3 < program->data_pointers.count; i += 4) {
            if (program->data_pointers.items[i + 2] == SECTION_PROCEDURE) {
                reach_mark_procedure(program, program->data_pointers.items[i + 3], reachable, foreign_used, proc_queue, &q_tail);
            }
        }

        U32_Array glob_procs = {0};
        while (q_head < q_tail || g_head < g_tail) {
            while (q_head < q_tail) {
                u32 p = proc_queue[q_head++];
                for (u32 k = raw_call_firsts[p]; k + 1 < raw_call_ends[p]; k += 2) {
                    reach_mark_procedure(program, raw_calls.items[k + 1], reachable, foreign_used, proc_queue, &q_tail);
                }
                for (u32 k = raw_ref_firsts[p]; k + 2 < raw_ref_ends[p]; k += 3) {
                    u32 sec = raw_refs.items[k + 1];
                    u32 off = raw_refs.items[k + 2];
                    if (sec == SECTION_PROCEDURE) reach_mark_procedure(program, off, reachable, foreign_used, proc_queue, &q_tail);
                    else if (sec == SECTION_GLOBAL) reach_mark_global(program, off, global_used, glob_queue, &g_tail);
                }
                for (u32 k = raw_piece_ptr_firsts[p]; k + 2 < raw_piece_ptr_ends[p]; k += 3) {
                    u32 sec = raw_piece_pointers.items[k + 1];
                    u32 off = raw_piece_pointers.items[k + 2];
                    if (sec == SECTION_PROCEDURE) reach_mark_procedure(program, off, reachable, foreign_used, proc_queue, &q_tail);
                    else if (sec == SECTION_GLOBAL) reach_mark_global(program, off, global_used, glob_queue, &g_tail);
                }
            }
            while (g_head < g_tail) {
                u32 entity = glob_queue[g_head++];
                u32 declaration = entities->nodes[entity];
                if (declaration != 0 && src->node_kinds[declaration] == NODE_DECLARATION) {
                    u32 values = record_field(src, src->node_a[declaration], 3);
                    u32 idx = entities->value_indexes[entity];
                    u32 value = idx < list_count(src, values) ? list_items(src, values)[idx] : 0;
                    if (value != 0 && src->node_kinds[value] != NODE_UNDEFINED) {
                        glob_procs.count = 0;
                        data_collect_procedures(program, entities->types[entity], value, arena, &glob_procs);
                        for (u32 i = 0; i < glob_procs.count; i++) {
                            reach_mark_procedure(program, glob_procs.items[i], reachable, foreign_used, proc_queue, &q_tail);
                        }
                    }
                }
            }
        }

        // Place live globals in deterministic ascending entity order partitioned
        // into two passes: rodata and initialized/pointer writable globals first,
        // then zero-initialized writable globals at the tail of .data (.bss).
        if (g_tail > 0) {
            for (u32 i = 1; i < g_tail; i++) {
                u32 key = glob_queue[i];
                u32 j = i;
                while (j > 0 && glob_queue[j - 1] > key) {
                    glob_queue[j] = glob_queue[j - 1];
                    j--;
                }
                glob_queue[j] = key;
            }
            for (u32 i = 0; i < g_tail; i++) {
                if (!data_global_is_zero(program, glob_queue[i])) data_global(program, glob_queue[i]);
            }
            for (u32 i = 0; i < g_tail; i++) {
                if (data_global_is_zero(program, glob_queue[i])) data_global(program, glob_queue[i]);
            }
        }

        bool all_kept = q_tail + import_count == proc_count;
        if (all_kept && piece_pool.used == 0 && raw_piece_pointers.count == 0) {
            // Fast path: every procedure is live and no rodata pieces need compaction,
            // so raw_code already has the exact final layout.
            program->code_starts = raw_code_starts;
            program->code_ends = raw_code_ends;
            if (raw_calls.count > 0 || raw_refs.count > 0) {
                for (u32 p = 0; p < proc_count; p++) {
                    u32 placed = raw_code_starts[p];
                    for (u32 k = raw_call_firsts[p]; k + 1 < raw_call_ends[p]; k += 2) {
                        u32 at = raw_calls.items[k] + placed;
                        u32 target = raw_calls.items[k + 1];
                        x64_write_u32_at(raw_code.base + at, (u32)(i32)(raw_code_starts[target] - (at + 4)));
                    }
                    for (u32 k = raw_ref_firsts[p]; k + 2 < raw_ref_ends[p]; k += 3) {
                        u32 section = raw_refs.items[k + 1];
                        u32 offset = raw_refs.items[k + 2];
                        if (section == SECTION_GLOBAL) {
                            u32 ent = offset;
                            section = entities->kinds[ent] == ENTITY_CONSTANT || (entities->flags[ent] & ENTITY_RODATA) ? SECTION_RODATA : SECTION_DATA;
                            offset = (u32)(program->global_offsets[ent] - 1);
                        } else if (section == SECTION_RODATA && offset == (u32)old_context_offset) {
                            offset = (u32)program->context_default_offset;
                        }
                        u32_array_push(program->lists, &program->code_references, raw_refs.items[k] + placed);
                        u32_array_push(program->lists, &program->code_references, section);
                        u32_array_push(program->lists, &program->code_references, offset);
                    }
                }
            }
            program->foreign_procedures = (U32_Array){0};
            if (import_count > 0) {
                for (u32 p = 0; p < proc_count; p++) {
                    if (foreign_used[p]) u32_array_push(program->lists, &program->foreign_procedures, p);
                }
            }
            program->code = raw_code.base;
            program->code_size = (u32)raw_code.used;
            result = data_image(arena, program);
        } else {
            // Compact reachable procedures (and foreign import stubs) in ascending
            // procedure order, remapping piece and global references cleanly.
            Arena code;
            result = arena_create(&code, (u64)1 << 32);
            if (result) {
                program->code_starts = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, proc_count + 1);
                program->code_ends = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, proc_count + 1);
                U32_Array final_calls = {0};
                for (u32 p = 0; p < proc_count; p++) {
                    bool keep = reachable[p] != 0 || program->procedure_imports[p] != 0;
                    if (!keep) {
                        program->code_starts[p] = 0;
                        program->code_ends[p] = 0;
                        continue;
                    }
                    u64 piece_size = raw_piece_ends[p] - raw_piece_starts[p];
                    u64 piece_place = 0;
                    if (piece_size > 0) {
                        piece_place = data_reserve(program, SECTION_RODATA, piece_size, 16);
                        memcpy(program->rodata.base + piece_place, piece_pool.base + raw_piece_starts[p], piece_size);
                    }
                    for (u32 k = raw_piece_ptr_firsts[p]; k + 2 < raw_piece_ptr_ends[p]; k += 3) {
                        Section target = (Section)raw_piece_pointers.items[k + 1];
                        u64 target_offset = raw_piece_pointers.items[k + 2];
                        if (target == SECTION_PIECE) {
                            target = SECTION_RODATA;
                            target_offset += piece_place;
                        } else if (target == SECTION_GLOBAL) {
                            u32 ent = (u32)target_offset;
                            target = entities->kinds[ent] == ENTITY_CONSTANT || (entities->flags[ent] & ENTITY_RODATA) ? SECTION_RODATA : SECTION_DATA;
                            target_offset = program->global_offsets[ent] - 1;
                        }
                        data_pointer(program, SECTION_RODATA, piece_place + raw_piece_pointers.items[k], target, target_offset);
                    }
                    u32 size = raw_code_ends[p] - raw_code_starts[p];
                    if (release) {
                        while (code.used % PROCEDURE_ALIGN != 0) *(u8 *)arena_push_uninitialized(&code, 1, 1) = 0xCC;
                    }
                    u32 placed = (u32)code.used;
                    if (size > 0) {
                        u8 *to = arena_push_uninitialized(&code, size, 1);
                        memcpy(to, raw_code.base + raw_code_starts[p], size);
                    }
                    program->code_starts[p] = placed;
                    program->code_ends[p] = placed + size;
                    for (u32 k = raw_call_firsts[p]; k + 1 < raw_call_ends[p]; k += 2) {
                        u32_array_push(arena, &final_calls, raw_calls.items[k] + placed);
                        u32_array_push(arena, &final_calls, raw_calls.items[k + 1]);
                    }
                    for (u32 k = raw_ref_firsts[p]; k + 2 < raw_ref_ends[p]; k += 3) {
                        u32 section = raw_refs.items[k + 1];
                        u32 offset = raw_refs.items[k + 2];
                        if (section == SECTION_PIECE) {
                            section = SECTION_RODATA;
                            offset += (u32)piece_place;
                        } else if (section == SECTION_GLOBAL) {
                            u32 ent = offset;
                            section = entities->kinds[ent] == ENTITY_CONSTANT || (entities->flags[ent] & ENTITY_RODATA) ? SECTION_RODATA : SECTION_DATA;
                            offset = (u32)(program->global_offsets[ent] - 1);
                        } else if (section == SECTION_RODATA && offset == (u32)old_context_offset) {
                            offset = (u32)program->context_default_offset;
                        }
                        u32_array_push(program->lists, &program->code_references, raw_refs.items[k] + placed);
                        u32_array_push(program->lists, &program->code_references, section);
                        u32_array_push(program->lists, &program->code_references, offset);
                    }
                }
                for (u32 i = 0; i + 1 < final_calls.count; i += 2) {
                    u32 at = final_calls.items[i];
                    u32 target = final_calls.items[i + 1];
                    x64_write_u32_at(code.base + at, (u32)(i32)(program->code_starts[target] - (at + 4)));
                }
                program->foreign_procedures = (U32_Array){0};
                if (import_count > 0) {
                    for (u32 p = 0; p < proc_count; p++) {
                        if (foreign_used[p]) u32_array_push(program->lists, &program->foreign_procedures, p);
                    }
                }
                program->code = code.base;
                program->code_size = (u32)code.used;
                result = data_image(arena, program);
                arena_destroy(&code);
            }
        }
    }
    for (u32 t = 0; t < threads; t++) {
        arena_destroy(&generation->codes[t]);
        arena_destroy(&generation->lists[t]);
        arena_destroy(&generation->piece_bytes[t]);
    }
    arena_destroy(&irs);
    arena_destroy(&piece_pool);
    arena_destroy(&raw_code);
    return result;
}

void x64_generate_jit_ir(Arena *arena, Program *program, Ir *ir, u32 procedure, Emitter *emitter, void *host_trampoline, void *host_interpreter) {
    if (procedure != NO_PROCEDURE && procedure_is_asm(program, procedure)) {
        x64_emit_asm_procedure(program, procedure, emitter);
    } else {
        Generator generator = {0};
        generator.program = program;
        generator.ir = ir;
        generator.arena = arena;
        generator.e = emitter;
        // Always preserve r15 as Formula's context pointer during --impure #run,
        // because whole-program check_context has not run yet during typecheck.
        generator.keeps_context = true;
        generator.win64 = procedure != NO_PROCEDURE && type_call_is_win64(&program->types, program->procedure_types[procedure]);
        generator.release = false;
        generator.host_trampoline = host_trampoline;
        generator.host_interpreter = host_interpreter;
        generator.current_procedure = procedure;
        ir->arena = arena;
        generate_procedure(&generator, procedure);
    }
}
