// x86-64 ABI conventions (SysV and Win64), value loading/storing, memory
// operands, parallel moves, prologue/epilogue, and call lowering.
#include "x64_internal.h"

const u8 x64_caller_saved[4] = {RSI, RDI, R8, R9};
const u8 x64_callee_saved[5] = {RBX, R12, R13, R14, R15};

static const u8 sysv_args[6] = {RDI, RSI, RDX, RCX, R8, R9};
static const u8 win64_args[4] = {RCX, RDX, R8, R9};

static const X64_Abi abi_sysv = {
    sysv_args, 6, 8, false, 0, 16, 0,
};

static const X64_Abi abi_win64 = {
    win64_args, 4, 4, true, 32, 6, 10,
};

const X64_Abi *x64_abi_get(bool win64) {
    return win64 ? &abi_win64 : &abi_sysv;
}

// Gives the value in the register.
void x64_load_value(Generator *g, u8 reg, u32 value) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Ir_Op op = (Ir_Op)ir->ops[value];
    if (op == IR_CONSTANT) {
        x64_move_constant(e, reg, ir->constants[value]);
    } else if (op == IR_SLOT) {
        x64_lea_frame(e, reg, g->locations[value].offset);
    } else if (op == IR_PROCEDURE) {
        // lea reg, [rip + displacement] to the start of the procedure, resolved as a call.
        x64_rex(e, true, reg, 0, 0, false);
        x64_emit(e, 0x8D);
        x64_emit(e, (u8)(0x05 | ((reg & 7) << 3)));
        u32_array_push(e->arena, &e->call_offsets, x64_code_offset(e));
        u32_array_push(e->arena, &e->call_offsets, ir->a[value]);
        x64_emit_u32(e, 0);
    } else if (op == IR_DATA) {
        // lea reg, [rip + displacement]: the image resolves the displacement.
        x64_rex(e, true, reg, 0, 0, false);
        x64_emit(e, 0x8D);
        x64_emit(e, (u8)(0x05 | ((reg & 7) << 3)));
        u32_array_push(e->arena, &e->references, x64_code_offset(e));
        u32_array_push(e->arena, &e->references, ir->a[value]);
        u32_array_push(e->arena, &e->references, ir->b[value]);
        x64_emit_u32(e, 0);
    } else if (g->locations[value].reg != NO_REGISTER) {
        x64_move(e, reg, g->locations[value].reg);
    } else if (g->release && g->rax_value == value) {
        x64_move(e, reg, RAX);
    } else {
        x64_load_frame(e, reg, g->locations[value].offset);
    }
    if (reg == RAX && !(g->release && g->rax_value == value && op != IR_CONSTANT && op != IR_SLOT && op != IR_PROCEDURE && op != IR_DATA && g->locations[value].reg == NO_REGISTER)) {
        g->rax_value = IR_NO_VALUE;
    }
}

void x64_store_value(Generator *g, u32 value, u8 reg) {
    Location location = g->locations[value];
    if (location.reg != NO_REGISTER) {
        x64_move(g->e, location.reg, reg);
        if (location.reg == RAX) g->rax_value = IR_NO_VALUE;
    } else if (location.offset != 0) {
        x64_store_frame(g->e, location.offset, reg);
    }
}

// x64_load_value with no write of the flags: 0 is a mov of an immediate, not an xor.
void x64_load_keeping_flags(Generator *g, u8 reg, u32 value) {
    Emitter *e = g->e;
    if (g->ir->ops[value] == IR_CONSTANT && g->ir->constants[value] == 0) {
        x64_rex(e, false, 0, 0, reg, false);
        x64_emit(e, (u8)(0xB8 + (reg & 7)));
        x64_emit_u32(e, 0);
        if (reg == RAX) g->rax_value = IR_NO_VALUE;
    } else {
        x64_load_value(g, reg, value);
    }
}

void x64_vector_from(Generator *g, u8 xmm, Location location, bool zero) {
    Emitter *e = g->e;
    if (zero) {
        x64_sse_registers(e, 0x66, 0xEF, xmm, xmm);
    } else if (x64_is_xmm(location.reg)) {
        if (location.reg - XMM0 != xmm) {
            x64_rex(e, false, xmm, 0, (u8)(location.reg - XMM0), false);
            x64_emit(e, 0x0F);
            x64_emit(e, 0x28); // movaps
            x64_emit(e, (u8)(0xC0 | ((xmm & 7) << 3) | ((location.reg - XMM0) & 7)));
        }
    } else {
        x64_sse_memory_at(e, 0xF3, 0x6F, xmm, RBP, location.offset); // movdqu
    }
}

void x64_vector_to(Generator *g, Location location, u8 xmm) {
    Emitter *e = g->e;
    if (x64_is_xmm(location.reg)) {
        if (location.reg - XMM0 != xmm) {
            x64_rex(e, false, (u8)(location.reg - XMM0), 0, xmm, false);
            x64_emit(e, 0x0F);
            x64_emit(e, 0x28);
            x64_emit(e, (u8)(0xC0 | (((location.reg - XMM0) & 7) << 3) | (xmm & 7)));
        }
    } else if (location.offset != 0) {
        x64_sse_memory_at(e, 0xF3, 0x7F, xmm, RBP, location.offset);
    }
}

void x64_vector_load(Generator *g, u8 xmm, u32 value) {
    x64_vector_from(g, xmm, g->locations[value], g->ir->ops[value] == IR_CONSTANT);
}

// The xmm register of a vector operand: its own, or xmm n loaded with it.
u8 x64_vector_operand(Generator *g, u32 value, u8 xmm) {
    u8 result = xmm;
    Location location = g->locations[value];
    if (g->ir->ops[value] != IR_CONSTANT && x64_is_xmm(location.reg)) result = (u8)(location.reg - XMM0);
    else x64_vector_load(g, xmm, value);
    return result;
}

// A float value in an xmm register: its bits through r11 or from its slot.
void x64_load_float(Generator *g, u8 xmm, u32 value) {
    Ir *ir = g->ir;
    if (ir->ops[value] != IR_CONSTANT && x64_is_xmm(g->locations[value].reg)) {
        x64_move(g->e, (u8)(XMM0 + xmm), g->locations[value].reg);
    } else if (ir->ops[value] == IR_CONSTANT || g->locations[value].reg != NO_REGISTER) {
        x64_load_value(g, R11, value);
        x64_move_to_xmm(g->e, xmm, R11);
    } else {
        x64_sse_frame(g->e, ir->types[value] == IR_F32 ? 0xF3 : 0xF2, 0x10, xmm, g->locations[value].offset);
    }
}

// The xmm register of a float operand: its own, or the scratch loaded with it.
u8 x64_float_operand(Generator *g, u32 value, u8 scratch) {
    u8 result = scratch;
    if (g->ir->ops[value] != IR_CONSTANT && x64_is_xmm(g->locations[value].reg)) result = (u8)(g->locations[value].reg - XMM0);
    else x64_load_float(g, scratch, value);
    return result;
}

void x64_store_float(Generator *g, u32 value, u8 xmm) {
    if (x64_is_xmm(g->locations[value].reg)) {
        x64_move(g->e, g->locations[value].reg, (u8)(XMM0 + xmm));
    } else {
        x64_move_from_xmm(g->e, R11, xmm);
        x64_store_value(g, value, R11);
    }
}

// The register that holds a value, or NO_REGISTER: a constant, an address,
// or a value in the frame.
u8 x64_register_of(Generator *g, u32 value) {
    Ir_Op op = (Ir_Op)g->ir->ops[value];
    bool placed = op != IR_CONSTANT && op != IR_SLOT && op != IR_PROCEDURE && op != IR_DATA && !x64_is_xmm(g->locations[value].reg);
    return placed ? g->locations[value].reg : NO_REGISTER;
}

// The register where an instruction writes its value: the register of the
// value, or rax for a value in the frame, which x64_store_value writes after.
u8 x64_result_register(Generator *g, u32 value) {
    u8 result = x64_register_of(g, value);
    return result == NO_REGISTER ? RAX : result;
}

// The register of the value, or the scratch register loaded with it.
u8 x64_operand_register(Generator *g, u32 value, u8 scratch) {
    u8 result = x64_register_of(g, value);
    if (result == NO_REGISTER) {
        x64_load_value(g, scratch, value);
        result = scratch;
    }
    return result;
}

// A constant that an instruction holds as a sign-extended 32-bit immediate.
bool x64_immediate_of(Ir *ir, u32 value, i32 *immediate) {
    i64 constant = ir->constants[value];
    bool result = ir->ops[value] == IR_CONSTANT && constant >= (i64)-2147483647 - 1 && constant <= (i64)2147483647;
    if (result) *immediate = (i32)constant;
    return result;
}

// The register of an operand of an address: its own, or the scratch loaded with it.
u8 x64_address_register(Generator *g, u32 value, u8 scratch) {
    u8 result = x64_register_of(g, value);
    if (result == NO_REGISTER) {
        x64_load_value(g, scratch, value);
        result = scratch;
    }
    return result;
}

// A slot is rbp plus its offset; any other base and the index are their
// registers, or the scratch registers rax and rdx (r11 in release) loaded with them.
Memory x64_memory_of(Generator *g, u32 v) {
    Ir *ir = g->ir;
    u32 address = ir->a[v];
    Memory result = {RAX, NO_REGISTER, 0, (i32)ir->constants[v]};
    if (ir->ops[address] == IR_SLOT) {
        result.base = RBP;
        result.displacement += g->locations[address].offset;
    } else {
        result.base = x64_address_register(g, address, RAX);
    }
    if (ir->c[v] != IR_NO_VALUE) {
        // The release mode leaves rdx to the values (rdx_writes): an index
        // with no register goes to r11.
        result.index = x64_address_register(g, ir->c[v], g->release ? R11 : RDX);
        result.scale = (u8)(ir->b2[v] >> ADDRESS_SCALE_SHIFT);
    }
    return result;
}

// A load of the release mode: straight into the register of the value, an
// xmm register for a float, with its displacement.
void x64_emit_load(Generator *g, u32 v) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Ir_Type type = (Ir_Type)ir->types[v];
    Memory m = x64_memory_of(g, v);
    if (ir_type_is_float(type) && x64_is_xmm(g->locations[v].reg)) {
        x64_sse_memory_operand(e, type == IR_F32 ? 0xF3 : 0xF2, 0x10, (u8)(g->locations[v].reg - XMM0), m); // movss or movsd
    } else {
        u8 d = x64_result_register(g, v);
        switch (type) {
        case IR_S8: x64_memory_rex(e, true, d, m, false); x64_emit(e, 0x0F); x64_emit(e, 0xBE); break;
        case IR_U8: x64_memory_rex(e, false, d, m, false); x64_emit(e, 0x0F); x64_emit(e, 0xB6); break;
        case IR_S16: x64_memory_rex(e, true, d, m, false); x64_emit(e, 0x0F); x64_emit(e, 0xBF); break;
        case IR_U16: x64_memory_rex(e, false, d, m, false); x64_emit(e, 0x0F); x64_emit(e, 0xB7); break;
        case IR_S32: x64_memory_rex(e, true, d, m, false); x64_emit(e, 0x63); break;
        case IR_U32: case IR_F32: x64_memory_rex(e, false, d, m, false); x64_emit(e, 0x8B); break;
        default: x64_memory_rex(e, true, d, m, false); x64_emit(e, 0x8B); break;
        }
        x64_memory_at(e, d, m);
        x64_store_value(g, v, d);
    }
}

// A store of the release mode: a float from its xmm register, a constant of
// 32 bits as an immediate, any other value from its register.
void x64_emit_store(Generator *g, u32 v) {
    Ir *ir = g->ir;
    Emitter *e = g->e;
    u32 value = ir->b[v];
    Ir_Type stored = (Ir_Type)ir->types[value];
    u32 width = (u32)ir_size(stored);
    Memory m = x64_memory_of(g, v);
    i32 immediate;
    if (ir_type_is_float(stored) && ir->ops[value] != IR_CONSTANT && x64_is_xmm(g->locations[value].reg)) {
        x64_sse_memory_operand(e, stored == IR_F32 ? 0xF3 : 0xF2, 0x11, (u8)(g->locations[value].reg - XMM0), m); // movss or movsd
    } else if (x64_immediate_of(ir, value, &immediate)) {
        // mov [memory], imm of the width: C6 for a byte, C7 for the others.
        if (width == 2) x64_emit(e, 0x66);
        x64_memory_rex(e, width == 8, 0, m, false);
        x64_emit(e, width == 1 ? 0xC6 : 0xC7);
        x64_memory_at(e, 0, m);
        if (width == 1) x64_emit(e, (u8)immediate);
        else if (width == 2) { x64_emit(e, (u8)immediate); x64_emit(e, (u8)(immediate >> 8)); }
        else x64_emit_u32(e, (u32)immediate);
    } else {
        u8 source = (g->release && g->rax_value == value && m.base != RAX && m.index != RAX)
                        ? RAX
                        : x64_address_register(g, value, RCX);
        // mov [memory], source of the width.
        if (width == 2) x64_emit(e, 0x66);
        x64_memory_rex(e, width == 8, source, m, width == 1 && source >= 4);
        x64_emit(e, width == 1 ? 0x88 : 0x89);
        x64_memory_at(e, source, m);
    }
}

static void move_to(Generator *g, Location destination, u8 source_reg) {
    if (destination.reg != NO_REGISTER) x64_move(g->e, destination.reg, source_reg);
    else if (x64_is_xmm(source_reg)) x64_sse_frame(g->e, 0x66, 0xD6, (u8)(source_reg - XMM0), destination.offset); // movq [frame], xmm
    else x64_store_frame(g->e, destination.offset, source_reg);
}

// A scratch register that no pending move reads or writes. The release mode
// keeps values in r10, r11 and rdx, so none of them is a scratch there.
static u8 free_temporary(Move *moves, u32 count, bool release) {
    static const u8 candidates[5] = {RAX, RCX, R11, R10, RDX};
    u8 result = NO_REGISTER;
    for (u32 c = 0; c < 5 && result == NO_REGISTER; c++) {
        if (release && (candidates[c] == R10 || candidates[c] == R11 || candidates[c] == RDX)) continue;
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

void x64_parallel_move(Generator *g, Move *moves, u32 count) {
    g->rax_value = IR_NO_VALUE;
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
        if (moves[i].from_reg != NO_REGISTER && x64_location_equal(moves[i].destination, (Location){moves[i].from_reg, 0})) moves[i].done = true;
        else if (moves[i].from_reg == NO_REGISTER && source.reg == NO_REGISTER && source.offset != 0 && x64_location_equal(moves[i].destination, source)) moves[i].done = true;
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
                } else if (moves[i].destination.reg != NO_REGISTER && !x64_is_xmm(moves[i].destination.reg)) {
                    x64_load_value(g, moves[i].destination.reg, moves[i].value);
                } else {
                    // To the frame, or to an xmm register: through a free general register.
                    moves[i].done = true;
                    u8 temporary = free_temporary(moves, count, g->release);
                    moves[i].done = false;
                    x64_load_value(g, temporary, moves[i].value);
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
                x64_move(e, temporary, held);
                for (u32 j = 0; j < count; j++) {
                    if (!moves[j].done && moves[j].from_reg == held) moves[j].from_reg = temporary;
                }
            } else {
                u32 value = moves[i].value;
                x64_load_value(g, temporary, value);
                for (u32 j = 0; j < count; j++) {
                    if (!moves[j].done && moves[j].from_reg == NO_REGISTER && moves[j].value == value) moves[j].from_reg = temporary;
                }
            }
        }
    }
}

// The moves of the vector phis of a target, all at once: a move waits while
// another one still reads its destination; a cycle breaks through xmm1.
// Vectors never meet the general registers, so these moves come before the
// others and touch none of their places.
void x64_vector_moves(Generator *g, U32_Array *instructions, u32 index) {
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
            done[count] = !zeros[count] && x64_location_equal(destinations[count], sources[count]);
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
                    if (j != i && !done[j] && !zeros[j] && x64_location_equal(sources[j], destinations[i])) blocked = true;
                }
                if (!blocked) {
                    x64_vector_from(g, 0, sources[i], zeros[i]);
                    x64_vector_to(g, destinations[i], 0);
                    done[i] = true;
                    remaining--;
                    progress = true;
                }
            }
            if (!progress) {
                u32 i = 0;
                while (done[i]) i++;
                Location held = sources[i];
                x64_vector_from(g, 1, held, false);
                for (u32 j = 0; j < count; j++) {
                    if (!done[j] && !zeros[j] && x64_location_equal(sources[j], held)) sources[j] = (Location){XMM0 + 1, 0};
                }
            }
        }
        scratch_end(scratch);
    }
}

// Loads the register of a value from its slot, or stores it there.
void x64_slot_move(Generator *g, u32 x, bool load) {
    Location location = g->locations[x];
    if (x64_is_xmm(location.reg)) x64_sse_frame(g->e, 0xF2, load ? 0x10 : 0x11, (u8)(location.reg - XMM0), location.offset); // movsd
    else if (load) x64_load_frame(g->e, location.reg, location.offset);
    else x64_store_frame(g->e, location.offset, location.reg);
}

// Whether the position is in a hole of the value.
bool x64_in_hole(Generator *g, u32 x, u32 position) {
    bool result = false;
    for (u32 h = g->hole_firsts != NULL ? g->hole_firsts[x] : IR_NO_VALUE; h != IR_NO_VALUE && !result; h = g->holes.items[h + HOLE_NEXT]) {
        result = position >= g->holes.items[h + HOLE_START] && position <= g->holes.items[h + HOLE_END];
    }
    return result;
}

// Stores (before a call) or loads (after it) the values in caller-saved
// registers that live across the call: rsi, rdi, r8, r9 and the xmm registers.
void x64_crossing_save(Generator *g, u32 call, bool load) {
    for (u32 i = 0; i < g->crossing_count[call]; i++) {
        u32 x = g->crossing.items[g->crossing_first[call] + i];
        Location location = g->locations[x];
        bool caller_saved_register = location.reg == RSI || location.reg == RDI || location.reg == R8 || location.reg == R9 || x64_is_xmm(location.reg);
        // In a hole of the value, its register holds another value.
        if (!caller_saved_register || location.offset == 0 || x64_in_hole(g, x, g->positions[call])) continue;
        x64_slot_move(g, x, load);
    }
}

// Whether a result of the call in its block reads its fourth result.
bool x64_fourth_result_read(Ir *ir, u32 call) {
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
void x64_call_win64(Generator *g, u32 v) {
    const X64_Abi *abi = x64_abi_get(true);
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Ir_Type type = (Ir_Type)ir->types[v];
    u32 list = ir->c[v];
    u32 count = ir->extra.items[list];
    u32 stack_bytes = (abi->shadow_space + 8 * (count > abi->int_arg_count ? count - abi->int_arg_count : 0) + 15) & ~(u32)15;
    x64_rex(e, true, 0, 0, RSP, false);
    x64_emit(e, 0x81);
    x64_emit(e, (u8)(0xE8 | (RSP & 7)));
    x64_emit_u32(e, stack_bytes);
    // The stack first: a float goes through xmm0, which the floats below write after.
    for (u32 i = abi->int_arg_count; i < count; i++) {
        u32 argument = ir->extra.items[list + 1 + i];
        i32 place = (i32)(abi->shadow_space + 8 * (i - abi->int_arg_count));
        if (ir_type_is_float((Ir_Type)ir->types[argument])) {
            x64_load_float(g, 0, argument);
            x64_sse_memory_at(e, ir->types[argument] == IR_F32 ? 0xF3 : 0xF2, 0x11, 0, RSP, place);
        } else {
            x64_load_value(g, R11, argument);
            x64_memory_move(e, false, 8, R11, RSP, place);
        }
    }
    // The floats next: their loads use r11, which the moves below may hold.
    for (u32 i = 0; i < count && i < abi->float_arg_count; i++) {
        u32 argument = ir->extra.items[list + 1 + i];
        if (ir_type_is_float((Ir_Type)ir->types[argument])) x64_load_float(g, (u8)i, argument);
    }
    Move moves[5];
    u32 move_count = 0;
    for (u32 i = 0; i < count && i < abi->int_arg_count; i++) {
        u32 argument = ir->extra.items[list + 1 + i];
        if (ir_type_is_float((Ir_Type)ir->types[argument])) continue;
        moves[move_count].destination = (Location){abi->int_args[i], 0};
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
    x64_parallel_move(g, moves, move_count);
    if (ir->ops[v] == IR_CALL_INDIRECT) {
        x64_emit(e, 0x41);
        x64_emit(e, 0xFF);
        x64_emit(e, (u8)(0xD0 | (R10 & 7)));
    } else {
        x64_emit(e, 0xE8);
        u32_array_push(e->arena, &e->call_offsets, x64_code_offset(e));
        u32_array_push(e->arena, &e->call_offsets, ir->a[v]);
        x64_emit_u32(e, 0);
    }
    x64_rex(e, true, 0, 0, RSP, false);
    x64_emit(e, 0x81);
    x64_emit(e, (u8)(0xC0 | (RSP & 7)));
    x64_emit_u32(e, stack_bytes);
    if (ir_type_is_float(type)) {
        x64_store_float(g, v, 0);
    } else {
        x64_canonical(e, RAX, type);
        x64_store_value(g, v, RAX);
    }
}

static void x64_call_sysv_c(Generator *g, u32 v) {
    const X64_Abi *abi = x64_abi_get(false);
    Ir *ir = g->ir;
    Emitter *e = g->e;
    Types *types = &g->program->types;
    Ir_Op op = (Ir_Op)ir->ops[v];
    Ir_Type type = (Ir_Type)ir->types[v];
    u32 callee_type = (u32)ir->constants[v];
    u32 list = ir->c[v];
    u32 count = ir->extra.items[list];

    Temp scratch = scratch_begin(&g->arena, 1);
    u32 max_args = types->field_counts[callee_type] * 2 + 2;
    Sysv_Arg *args = ARENA_PUSH_ARRAY(scratch.arena, Sysv_Arg, max_args);
    u32 stack_bytes = 0;
    u32 planned = sysv_plan_call(types, callee_type, NULL, args, &stack_bytes);
    ASSERT(planned == count);

    if (stack_bytes > 0) {
        x64_rex(e, true, 0, 0, RSP, false);
        x64_emit(e, 0x81);
        x64_emit(e, (u8)(0xE8 | (RSP & 7)));
        x64_emit_u32(e, stack_bytes);
        for (u32 i = 0; i < count; i++) {
            u32 argument = ir->extra.items[list + 1 + i];
            if (args[i].kind == SYSV_ARG_STACK_SCALAR) {
                i32 place = (i32)args[i].stack_offset;
                if (ir_type_is_float((Ir_Type)ir->types[argument])) {
                    x64_load_float(g, 0, argument);
                    x64_sse_memory_at(e, ir->types[argument] == IR_F32 ? 0xF3 : 0xF2, 0x11, 0, RSP, place);
                } else {
                    x64_load_value(g, R11, argument);
                    x64_memory_move(e, false, 8, R11, RSP, place);
                }
            } else if (args[i].kind == SYSV_ARG_STACK_MEMORY) {
                // Load source address into rcx before setting dest [rsp + offset] in rax.
                x64_load_value(g, RCX, argument);
                x64_rex(e, true, RAX, 0, RSP, false);
                x64_emit(e, 0x8D);
                x64_memory_operand(e, RAX, RSP, (i32)args[i].stack_offset);
                g->rax_value = IR_NO_VALUE;
                x64_copy_bytes(e, args[i].byte_size, false);
            }
        }
    }

    // Load XMM argument registers first: x64_load_float uses r11 as scratch.
    u32 xmm_used = 0;
    for (u32 i = 0; i < count; i++) {
        if (args[i].kind == SYSV_ARG_REG && args[i].reg_class == SYSV_SSE) {
            x64_load_float(g, args[i].reg_index, ir->extra.items[list + 1 + i]);
            if ((u32)args[i].reg_index + 1 > xmm_used) xmm_used = (u32)args[i].reg_index + 1;
        }
    }

    Move moves[7];
    u32 move_count = 0;
    for (u32 i = 0; i < count; i++) {
        if (args[i].kind == SYSV_ARG_REG && args[i].reg_class == SYSV_INTEGER) {
            moves[move_count].destination = (Location){abi->int_args[args[i].reg_index], 0};
            moves[move_count].value = ir->extra.items[list + 1 + i];
            moves[move_count].from_reg = NO_REGISTER;
            move_count++;
        }
    }
    if (op == IR_CALL_INDIRECT) {
        moves[move_count].destination = (Location){R10, 0};
        moves[move_count].value = ir->a[v];
        moves[move_count].from_reg = NO_REGISTER;
        move_count++;
    }
    x64_parallel_move(g, moves, move_count);
    // SysV ABI: al carries the number of vector registers used (for variadic C callees).
    x64_move_constant(e, RAX, (i64)xmm_used);

    if (op == IR_CALL_INDIRECT) {
        x64_emit(e, 0x41);
        x64_emit(e, 0xFF);
        x64_emit(e, (u8)(0xD0 | (R10 & 7)));
    } else {
        x64_emit(e, 0xE8);
        u32_array_push(e->arena, &e->call_offsets, x64_code_offset(e));
        u32_array_push(e->arena, &e->call_offsets, ir->a[v]);
        x64_emit_u32(e, 0);
    }
    if (stack_bytes > 0) {
        x64_rex(e, true, 0, 0, RSP, false);
        x64_emit(e, 0x81);
        x64_emit(e, (u8)(0xC0 | (RSP & 7)));
        x64_emit_u32(e, stack_bytes);
    }
    if (!g->release || x64_fourth_result_read(ir, v)) x64_move(e, R10, R8);
    if (ir_type_is_float(type)) {
        x64_store_float(g, v, 0);
    } else if (type != IR_VOID) {
        // C callees do not guarantee sign/zero extension above narrow return types.
        x64_canonical(e, RAX, type);
        x64_store_value(g, v, RAX);
    }
    scratch_end(scratch);
}

void x64_call_sysv(Generator *g, u32 v) {
    if (g->ir->b2[v] & CALL_SYSV_C) {
        x64_call_sysv_c(g, v);
    } else {
        const X64_Abi *abi = x64_abi_get(false);
        Ir *ir = g->ir;
        Emitter *e = g->e;
        Ir_Op op = (Ir_Op)ir->ops[v];
        Ir_Type type = (Ir_Type)ir->types[v];
        u32 list = ir->c[v];
        u32 count = ir->extra.items[list];
        u32 integer_count = 0;
        u32 float_count = 0;
        for (u32 i = 0; i < count; i++) {
            if (ir_type_is_float((Ir_Type)ir->types[ir->extra.items[list + 1 + i]])) float_count++;
            else integer_count++;
        }
        if (float_count > abi->float_arg_count) fault_stop(__FILE__, __LINE__, "more than 8 float arguments come with the stack floats");
        u32 stack_words = integer_count > abi->int_arg_count ? integer_count - abi->int_arg_count : 0;
        u32 stack_bytes = (stack_words * 8 + 15) & ~(u32)15;
        if (stack_bytes > 0) {
            x64_rex(e, true, 0, 0, RSP, false);
            x64_emit(e, 0x81);
            x64_emit(e, (u8)(0xE8 | (RSP & 7)));
            x64_emit_u32(e, stack_bytes);
            u32 seen = 0;
            u32 word = 0;
            for (u32 i = 0; i < count; i++) {
                u32 argument = ir->extra.items[list + 1 + i];
                if (ir_type_is_float((Ir_Type)ir->types[argument])) continue;
                if (seen++ < abi->int_arg_count) continue;
                x64_load_value(g, R11, argument);
                x64_memory_move(e, false, 8, R11, RSP, (i32)(8 * word++));
            }
        }
        // The floats first: their loads use r11, which the moves below may hold.
        u32 xmm = 0;
        for (u32 i = 0; i < count; i++) {
            u32 argument = ir->extra.items[list + 1 + i];
            if (ir_type_is_float((Ir_Type)ir->types[argument])) x64_load_float(g, (u8)xmm++, argument);
        }
        Move moves[7];
        u32 move_count = 0;
        u32 integer_index = 0;
        for (u32 i = 0; i < count && integer_index < abi->int_arg_count; i++) {
            u32 argument = ir->extra.items[list + 1 + i];
            if (ir_type_is_float((Ir_Type)ir->types[argument])) continue;
            moves[move_count].destination = (Location){abi->int_args[integer_index++], 0};
            moves[move_count].value = argument;
            moves[move_count].from_reg = NO_REGISTER;
            move_count++;
        }
        if (op == IR_CALL_INDIRECT) {
            // The address of the procedure goes to r10 with the arguments, so no move breaks it.
            moves[move_count].destination = (Location){R10, 0};
            moves[move_count].value = ir->a[v];
            moves[move_count].from_reg = NO_REGISTER;
            move_count++;
        }
        x64_parallel_move(g, moves, move_count);
        if (op == IR_CALL_INDIRECT) {
            x64_emit(e, 0x41);
            x64_emit(e, 0xFF);
            x64_emit(e, (u8)(0xD0 | (R10 & 7)));
        } else {
            x64_emit(e, 0xE8);
            u32_array_push(e->arena, &e->call_offsets, x64_code_offset(e));
            u32_array_push(e->arena, &e->call_offsets, ir->a[v]);
            x64_emit_u32(e, 0);
        }
        if (stack_bytes > 0) {
            x64_rex(e, true, 0, 0, RSP, false);
            x64_emit(e, 0x81);
            x64_emit(e, (u8)(0xC0 | (RSP & 7)));
            x64_emit_u32(e, stack_bytes);
        }
        // The fourth result comes in r8, which holds values: keep it in r10.
        // The release mode moves it only when a result reads it.
        if (!g->release || x64_fourth_result_read(ir, v)) x64_move(e, R10, R8);
        if (ir_type_is_float(type)) x64_store_float(g, v, 0);
        else x64_store_value(g, v, RAX);
    }
}

void x64_prologue(Generator *g, u32 procedure) {
    const X64_Abi *abi = x64_abi_get(g->win64);
    Ir *ir = g->ir;
    Emitter *e = g->e;
    // The frame pointer, the callee-saved registers, the frame.
    x64_push(e, RBP);
    x64_move(e, RBP, RSP);
    for (u32 i = 0; i < g->saved_count; i++) x64_push(e, g->saved[i]);
    if (g->frame_size > 0) {
        if (g->frame_size >= 4096) x64_move(e, R11, RSP);
        x64_rex(e, true, 0, 0, RSP, false);
        x64_emit(e, 0x81);
        x64_emit(e, (u8)(0xE8 | (RSP & 7)));
        x64_emit_u32(e, g->frame_size);
        if (g->frame_size >= 4096) {
            // Probe every 4 KiB guard page in descending order so Windows
            // (and guard-page stacks on Modus) commit the full frame cleanly
            // without triggering STATUS_ACCESS_VIOLATION.
            u32 probe_loop = x64_code_offset(e);
            x64_rex(e, true, 0, 0, R11, false);
            x64_emit(e, 0x81);
            x64_emit(e, (u8)(0xE8 | (R11 & 7)));
            x64_emit_u32(e, 4096);
            x64_register_register(e, 0x39, R11, RSP);
            u32 probe_done = x64_short_jump(e, 0x76);
            x64_rex(e, false, 0, 0, R11, false);
            x64_emit(e, 0xF6);
            x64_emit(e, (u8)(R11 & 7));
            x64_emit(e, 0x00);
            x64_emit(e, 0xEB);
            x64_emit(e, (u8)(probe_loop - (x64_code_offset(e) + 1)));
            x64_short_land(e, probe_done);
            x64_emit(e, 0xF6);
            x64_emit(e, 0x04);
            x64_emit(e, 0x24);
            x64_emit(e, 0x00);
        }
    }
    // movdqu xmm6 to xmm15 to the frame on win64.
    for (u32 k = 0; k < abi->xmm_callee_count; k++) {
        x64_sse_memory_at(e, 0xF3, 0x7F, (u8)(abi->xmm_callee_first + k), RBP, g->xmm_save + (i32)(16 * k));
    }
    // The parameters from their registers to their places, extended by their types.
    if (procedure != NO_PROCEDURE) {
        Program *program = g->program;
        Types *types = &program->types;
        u32 procedure_type = program->procedure_types[procedure];
        bool is_sysv = type_call_is_sysv_c(types, procedure_type);
        u32 field_count = types->field_counts[procedure_type];
        if (is_sysv) {
            u32 entry = g->order[0];
            U32_Array *entry_list = &ir->block_instructions[entry];
            Temp param_scratch = scratch_begin(&g->arena, 1);
            u32 max_args = field_count * 2 + 2;
            Sysv_Arg *args = ARENA_PUSH_ARRAY(param_scratch.arena, Sysv_Arg, max_args);
            u32 total = sysv_plan_call(types, procedure_type, NULL, args, NULL);
            Move moves[6];
            u32 count = 0;
            for (u32 k = 0; k < entry_list->count; k++) {
                u32 v = entry_list->items[k];
                if (ir->ops[v] != IR_PARAMETER || (g->locations[v].reg == NO_REGISTER && g->locations[v].offset == 0)) continue;
                u32 idx = ir->a[v];
                ASSERT(idx < total);
                if (args[idx].kind == SYSV_ARG_REG) {
                    if (args[idx].reg_class == SYSV_SSE) {
                        u8 arrival = (u8)(XMM0 + args[idx].reg_index);
                        if (x64_is_xmm(g->locations[v].reg)) x64_move(e, g->locations[v].reg, arrival);
                        else x64_sse_frame(e, ir->types[v] == IR_F32 ? 0xF3 : 0xF2, 0x11, args[idx].reg_index, g->locations[v].offset);
                    } else {
                        moves[count].destination = g->locations[v];
                        moves[count].value = v;
                        moves[count].from_reg = abi->int_args[args[idx].reg_index];
                        count++;
                    }
                }
            }
            for (u32 i = 0; i < count; i++) x64_canonical(e, moves[i].from_reg, (Ir_Type)ir->types[moves[i].value]);
            x64_parallel_move(g, moves, count);
            for (u32 k = 0; k < entry_list->count; k++) {
                u32 v = entry_list->items[k];
                if (ir->ops[v] != IR_PARAMETER || (g->locations[v].reg == NO_REGISTER && g->locations[v].offset == 0)) continue;
                u32 idx = ir->a[v];
                if (args[idx].kind == SYSV_ARG_STACK_SCALAR) {
                    i32 place = (i32)(16 + args[idx].stack_offset);
                    if (ir_type_is_float((Ir_Type)ir->types[v])) {
                        x64_sse_frame(e, ir->types[v] == IR_F32 ? 0xF3 : 0xF2, 0x10, 0, place);
                        x64_store_float(g, v, 0);
                    } else {
                        x64_load_frame(e, RAX, place);
                        x64_canonical(e, RAX, (Ir_Type)ir->types[v]);
                        x64_store_value(g, v, RAX);
                    }
                } else if (args[idx].kind == SYSV_ARG_STACK_MEMORY) {
                    x64_lea_frame(e, RAX, (i32)(16 + args[idx].stack_offset));
                    x64_store_value(g, v, RAX);
                }
            }
            scratch_end(param_scratch);
        } else {
            u32 shift = results_in_memory(types, procedure_type) ? 1 : 0;
            u32 total = field_count + shift;
            if (total > 0) {
                u32 entry = g->order[0];
                U32_Array *entry_list = &ir->block_instructions[entry];
                u8 arrivals_buf[16];
                i32 stack_buf[16];
                Temp param_scratch = {0};
                u8 *arrivals = arrivals_buf;
                i32 *stack_places = stack_buf;
                if (total > 16) {
                    param_scratch = scratch_begin(&g->arena, 1);
                    arrivals = ARENA_PUSH_ARRAY_UNINITIALIZED(param_scratch.arena, u8, total + 1);
                    stack_places = ARENA_PUSH_ARRAY_UNINITIALIZED(param_scratch.arena, i32, total + 1);
                }
                u32 integer_next = 0;
                u32 float_next = 0;
                bool has_stack_params = false;
                for (u32 i = 0; i < total; i++) {
                    bool is_float = i >= shift && types->kinds[types->field_types[types->field_firsts[procedure_type] + i - shift]] == KIND_FLOAT;
                    arrivals[i] = NO_REGISTER;
                    stack_places[i] = 0;
                    if (abi->positional_args) {
                        if (i < abi->int_arg_count) {
                            arrivals[i] = is_float ? (u8)(XMM0 + i) : abi->int_args[i];
                        } else {
                            stack_places[i] = (i32)(16 + abi->shadow_space + 8 * (i - abi->int_arg_count));
                            has_stack_params = true;
                        }
                    } else if (is_float) {
                        if (float_next >= abi->float_arg_count) fault_stop(__FILE__, __LINE__, "more than 8 float parameters come with the stack floats");
                        arrivals[i] = (u8)(XMM0 + float_next++);
                    } else if (integer_next < abi->int_arg_count) {
                        arrivals[i] = abi->int_args[integer_next++];
                    } else {
                        stack_places[i] = (i32)(16 + 8 * (integer_next++ - abi->int_arg_count));
                        has_stack_params = true;
                    }
                }
                Move moves[6];
                u32 count = 0;
                for (u32 k = 0; k < entry_list->count; k++) {
                    u32 v = entry_list->items[k];
                    if (ir->ops[v] != IR_PARAMETER || (g->locations[v].reg == NO_REGISTER && g->locations[v].offset == 0)) continue;
                    u8 arrival = arrivals[ir->a[v]];
                    if (x64_is_xmm(arrival)) {
                        if (x64_is_xmm(g->locations[v].reg)) x64_move(e, g->locations[v].reg, arrival);
                        else x64_sse_frame(e, ir->types[v] == IR_F32 ? 0xF3 : 0xF2, 0x11, (u8)(arrival - XMM0), g->locations[v].offset);
                    } else if (arrival != NO_REGISTER) {
                        moves[count].destination = g->locations[v];
                        moves[count].value = v;
                        moves[count].from_reg = arrival;
                        count++;
                    }
                }
                for (u32 i = 0; i < count; i++) x64_canonical(e, moves[i].from_reg, (Ir_Type)ir->types[moves[i].value]);
                if (count > 0) x64_parallel_move(g, moves, count);
                // The parameters on the stack: above the return address and the saved rbp.
                if (has_stack_params) {
                    for (u32 k = 0; k < entry_list->count; k++) {
                        u32 v = entry_list->items[k];
                        if (ir->ops[v] != IR_PARAMETER || arrivals[ir->a[v]] != NO_REGISTER) continue;
                        if (g->locations[v].reg == NO_REGISTER && g->locations[v].offset == 0) continue;
                        if (ir_type_is_float((Ir_Type)ir->types[v])) {
                            x64_sse_frame(e, ir->types[v] == IR_F32 ? 0xF3 : 0xF2, 0x10, 0, stack_places[ir->a[v]]);
                            x64_store_float(g, v, 0);
                        } else {
                            x64_load_frame(e, R11, stack_places[ir->a[v]]);
                            x64_canonical(e, R11, (Ir_Type)ir->types[v]);
                            x64_store_value(g, v, R11);
                        }
                    }
                }
                if (total > 16) scratch_end(param_scratch);
            }
        }
    }
}

void x64_epilogue(Generator *g) {
    const X64_Abi *abi = x64_abi_get(g->win64);
    Emitter *e = g->e;
    // movdqu xmm6 to xmm15 back from the frame on win64.
    for (u32 k = 0; k < abi->xmm_callee_count; k++) {
        x64_sse_memory_at(e, 0xF3, 0x6F, (u8)(abi->xmm_callee_first + k), RBP, g->xmm_save + (i32)(16 * k));
    }
    if (g->saved_count > 0) {
        // rsp back to the saved registers: lea rsp, [rbp - 8 * count]
        x64_rex(e, true, RSP, 0, RBP, false);
        x64_emit(e, 0x8D);
        x64_memory_operand(e, RSP, RBP, -(i32)(8 * g->saved_count));
        for (u32 i = g->saved_count; i > 0; i--) x64_pop(e, g->saved[i - 1]);
    } else {
        x64_move(e, RSP, RBP);
    }
    x64_pop(e, RBP);
    x64_emit(e, 0xC3);
}
