// The lowering of a checked procedure to the SSA IR. The SSA form is built
// directly, by the algorithm of Braun et al. (2013): a variable of the
// source is read and written per block, and a block is sealed when all its
// predecessors are known. A variable whose address is taken lives in a stack
// slot instead.
#include "ir.h"
#include "data.h"

#define NO_BLOCK 0xFFFFFFFFu
#define TARGET_MOST 256
#define DEFER_MOST 1024

typedef struct Target {
    u32 node;
    u32 break_block;
    u32 continue_block;   // NO_BLOCK for a switch
    u32 defer_count;      // the defers that the target sees at its start
    u32 next_case_block;  // the body of the next case, for fallthrough
} Target;

typedef struct Lowerer {
    Program *program;
    Data_Piece *piece;   // the data of the parallel phase, or NULL: rodata
    Source *s;
    Types *types;
    Ir *ir;
    Arena *arena;
    u32 procedure;
    u32 block;

    // For each entity of the procedure, from entity_first: its variable + 1,
    // or its slot value + 1.
    u32 entity_first;
    u32 entity_end;
    u32 *entity_variables;
    u32 *entity_slots;
    u8 *variable_types;
    u32 variable_count;
    u32 variable_capacity;

    // Braun: the definition of a variable in a block, by open addressing.
    u64 *definition_keys;
    u32 *definition_values;
    u32 definition_capacity;
    u32 definition_count;
    u8 *block_sealed;
    U32_Array *block_incomplete; // pairs: variable, phi

    // The hidden pointer to the memory of the results, or IR_NO_VALUE.
    u32 hidden_results;
    // An intrinsic with two results that are values (overflow_add): its
    // first value + 1, which stands for the call, and its second value.
    u32 pair_first;
    u32 pair_second;

    u32 target_count;
    u32 defer_count;
    // Nesting depth of lexical scopes: 1 is the procedure body root block; >1 is a nested scope.
    u32 scope_depth;
    // #no_bounds_check on the procedure or the block around: no check of an index.
    bool bounds_off;

    // Fixed-capacity stacks kept at the tail so lower() zeroes only the header above.
    Target targets[TARGET_MOST];
    u32 defers[DEFER_MOST];
    // For a push_context, the context to restore at its exits; else IR_NO_VALUE.
    u32 defer_contexts[DEFER_MOST];
    // For a local stack slot in a nested scope, the slot whose lifetime ends here; else IR_NO_VALUE.
    u32 defer_slots[DEFER_MOST];
} Lowerer;

static void lower_statement(Lowerer *l, u32 node);
static u32 lower_expression(Lowerer *l, u32 node);
static u32 slot_new(Lowerer *l, u64 size, u32 align);
static void store_to(Lowerer *l, u32 address, u32 value, u32 type);
static u32 load_from(Lowerer *l, u32 address, u32 type);
static u32 overflow_word(Lowerer *l, Builtin builtin, u32 a, u32 b, bool is_signed, u32 *overflowed);
static u32 bits_operation(Lowerer *l, Builtin builtin, u32 x, u32 bits);
static u32 word_unsigned(Lowerer *l, u32 value, u32 bits);
static void bounds_check(Lowerer *l, u32 node, u32 index, u32 limit, bool slice);

Ir_Type ir_type_of(Types *types, u32 type) {
    Ir_Type result = IR_VOID;
    switch ((Type_Kind)types->kinds[type]) {
    case KIND_INTEGER:
    case KIND_ENUM:
    case KIND_BOOLEAN:
    case KIND_BIT_SET: {
        bool is_signed = (types->flags[type] & TYPE_FLAG_SIGNED) != 0;
        switch (types->sizes[type]) {
        case 1: result = is_signed ? IR_S8 : IR_U8; break;
        case 2: result = is_signed ? IR_S16 : IR_U16; break;
        case 4: result = is_signed ? IR_S32 : IR_U32; break;
        case 8: result = IR_64; break;
        default: break;
        }
        break;
    }
    case KIND_POINTER:
    case KIND_MULTI_POINTER:
    case KIND_RAWPTR:
    case KIND_PROCEDURE:
    case KIND_CSTRING:
    case KIND_TYPEID:
        result = IR_64;
        break;
    case KIND_UNTYPED_INTEGER:
    case KIND_UNTYPED_RUNE:
        result = IR_64;
        break;
    case KIND_UNTYPED_BOOLEAN:
        result = IR_U8;
        break;
    case KIND_FLOAT:
        result = types->sizes[type] == 4 ? IR_F32 : IR_F64;
        break;
    case KIND_UNTYPED_FLOAT:
        result = IR_F64;
        break;
    default:
        break;
    }
    return result;
}

// An integer of 128 bits lives in memory in the debug mode: its operations
// work on its two halves.
static bool type_wide(Types *types, u32 type) {
    Type_Kind kind = (Type_Kind)types->kinds[type];
    return (kind == KIND_INTEGER || kind == KIND_ENUM || kind == KIND_BIT_SET) && types->sizes[type] == 16;
}

bool type_in_memory(Types *types, u32 type) {
    Type_Kind kind = (Type_Kind)types->kinds[type];
    return kind == KIND_STRUCT || kind == KIND_ARRAY || kind == KIND_UNION || kind == KIND_SLICE || kind == KIND_STRING || kind == KIND_ANY || kind == KIND_TUPLE ||
           kind == KIND_SIMD || kind == KIND_SOA || type_wide(types, type);
}

Ir_Type win64_register_type(Types *types, u32 type) {
    u64 size = types->sizes[type];
    Ir_Type result = IR_VOID;
    if (type_in_memory(types, type)) result = size == 1 ? IR_U8 : size == 2 ? IR_U16 : size == 4 ? IR_U32 : size == 8 ? IR_64 : IR_VOID;
    return result;
}

static u8 sysv_merge_class(u8 a, u8 b) {
    u8 result = SYSV_MEMORY;
    if (a == b) result = a;
    else if (a == SYSV_NO_CLASS) result = b;
    else if (b == SYSV_NO_CLASS) result = a;
    else if (a == SYSV_MEMORY || b == SYSV_MEMORY) result = SYSV_MEMORY;
    else if (a == SYSV_INTEGER || b == SYSV_INTEGER) result = SYSV_INTEGER;
    else result = SYSV_SSE;
    return result;
}

static void sysv_classify_fields(Types *types, u32 type, u64 offset, u8 classes[2], bool *memory) {
    if (*memory) {
        // Already MEMORY: nothing more to classify.
    } else {
        Type_Kind kind = (Type_Kind)types->kinds[type];
        switch (kind) {
        case KIND_INTEGER:
        case KIND_ENUM:
        case KIND_BOOLEAN:
        case KIND_BIT_SET: {
            u64 size = types->sizes[type];
            if (size == 16) {
                if (offset != 0) *memory = true;
                else {
                    classes[0] = sysv_merge_class(classes[0], SYSV_INTEGER);
                    classes[1] = sysv_merge_class(classes[1], SYSV_INTEGER);
                }
            } else if (size > 0) {
                if ((offset % size) != 0 || offset + size > 16) *memory = true;
                else classes[offset / 8] = sysv_merge_class(classes[offset / 8], SYSV_INTEGER);
            }
            break;
        }
        case KIND_POINTER:
        case KIND_MULTI_POINTER:
        case KIND_RAWPTR:
        case KIND_PROCEDURE:
        case KIND_CSTRING:
        case KIND_TYPEID:
            if ((offset % 8) != 0 || offset + 8 > 16) *memory = true;
            else classes[offset / 8] = sysv_merge_class(classes[offset / 8], SYSV_INTEGER);
            break;
        case KIND_FLOAT: {
            u64 size = types->sizes[type];
            if (size > 0) {
                if ((offset % size) != 0 || offset + size > 16) *memory = true;
                else classes[offset / 8] = sysv_merge_class(classes[offset / 8], SYSV_SSE);
            }
            break;
        }
        case KIND_STRUCT: {
            u32 first = types->field_firsts[type];
            u32 count = types->field_counts[type];
            for (u32 i = 0; i < count && !*memory; i++) {
                sysv_classify_fields(types, types->field_types[first + i], offset + types->field_offsets[first + i], classes, memory);
            }
            break;
        }
        case KIND_ARRAY: {
            u32 element = types->elements[type];
            u64 element_size = types->sizes[element];
            u64 count = types->counts[type];
            for (u64 i = 0; i < count && !*memory; i++) {
                sysv_classify_fields(types, element, offset + i * element_size, classes, memory);
            }
            break;
        }
        case KIND_SLICE:
        case KIND_STRING:
        case KIND_ANY:
            if (offset != 0) *memory = true;
            else {
                classes[0] = sysv_merge_class(classes[0], SYSV_INTEGER);
                classes[1] = sysv_merge_class(classes[1], SYSV_INTEGER);
            }
            break;
        default:
            *memory = true;
            break;
        }
    }
}

Sysv_Type sysv_classify_type(Types *types, u32 type) {
    Sysv_Type result = {{SYSV_NO_CLASS, SYSV_NO_CLASS}, {0, 0}, 0};
    u64 size = types->sizes[type];
    if (!type_in_memory(types, type)) {
        if (type != TYPE_VOID && size > 0) {
            result.classes[0] = types->kinds[type] == KIND_FLOAT ? SYSV_SSE : SYSV_INTEGER;
            result.sizes[0] = (u8)size;
            result.count = 1;
        }
    } else if (size == 0) {
        result.count = 0;
    } else if (size > 16) {
        result.classes[0] = SYSV_MEMORY;
        result.count = SYSV_COUNT_MEMORY;
    } else {
        u8 classes[2] = {SYSV_NO_CLASS, SYSV_NO_CLASS};
        bool memory = false;
        sysv_classify_fields(types, type, 0, classes, &memory);
        if (memory || classes[0] == SYSV_MEMORY || classes[1] == SYSV_MEMORY) {
            result.classes[0] = SYSV_MEMORY;
            result.count = SYSV_COUNT_MEMORY;
        } else {
            u8 eb_count = size > 8 ? 2 : 1;
            if (eb_count == 2 && classes[1] == SYSV_NO_CLASS) eb_count = 1;
            if (classes[0] == SYSV_NO_CLASS) {
                if (eb_count == 1) {
                    result.count = 0;
                } else {
                    result.classes[0] = SYSV_MEMORY;
                    result.count = SYSV_COUNT_MEMORY;
                }
            } else {
                result.classes[0] = classes[0];
                result.classes[1] = eb_count == 2 ? classes[1] : SYSV_NO_CLASS;
                result.sizes[0] = (u8)(size > 8 ? 8 : size);
                result.sizes[1] = eb_count == 2 ? (u8)(size - 8) : 0;
                result.count = eb_count;
            }
        }
    }
    return result;
}

Ir_Type sysv_eightbyte_ir_type(u8 cls, u8 size) {
    Ir_Type result = IR_64;
    if (cls == SYSV_SSE) {
        result = size <= 4 ? IR_F32 : IR_F64;
    } else {
        result = size == 1 ? IR_U8 : size == 2 ? IR_U16 : size == 4 ? IR_U32 : IR_64;
    }
    return result;
}

u32 sysv_plan_call(Types *types, u32 procedure_type, Sysv_Param *params, Sysv_Arg *args, u32 *stack_bytes_out) {
    u32 first = types->field_firsts[procedure_type];
    u32 param_count = types->field_counts[procedure_type];
    u32 gp = 0;
    u32 xmm = 0;
    u32 stack_offset = 0;
    u32 ir_index = 0;

    if (results_in_memory(types, procedure_type)) {
        if (args != NULL) {
            args[ir_index].kind = SYSV_ARG_REG;
            args[ir_index].reg_class = SYSV_INTEGER;
            args[ir_index].reg_index = (u8)gp;
            args[ir_index].stack_offset = 0;
            args[ir_index].byte_size = 8;
        }
        gp++;
        ir_index++;
    }

    for (u32 p = 0; p < param_count; p++) {
        u32 pt = types->field_types[first + p];
        Sysv_Type st = sysv_classify_type(types, pt);
        Sysv_Param sp;
        sp.ir_first = ir_index;
        sp.ir_count = 0;
        sp.kind = SYSV_PARAM_SCALAR;
        sp.info = st;

        if (!type_in_memory(types, pt)) {
            sp.ir_count = 1;
            sp.kind = SYSV_PARAM_SCALAR;
            bool is_sse = st.classes[0] == SYSV_SSE;
            if (is_sse && xmm < 8) {
                if (args != NULL) {
                    args[ir_index].kind = SYSV_ARG_REG;
                    args[ir_index].reg_class = SYSV_SSE;
                    args[ir_index].reg_index = (u8)xmm;
                    args[ir_index].stack_offset = 0;
                    args[ir_index].byte_size = st.sizes[0];
                }
                xmm++;
            } else if (!is_sse && gp < 6) {
                if (args != NULL) {
                    args[ir_index].kind = SYSV_ARG_REG;
                    args[ir_index].reg_class = SYSV_INTEGER;
                    args[ir_index].reg_index = (u8)gp;
                    args[ir_index].stack_offset = 0;
                    args[ir_index].byte_size = st.sizes[0];
                }
                gp++;
            } else {
                if (args != NULL) {
                    args[ir_index].kind = SYSV_ARG_STACK_SCALAR;
                    args[ir_index].reg_class = st.classes[0];
                    args[ir_index].reg_index = 0xFF;
                    args[ir_index].stack_offset = stack_offset;
                    args[ir_index].byte_size = st.sizes[0];
                }
                stack_offset += 8;
            }
            ir_index++;
        } else if (st.count == 0) {
            sp.ir_count = 0;
            sp.kind = SYSV_PARAM_EMPTY;
        } else {
            bool in_regs = false;
            if (st.count == 1 || st.count == 2) {
                u32 need_gp = 0;
                u32 need_xmm = 0;
                for (u32 e = 0; e < st.count; e++) {
                    if (st.classes[e] == SYSV_SSE) need_xmm++;
                    else if (st.classes[e] == SYSV_INTEGER) need_gp++;
                }
                if (gp + need_gp <= 6 && xmm + need_xmm <= 8) in_regs = true;
            }
            if (in_regs) {
                sp.ir_count = st.count;
                sp.kind = SYSV_PARAM_REG_AGGREGATE;
                for (u32 e = 0; e < st.count; e++) {
                    bool is_sse = st.classes[e] == SYSV_SSE;
                    if (args != NULL) {
                        args[ir_index].kind = SYSV_ARG_REG;
                        args[ir_index].reg_class = st.classes[e];
                        args[ir_index].reg_index = (u8)(is_sse ? xmm : gp);
                        args[ir_index].stack_offset = 0;
                        args[ir_index].byte_size = st.sizes[e];
                    }
                    if (is_sse) xmm++;
                    else gp++;
                    ir_index++;
                }
            } else {
                // SysV §3.2.3: if not enough registers remain, spill whole aggregate to stack
                // without consuming remaining GP or XMM registers.
                u32 align = types->aligns[pt] > 8 ? types->aligns[pt] : 8;
                stack_offset = (stack_offset + align - 1) & ~(align - 1);
                u32 size = (u32)types->sizes[pt];
                u32 rounded = (size + 7) & ~(u32)7;
                sp.ir_count = 1;
                sp.kind = SYSV_PARAM_MEMORY;
                if (args != NULL) {
                    args[ir_index].kind = SYSV_ARG_STACK_MEMORY;
                    args[ir_index].reg_class = SYSV_MEMORY;
                    args[ir_index].reg_index = 0xFF;
                    args[ir_index].stack_offset = stack_offset;
                    args[ir_index].byte_size = size;
                }
                stack_offset += rounded;
                ir_index++;
            }
        }
        if (params != NULL) params[p] = sp;
    }
    if (stack_bytes_out != NULL) *stack_bytes_out = (stack_offset + 15) & ~(u32)15;
    return ir_index;
}

bool results_in_memory(Types *types, u32 procedure_type) {
    u32 first = types->field_firsts[procedure_type] + types->field_counts[procedure_type];
    u32 count = types->result_counts[procedure_type];
    // rax, rdx, rcx and r8 hold four results: more go through memory.
    bool result = count > 4;
    for (u32 i = 0; i < count; i++) {
        u32 type = types->field_types[first + i];
        // Several results with a float among them go through memory too: the
        // registers of the results are the integer registers.
        if (type_in_memory(types, type) || (count > 1 && types->kinds[type] == KIND_FLOAT)) result = true;
    }
    // The call form "win64" (and "c" on Windows) returns a 1, 2, 4 or 8 byte record in rax.
    if (type_call_is_win64(types, procedure_type) && count == 1 && win64_register_type(types, types->field_types[first]) != IR_VOID) result = false;
    // The call form "c" on SysV returns <= 16-byte non-MEMORY aggregates in rax/rdx/xmm0/xmm1.
    if (type_call_is_sysv_c(types, procedure_type) && count == 1) {
        Sysv_Type st = sysv_classify_type(types, types->field_types[first]);
        if (st.count != SYSV_COUNT_MEMORY) result = false;
    }
    return result;
}

u64 results_layout(Types *types, u32 procedure_type, u64 *offsets, u32 *align) {
    u32 first = types->field_firsts[procedure_type] + types->field_counts[procedure_type];
    u64 offset = 0;
    u32 most = 8;
    for (u32 i = 0; i < types->result_counts[procedure_type]; i++) {
        u32 type = types->field_types[first + i];
        u32 a = types->aligns[type] == 0 ? 1 : types->aligns[type];
        if (a > most) most = a;
        offset = (offset + a - 1) & ~(u64)(a - 1);
        offsets[i] = offset;
        offset += types->sizes[type];
    }
    *align = most;
    u64 result = (offset + most - 1) & ~(u64)(most - 1);
    return result;
}

static bool type_signed(Types *types, u32 type) {
    return (types->flags[type] & TYPE_FLAG_SIGNED) != 0;
}

// The arrays of the IR grow by doubling in the arena of the procedure. The
// creation of each value and each block sets each of its elements, so the
// new memory is not zeroed: that zeroing was the largest cost of the lowering.
#define GROW(arena, array, type, old_count, new_count)                              \
    do {                                                                            \
        type *grown_ = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, type, new_count);      \
        if ((old_count) > 0) memcpy(grown_, array, sizeof(type) * (old_count));     \
        array = grown_;                                                             \
    } while (0)

static void values_grow(Lowerer *l) {
    ir_values_grow(l->ir, 1);
}

static void blocks_grow(Lowerer *l) {
    Ir *ir = l->ir;
    u32 capacity = ir->block_capacity == 0 ? 16 : ir->block_capacity * 2;
    GROW(l->arena, ir->block_instructions, U32_Array, ir->block_count, capacity);
    GROW(l->arena, ir->block_predecessors, U32_Array, ir->block_count, capacity);
    GROW(l->arena, l->block_sealed, u8, ir->block_count, capacity);
    GROW(l->arena, l->block_incomplete, U32_Array, ir->block_count, capacity);
    ir->block_capacity = capacity;
}

static u32 variable_new(Lowerer *l, Ir_Type type) {
    if (l->variable_count == l->variable_capacity) {
        u32 capacity = l->variable_capacity == 0 ? 16 : l->variable_capacity * 2;
        GROW(l->arena, l->variable_types, u8, l->variable_count, capacity);
        l->variable_capacity = capacity;
    }
    u32 result = l->variable_count++;
    l->variable_types[result] = (u8)type;
    return result;
}

static u32 value_new(Lowerer *l, Ir_Op op, Ir_Type type, u32 a, u32 b, u32 c, i64 constant) {
    Ir *ir = l->ir;
    if (ir->count == ir->capacity) values_grow(l);
    u32 result = ir->count++;
    ir->ops[result] = (u8)op;
    ir->types[result] = (u8)type;
    ir->b2[result] = 0;
    ir->a[result] = a;
    ir->b[result] = b;
    ir->c[result] = c;
    ir->constants[result] = constant;
    ir->blocks[result] = NO_BLOCK;
    ir->replacements[result] = IR_NO_VALUE;
    return result;
}

static u32 block_new(Lowerer *l) {
    Ir *ir = l->ir;
    if (ir->block_count == ir->block_capacity) blocks_grow(l);
    u32 result = ir->block_count++;
    ir->block_instructions[result] = (U32_Array){0};
    ir->block_predecessors[result] = (U32_Array){0};
    l->block_sealed[result] = 0;
    l->block_incomplete[result] = (U32_Array){0};
    return result;
}

// Code after a terminator goes to a block that no edge reaches.
static void ensure_block(Lowerer *l) {
    if (l->block == NO_BLOCK) {
        l->block = block_new(l);
        l->block_sealed[l->block] = 1;
    }
}

static u32 emit(Lowerer *l, Ir_Op op, Ir_Type type, u32 a, u32 b, u32 c) {
    ensure_block(l);
    u32 result = value_new(l, op, type, a, b, c, 0);
    l->ir->blocks[result] = l->block;
    u32_array_push(l->arena, &l->ir->block_instructions[l->block], result);
    if (ir_is_terminator(op)) l->block = NO_BLOCK;
    return result;
}

// A constant is no instruction: the backend writes it where it is used.
static u32 constant(Lowerer *l, Ir_Type type, i64 value) {
    return value_new(l, IR_CONSTANT, type, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE, value);
}

static void jump(Lowerer *l, u32 target) {
    if (l->block != NO_BLOCK) {
        u32_array_push(l->arena, &l->ir->block_predecessors[target], l->block);
        emit(l, IR_JUMP, IR_VOID, target, IR_NO_VALUE, IR_NO_VALUE);
    }
}

static void branch(Lowerer *l, u32 condition, u32 if_true, u32 if_false) {
    if (l->block != NO_BLOCK) {
        u32_array_push(l->arena, &l->ir->block_predecessors[if_true], l->block);
        u32_array_push(l->arena, &l->ir->block_predecessors[if_false], l->block);
        emit(l, IR_BRANCH, IR_VOID, condition, if_true, if_false);
    }
}

static u32 list_make(Lowerer *l, u32 count, const u32 *items) {
    U32_Array *extra = &l->ir->extra;
    u32 result = extra->count;
    u32_array_push(l->arena, extra, count);
    for (u32 i = 0; i < count; i++) u32_array_push(l->arena, extra, items[i]);
    return result;
}

// The SSA construction of Braun et al.
// The slot of the definition; a missing one is added with the key.
static u32 *definition_slot(Lowerer *l, u32 variable, u32 block, bool *found) {
    u64 key = ((u64)variable << 32) | block;
    u32 mask = l->definition_capacity - 1;
    u32 slot = (u32)((key * 0x9E3779B97F4A7C15u) >> 40) & mask;
    u32 *result = NULL;
    *found = false;
    while (result == NULL) {
        if (l->definition_keys[slot] == 0) {
            l->definition_keys[slot] = key + 1;
            l->definition_values[slot] = IR_NO_VALUE;
            result = &l->definition_values[slot];
        } else if (l->definition_keys[slot] == key + 1) {
            *found = true;
            result = &l->definition_values[slot];
        } else {
            slot = (slot + 1) & mask;
        }
    }
    return result;
}

static void definitions_grow(Lowerer *l) {
    u64 *old_keys = l->definition_keys;
    u32 *old_values = l->definition_values;
    u32 old_capacity = l->definition_capacity;
    l->definition_capacity = old_capacity == 0 ? 16 : old_capacity * 2;
    l->definition_keys = ARENA_PUSH_ARRAY(l->arena, u64, l->definition_capacity);
    l->definition_values = ARENA_PUSH_ARRAY(l->arena, u32, l->definition_capacity);
    for (u32 i = 0; i < old_capacity; i++) {
        if (old_keys[i] != 0) {
            u64 key = old_keys[i] - 1;
            bool found;
            *definition_slot(l, (u32)(key >> 32), (u32)key, &found) = old_values[i];
        }
    }
}

static void write_variable(Lowerer *l, u32 variable, u32 block, u32 value) {
    bool found;
    if ((l->definition_count + 1) * 2 > l->definition_capacity) definitions_grow(l);
    u32 *slot = definition_slot(l, variable, block, &found);
    if (!found) l->definition_count++;
    *slot = value;
}

static u32 read_variable(Lowerer *l, u32 variable, u32 block);

static u32 phi_new(Lowerer *l, u32 variable, u32 block) {
    Ir *ir = l->ir;
    u32 result = value_new(l, IR_PHI, (Ir_Type)l->variable_types[variable], IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE, 0);
    ir->blocks[result] = block;
    // The phis of a block come first in it.
    U32_Array *list = &ir->block_instructions[block];
    u32 at = 0;
    while (at < list->count && ir->ops[list->items[at]] == IR_PHI) at++;
    u32_array_push(l->arena, list, 0);
    for (u32 i = list->count - 1; i > at; i--) list->items[i] = list->items[i - 1];
    list->items[at] = result;
    return result;
}

static u32 try_remove_trivial_phi(Lowerer *l, u32 phi) {
    Ir *ir = l->ir;
    u32 list = ir->c[phi];
    u32 count = ir->extra.items[list];
    u32 same = IR_NO_VALUE;
    bool trivial = true;
    for (u32 i = 0; i < count && trivial; i++) {
        u32 operand = ir_resolve(ir, ir->extra.items[list + 1 + i]);
        if (operand == same || operand == phi) continue;
        if (same != IR_NO_VALUE) trivial = false;
        else same = operand;
    }
    u32 result = phi;
    if (trivial) {
        if (same == IR_NO_VALUE) same = constant(l, (Ir_Type)ir->types[phi], 0);
        ir->ops[phi] = IR_NOP;
        ir->replacements[phi] = same;
        result = same;
    }
    return result;
}

static u32 add_phi_operands(Lowerer *l, u32 variable, u32 phi) {
    Ir *ir = l->ir;
    U32_Array *predecessors = &ir->block_predecessors[ir->blocks[phi]];
    u32 count = predecessors->count;
    Temp scratch = scratch_begin(&l->arena, 1);
    u32 *operands = ARENA_PUSH_ARRAY(scratch.arena, u32, count + 1);
    for (u32 i = 0; i < count; i++) operands[i] = read_variable(l, variable, predecessors->items[i]);
    ir->c[phi] = list_make(l, count, operands);
    scratch_end(scratch);
    return try_remove_trivial_phi(l, phi);
}

static u32 read_variable(Lowerer *l, u32 variable, u32 block) {
    bool found;
    if ((l->definition_count + 1) * 2 > l->definition_capacity) definitions_grow(l);
    u32 *slot = definition_slot(l, variable, block, &found);
    if (!found) l->definition_count++;
    u32 result;
    if (found && *slot != IR_NO_VALUE) {
        result = ir_resolve(l->ir, *slot);
    } else if (!l->block_sealed[block]) {
        result = phi_new(l, variable, block);
        u32_array_push(l->arena, &l->block_incomplete[block], variable);
        u32_array_push(l->arena, &l->block_incomplete[block], result);
        write_variable(l, variable, block, result);
    } else if (l->ir->block_predecessors[block].count == 0) {
        result = constant(l, (Ir_Type)l->variable_types[variable], 0);
        write_variable(l, variable, block, result);
    } else if (l->ir->block_predecessors[block].count == 1) {
        result = read_variable(l, variable, l->ir->block_predecessors[block].items[0]);
        write_variable(l, variable, block, result);
    } else {
        u32 phi = phi_new(l, variable, block);
        write_variable(l, variable, block, phi);
        result = add_phi_operands(l, variable, phi);
        write_variable(l, variable, block, result);
    }
    return result;
}

static void seal_block(Lowerer *l, u32 block) {
    U32_Array *incomplete = &l->block_incomplete[block];
    for (u32 i = 0; i + 1 < incomplete->count; i += 2) add_phi_operands(l, incomplete->items[i], incomplete->items[i + 1]);
    incomplete->count = 0;
    l->block_sealed[block] = 1;
}

static void lower_error(Lowerer *l, u32 node, const char *message) {
    Data_Piece *piece = l->piece;
    if (piece == NULL) {
        source_error(l->s, l->s->token_starts[l->s->node_tokens[node]], message);
    } else {
        // The count goes on past the room: the join sees that an error came.
        if (piece->error_count < DATA_PIECE_ERRORS) {
            piece->error_nodes[piece->error_count] = node;
            piece->error_messages[piece->error_count] = message;
        }
        piece->error_count++;
    }
}

static Ir_Type node_ir_type(Lowerer *l, u32 node) {
    u32 type = l->program->node_types[node];
    Ir_Type result = type_in_memory(l->types, type) ? IR_64 : ir_type_of(l->types, type);
    if (result == IR_VOID && type != TYPE_VOID) lower_error(l, node, "values of this type come with a later layer of the compiler");
    return result;
}

static i64 constant_bits_of(Lowerer *l, u32 type_index, u32 index) {
    Constants *k = &l->program->constants;
    Ir_Type type = ir_type_of(l->types, type_index);
    i64 value = (i64)k->integers[index].low;
    if (k->kinds[index] == CONSTANT_FLOAT) {
        // The bits of the float, of its width.
        double f = k->floats[index];
        if (type == IR_F32) {
            float narrow = (float)f;
            u32 bits;
            memcpy(&bits, &narrow, 4);
            value = (i64)bits;
        } else {
            memcpy(&value, &f, 8);
        }
    } else if (type == IR_F32 || type == IR_F64) {
        // An integer constant in a float place: the checker made it a float constant.
        double f = (double)value;
        if (type == IR_F32) {
            float narrow = (float)f;
            u32 bits;
            memcpy(&bits, &narrow, 4);
            value = (i64)bits;
        } else {
            memcpy(&value, &f, 8);
        }
    }
    // A value in a register is extended by its type.
    switch (type) {
    case IR_S8: value = (i8)value; break;
    case IR_U8: value = (u8)value; break;
    case IR_S16: value = (i16)value; break;
    case IR_U16: value = (u16)value; break;
    case IR_S32: value = (i32)value; break;
    case IR_U32: value = (u32)value; break;
    default: break;
    }
    return value;
}

// The variable of a local entity: SSA, or a stack slot when its address is taken.
static void local_create(Lowerer *l, u32 entity) {
    Entities *e = &l->program->entities;
    u32 type = e->types[entity];
    if ((e->flags[entity] & ENTITY_ADDRESS_TAKEN) || type_in_memory(l->types, type)) {
        u32 slot = slot_new(l, l->types->sizes[type], l->types->aligns[type]);
        l->entity_slots[entity - l->entity_first] = slot + 1;
        if (l->scope_depth > 1 && l->defer_count < DEFER_MOST) {
            l->defer_contexts[l->defer_count] = IR_NO_VALUE;
            l->defer_slots[l->defer_count] = slot;
            l->defers[l->defer_count++] = 0;
        }
    } else {
        u32 variable = variable_new(l, ir_type_of(l->types, type));
        l->entity_variables[entity - l->entity_first] = variable + 1;
    }
}

static void local_write(Lowerer *l, u32 entity, u32 value) {
    if (l->entity_slots[entity - l->entity_first] != 0) {
        store_to(l, l->entity_slots[entity - l->entity_first] - 1, value, l->program->entities.types[entity]);
    } else {
        ensure_block(l);
        write_variable(l, l->entity_variables[entity - l->entity_first] - 1, l->block, value);
    }
}

static u32 local_read(Lowerer *l, u32 entity) {
    u32 result;
    if (l->entity_slots[entity - l->entity_first] != 0) {
        result = load_from(l, l->entity_slots[entity - l->entity_first] - 1, l->program->entities.types[entity]);
    } else {
        ensure_block(l);
        result = read_variable(l, l->entity_variables[entity - l->entity_first] - 1, l->block);
    }
    return result;
}

static u32 binary_value(Lowerer *l, Ir_Op op, Ir_Type type, u32 a, u32 b, bool is_signed) {
    u32 result = emit(l, op, type, a, b, IR_NO_VALUE);
    l->ir->b2[result] = is_signed ? 1 : 0;
    return result;
}

// An entity of the body; a @(static) variable lives in data, as a global.
static bool entity_is_local(Lowerer *l, u32 entity) {
    return entity >= l->entity_first && entity < l->entity_end && !(l->program->entities.flags[entity] & (ENTITY_GLOBAL | ENTITY_ALIAS));
}

static u32 data_address(Lowerer *l, Section section, u64 offset) {
    return value_new(l, IR_DATA, IR_64, section, (u32)offset, IR_NO_VALUE, 0);
}

static u32 global_address(Lowerer *l, u32 entity) {
    u32 result;
    if (l->piece != NULL) {
        result = data_address(l, SECTION_GLOBAL, entity);
    } else {
        Entities *e = &l->program->entities;
        Section section = e->kinds[entity] == ENTITY_CONSTANT || (e->flags[entity] & ENTITY_RODATA) ? SECTION_RODATA : SECTION_DATA;
        result = data_address(l, section, data_global(l->program, entity));
    }
    return result;
}

// The data of the lowering: in the piece of the procedure on a thread of the
// parallel phase, in rodata with no piece. Each one gives its section.
static u64 piece_reserve(Data_Piece *piece, u64 size, u64 align) {
    u8 *memory = (u8 *)arena_push(piece->bytes, size == 0 ? 1 : size, align);
    return (u64)(memory - piece->bytes->base) - piece->start;
}

static u8 *piece_at(Data_Piece *piece, u64 offset) {
    return piece->bytes->base + piece->start + offset;
}

static u64 lower_reserve(Lowerer *l, u64 size, u64 align, Section *section, u8 **at) {
    u64 result;
    if (l->piece != NULL) {
        result = piece_reserve(l->piece, size, align);
        *at = piece_at(l->piece, result);
        *section = SECTION_PIECE;
    } else {
        result = data_reserve(l->program, SECTION_RODATA, size, align);
        *at = l->program->rodata.base + result;
        *section = SECTION_RODATA;
    }
    return result;
}

// The bytes and a 0. With no piece, two equal strings have one offset.
static u64 lower_string_bytes(Lowerer *l, Text bytes, Section *section) {
    u64 result;
    if (l->piece != NULL) {
        u8 *at;
        result = lower_reserve(l, bytes.count + 1, 1, section, &at);
        memcpy(at, bytes.bytes, bytes.count);
    } else {
        result = data_string_bytes(l->program, bytes);
        *section = SECTION_RODATA;
    }
    return result;
}

static u32 string_bytes_address(Lowerer *l, Text bytes) {
    Section section;
    u64 offset = lower_string_bytes(l, bytes, &section);
    return data_address(l, section, offset);
}

static u32 slot_new(Lowerer *l, u64 size, u32 align) {
    return value_new(l, IR_SLOT, IR_64, (u32)(size == 0 ? 1 : size), align == 0 ? 1 : align, IR_NO_VALUE, 0);
}

static u32 address_add(Lowerer *l, u32 base, u64 offset) {
    u32 result = base;
    if (offset != 0) result = binary_value(l, IR_ADD, IR_64, base, constant(l, IR_64, (i64)offset), false);
    return result;
}

// Builds a 16-byte string header (ptr, len) in a stack slot using a RIP-relative
// pointer to raw UTF-8 bytes in .rodata so string literals emit zero .rodata rebases.
static u32 string_value(Lowerer *l, Text bytes) {
    u32 slot = slot_new(l, 16, 8);
    u32 data = string_bytes_address(l, bytes);
    emit(l, IR_STORE, IR_VOID, slot, data, IR_NO_VALUE);
    u32 length = constant(l, IR_64, (i64)bytes.count);
    u32 len_at = address_add(l, slot, 8);
    emit(l, IR_STORE, IR_VOID, len_at, length, IR_NO_VALUE);
    return slot;
}

// Returns true when an lvalue expression accesses memory through a ^volatile or [^]volatile pointer.
static bool lvalue_is_volatile(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    bool result = false;
    Node_Kind kind = (Node_Kind)s->node_kinds[node];
    if (kind == NODE_DEREFERENCE) {
        u32 ptr_type = program->node_types[s->node_a[node]];
        result = (types->flags[ptr_type] & TYPE_FLAG_VOLATILE) != 0;
    } else if (kind == NODE_SELECTOR) {
        u32 base = s->node_a[node];
        u32 base_type = program->node_types[base];
        if (types->kinds[base_type] == KIND_POINTER && (types->flags[base_type] & TYPE_FLAG_VOLATILE) != 0) result = true;
        else result = lvalue_is_volatile(l, base);
    } else if (kind == NODE_INDEX) {
        u32 base = s->node_a[node];
        u32 base_type = program->node_types[base];
        if ((types->kinds[base_type] == KIND_POINTER || types->kinds[base_type] == KIND_MULTI_POINTER) &&
            (types->flags[base_type] & TYPE_FLAG_VOLATILE) != 0) result = true;
        else result = lvalue_is_volatile(l, base);
    }
    return result;
}

static u32 sysv_load_eightbyte(Lowerer *l, u32 base, u64 offset, u8 size, u8 cls) {
    u32 address = address_add(l, base, offset);
    Ir_Type ir_type = sysv_eightbyte_ir_type(cls, size);
    u32 result;
    if (cls == SYSV_SSE || size == 1 || size == 2 || size == 4 || size == 8) {
        result = emit(l, IR_LOAD, ir_type, address, IR_NO_VALUE, IR_NO_VALUE);
    } else {
        // Non-power-of-two integer eightbyte (3, 5, 6, or 7 bytes): copy into a zeroed
        // 8-byte slot so the 64-bit load never reads past the struct boundary.
        u32 scratch = slot_new(l, 8, 8);
        emit(l, IR_ZERO, IR_VOID, scratch, IR_NO_VALUE, 8);
        emit(l, IR_COPY, IR_VOID, scratch, address, size);
        result = emit(l, IR_LOAD, IR_64, scratch, IR_NO_VALUE, IR_NO_VALUE);
    }
    return result;
}

static void sysv_store_eightbyte(Lowerer *l, u32 base, u64 offset, u8 size, u8 cls, u32 value) {
    u32 address = address_add(l, base, offset);
    if (cls == SYSV_SSE || size == 1 || size == 2 || size == 4 || size == 8) {
        emit(l, IR_STORE, IR_VOID, address, value, IR_NO_VALUE);
    } else {
        u32 scratch = slot_new(l, 8, 8);
        emit(l, IR_STORE, IR_VOID, scratch, value, IR_NO_VALUE);
        emit(l, IR_COPY, IR_VOID, address, scratch, size);
    }
}

// Writes a value of the type to the address: a store, or a copy of memory.
static void store_to_volatile(Lowerer *l, u32 address, u32 value, u32 type, bool is_volatile) {
    if (type_in_memory(l->types, type)) {
        u32 copy = emit(l, IR_COPY, IR_VOID, address, value, (u32)l->types->sizes[type]);
        if (is_volatile) l->ir->b2[copy] |= COPY_VOLATILE;
    } else {
        u32 store = emit(l, IR_STORE, IR_VOID, address, value, IR_NO_VALUE);
        if (is_volatile) l->ir->b2[store] |= STORE_VOLATILE;
    }
}

static void store_to(Lowerer *l, u32 address, u32 value, u32 type) {
    store_to_volatile(l, address, value, type, false);
}

// Reads a value of the type at the address: a load, or the address itself (or volatile copy).
static u32 load_from_volatile(Lowerer *l, u32 address, u32 type, bool is_volatile) {
    u32 result = address;
    if (type_in_memory(l->types, type)) {
        if (is_volatile) {
            result = slot_new(l, l->types->sizes[type], l->types->aligns[type]);
            u32 copy = emit(l, IR_COPY, IR_VOID, result, address, (u32)l->types->sizes[type]);
            l->ir->b2[copy] |= COPY_VOLATILE;
        }
    } else {
        result = emit(l, IR_LOAD, ir_type_of(l->types, type), address, IR_NO_VALUE, IR_NO_VALUE);
        if (is_volatile) l->ir->b2[result] |= LOAD_VOLATILE;
    }
    return result;
}

static u32 load_from(Lowerer *l, u32 address, u32 type) {
    return load_from_volatile(l, address, type, false);
}

static u32 tuple_source_type(Lowerer *l, u32 node) {
    u32 result = l->program->node_types[node];
    if (l->s->node_kinds[node] == NODE_CALL) {
        u32 callee = l->program->node_types[l->s->node_a[node]];
        if (l->types->kinds[callee] == KIND_PROCEDURE) result = callee;
    }
    return result;
}

// The result i of a call or tuple expression: in a register, or in the record of the hidden pointer.
static u32 call_result(Lowerer *l, u32 call, u32 callee_type, u32 i) {
    Types *types = l->types;
    u32 first = types->kinds[callee_type] == KIND_TUPLE
              ? types->field_firsts[callee_type]
              : types->field_firsts[callee_type] + types->field_counts[callee_type];
    u32 type = types->field_types[first + i];
    u32 result;
    // A call with a hidden pointer of its results; an intrinsic gives its results in registers.
    bool is_call = l->ir->ops[call] == IR_CALL || l->ir->ops[call] == IR_CALL_INDIRECT;
    if (!is_call && call + 1 == l->pair_first && i == 1) {
        result = l->pair_second;
    } else if (is_call && l->ir->b[call] != IR_NO_VALUE) {
        u64 offsets[256];
        u32 align;
        results_layout(types, callee_type, offsets, &align);
        result = load_from(l, address_add(l, l->ir->b[call], offsets[i]), type);
    } else if (i == 0) {
        result = call;
    } else {
        result = emit(l, IR_RESULT, ir_type_of(types, type), call, i, IR_NO_VALUE);
    }
    return result;
}

static u32 lower_address(Lowerer *l, u32 node);
static u32 slice_literal(Lowerer *l, u32 node, u32 type);
static u32 lower_condition_branch(Lowerer *l, u32 node, u32 if_true, u32 if_false);

// && and ||: the right operand runs only when it decides.
static u32 lower_logical(Lowerer *l, u32 node) {
    u32 right_block = block_new(l);
    u32 true_block = block_new(l);
    u32 false_block = block_new(l);
    u32 join = block_new(l);
    lower_condition_branch(l, node, true_block, false_block);
    (void)right_block;
    seal_block(l, right_block);
    seal_block(l, true_block);
    seal_block(l, false_block);
    // A variable of its own carries the value to the join.
    u32 variable = variable_new(l, IR_U8);
    l->block = true_block;
    write_variable(l, variable, true_block, constant(l, IR_U8, 1));
    jump(l, join);
    l->block = false_block;
    write_variable(l, variable, false_block, constant(l, IR_U8, 0));
    jump(l, join);
    seal_block(l, join);
    l->block = join;
    u32 result = read_variable(l, variable, join);
    return result;
}

// Branches on a boolean expression, with the short circuit of && and ||.
static u32 lower_condition_branch(Lowerer *l, u32 node, u32 if_true, u32 if_false) {
    Source *s = l->s;
    Program *program = l->program;
    Token_Kind op = (Token_Kind)s->token_kinds[s->node_tokens[node]];
    if (program->node_modes[node] != MODE_CONSTANT && s->node_kinds[node] == NODE_BINARY && (op == TOKEN_AND_AND || op == TOKEN_OR_OR)) {
        u32 middle = block_new(l);
        if (op == TOKEN_AND_AND) lower_condition_branch(l, s->node_a[node], middle, if_false);
        else lower_condition_branch(l, s->node_a[node], if_true, middle);
        seal_block(l, middle);
        l->block = middle;
        lower_condition_branch(l, s->node_b[node], if_true, if_false);
    } else if (program->node_modes[node] != MODE_CONSTANT && s->node_kinds[node] == NODE_UNARY && op == TOKEN_NOT) {
        lower_condition_branch(l, s->node_a[node], if_false, if_true);
    } else {
        u32 value = lower_expression(l, node);
        branch(l, value, if_true, if_false);
    }
    return 0;
}

static Ir_Op comparison_op(Token_Kind kind) {
    Ir_Op result = IR_EQUAL;
    switch (kind) {
    case TOKEN_EQUAL_EQUAL: result = IR_EQUAL; break;
    case TOKEN_NOT_EQUAL: result = IR_NOT_EQUAL; break;
    case TOKEN_LESS: result = IR_LESS; break;
    case TOKEN_LESS_EQUAL: result = IR_LESS_EQUAL; break;
    case TOKEN_GREATER: result = IR_GREATER; break;
    case TOKEN_GREATER_EQUAL: result = IR_GREATER_EQUAL; break;
    default: break;
    }
    return result;
}

// A comparison of two strings: the bytes in order, then the lengths.
static u32 union_tag(Lowerer *l, u32 address, u32 union_type);

// The equality of two strings: other lengths differ at once, else the bytes
// until the first that differs. No order is built: a loop of the bytes and
// one branch for each, as clang makes of memcmp == 0.
static u32 lower_string_equal(Lowerer *l, Token_Kind op, u32 a, u32 b) {
    u32 a_data = emit(l, IR_LOAD, IR_64, a, IR_NO_VALUE, IR_NO_VALUE);
    u32 a_length = emit(l, IR_LOAD, IR_64, address_add(l, a, 8), IR_NO_VALUE, IR_NO_VALUE);
    u32 b_data = emit(l, IR_LOAD, IR_64, b, IR_NO_VALUE, IR_NO_VALUE);
    u32 b_length = emit(l, IR_LOAD, IR_64, address_add(l, b, 8), IR_NO_VALUE, IR_NO_VALUE);
    bool equal = op == TOKEN_EQUAL_EQUAL;
    u32 verdict = variable_new(l, IR_U8);
    u32 counter = variable_new(l, IR_64);
    ensure_block(l);
    write_variable(l, counter, l->block, constant(l, IR_64, 0));
    u32 head = block_new(l);
    u32 body = block_new(l);
    u32 next = block_new(l);
    u32 same = block_new(l);
    u32 differ = block_new(l);
    u32 join = block_new(l);
    branch(l, binary_value(l, IR_EQUAL, IR_U8, a_length, b_length, false), head, differ);
    l->block = head;
    u32 i = read_variable(l, counter, head);
    branch(l, binary_value(l, IR_LESS, IR_U8, i, a_length, false), body, same);
    seal_block(l, body);
    l->block = body;
    u32 x = emit(l, IR_LOAD, IR_U8, binary_value(l, IR_ADD, IR_64, a_data, i, false), IR_NO_VALUE, IR_NO_VALUE);
    u32 y = emit(l, IR_LOAD, IR_U8, binary_value(l, IR_ADD, IR_64, b_data, i, false), IR_NO_VALUE, IR_NO_VALUE);
    branch(l, binary_value(l, IR_NOT_EQUAL, IR_U8, x, y, false), differ, next);
    seal_block(l, next);
    l->block = next;
    write_variable(l, counter, next, binary_value(l, IR_ADD, IR_64, i, constant(l, IR_64, 1), false));
    jump(l, head);
    seal_block(l, head);
    seal_block(l, same);
    l->block = same;
    write_variable(l, verdict, same, constant(l, IR_U8, equal ? 1 : 0));
    jump(l, join);
    seal_block(l, differ);
    l->block = differ;
    write_variable(l, verdict, differ, constant(l, IR_U8, equal ? 0 : 1));
    jump(l, join);
    seal_block(l, join);
    l->block = join;
    u32 result = read_variable(l, verdict, join);
    return result;
}

static u32 lower_string_order(Lowerer *l, Token_Kind op, u32 a, u32 b) {
    u32 a_data = emit(l, IR_LOAD, IR_64, a, IR_NO_VALUE, IR_NO_VALUE);
    u32 a_length = emit(l, IR_LOAD, IR_64, address_add(l, a, 8), IR_NO_VALUE, IR_NO_VALUE);
    u32 b_data = emit(l, IR_LOAD, IR_64, b, IR_NO_VALUE, IR_NO_VALUE);
    u32 b_length = emit(l, IR_LOAD, IR_64, address_add(l, b, 8), IR_NO_VALUE, IR_NO_VALUE);
    // order: -1, 0 or 1, by the first byte that differs, else by the lengths.
    u32 order = variable_new(l, IR_64);
    u32 counter = variable_new(l, IR_64);
    u32 shorter_less = binary_value(l, IR_LESS, IR_U8, a_length, b_length, false);
    u32 shorter = emit(l, IR_SELECT, IR_64, shorter_less, a_length, b_length);
    ensure_block(l);
    write_variable(l, counter, l->block, constant(l, IR_64, 0));
    u32 head = block_new(l);
    u32 body = block_new(l);
    u32 differ = block_new(l);
    u32 next = block_new(l);
    u32 lengths = block_new(l);
    u32 join = block_new(l);
    jump(l, head);
    l->block = head;
    u32 i = read_variable(l, counter, head);
    branch(l, binary_value(l, IR_LESS, IR_U8, i, shorter, false), body, lengths);
    seal_block(l, body);
    l->block = body;
    u32 x = emit(l, IR_LOAD, IR_U8, binary_value(l, IR_ADD, IR_64, a_data, i, false), IR_NO_VALUE, IR_NO_VALUE);
    u32 y = emit(l, IR_LOAD, IR_U8, binary_value(l, IR_ADD, IR_64, b_data, i, false), IR_NO_VALUE, IR_NO_VALUE);
    branch(l, binary_value(l, IR_NOT_EQUAL, IR_U8, x, y, false), differ, next);
    seal_block(l, differ);
    l->block = differ;
    // One value for each statement: the order of the arguments of a C call is
    // not fixed, and the numbers of the values must not depend on it.
    u32 byte_less = binary_value(l, IR_LESS, IR_U8, x, y, false);
    u32 minus_one = constant(l, IR_64, -1);
    u32 plus_one = constant(l, IR_64, 1);
    write_variable(l, order, differ, emit(l, IR_SELECT, IR_64, byte_less, minus_one, plus_one));
    jump(l, join);
    seal_block(l, next);
    l->block = next;
    write_variable(l, counter, next, binary_value(l, IR_ADD, IR_64, i, constant(l, IR_64, 1), false));
    jump(l, head);
    seal_block(l, head);
    seal_block(l, lengths);
    l->block = lengths;
    u32 same_length = binary_value(l, IR_EQUAL, IR_U8, a_length, b_length, false);
    u32 zero = constant(l, IR_64, 0);
    u32 one = constant(l, IR_64, 1);
    u32 equal_or_greater = emit(l, IR_SELECT, IR_64, same_length, zero, one);
    u32 less_one = constant(l, IR_64, -1);
    u32 by_length = emit(l, IR_SELECT, IR_64, shorter_less, less_one, equal_or_greater);
    write_variable(l, order, lengths, by_length);
    jump(l, join);
    seal_block(l, join);
    l->block = join;
    u32 result_order = read_variable(l, order, join);
    Ir_Op compare = IR_EQUAL;
    switch (op) {
    case TOKEN_EQUAL_EQUAL: compare = IR_EQUAL; break;
    case TOKEN_NOT_EQUAL: compare = IR_NOT_EQUAL; break;
    case TOKEN_LESS: compare = IR_LESS; break;
    case TOKEN_LESS_EQUAL: compare = IR_LESS_EQUAL; break;
    case TOKEN_GREATER: compare = IR_GREATER; break;
    default: compare = IR_GREATER_EQUAL; break;
    }
    u32 result = binary_value(l, compare, IR_U8, result_order, constant(l, IR_64, 0), true);
    return result;
}

static u32 lower_string_compare(Lowerer *l, Token_Kind op, u32 a, u32 b) {
    u32 result;
    if (op == TOKEN_EQUAL_EQUAL || op == TOKEN_NOT_EQUAL) result = lower_string_equal(l, op, a, b);
    else result = lower_string_order(l, op, a, b);
    return result;
}

// The halves of a value of 128 bits.
typedef struct Wide {
    u32 low;
    u32 high;
} Wide;

static Wide wide_load(Lowerer *l, u32 address) {
    Wide result;
    result.low = emit(l, IR_LOAD, IR_64, address, IR_NO_VALUE, IR_NO_VALUE);
    u32 high_address = address_add(l, address, 8);
    result.high = emit(l, IR_LOAD, IR_64, high_address, IR_NO_VALUE, IR_NO_VALUE);
    return result;
}

static u32 wide_store(Lowerer *l, Wide value) {
    u32 result = slot_new(l, 16, 16);
    emit(l, IR_STORE, IR_VOID, result, value.low, IR_NO_VALUE);
    u32 high_address = address_add(l, result, 8);
    emit(l, IR_STORE, IR_VOID, high_address, value.high, IR_NO_VALUE);
    return result;
}

static u32 wide_zero(Lowerer *l) {
    return constant(l, IR_64, 0);
}

static Wide wide_add(Lowerer *l, Wide a, Wide b) {
    Wide result;
    u32 low = binary_value(l, IR_ADD, IR_64, a.low, b.low, false);
    u32 carry = binary_value(l, IR_LESS, IR_U8, low, a.low, false);
    u32 carry_word = emit(l, IR_CONVERT, IR_64, carry, IR_NO_VALUE, IR_NO_VALUE);
    u32 high = binary_value(l, IR_ADD, IR_64, a.high, b.high, false);
    result.high = binary_value(l, IR_ADD, IR_64, high, carry_word, false);
    result.low = low;
    return result;
}

static Wide wide_subtract(Lowerer *l, Wide a, Wide b) {
    Wide result;
    u32 low = binary_value(l, IR_SUBTRACT, IR_64, a.low, b.low, false);
    u32 borrow = binary_value(l, IR_LESS, IR_U8, a.low, b.low, false);
    u32 borrow_word = emit(l, IR_CONVERT, IR_64, borrow, IR_NO_VALUE, IR_NO_VALUE);
    u32 high = binary_value(l, IR_SUBTRACT, IR_64, a.high, b.high, false);
    result.high = binary_value(l, IR_SUBTRACT, IR_64, high, borrow_word, false);
    result.low = low;
    return result;
}

static Wide wide_negate(Lowerer *l, Wide a) {
    Wide zero;
    zero.low = wide_zero(l);
    zero.high = wide_zero(l);
    Wide result = wide_subtract(l, zero, a);
    return result;
}

static Wide wide_select(Lowerer *l, u32 condition, Wide a, Wide b) {
    Wide result;
    u32 low = emit(l, IR_SELECT, IR_64, condition, a.low, b.low);
    u32 high = emit(l, IR_SELECT, IR_64, condition, a.high, b.high);
    result.low = low;
    result.high = high;
    return result;
}

// The product of two words, all 128 bits: the low word and the high word
// of one mul.
static Wide word_product(Lowerer *l, u32 a, u32 b) {
    Wide result;
    u32 low = binary_value(l, IR_MULTIPLY, IR_64, a, b, false);
    u32 high = emit(l, IR_MULTIPLY_HIGH, IR_64, a, b, IR_NO_VALUE);
    result.low = low;
    result.high = high;
    return result;
}

static Wide wide_multiply(Lowerer *l, Wide a, Wide b) {
    Wide product = word_product(l, a.low, b.low);
    u32 cross_a = binary_value(l, IR_MULTIPLY, IR_64, a.low, b.high, false);
    u32 cross_b = binary_value(l, IR_MULTIPLY, IR_64, a.high, b.low, false);
    u32 high = binary_value(l, IR_ADD, IR_64, product.high, cross_a, false);
    Wide result;
    result.high = binary_value(l, IR_ADD, IR_64, high, cross_b, false);
    result.low = product.low;
    return result;
}

// Shifts by a count in a word. A shift of the IR by the width or more gives
// 0, so the two cases of a count below and above 64 combine with no branch.
static Wide wide_shift(Lowerer *l, bool left, bool arithmetic, Wide a, u32 count) {
    u32 sixty_four = constant(l, IR_64, 64);
    u32 below = binary_value(l, IR_LESS, IR_U8, count, sixty_four, false);
    u32 rest = binary_value(l, IR_SUBTRACT, IR_64, sixty_four, count, false);
    u32 past = binary_value(l, IR_SUBTRACT, IR_64, count, sixty_four, false);
    Wide near;
    Wide far;
    if (left) {
        near.low = emit(l, IR_SHIFT_LEFT, IR_64, a.low, count, 64);
        u32 high = emit(l, IR_SHIFT_LEFT, IR_64, a.high, count, 64);
        u32 carried = emit(l, IR_SHIFT_RIGHT, IR_64, a.low, rest, 64);
        near.high = binary_value(l, IR_OR, IR_64, high, carried, false);
        far.low = wide_zero(l);
        far.high = emit(l, IR_SHIFT_LEFT, IR_64, a.low, past, 64);
    } else {
        u32 low = emit(l, IR_SHIFT_RIGHT, IR_64, a.low, count, 64);
        u32 carried = emit(l, IR_SHIFT_LEFT, IR_64, a.high, rest, 64);
        near.low = binary_value(l, IR_OR, IR_64, low, carried, false);
        near.high = emit(l, IR_SHIFT_RIGHT, IR_64, a.high, count, 64);
        l->ir->b2[near.high] = arithmetic ? 1 : 0;
        far.low = emit(l, IR_SHIFT_RIGHT, IR_64, a.high, past, 64);
        l->ir->b2[far.low] = arithmetic ? 1 : 0;
        if (arithmetic) {
            u32 sixty_three = constant(l, IR_64, 63);
            far.high = emit(l, IR_SHIFT_RIGHT, IR_64, a.high, sixty_three, 64);
            l->ir->b2[far.high] = 1;
        } else {
            far.high = wide_zero(l);
        }
    }
    Wide result = wide_select(l, below, near, far);
    return result;
}

static u32 wide_compare(Lowerer *l, Ir_Op op, Wide a, Wide b, bool is_signed) {
    u32 result;
    if (op == IR_EQUAL || op == IR_NOT_EQUAL) {
        u32 low = binary_value(l, IR_XOR, IR_64, a.low, b.low, false);
        u32 high = binary_value(l, IR_XOR, IR_64, a.high, b.high, false);
        u32 both = binary_value(l, IR_OR, IR_64, low, high, false);
        u32 zero = wide_zero(l);
        result = binary_value(l, op, IR_U8, both, zero, false);
    } else {
        // The high halves decide, with the sign; equal high halves leave it to the low ones.
        u32 high_equal = binary_value(l, IR_EQUAL, IR_U8, a.high, b.high, false);
        u32 by_high = binary_value(l, op, IR_U8, a.high, b.high, is_signed);
        u32 by_low = binary_value(l, op, IR_U8, a.low, b.low, false);
        result = emit(l, IR_SELECT, IR_U8, high_equal, by_low, by_high);
    }
    return result;
}

// Division by 128 steps of shift and subtract: the runtime library of
// formula does not exist yet, so each site holds its loop.
static void wide_divide_unsigned(Lowerer *l, Wide a, Wide b, Wide *quotient, Wide *remainder) {
    Wide zero;
    zero.low = wide_zero(l);
    zero.high = wide_zero(l);
    u32 zero_divisor = wide_compare(l, IR_EQUAL, b, zero, false);
    u32 trap_block = block_new(l);
    u32 start = block_new(l);
    branch(l, zero_divisor, trap_block, start);
    seal_block(l, trap_block);
    seal_block(l, start);
    l->block = trap_block;
    emit(l, IR_TRAP, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
    l->block = start;
    u32 variables[5];
    for (u32 i = 0; i < 5; i++) variables[i] = variable_new(l, IR_64);
    u32 steps_start = constant(l, IR_64, 128);
    write_variable(l, variables[0], start, steps_start);
    for (u32 i = 1; i < 5; i++) {
        u32 nothing = wide_zero(l);
        write_variable(l, variables[i], start, nothing);
    }
    u32 head = block_new(l);
    u32 body = block_new(l);
    u32 exit = block_new(l);
    jump(l, head);
    l->block = head;
    u32 steps = read_variable(l, variables[0], head);
    u32 none = wide_zero(l);
    u32 more = binary_value(l, IR_NOT_EQUAL, IR_U8, steps, none, false);
    branch(l, more, body, exit);
    seal_block(l, body);
    l->block = body;
    u32 counter = read_variable(l, variables[0], body);
    u32 one = constant(l, IR_64, 1);
    u32 bit = binary_value(l, IR_SUBTRACT, IR_64, counter, one, false);
    Wide q;
    q.low = read_variable(l, variables[1], body);
    q.high = read_variable(l, variables[2], body);
    Wide r;
    r.low = read_variable(l, variables[3], body);
    r.high = read_variable(l, variables[4], body);
    // r = r << 1 | the bit of a.
    u32 sixty_four = constant(l, IR_64, 64);
    u32 past = binary_value(l, IR_SUBTRACT, IR_64, bit, sixty_four, false);
    u32 from_low = emit(l, IR_SHIFT_RIGHT, IR_64, a.low, bit, 64);
    u32 from_high = emit(l, IR_SHIFT_RIGHT, IR_64, a.high, past, 64);
    u32 a_bit = binary_value(l, IR_OR, IR_64, from_low, from_high, false);
    a_bit = binary_value(l, IR_AND, IR_64, a_bit, one, false);
    Wide shifted = wide_shift(l, true, false, r, one);
    shifted.low = binary_value(l, IR_OR, IR_64, shifted.low, a_bit, false);
    u32 fits = wide_compare(l, IR_GREATER_EQUAL, shifted, b, false);
    Wide reduced = wide_subtract(l, shifted, b);
    Wide next_r = wide_select(l, fits, reduced, shifted);
    Wide fit;
    fit.low = emit(l, IR_CONVERT, IR_64, fits, IR_NO_VALUE, IR_NO_VALUE);
    fit.high = wide_zero(l);
    Wide q_bit = wide_shift(l, true, false, fit, bit);
    Wide next_q;
    next_q.low = binary_value(l, IR_OR, IR_64, q.low, q_bit.low, false);
    next_q.high = binary_value(l, IR_OR, IR_64, q.high, q_bit.high, false);
    write_variable(l, variables[0], body, bit);
    write_variable(l, variables[1], body, next_q.low);
    write_variable(l, variables[2], body, next_q.high);
    write_variable(l, variables[3], body, next_r.low);
    write_variable(l, variables[4], body, next_r.high);
    jump(l, head);
    seal_block(l, head);
    seal_block(l, exit);
    l->block = exit;
    quotient->low = read_variable(l, variables[1], exit);
    quotient->high = read_variable(l, variables[2], exit);
    remainder->low = read_variable(l, variables[3], exit);
    remainder->high = read_variable(l, variables[4], exit);
}

static void wide_divide(Lowerer *l, Wide a, Wide b, bool is_signed, Wide *quotient, Wide *remainder) {
    if (!is_signed) {
        wide_divide_unsigned(l, a, b, quotient, remainder);
    } else {
        // The magnitudes, then the signs: the quotient is negative when the
        // signs differ, the remainder has the sign of the dividend.
        u32 zero = wide_zero(l);
        u32 a_negative = binary_value(l, IR_LESS, IR_U8, a.high, zero, true);
        u32 b_negative = binary_value(l, IR_LESS, IR_U8, b.high, zero, true);
        Wide negated = wide_negate(l, a);
        Wide a_magnitude = wide_select(l, a_negative, negated, a);
        negated = wide_negate(l, b);
        Wide b_magnitude = wide_select(l, b_negative, negated, b);
        Wide q;
        Wide r;
        wide_divide_unsigned(l, a_magnitude, b_magnitude, &q, &r);
        u32 differ = binary_value(l, IR_XOR, IR_U8, a_negative, b_negative, false);
        negated = wide_negate(l, q);
        *quotient = wide_select(l, differ, negated, q);
        negated = wide_negate(l, r);
        *remainder = wide_select(l, a_negative, negated, r);
    }
}

// A word from a value of any integer type, for a count of a shift.
static u32 word_of(Lowerer *l, u32 value, u32 type) {
    u32 result;
    if (type_wide(l->types, type)) result = emit(l, IR_LOAD, IR_64, value, IR_NO_VALUE, IR_NO_VALUE);
    else result = emit(l, IR_CONVERT, IR_64, value, IR_NO_VALUE, IR_NO_VALUE);
    return result;
}

// An operation on integers of 128 bits: the address of the result, or a
// boolean for a comparison. a and b are addresses; b is a count for a shift.
// The word of a bit set of 128 bits that holds the bit, and the bit in it.
static u32 wide_bit_word(Lowerer *l, Wide set, u32 bit, u32 *in_word) {
    u32 sixty_four = constant(l, IR_64, 64);
    u32 upper = binary_value(l, IR_GREATER_EQUAL, IR_U8, bit, sixty_four, false);
    u32 mask = constant(l, IR_64, 63);
    *in_word = binary_value(l, IR_AND, IR_64, bit, mask, false);
    return emit(l, IR_SELECT, IR_64, upper, set.high, set.low);
}

static u32 wide_operation(Lowerer *l, Token_Kind op, u32 type, u32 a_address, u32 b_value, u32 b_type) {
    bool is_signed = type_signed(l->types, type);
    Wide a = wide_load(l, a_address);
    Wide value = a;
    u32 result = IR_NO_VALUE;
    bool set = l->types->kinds[type] == KIND_BIT_SET;
    // A bit set: + is the union, - the difference.
    if (set && op == TOKEN_PLUS) op = TOKEN_OR;
    if (set && op == TOKEN_MINUS) op = TOKEN_AND_NOT;
    bool subset = set && (op == TOKEN_LESS || op == TOKEN_LESS_EQUAL || op == TOKEN_GREATER || op == TOKEN_GREATER_EQUAL);
    if (subset) {
        // a <= b: no bit of a outside b; a < b: and a != b. >= and > swap the sides.
        Wide b = wide_load(l, b_value);
        bool swap = op == TOKEN_GREATER_EQUAL || op == TOKEN_GREATER;
        Wide inner = swap ? b : a;
        Wide outer = swap ? a : b;
        u32 outside_low = emit(l, IR_NOT, IR_64, outer.low, IR_NO_VALUE, IR_NO_VALUE);
        u32 outside_high = emit(l, IR_NOT, IR_64, outer.high, IR_NO_VALUE, IR_NO_VALUE);
        u32 extra_low = binary_value(l, IR_AND, IR_64, inner.low, outside_low, false);
        u32 extra_high = binary_value(l, IR_AND, IR_64, inner.high, outside_high, false);
        u32 extra = binary_value(l, IR_OR, IR_64, extra_low, extra_high, false);
        u32 zero = constant(l, IR_64, 0);
        result = binary_value(l, IR_EQUAL, IR_U8, extra, zero, false);
        if (op == TOKEN_LESS || op == TOKEN_GREATER) {
            u32 differ = wide_compare(l, IR_NOT_EQUAL, a, b, false);
            result = binary_value(l, IR_AND, IR_U8, result, differ, false);
        }
    } else if (op == TOKEN_SHIFT_LEFT || op == TOKEN_SHIFT_RIGHT) {
        u32 count = word_of(l, b_value, b_type);
        value = wide_shift(l, op == TOKEN_SHIFT_LEFT, is_signed, a, count);
        result = wide_store(l, value);
    } else {
        Wide b = wide_load(l, b_value);
        switch (op) {
        case TOKEN_PLUS: value = wide_add(l, a, b); break;
        case TOKEN_MINUS: value = wide_subtract(l, a, b); break;
        case TOKEN_STAR: value = wide_multiply(l, a, b); break;
        case TOKEN_SLASH:
        case TOKEN_PERCENT:
        case TOKEN_PERCENT_PERCENT: {
            Wide q;
            Wide r;
            wide_divide(l, a, b, is_signed, &q, &r);
            value = op == TOKEN_SLASH ? q : r;
            if (op == TOKEN_PERCENT_PERCENT && is_signed) {
                // The sign of the divisor: r + b when r is not 0 and the signs differ.
                Wide zero;
                zero.low = wide_zero(l);
                zero.high = zero.low;
                u32 nonzero = wide_compare(l, IR_NOT_EQUAL, r, zero, false);
                u32 signs = binary_value(l, IR_XOR, IR_64, r.high, b.high, false);
                u32 differ = binary_value(l, IR_LESS, IR_U8, signs, zero.low, true);
                u32 both = binary_value(l, IR_AND, IR_U8, nonzero, differ, false);
                Wide adjusted = wide_add(l, r, b);
                value = wide_select(l, both, adjusted, r);
            }
            break;
        }
        case TOKEN_AND:
        case TOKEN_OR:
        case TOKEN_TILDE:
        case TOKEN_AND_NOT: {
            Ir_Op bitwise = op == TOKEN_OR ? IR_OR : op == TOKEN_TILDE ? IR_XOR : IR_AND;
            if (op == TOKEN_AND_NOT) {
                b.low = emit(l, IR_NOT, IR_64, b.low, IR_NO_VALUE, IR_NO_VALUE);
                b.high = emit(l, IR_NOT, IR_64, b.high, IR_NO_VALUE, IR_NO_VALUE);
            }
            value.low = binary_value(l, bitwise, IR_64, a.low, b.low, false);
            value.high = binary_value(l, bitwise, IR_64, a.high, b.high, false);
            break;
        }
        default:
            result = wide_compare(l, comparison_op(op), a, b, is_signed);
            break;
        }
        if (result == IR_NO_VALUE) result = wide_store(l, value);
    }
    return result;
}

static bool union_has_tag(Types *types, u32 union_type);
static Ir_Type tag_ir_type(Types *types, u32 union_type);
static u32 place_value(Lowerer *l, u32 node, u32 place_type);
static void assertion_failed(Lowerer *l, u32 node, u32 message_node);
static void bounds_check(Lowerer *l, u32 node, u32 index, u32 limit, bool slice);
static u32 cstring_length(Lowerer *l, u32 pointer);
static u32 lower_string_compare(Lowerer *l, Token_Kind op, u32 a, u32 b);

// Vectors live in memory in the debug mode: each operation works lane by
// lane with the scalar operations of the IR.
static u32 lane_address(Lowerer *l, u32 vector, u32 element, u32 lane) {
    return address_add(l, vector, (u64)lane * l->types->sizes[element]);
}

static u32 lane_load(Lowerer *l, u32 vector, u32 element, u32 lane) {
    u32 address = lane_address(l, vector, element, lane);
    return emit(l, IR_LOAD, ir_type_of(l->types, element), address, IR_NO_VALUE, IR_NO_VALUE);
}

static void lane_store(Lowerer *l, u32 vector, u32 element, u32 lane, u32 value) {
    u32 address = lane_address(l, vector, element, lane);
    emit(l, IR_STORE, IR_VOID, address, value, IR_NO_VALUE);
}

// The scalar operation of a binary operator on one lane.
static u32 lane_operation(Lowerer *l, Token_Kind op, u32 element, u32 x, u32 y) {
    Types *types = l->types;
    Ir_Type type = ir_type_of(types, element);
    bool is_signed = type_signed(types, element);
    u32 result = IR_NO_VALUE;
    switch (op) {
    case TOKEN_PLUS: result = binary_value(l, IR_ADD, type, x, y, is_signed); break;
    case TOKEN_MINUS: result = binary_value(l, IR_SUBTRACT, type, x, y, is_signed); break;
    case TOKEN_STAR: result = binary_value(l, IR_MULTIPLY, type, x, y, is_signed); break;
    case TOKEN_SLASH: result = binary_value(l, IR_DIVIDE, type, x, y, is_signed); break;
    case TOKEN_PERCENT: result = binary_value(l, IR_REMAINDER, type, x, y, is_signed); break;
    case TOKEN_AND: result = binary_value(l, IR_AND, type, x, y, false); break;
    case TOKEN_OR: result = binary_value(l, IR_OR, type, x, y, false); break;
    case TOKEN_TILDE: result = binary_value(l, IR_XOR, type, x, y, false); break;
    case TOKEN_AND_NOT: {
        u32 inverted = emit(l, IR_NOT, type, y, IR_NO_VALUE, IR_NO_VALUE);
        result = binary_value(l, IR_AND, type, x, inverted, false);
        break;
    }
    case TOKEN_SHIFT_LEFT:
    case TOKEN_SHIFT_RIGHT:
        result = emit(l, op == TOKEN_SHIFT_LEFT ? IR_SHIFT_LEFT : IR_SHIFT_RIGHT, type, x, y, (u32)types->sizes[element] * 8);
        l->ir->b2[result] = is_signed ? 1 : 0;
        break;
    default:
        break;
    }
    return result;
}

static u32 vector_new(Lowerer *l, u32 vector) {
    return slot_new(l, l->types->sizes[vector], l->types->aligns[vector]);
}

// The operation of SSE2 for an operator on a vector of 16 bytes, or false
// when the lanes go one by one: integer division and remainder, shifts, the
// product of lanes other than 16 bits (pmulld is SSE4.1).
//
// In the release mode a vector of 4 lanes or fewer keeps its lanes: scalar
// replacement puts each lane in a register, and the chains of the lanes run
// side by side, which beats a store and a load of 16 bytes for each
// operation (measure in src/md/infrastructure/compiler_architecture.md).
static bool vector_in_sse(Lowerer *l, u32 vector);

static bool vector_sse(Lowerer *l, Token_Kind op, u32 vector, Vector_Op *operation) {
    Types *types = l->types;
    u32 element = types->elements[vector];
    bool floats = types->kinds[element] == KIND_FLOAT;
    u64 lane = types->sizes[element];
    bool result = vector_in_sse(l, vector);
    switch (op) {
    case TOKEN_PLUS: *operation = VECTOR_ADD; break;
    case TOKEN_MINUS: *operation = VECTOR_SUBTRACT; break;
    case TOKEN_STAR: *operation = VECTOR_MULTIPLY; result = result && (floats || lane == 2); break;
    case TOKEN_SLASH: *operation = VECTOR_DIVIDE; result = result && floats; break;
    case TOKEN_AND: *operation = VECTOR_AND; result = result && !floats; break;
    case TOKEN_OR: *operation = VECTOR_OR; result = result && !floats; break;
    case TOKEN_TILDE: *operation = VECTOR_XOR; result = result && !floats; break;
    case TOKEN_AND_NOT: *operation = VECTOR_AND_NOT; result = result && !floats; break;
    default: result = false; break;
    }
    return result;
}

// Whether the operations of a vector type go to SSE: 16 bytes. The release
// mode keeps the vectors in xmm registers (vectors_promote).
static bool vector_in_sse(Lowerer *l, u32 vector) {
    return l->types->sizes[vector] == 16;
}

// A #simd literal whose lanes are all constants: its bytes in rodata, so a
// vector operation loads it whole. Lanes written one by one and then loaded
// as 16 bytes would wait for the stores (no store forwarding).
static bool vector_constant(Lowerer *l, u32 node, u32 *address) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 type = program->node_types[node];
    u32 element = types->elements[type];
    u32 elements = s->node_b[node];
    u32 count = list_count(s, elements);
    // Lanes that stay lanes fold as constants from their stores instead.
    bool result = types->kinds[type] == KIND_SIMD && vector_in_sse(l, type) && (types->kinds[element] == KIND_INTEGER || types->kinds[element] == KIND_FLOAT) &&
                  types->sizes[element] <= 8 && count <= types->counts[type];
    for (u32 i = 0; i < count && result; i++) {
        u32 item = list_items(s, elements)[i];
        Constant_Kind kind = (Constant_Kind)program->constants.kinds[program->node_constants[item]];
        result = s->node_kinds[item] != NODE_FIELD_VALUE && program->node_modes[item] == MODE_CONSTANT && (kind == CONSTANT_INTEGER || kind == CONSTANT_FLOAT);
    }
    if (result) {
        Section section;
        u8 *at;
        u64 size = types->sizes[element];
        u64 offset = lower_reserve(l, types->sizes[type], 16, &section, &at);
        memset(at, 0, types->sizes[type]);
        for (u32 i = 0; i < count; i++) {
            u32 constant = program->node_constants[list_items(s, elements)[i]];
            u64 bits;
            if (types->kinds[element] == KIND_FLOAT) {
                double value = program->constants.kinds[constant] == CONSTANT_FLOAT ? program->constants.floats[constant] : (double)(i64)program->constants.integers[constant].low;
                float narrow = (float)value;
                if (size == 4) {
                    u32 word;
                    memcpy(&word, &narrow, 4);
                    bits = word;
                } else {
                    memcpy(&bits, &value, 8);
                }
            } else {
                bits = program->constants.integers[constant].low;
            }
            memcpy(at + i * size, &bits, size);
        }
        *address = data_address(l, section, offset);
    }
    return result;
}

static u32 vector_binary(Lowerer *l, Token_Kind op, u32 vector, u32 a, u32 b) {
    u32 element = l->types->elements[vector];
    u32 result = vector_new(l, vector);
    Vector_Op operation;
    bool sse = vector_sse(l, op, vector, &operation);
    if (sse) {
        u32 instruction = emit(l, IR_VECTOR, ir_type_of(l->types, element), result, a, b);
        l->ir->b2[instruction] = (u8)operation;
    }
    for (u32 lane = 0; lane < l->types->counts[vector] && !sse; lane++) {
        u32 x = lane_load(l, a, element, lane);
        u32 y = lane_load(l, b, element, lane);
        u32 value = lane_operation(l, op, element, x, y);
        lane_store(l, result, element, lane, value);
    }
    return result;
}

// Arrays: the operator on each element. A number on one side goes to each element.
static u32 array_binary(Lowerer *l, Token_Kind op, u32 array, u32 a, u32 b, u32 a_type, u32 b_type) {
    Types *types = l->types;
    u32 element = types->elements[array];
    bool a_array = types->kinds[a_type] == KIND_ARRAY;
    bool b_array = types->kinds[b_type] == KIND_ARRAY;
    u32 result = vector_new(l, array);
    for (u32 lane = 0; lane < types->counts[array]; lane++) {
        u32 x = a_array ? lane_load(l, a, element, lane) : a;
        u32 y = b_array ? lane_load(l, b, element, lane) : b;
        u32 value = lane_operation(l, op, element, x, y);
        lane_store(l, result, element, lane, value);
    }
    return result;
}

static u32 vector_unary(Lowerer *l, Token_Kind op, u32 vector, u32 a) {
    u32 element = l->types->elements[vector];
    Ir_Type type = ir_type_of(l->types, element);
    u32 result = vector_new(l, vector);
    for (u32 lane = 0; lane < l->types->counts[vector]; lane++) {
        u32 x = lane_load(l, a, element, lane);
        u32 value = op == TOKEN_PLUS ? x : emit(l, op == TOKEN_MINUS ? IR_NEGATE : IR_NOT, type, x, IR_NO_VALUE, IR_NO_VALUE);
        lane_store(l, result, element, lane, value);
    }
    return result;
}

// The least and the greatest value of an integer element, as words.
static i64 element_least(Types *types, u32 element) {
    u32 bits = (u32)types->sizes[element] * 8;
    return type_signed(types, element) ? (i64)((u64)-1 << (bits - 1)) : 0;
}

static i64 element_greatest(Types *types, u32 element) {
    u32 bits = (u32)types->sizes[element] * 8;
    i64 result = bits == 64 ? -1 : (i64)(((u64)1 << bits) - 1);
    if (type_signed(types, element)) result = (i64)(((u64)1 << (bits - 1)) - 1);
    return result;
}

static u32 lane_saturating(Lowerer *l, bool add, u32 element, u32 x, u32 y) {
    Types *types = l->types;
    Ir_Type type = ir_type_of(types, element);
    u32 result;
    if (type_signed(types, element)) {
        u32 r = binary_value(l, add ? IR_ADD : IR_SUBTRACT, type, x, y, true);
        // The overflow of an addition: x and y share a sign that r lacks; of
        // a subtraction: x and y differ in sign and r lacks the sign of x.
        u32 left = binary_value(l, IR_XOR, IR_64, x, r, false);
        u32 right = add ? binary_value(l, IR_XOR, IR_64, y, r, false) : binary_value(l, IR_XOR, IR_64, x, y, false);
        u32 both = binary_value(l, IR_AND, IR_64, left, right, false);
        u32 zero = constant(l, IR_64, 0);
        u32 overflow = binary_value(l, IR_LESS, IR_U8, both, zero, true);
        u32 negative = binary_value(l, IR_LESS, IR_U8, x, zero, true);
        u32 least = constant(l, type, element_least(types, element));
        u32 greatest = constant(l, type, element_greatest(types, element));
        u32 limit = emit(l, IR_SELECT, type, negative, least, greatest);
        result = emit(l, IR_SELECT, type, overflow, limit, r);
    } else if (add) {
        u32 r = binary_value(l, IR_ADD, type, x, y, false);
        u32 wrapped = binary_value(l, IR_LESS, IR_U8, r, x, false);
        u32 greatest = constant(l, type, element_greatest(types, element));
        result = emit(l, IR_SELECT, type, wrapped, greatest, r);
    } else {
        u32 r = binary_value(l, IR_SUBTRACT, type, x, y, false);
        u32 under = binary_value(l, IR_LESS, IR_U8, x, y, false);
        u32 zero = constant(l, type, 0);
        result = emit(l, IR_SELECT, type, under, zero, r);
    }
    return result;
}

// min or max of one lane: the comparison of the element type, then a select.
static u32 lane_extreme(Lowerer *l, bool least, u32 element, u32 x, u32 y) {
    Types *types = l->types;
    Ir_Type type = ir_type_of(types, element);
    u32 less = binary_value(l, IR_LESS, IR_U8, x, y, type_signed(types, element));
    u32 result = least ? emit(l, IR_SELECT, type, less, x, y) : emit(l, IR_SELECT, type, less, y, x);
    return result;
}

// If a vector expression broadcasts one scalar to all lanes (Four(c),
// cast(Four)c, or a constant literal with equal lanes), returns that scalar
// node so SSE2 uniform shifts can avoid per-lane lowering.
static u32 uniform_vector_scalar(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 result = 0;
    if (s->node_kinds[node] == NODE_CAST && s->token_kinds[s->node_tokens[node]] != TOKEN_TRANSMUTE) {
        u32 inner = s->node_b[node];
        if (types->kinds[program->node_types[inner]] != KIND_SIMD) result = inner;
    } else if (s->node_kinds[node] == NODE_CALL && program->node_modes[s->node_a[node]] == MODE_TYPE && list_count(s, s->node_b[node]) == 1) {
        u32 inner = list_items(s, s->node_b[node])[0];
        if (types->kinds[program->node_types[inner]] != KIND_SIMD) result = inner;
    } else if (s->node_kinds[node] == NODE_COMPOUND && types->kinds[program->node_types[node]] == KIND_SIMD) {
        u32 list = s->node_b[node];
        u32 count = list_count(s, list);
        u32 vector = program->node_types[node];
        if (count == types->counts[vector] && count > 0) {
            u32 first = list_items(s, list)[0];
            bool same = s->node_kinds[first] != NODE_FIELD_VALUE && program->node_modes[first] == MODE_CONSTANT &&
                        program->constants.kinds[program->node_constants[first]] == CONSTANT_INTEGER;
            u64 expected = same ? program->constants.integers[program->node_constants[first]].low : 0;
            for (u32 i = 1; i < count && same; i++) {
                u32 item = list_items(s, list)[i];
                if (s->node_kinds[item] == NODE_FIELD_VALUE || program->node_modes[item] != MODE_CONSTANT ||
                    program->constants.kinds[program->node_constants[item]] != CONSTANT_INTEGER ||
                    program->constants.integers[program->node_constants[item]].low != expected) {
                    same = false;
                }
            }
            if (same) result = first;
        }
    }
    return result;
}

static u32 lower_vector_intrinsic(Lowerer *l, u32 node, Builtin builtin) {
    Source *s = l->s;
    Types *types = l->types;
    Program *program = l->program;
    u32 arguments = s->node_b[node];
    u32 count = list_count(s, arguments);
    u32 *items = list_items(s, arguments);
    u32 vector = program->node_types[items[0]];
    u32 element = types->elements[vector];
    u32 lanes = (u32)types->counts[vector];
    Ir_Type type = ir_type_of(types, element);
    u32 a = lower_expression(l, items[0]);
    u32 result = IR_NO_VALUE;
    switch (builtin) {
    case BUILTIN_SIMD_ADD: case BUILTIN_SIMD_SUB: case BUILTIN_SIMD_MUL: case BUILTIN_SIMD_DIV: case BUILTIN_SIMD_REM:
    case BUILTIN_SIMD_AND: case BUILTIN_SIMD_OR: case BUILTIN_SIMD_XOR: case BUILTIN_SIMD_AND_NOT: case BUILTIN_SIMD_SHL: case BUILTIN_SIMD_SHR: {
        static const Token_Kind tokens[] = {TOKEN_PLUS, TOKEN_MINUS, TOKEN_STAR, TOKEN_SLASH, TOKEN_PERCENT, TOKEN_AND, TOKEN_OR,
                                            TOKEN_TILDE, TOKEN_AND_NOT, TOKEN_SHIFT_LEFT, TOKEN_SHIFT_RIGHT};
        u32 shift_scalar = (builtin == BUILTIN_SIMD_SHL || builtin == BUILTIN_SIMD_SHR) ? uniform_vector_scalar(l, items[1]) : 0;
        u64 lane_size = types->sizes[element];
        bool sse_shift = shift_scalar != 0 && vector_in_sse(l, vector) && types->kinds[element] == KIND_INTEGER &&
                         (lane_size == 2 || lane_size == 4 || (lane_size == 8 && (builtin == BUILTIN_SIMD_SHL || !type_signed(types, element))));
        if (sse_shift) {
            u32 shift = lower_expression(l, shift_scalar);
            if (l->ir->types[shift] != IR_64) shift = emit(l, IR_CONVERT, IR_64, shift, IR_NO_VALUE, IR_NO_VALUE);
            result = vector_new(l, vector);
            u32 v = emit(l, IR_VECTOR, type, result, a, shift);
            l->ir->b2[v] = (u8)(builtin == BUILTIN_SIMD_SHL ? VECTOR_SHIFT_LEFT : VECTOR_SHIFT_RIGHT);
            break;
        }
        u32 b = lower_expression(l, items[1]);
        u32 counts = program->node_types[items[1]];
        if (counts != vector) {
            // The counts of a shift in lanes of another unsigned type.
            Token_Kind op = tokens[builtin - BUILTIN_SIMD_ADD];
            u32 count_element = types->elements[counts];
            result = vector_new(l, vector);
            for (u32 lane = 0; lane < lanes; lane++) {
                u32 x = lane_load(l, a, element, lane);
                u32 shift = lane_load(l, b, count_element, lane);
                u32 y = shift;
                if (ir_type_of(types, count_element) != type) y = emit(l, IR_CONVERT, type, shift, IR_NO_VALUE, IR_NO_VALUE);
                if (types->sizes[count_element] > types->sizes[element]) {
                    // A count past the width of the lane gives 0 or the sign, as a shift of the language.
                    u32 width = constant(l, ir_type_of(types, count_element), (i64)types->sizes[element] * 8);
                    u32 past = binary_value(l, IR_GREATER_EQUAL, IR_U8, shift, width, false);
                    u32 most = constant(l, type, (i64)types->sizes[element] * 8);
                    y = emit(l, IR_SELECT, type, past, most, y);
                }
                lane_store(l, result, element, lane, lane_operation(l, op, element, x, y));
            }
        } else {
            result = vector_binary(l, tokens[builtin - BUILTIN_SIMD_ADD], vector, a, b);
        }
        break;
    }
    case BUILTIN_SIMD_NEG:
        result = vector_unary(l, TOKEN_MINUS, vector, a);
        break;
    case BUILTIN_SIMD_ABS:
        result = vector_new(l, vector);
        for (u32 lane = 0; lane < lanes; lane++) {
            u32 x = lane_load(l, a, element, lane);
            u32 value = x;
            if (type_signed(types, element) || type_is_float(types, element)) {
                u32 negated = emit(l, IR_NEGATE, type, x, IR_NO_VALUE, IR_NO_VALUE);
                u32 zero = constant(l, type, 0);
                u32 below = binary_value(l, IR_LESS, IR_U8, x, zero, true);
                value = emit(l, IR_SELECT, type, below, negated, x);
            }
            lane_store(l, result, element, lane, value);
        }
        break;
    case BUILTIN_SIMD_MIN:
    case BUILTIN_SIMD_MAX:
    case BUILTIN_SIMD_SATURATING_ADD:
    case BUILTIN_SIMD_SATURATING_SUB: {
        u32 b = lower_expression(l, items[1]);
        result = vector_new(l, vector);
        for (u32 lane = 0; lane < lanes; lane++) {
            u32 x = lane_load(l, a, element, lane);
            u32 y = lane_load(l, b, element, lane);
            u32 value;
            if (builtin == BUILTIN_SIMD_MIN || builtin == BUILTIN_SIMD_MAX) value = lane_extreme(l, builtin == BUILTIN_SIMD_MIN, element, x, y);
            else value = lane_saturating(l, builtin == BUILTIN_SIMD_SATURATING_ADD, element, x, y);
            lane_store(l, result, element, lane, value);
        }
        break;
    }
    case BUILTIN_SIMD_CLAMP: {
        u32 least = lower_expression(l, items[1]);
        u32 greatest = lower_expression(l, items[2]);
        result = vector_new(l, vector);
        for (u32 lane = 0; lane < lanes; lane++) {
            u32 x = lane_load(l, a, element, lane);
            u32 low = lane_load(l, least, element, lane);
            u32 high = lane_load(l, greatest, element, lane);
            u32 raised = lane_extreme(l, false, element, x, low);
            u32 value = lane_extreme(l, true, element, raised, high);
            lane_store(l, result, element, lane, value);
        }
        break;
    }
    case BUILTIN_SIMD_LANES_EQ: case BUILTIN_SIMD_LANES_NE: case BUILTIN_SIMD_LANES_LT:
    case BUILTIN_SIMD_LANES_LE: case BUILTIN_SIMD_LANES_GT: case BUILTIN_SIMD_LANES_GE: {
        static const Ir_Op comparisons[] = {IR_EQUAL, IR_NOT_EQUAL, IR_LESS, IR_LESS_EQUAL, IR_GREATER, IR_GREATER_EQUAL};
        u32 b = lower_expression(l, items[1]);
        u32 mask = program->node_types[node];
        u32 mask_element = types->elements[mask];
        Ir_Type mask_type = ir_type_of(types, mask_element);
        result = vector_new(l, mask);
        for (u32 lane = 0; lane < lanes; lane++) {
            u32 x = lane_load(l, a, element, lane);
            u32 y = lane_load(l, b, element, lane);
            u32 holds = binary_value(l, comparisons[builtin - BUILTIN_SIMD_LANES_EQ], IR_U8, x, y, type_signed(types, element));
            u32 ones = constant(l, mask_type, element_greatest(types, mask_element));
            u32 zero = constant(l, mask_type, 0);
            u32 value = emit(l, IR_SELECT, mask_type, holds, ones, zero);
            lane_store(l, result, mask_element, lane, value);
        }
        break;
    }
    case BUILTIN_SIMD_EXTRACT: {
        u32 lane = (u32)program->constants.integers[program->node_constants[items[1]]].low;
        result = lane_load(l, a, element, lane);
        break;
    }
    case BUILTIN_SIMD_REPLACE: {
        u32 lane = (u32)program->constants.integers[program->node_constants[items[1]]].low;
        u32 value = lower_expression(l, items[2]);
        result = vector_new(l, vector);
        emit(l, IR_COPY, IR_VOID, result, a, (u32)types->sizes[vector]);
        lane_store(l, result, element, lane, value);
        break;
    }
    case BUILTIN_SIMD_REDUCE_ADD: case BUILTIN_SIMD_REDUCE_MUL: case BUILTIN_SIMD_REDUCE_MIN: case BUILTIN_SIMD_REDUCE_MAX:
    case BUILTIN_SIMD_REDUCE_AND: case BUILTIN_SIMD_REDUCE_OR: case BUILTIN_SIMD_REDUCE_XOR: {
        // From the first lane to the last, in order.
        result = lane_load(l, a, element, 0);
        for (u32 lane = 1; lane < lanes; lane++) {
            u32 x = lane_load(l, a, element, lane);
            switch (builtin) {
            case BUILTIN_SIMD_REDUCE_ADD: result = lane_operation(l, TOKEN_PLUS, element, result, x); break;
            case BUILTIN_SIMD_REDUCE_MUL: result = lane_operation(l, TOKEN_STAR, element, result, x); break;
            case BUILTIN_SIMD_REDUCE_MIN: result = lane_extreme(l, true, element, result, x); break;
            case BUILTIN_SIMD_REDUCE_MAX: result = lane_extreme(l, false, element, result, x); break;
            case BUILTIN_SIMD_REDUCE_AND: result = lane_operation(l, TOKEN_AND, element, result, x); break;
            case BUILTIN_SIMD_REDUCE_OR: result = lane_operation(l, TOKEN_OR, element, result, x); break;
            default: result = lane_operation(l, TOKEN_TILDE, element, result, x); break;
            }
        }
        break;
    }
    case BUILTIN_SIMD_SHUFFLE: {
        u32 b = lower_expression(l, items[1]);
        u32 shuffled = program->node_types[node];
        result = vector_new(l, shuffled);
        for (u32 i = 2; i < count; i++) {
            u32 index = (u32)program->constants.integers[program->node_constants[items[i]]].low;
            u32 value = index < lanes ? lane_load(l, a, element, index) : lane_load(l, b, element, index - lanes);
            lane_store(l, result, element, i - 2, value);
        }
        break;
    }
    case BUILTIN_SIMD_SELECT: {
        u32 values = program->node_types[items[1]];
        u32 value_element = types->elements[values];
        Ir_Type value_type = ir_type_of(types, value_element);
        u32 x = lower_expression(l, items[1]);
        u32 y = lower_expression(l, items[2]);
        result = vector_new(l, values);
        for (u32 lane = 0; lane < lanes; lane++) {
            u32 condition = lane_load(l, a, element, lane);
            u32 zero = constant(l, type, 0);
            u32 holds = binary_value(l, IR_NOT_EQUAL, IR_U8, condition, zero, false);
            u32 first = lane_load(l, x, value_element, lane);
            u32 second = lane_load(l, y, value_element, lane);
            u32 value = emit(l, IR_SELECT, value_type, holds, first, second);
            lane_store(l, result, value_element, lane, value);
        }
        break;
    }
    default:
        break;
    }
    return result;
}

// a == b of two values of the type at the addresses: 1 or 0. Records go
// field by field, arrays element by element: a loop past 16 elements.
static u32 lower_equal(Lowerer *l, u32 type, u32 a, u32 b) {
    Types *types = l->types;
    Type_Kind kind = (Type_Kind)types->kinds[type];
    u32 result;
    if (kind == KIND_STRUCT) {
        result = constant(l, IR_U8, 1);
        for (u32 i = 0; i < types->field_counts[type]; i++) {
            u32 field = types->field_firsts[type] + i;
            u32 x = address_add(l, a, types->field_offsets[field]);
            u32 y = address_add(l, b, types->field_offsets[field]);
            u32 same = lower_equal(l, types->field_types[field], x, y);
            result = binary_value(l, IR_AND, IR_U8, result, same, false);
        }
    } else if (kind == KIND_ARRAY && types->counts[type] <= 16) {
        u32 element = types->elements[type];
        result = constant(l, IR_U8, 1);
        for (u32 i = 0; i < types->counts[type]; i++) {
            u32 x = address_add(l, a, (u64)i * types->sizes[element]);
            u32 y = address_add(l, b, (u64)i * types->sizes[element]);
            u32 same = lower_equal(l, element, x, y);
            result = binary_value(l, IR_AND, IR_U8, result, same, false);
        }
    } else if (kind == KIND_ARRAY) {
        // A loop over the elements while they are equal.
        u32 element = types->elements[type];
        u32 counter = variable_new(l, IR_64);
        u32 equal = variable_new(l, IR_U8);
        ensure_block(l);
        u32 zero = constant(l, IR_64, 0);
        u32 yes = constant(l, IR_U8, 1);
        write_variable(l, counter, l->block, zero);
        write_variable(l, equal, l->block, yes);
        u32 head = block_new(l);
        u32 body = block_new(l);
        u32 exit = block_new(l);
        jump(l, head);
        l->block = head;
        u32 index = read_variable(l, counter, head);
        u32 so_far = read_variable(l, equal, head);
        u32 count = constant(l, IR_64, (i64)types->counts[type]);
        u32 inside = binary_value(l, IR_LESS, IR_U8, index, count, false);
        u32 go_on = binary_value(l, IR_AND, IR_U8, inside, so_far, false);
        branch(l, go_on, body, exit);
        seal_block(l, body);
        l->block = body;
        u32 size = constant(l, IR_64, (i64)types->sizes[element]);
        u32 offset = binary_value(l, IR_MULTIPLY, IR_64, index, size, false);
        u32 x = binary_value(l, IR_ADD, IR_64, a, offset, false);
        u32 y = binary_value(l, IR_ADD, IR_64, b, offset, false);
        u32 same = lower_equal(l, element, x, y);
        write_variable(l, equal, l->block, same);
        u32 one = constant(l, IR_64, 1);
        u32 next = binary_value(l, IR_ADD, IR_64, index, one, false);
        write_variable(l, counter, l->block, next);
        jump(l, head);
        seal_block(l, head);
        seal_block(l, exit);
        l->block = exit;
        result = read_variable(l, equal, exit);
    } else if (kind == KIND_UNION) {
        u32 variants = types->field_counts[type];
        u32 first = types->field_firsts[type];
        if (variants == 0) {
            result = constant(l, IR_U8, 1);
        } else if (!union_has_tag(types, type) || (types->flags[type] & TYPE_FLAG_NIL_TAG)) {
            result = lower_equal(l, types->field_types[first], a, b);
        } else {
            bool no_nil = (types->flags[type] & TYPE_FLAG_NO_NIL) != 0;
            Ir_Type tag_type = tag_ir_type(types, type);
            ensure_block(l);
            u32 eq_var = variable_new(l, IR_U8);
            u32 zero = constant(l, IR_U8, 0);
            write_variable(l, eq_var, l->block, zero);
            u32 tag_a = union_tag(l, a, type);
            u32 tag_b = union_tag(l, b, type);
            u32 same_tag = binary_value(l, IR_EQUAL, IR_U8, tag_a, tag_b, false);
            u32 check_payload = block_new(l);
            u32 done = block_new(l);
            branch(l, same_tag, check_payload, done);
            seal_block(l, check_payload);
            l->block = check_payload;
            if (!no_nil) {
                u32 one = constant(l, IR_U8, 1);
                write_variable(l, eq_var, l->block, one);
            }
            for (u32 i = 0; i < variants; i++) {
                u32 variant = types->field_types[first + i];
                if (no_nil && i + 1 == variants) {
                    u32 same = lower_equal(l, variant, a, b);
                    write_variable(l, eq_var, l->block, same);
                    jump(l, done);
                } else {
                    i64 expected = (i64)i + (no_nil ? 0 : 1);
                    u32 tag_const = constant(l, tag_type, expected);
                    u32 is_variant = binary_value(l, IR_EQUAL, IR_U8, tag_a, tag_const, false);
                    u32 match_block = block_new(l);
                    u32 next_block = i + 1 < variants ? block_new(l) : done;
                    branch(l, is_variant, match_block, next_block);
                    seal_block(l, match_block);
                    l->block = match_block;
                    u32 same = lower_equal(l, variant, a, b);
                    write_variable(l, eq_var, l->block, same);
                    jump(l, done);
                    if (i + 1 < variants) {
                        seal_block(l, next_block);
                        l->block = next_block;
                    }
                }
            }
            seal_block(l, done);
            l->block = done;
            result = read_variable(l, eq_var, done);
        }
    } else if (kind == KIND_STRING) {
        result = lower_string_compare(l, TOKEN_EQUAL_EQUAL, a, b);
    } else if (type_wide(types, type)) {
        result = wide_operation(l, TOKEN_EQUAL_EQUAL, type, a, b, type);
    } else {
        u32 x = load_from(l, a, type);
        u32 y = load_from(l, b, type);
        result = binary_value(l, IR_EQUAL, IR_U8, x, y, type_signed(types, type));
    }
    return result;
}

static u32 any_is_nil(Lowerer *l, u32 value) {
    u32 zero = constant(l, IR_64, 0);
    u32 data = emit(l, IR_LOAD, IR_64, value, IR_NO_VALUE, IR_NO_VALUE);
    u32 id_place = address_add(l, value, 8);
    u32 id = emit(l, IR_LOAD, IR_64, id_place, IR_NO_VALUE, IR_NO_VALUE);
    u32 combined = binary_value(l, IR_OR, IR_64, data, id, false);
    u32 result = binary_value(l, IR_EQUAL, IR_U8, combined, zero, false);
    return result;
}

// Whether the slice at the address has no data or no element: Odin calls it nil.
static u32 slice_empty(Lowerer *l, u32 slice) {
    u32 zero = constant(l, IR_64, 0);
    u32 data = emit(l, IR_LOAD, IR_64, slice, IR_NO_VALUE, IR_NO_VALUE);
    u32 count_place = address_add(l, slice, 8);
    u32 count = emit(l, IR_LOAD, IR_64, count_place, IR_NO_VALUE, IR_NO_VALUE);
    u32 no_data = binary_value(l, IR_EQUAL, IR_U8, data, zero, false);
    u32 no_element = binary_value(l, IR_EQUAL, IR_U8, count, zero, false);
    return binary_value(l, IR_OR, IR_U8, no_data, no_element, false);
}

// Checked arithmetic (+?, -?, *?): returns wrapped result and sets *overflowed (1 on overflow).
static u32 checked_integer(Lowerer *l, Builtin builtin, u32 int_type, u32 a, u32 b, u32 *overflowed) {
    Types *types = l->types;
    u32 bits = (u32)types->sizes[int_type] * 8;
    bool is_signed = type_signed(types, int_type);
    Ir_Type ir_type = ir_type_of(types, int_type);
    u32 result;
    if (bits == 64) {
        result = overflow_word(l, builtin, a, b, is_signed, overflowed);
    } else {
        Ir_Op op = builtin == BUILTIN_OVERFLOW_ADD ? IR_ADD : builtin == BUILTIN_OVERFLOW_SUB ? IR_SUBTRACT : IR_MULTIPLY;
        u32 wide_a = emit(l, IR_CONVERT, IR_64, a, IR_NO_VALUE, IR_NO_VALUE);
        u32 wide_b = emit(l, IR_CONVERT, IR_64, b, IR_NO_VALUE, IR_NO_VALUE);
        u32 exact = binary_value(l, op, IR_64, wide_a, wide_b, is_signed);
        result = emit(l, IR_CONVERT, ir_type, exact, IR_NO_VALUE, IR_NO_VALUE);
        u32 back = emit(l, IR_CONVERT, IR_64, result, IR_NO_VALUE, IR_NO_VALUE);
        *overflowed = binary_value(l, IR_NOT_EQUAL, IR_U8, exact, back, false);
    }
    return result;
}

// Saturating integer arithmetic (+|, -|, *|) for any integer type up to 64 bits.
static u32 saturating_integer(Lowerer *l, Token_Kind op, u32 int_type, u32 a, u32 b) {
    u32 result;
    if (op == TOKEN_PLUS_BAR || op == TOKEN_MINUS_BAR) {
        result = lane_saturating(l, op == TOKEN_PLUS_BAR, int_type, a, b);
    } else {
        Types *types = l->types;
        Ir_Type ir_type = ir_type_of(types, int_type);
        u32 overflowed;
        u32 wrapped = checked_integer(l, BUILTIN_OVERFLOW_MUL, int_type, a, b, &overflowed);
        u32 greatest = constant(l, ir_type, element_greatest(types, int_type));
        u32 limit = greatest;
        if (type_signed(types, int_type)) {
            u32 xored = binary_value(l, IR_XOR, IR_64, a, b, false);
            u32 zero = constant(l, IR_64, 0);
            u32 negative = binary_value(l, IR_LESS, IR_U8, xored, zero, true);
            u32 least = constant(l, ir_type, element_least(types, int_type));
            limit = emit(l, IR_SELECT, ir_type, negative, least, greatest);
        }
        result = emit(l, IR_SELECT, ir_type, overflowed, limit, wrapped);
    }
    return result;
}

static u32 lower_binary(Lowerer *l, u32 node) {
    Source *s = l->s;
    Types *types = l->types;
    Token_Kind op = (Token_Kind)s->token_kinds[s->node_tokens[node]];
    u32 result = IR_NO_VALUE;
    if (op == TOKEN_AND_AND || op == TOKEN_OR_OR) {
        result = lower_logical(l, node);
    } else {
        u32 left_node = s->node_a[node];
        u32 right_node = s->node_b[node];
        u32 left_conv = l->program->node_conversions[left_node];
        u32 operand_type = (left_conv != 0 && (types->kinds[left_conv] == KIND_UNION || types->kinds[left_conv] == KIND_ANY)) ? left_conv : l->program->node_types[left_node];
        bool left_is_nil = l->program->node_types[left_node] == TYPE_UNTYPED_NIL ||
                           (node_names_entity(l->program, left_node) && l->program->entities.kinds[l->program->node_entities[left_node]] == ENTITY_NIL);
        bool right_is_nil = l->program->node_types[right_node] == TYPE_UNTYPED_NIL ||
                            (node_names_entity(l->program, right_node) && l->program->entities.kinds[l->program->node_entities[right_node]] == ENTITY_NIL);
        bool union_eq = types->kinds[operand_type] == KIND_UNION && !left_is_nil && !right_is_nil;
        bool is_signed = type_signed(types, operand_type);
        Ir_Type type = node_ir_type(l, node);
        u32 a = lower_expression(l, left_node);
        u32 b = lower_expression(l, right_node);
        if (type_wide(types, operand_type) && op != TOKEN_IN && op != TOKEN_NOT_IN) {
            result = wide_operation(l, op, operand_type, a, b, l->program->node_types[right_node]);
        } else if (types->kinds[operand_type] == KIND_SIMD) {
            u32 out_type = l->program->node_types[node];
            u32 element = types->elements[operand_type];
            u64 lanes = types->counts[operand_type];
            if (op == TOKEN_EQUAL_EQUAL && types->sizes[operand_type] == 16 && types->sizes[element] == 1 && types->kinds[element] == KIND_INTEGER) {
                result = vector_new(l, out_type);
                u32 instruction = emit(l, IR_VECTOR, IR_U8, result, a, b);
                l->ir->b2[instruction] = (u8)VECTOR_EQUAL;
            } else if (op == TOKEN_EQUAL_EQUAL || op == TOKEN_NOT_EQUAL || op == TOKEN_LESS ||
                op == TOKEN_LESS_EQUAL || op == TOKEN_GREATER || op == TOKEN_GREATER_EQUAL) {
                result = vector_new(l, out_type);
                Ir_Op cmp = comparison_op(op);
                bool elem_signed = type_signed(types, element);
                for (u64 lane = 0; lane < lanes; lane++) {
                    u32 x = lane_load(l, a, element, (u32)lane);
                    u32 y = lane_load(l, b, element, (u32)lane);
                    u32 holds = binary_value(l, cmp, IR_U8, x, y, elem_signed);
                    lane_store(l, result, TYPE_BOOL, (u32)lane, holds);
                }
            } else if (op == TOKEN_PLUS_BAR || op == TOKEN_MINUS_BAR || op == TOKEN_STAR_BAR) {
                result = vector_new(l, operand_type);
                for (u64 lane = 0; lane < lanes; lane++) {
                    u32 x = lane_load(l, a, element, (u32)lane);
                    u32 y = lane_load(l, b, element, (u32)lane);
                    u32 sat = saturating_integer(l, op, element, x, y);
                    lane_store(l, result, element, (u32)lane, sat);
                }
            } else {
                result = vector_binary(l, op, operand_type, a, b);
            }
        } else if (op == TOKEN_PLUS_BAR || op == TOKEN_MINUS_BAR || op == TOKEN_STAR_BAR) {
            result = saturating_integer(l, op, operand_type, a, b);
        } else if (op == TOKEN_PLUS_QUESTION || op == TOKEN_MINUS_QUESTION || op == TOKEN_STAR_QUESTION) {
            Builtin ob = op == TOKEN_PLUS_QUESTION ? BUILTIN_OVERFLOW_ADD : op == TOKEN_MINUS_QUESTION ? BUILTIN_OVERFLOW_SUB : BUILTIN_OVERFLOW_MUL;
            u32 overflowed;
            result = checked_integer(l, ob, operand_type, a, b, &overflowed);
            u32 zero = constant(l, IR_U8, 0);
            u32 ok_val = binary_value(l, IR_EQUAL, IR_U8, overflowed, zero, false);
            l->pair_first = result + 1;
            l->pair_second = ok_val;
        } else if (types->kinds[l->program->node_types[node]] == KIND_ARRAY) {
            result = array_binary(l, op, l->program->node_types[node], a, b, operand_type, l->program->node_types[right_node]);
        } else if ((op == TOKEN_EQUAL_EQUAL || op == TOKEN_NOT_EQUAL) &&
                   (types->kinds[operand_type] == KIND_ARRAY || types->kinds[operand_type] == KIND_STRUCT || union_eq)) {
            u32 same = lower_equal(l, operand_type, a, b);
            if (op == TOKEN_NOT_EQUAL) {
                u32 one = constant(l, IR_U8, 1);
                same = binary_value(l, IR_XOR, IR_U8, same, one, false);
            }
            result = same;
        } else switch (op) {
        case TOKEN_PLUS:
            if (types->kinds[operand_type] == KIND_BIT_SET) result = binary_value(l, IR_OR, type, a, b, false);
            else result = binary_value(l, IR_ADD, type, a, b, is_signed);
            break;
        case TOKEN_MINUS:
            if (types->kinds[operand_type] == KIND_BIT_SET) {
                u32 inverted = emit(l, IR_NOT, type, b, IR_NO_VALUE, IR_NO_VALUE);
                result = binary_value(l, IR_AND, type, a, inverted, false);
            } else {
                result = binary_value(l, IR_SUBTRACT, type, a, b, is_signed);
            }
            break;
        case TOKEN_STAR: result = binary_value(l, IR_MULTIPLY, type, a, b, is_signed); break;
        case TOKEN_SLASH: result = binary_value(l, IR_DIVIDE, type, a, b, is_signed); break;
        case TOKEN_PERCENT: result = binary_value(l, IR_REMAINDER, type, a, b, is_signed); break;
        case TOKEN_PERCENT_PERCENT: {
            u32 r = binary_value(l, IR_REMAINDER, type, a, b, is_signed);
            if (!is_signed) {
                result = r;
            } else {
                // The sign of the divisor: r + b when r and b differ in sign and r is not 0.
                u32 zero = constant(l, type, 0);
                u32 nonzero = binary_value(l, IR_NOT_EQUAL, IR_U8, r, zero, true);
                u32 signs = binary_value(l, IR_XOR, type, r, b, true);
                u32 differ = binary_value(l, IR_LESS, IR_U8, signs, zero, true);
                u32 both = binary_value(l, IR_AND, IR_U8, nonzero, differ, false);
                u32 adjusted = binary_value(l, IR_ADD, type, r, b, true);
                result = emit(l, IR_SELECT, type, both, adjusted, r);
            }
            break;
        }
        case TOKEN_AND: result = binary_value(l, IR_AND, type, a, b, is_signed); break;
        case TOKEN_OR: result = binary_value(l, IR_OR, type, a, b, is_signed); break;
        case TOKEN_TILDE: result = binary_value(l, IR_XOR, type, a, b, is_signed); break;
        case TOKEN_AND_NOT: {
            u32 inverted = emit(l, IR_NOT, type, b, IR_NO_VALUE, IR_NO_VALUE);
            result = binary_value(l, IR_AND, type, a, inverted, is_signed);
            break;
        }
        case TOKEN_SHIFT_LEFT:
        case TOKEN_SHIFT_RIGHT: {
            result = emit(l, op == TOKEN_SHIFT_LEFT ? IR_SHIFT_LEFT : IR_SHIFT_RIGHT, type, a, b, (u32)types->sizes[operand_type] * 8);
            l->ir->b2[result] = is_signed ? 1 : 0;
            break;
        }
        case TOKEN_IN:
        case TOKEN_NOT_IN: {
            // (set >> (value - least)) & 1; a set of 128 bits picks its word first.
            u32 set_type = l->program->node_types[right_node];
            u32 least = constant(l, IR_64, (i64)types->counts[set_type]);
            u32 bit = binary_value(l, IR_SUBTRACT, IR_64, a, least, false);
            u32 word = b;
            if (type_wide(types, set_type)) {
                Wide halves = wide_load(l, b);
                word = wide_bit_word(l, halves, bit, &bit);
            }
            u32 shifted = emit(l, IR_SHIFT_RIGHT, IR_64, word, bit, 64);
            u32 one = constant(l, IR_64, 1);
            u32 held = binary_value(l, IR_AND, IR_64, shifted, one, false);
            u32 zero = constant(l, IR_64, 0);
            result = binary_value(l, op == TOKEN_IN ? IR_NOT_EQUAL : IR_EQUAL, IR_U8, held, zero, false);
            break;
        }
        default:
            if (types->kinds[operand_type] == KIND_STRING) {
                result = lower_string_compare(l, op, a, b);
            } else if (types->kinds[operand_type] == KIND_UNION) {
                // A union against nil: its tag against 0.
                u32 left_tag = union_has_tag(types, operand_type) ? union_tag(l, a, operand_type) : constant(l, IR_64, 1);
                u32 right_tag = union_has_tag(types, operand_type) ? union_tag(l, b, operand_type) : constant(l, IR_64, 1);
                result = binary_value(l, comparison_op(op), IR_U8, left_tag, right_tag, false);
            } else if (types->kinds[operand_type] == KIND_BIT_SET && op != TOKEN_EQUAL_EQUAL && op != TOKEN_NOT_EQUAL) {
                // a <= b: no bit of a outside b; a < b: and a != b. >= and > swap the sides.
                bool swap = op == TOKEN_GREATER_EQUAL || op == TOKEN_GREATER;
                Ir_Type set_type = ir_type_of(types, operand_type);
                u32 inner = swap ? b : a;
                u32 outer = swap ? a : b;
                u32 outside = emit(l, IR_NOT, set_type, outer, IR_NO_VALUE, IR_NO_VALUE);
                u32 extra = binary_value(l, IR_AND, set_type, inner, outside, false);
                u32 zero = constant(l, set_type, 0);
                result = binary_value(l, IR_EQUAL, IR_U8, extra, zero, false);
                if (op == TOKEN_LESS || op == TOKEN_GREATER) {
                    u32 differ = binary_value(l, IR_NOT_EQUAL, IR_U8, a, b, false);
                    result = binary_value(l, IR_AND, IR_U8, result, differ, false);
                }
            } else if (types->kinds[operand_type] == KIND_SLICE) {
                // A slice against nil: whether each side has no data or no element.
                u32 left_empty = slice_empty(l, a);
                u32 right_empty = slice_empty(l, b);
                result = binary_value(l, comparison_op(op), IR_U8, left_empty, right_empty, false);
            } else if (types->kinds[operand_type] == KIND_ANY) {
                // An `any` against nil: whether each side has both data == nil and id == nil.
                u32 left_nil = any_is_nil(l, a);
                u32 right_nil = any_is_nil(l, b);
                result = binary_value(l, comparison_op(op), IR_U8, left_nil, right_nil, false);
            } else {
                result = binary_value(l, comparison_op(op), IR_U8, a, b, is_signed);
            }
            break;
        }
    }
    return result;
}

static u32 lower_conversion(Lowerer *l, u32 node, u32 value_node) {
    Types *types = l->types;
    u32 from = l->program->node_types[value_node];
    u32 to = l->program->node_types[node];
    u32 value = lower_expression(l, value_node);
    Ir_Type to_ir = node_ir_type(l, node);
    u32 result = value;
    bool transmute = l->s->node_kinds[node] == NODE_CAST && l->s->token_kinds[l->s->node_tokens[node]] == TOKEN_TRANSMUTE;
    bool wide_to = type_wide(types, to);
    bool wide_from = type_wide(types, from);
    bool integer_from = types->kinds[from] == KIND_INTEGER || types->kinds[from] == KIND_ENUM || types->kinds[from] == KIND_UNTYPED_INTEGER ||
                        types->kinds[from] == KIND_BOOLEAN || types->kinds[from] == KIND_UNTYPED_RUNE;
    bool integer_to = types->kinds[to] == KIND_INTEGER || types->kinds[to] == KIND_ENUM;
    if (transmute) {
        bool mem_from = type_in_memory(types, from);
        bool mem_to = type_in_memory(types, to);
        if (mem_from && mem_to) {
            // Copy into a slot of the target type so alignment (such as [4]u32
            // to #simd[4]u32) and value independence always hold.
            result = slot_new(l, types->sizes[to], types->aligns[to]);
            if (types->sizes[to] > 0) emit(l, IR_COPY, IR_VOID, result, value, (u32)types->sizes[to]);
        } else if (mem_from) {
            result = emit(l, IR_LOAD, to_ir, value, IR_NO_VALUE, IR_NO_VALUE);
        } else if (mem_to) {
            result = slot_new(l, types->sizes[to], types->aligns[to]);
            emit(l, IR_STORE, IR_VOID, result, value, IR_NO_VALUE);
        } else if (ir_type_is_float(ir_type_of(types, from)) != ir_type_is_float(to_ir)) {
            // The bits of a float as an integer, or back: through memory, as no
            // instruction of the IR moves bits between the two classes.
            u32 slot = slot_new(l, 8, 8);
            emit(l, IR_STORE, IR_VOID, slot, value, IR_NO_VALUE);
            result = emit(l, IR_LOAD, to_ir, slot, IR_NO_VALUE, IR_NO_VALUE);
        } else if (ir_type_of(types, from) != to_ir) {
            result = emit(l, IR_CONVERT, to_ir, value, IR_NO_VALUE, IR_NO_VALUE);
        }
    } else if (wide_to && !wide_from && integer_from) {
        // Extended by the sign of the source.
        Wide halves;
        halves.low = emit(l, IR_CONVERT, IR_64, value, IR_NO_VALUE, IR_NO_VALUE);
        if (type_signed(types, from)) {
            halves.high = emit(l, IR_SHIFT_RIGHT, IR_64, halves.low, constant(l, IR_64, 63), 64);
            l->ir->b2[halves.high] = 1;
        } else {
            halves.high = constant(l, IR_64, 0);
        }
        result = wide_store(l, halves);
    } else if (wide_from && !wide_to && integer_to) {
        u32 low = emit(l, IR_LOAD, IR_64, value, IR_NO_VALUE, IR_NO_VALUE);
        result = emit(l, IR_CONVERT, to_ir, low, IR_NO_VALUE, IR_NO_VALUE);
    } else if (wide_from != wide_to && (types->kinds[to] == KIND_BOOLEAN)) {
        Wide halves = wide_load(l, value);
        u32 both = binary_value(l, IR_OR, IR_64, halves.low, halves.high, false);
        result = binary_value(l, IR_NOT_EQUAL, to_ir, both, constant(l, IR_64, 0), false);
    } else if (types->kinds[from] == KIND_CSTRING && types->kinds[to] == KIND_STRING) {
        // A string of the bytes of the cstring up to its 0.
        u32 length = cstring_length(l, value);
        result = slot_new(l, 16, 8);
        emit(l, IR_STORE, IR_VOID, result, value, IR_NO_VALUE);
        emit(l, IR_STORE, IR_VOID, address_add(l, result, 8), length, IR_NO_VALUE);
    } else if ((wide_to || wide_from) && !(wide_to && wide_from)) {
        lower_error(l, node, "this conversion of an integer of 128 bits comes with a later layer of the compiler");
    } else if (types->kinds[to] == KIND_SIMD && types->kinds[from] != KIND_SIMD) {
        // A number to a vector: the number in each lane.
        result = vector_new(l, to);
        for (u32 lane = 0; lane < types->counts[to]; lane++) lane_store(l, result, types->elements[to], lane, value);
    } else if (types->kinds[to] == KIND_SIMD && types->kinds[from] == KIND_SIMD && types->elements[to] != types->elements[from]) {
        // A vector to a vector of another lane type: each lane converts.
        u32 from_element = types->elements[from];
        u32 to_element = types->elements[to];
        Ir_Type from_ir = ir_type_of(types, from_element);
        Ir_Type lane_ir = ir_type_of(types, to_element);
        result = vector_new(l, to);
        for (u32 lane = 0; lane < types->counts[to]; lane++) {
            u32 x = lane_load(l, value, from_element, lane);
            if (from_ir != lane_ir) {
                x = emit(l, IR_CONVERT, lane_ir, x, IR_NO_VALUE, IR_NO_VALUE);
                l->ir->b2[x] = (u8)((type_signed(types, from_element) ? 1 : 0) | (type_signed(types, to_element) ? 2 : 0));
            }
            lane_store(l, result, to_element, lane, x);
        }
    } else if (type_in_memory(types, to) || type_in_memory(types, from)) {
        // The same bytes: a value in memory keeps its address.
    } else if (types->kinds[to] == KIND_BOOLEAN && types->kinds[from] != KIND_BOOLEAN && types->kinds[from] != KIND_UNTYPED_BOOLEAN) {
        result = binary_value(l, IR_NOT_EQUAL, to_ir, value, constant(l, ir_type_of(types, from), 0), false);
    } else if (ir_type_of(types, from) != to_ir) {
        result = emit(l, IR_CONVERT, to_ir, value, IR_NO_VALUE, IR_NO_VALUE);
        // The signs of the source and of the target decide a conversion
        // between integers and floats: bit 0 the source, bit 1 the target.
        l->ir->b2[result] = (u8)((type_signed(types, from) ? 1 : 0) | (type_signed(types, to) ? 2 : 0));
    }
    return result;
}

static u32 lower_call(Lowerer *l, u32 node);
static u32 lower_or(Lowerer *l, u32 node);
static u32 lower_is(Lowerer *l, u32 node);
static u32 lower_type_assertion(Lowerer *l, u32 node, u32 *holds);
static void return_values(Lowerer *l, u32 *computed);
static void run_defers(Lowerer *l, u32 down_to);

static u32 lower_constant_value(Lowerer *l, u32 type, u32 index) {
    Program *program = l->program;
    u32 result = IR_NO_VALUE;
    if (program->constants.kinds[index] == CONSTANT_STRING) {
        Text bytes = program->constants.strings[index];
        if (l->types->kinds[type] == KIND_SLICE) {
            // #load(name, []T): the bytes, and their count of elements.
            result = slot_new(l, 16, 8);
            u32 data = string_bytes_address(l, bytes);
            emit(l, IR_STORE, IR_VOID, result, data, IR_NO_VALUE);
            u32 length = constant(l, IR_64, (i64)(bytes.count / l->types->sizes[l->types->elements[type]]));
            u32 len_at = address_add(l, result, 8);
            emit(l, IR_STORE, IR_VOID, len_at, length, IR_NO_VALUE);
        } else if (l->types->kinds[type] == KIND_CSTRING) {
            result = string_bytes_address(l, bytes);
        } else {
            result = string_value(l, bytes);
        }
    } else if (program->constants.kinds[index] == CONSTANT_BYTES) {
        // A value in memory from a #run: its bytes in rodata.
        if (l->piece != NULL) {
            Text bytes = program->constants.strings[index];
            Section section;
            u8 *at;
            u64 offset = lower_reserve(l, bytes.count, l->types->aligns[type], &section, &at);
            memcpy(at, bytes.bytes, bytes.count);
            result = data_address(l, section, offset);
        } else {
            result = data_address(l, SECTION_RODATA, data_bytes(program, index, l->types->aligns[type]));
        }
    } else if (type_wide(l->types, type)) {
        Int128 value = program->constants.integers[index];
        Wide halves;
        halves.low = constant(l, IR_64, (i64)value.low);
        halves.high = constant(l, IR_64, (i64)value.high);
        result = wide_store(l, halves);
    } else {
        Ir_Type ir_type = type_in_memory(l->types, type) ? IR_64 : ir_type_of(l->types, type);
        result = constant(l, ir_type, constant_bits_of(l, type, index));
    }
    return result;
}

static u32 lower_zero_value(Lowerer *l, u32 type) {
    u32 result;
    if (type_in_memory(l->types, type)) {
        u64 size = l->types->sizes[type];
        result = slot_new(l, size, l->types->aligns[type]);
        if (size > 0) emit(l, IR_ZERO, IR_VOID, result, IR_NO_VALUE, (u32)size);
    } else {
        result = constant(l, ir_type_of(l->types, type), 0);
    }
    return result;
}

static u32 lower_expression_inner(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    u32 result = IR_NO_VALUE;
    if (program->node_modes[node] == MODE_CONSTANT) {
        result = lower_constant_value(l, program->node_types[node], program->node_constants[node]);
    } else {
        // module.name reads as the name.
        Node_Kind node_kind = node_names_entity(program, node) ? NODE_NAME : (Node_Kind)s->node_kinds[node];
        switch (node_kind) {
        case NODE_NAME: {
            u32 entity = program->node_entities[node];
            Entity_Kind kind = (Entity_Kind)program->entities.kinds[entity];
            if (kind == ENTITY_VARIABLE && entity_is_local(l, entity)) result = local_read(l, entity);
            else if (kind == ENTITY_VARIABLE || kind == ENTITY_CONSTANT) result = load_from(l, lower_address(l, node), program->node_types[node]);
            else if (kind == ENTITY_PROCEDURE) result = value_new(l, IR_PROCEDURE, IR_64, named_procedure(program, node), IR_NO_VALUE, IR_NO_VALUE, 0);
            else lower_error(l, node, "this name gives no value");
            break;
        }
        case NODE_UNARY: {
            Token_Kind op = (Token_Kind)s->token_kinds[s->node_tokens[node]];
            u32 operand = lower_expression(l, s->node_a[node]);
            Ir_Type type = node_ir_type(l, node);
            if (l->types->kinds[program->node_types[node]] == KIND_SIMD || l->types->kinds[program->node_types[node]] == KIND_ARRAY) {
                result = vector_unary(l, op, program->node_types[node], operand);
            } else if (type_wide(l->types, program->node_types[node]) && (op == TOKEN_MINUS || op == TOKEN_TILDE)) {
                Wide value = wide_load(l, operand);
                Wide changed;
                if (op == TOKEN_MINUS) {
                    changed = wide_negate(l, value);
                } else {
                    changed.low = emit(l, IR_NOT, IR_64, value.low, IR_NO_VALUE, IR_NO_VALUE);
                    changed.high = emit(l, IR_NOT, IR_64, value.high, IR_NO_VALUE, IR_NO_VALUE);
                }
                result = wide_store(l, changed);
            } else if (op == TOKEN_MINUS) result = emit(l, IR_NEGATE, type, operand, IR_NO_VALUE, IR_NO_VALUE);
            else if (op == TOKEN_TILDE) result = emit(l, IR_NOT, type, operand, IR_NO_VALUE, IR_NO_VALUE);
            else if (op == TOKEN_NOT) result = binary_value(l, IR_XOR, type, operand, constant(l, type, 1), false);
            else result = operand;
            break;
        }
        case NODE_BINARY:
            if (s->token_kinds[s->node_tokens[node]] == TOKEN_IS) result = lower_is(l, node);
            else result = lower_binary(l, node);
            break;
        case NODE_TERNARY: {
            u32 fields = s->node_a[node];
            u32 then_block = block_new(l);
            u32 else_block = block_new(l);
            u32 join = block_new(l);
            lower_condition_branch(l, record_field(s, fields, 0), then_block, else_block);
            seal_block(l, then_block);
            seal_block(l, else_block);
            u32 variable = variable_new(l, node_ir_type(l, node));
            l->block = then_block;
            u32 then_value = lower_expression(l, record_field(s, fields, 1));
            if (l->block != NO_BLOCK) write_variable(l, variable, l->block, then_value);
            jump(l, join);
            l->block = else_block;
            u32 else_value = lower_expression(l, record_field(s, fields, 2));
            if (l->block != NO_BLOCK) write_variable(l, variable, l->block, else_value);
            jump(l, join);
            seal_block(l, join);
            l->block = join;
            result = read_variable(l, variable, join);
            break;
        }
        case NODE_CALL: result = lower_call(l, node); break;
        case NODE_CONTEXT: result = emit(l, IR_CONTEXT, IR_64, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE); break;
        case NODE_CAST: result = lower_conversion(l, node, s->node_b[node]); break;
        case NODE_AUTO_CAST: result = lower_conversion(l, node, s->node_a[node]); break;
        case NODE_ADDRESS:
            result = lower_address(l, s->node_a[node]);
            break;
        case NODE_DEREFERENCE:
        case NODE_SELECTOR:
        case NODE_INDEX: {
            if (s->node_kinds[node] == NODE_SELECTOR) {
                u32 base = s->node_a[node];
                u32 base_type = program->node_types[base];
                if (l->types->kinds[base_type] == KIND_POINTER) base_type = l->types->elements[base_type];
                Text field_name = token_text(s, s->node_tokens[node]);
                if (l->types->kinds[base_type] == KIND_BIT_SET && (text_equal(field_name, TEXT("first")) || text_equal(field_name, TEXT("last")))) {
                    bool is_first = text_equal(field_name, TEXT("first"));
                    u32 set_val = lower_expression(l, base);
                    u32 bit_pos;
                    if (type_wide(l->types, base_type)) {
                        Wide halves = wide_load(l, set_val);
                        u32 zero = constant(l, IR_64, 0);
                        u32 both = binary_value(l, IR_OR, IR_64, halves.low, halves.high, false);
                        u32 empty = binary_value(l, IR_EQUAL, IR_U8, both, zero, false);
                        u32 trap_block = block_new(l);
                        u32 ok_block = block_new(l);
                        branch(l, empty, trap_block, ok_block);
                        seal_block(l, trap_block);
                        seal_block(l, ok_block);
                        l->block = trap_block;
                        emit(l, IR_TRAP, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
                        l->block = ok_block;
                        u32 sixty_four = constant(l, IR_64, 64);
                        if (is_first) {
                            u32 lo_zero = binary_value(l, IR_EQUAL, IR_U8, halves.low, zero, false);
                            u32 lo_tz = bits_operation(l, BUILTIN_COUNT_TRAILING_ZEROS, halves.low, 64);
                            u32 hi_tz = bits_operation(l, BUILTIN_COUNT_TRAILING_ZEROS, halves.high, 64);
                            u32 hi_pos = binary_value(l, IR_ADD, IR_64, hi_tz, sixty_four, false);
                            bit_pos = emit(l, IR_SELECT, IR_64, lo_zero, hi_pos, lo_tz);
                        } else {
                            u32 hi_zero = binary_value(l, IR_EQUAL, IR_U8, halves.high, zero, false);
                            u32 hi_lz = bits_operation(l, BUILTIN_COUNT_LEADING_ZEROS, halves.high, 64);
                            u32 lo_lz = bits_operation(l, BUILTIN_COUNT_LEADING_ZEROS, halves.low, 64);
                            u32 c127 = constant(l, IR_64, 127);
                            u32 c63 = constant(l, IR_64, 63);
                            u32 hi_pos = binary_value(l, IR_SUBTRACT, IR_64, c127, hi_lz, false);
                            u32 lo_pos = binary_value(l, IR_SUBTRACT, IR_64, c63, lo_lz, false);
                            bit_pos = emit(l, IR_SELECT, IR_64, hi_zero, lo_pos, hi_pos);
                        }
                    } else {
                        u32 bits = (u32)l->types->sizes[base_type] * 8;
                        u32 x = word_unsigned(l, set_val, bits);
                        u32 zero = constant(l, IR_64, 0);
                        u32 empty = binary_value(l, IR_EQUAL, IR_U8, x, zero, false);
                        u32 trap_block = block_new(l);
                        u32 ok_block = block_new(l);
                        branch(l, empty, trap_block, ok_block);
                        seal_block(l, trap_block);
                        seal_block(l, ok_block);
                        l->block = trap_block;
                        emit(l, IR_TRAP, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
                        l->block = ok_block;
                        if (is_first) {
                            bit_pos = bits_operation(l, BUILTIN_COUNT_TRAILING_ZEROS, x, bits);
                        } else {
                            u32 lz = bits_operation(l, BUILTIN_COUNT_LEADING_ZEROS, x, bits);
                            u32 top = constant(l, IR_64, (i64)(bits - 1));
                            bit_pos = binary_value(l, IR_SUBTRACT, IR_64, top, lz, false);
                        }
                    }
                    u32 lowest = constant(l, IR_64, (i64)l->types->counts[base_type]);
                    u32 elem_val = binary_value(l, IR_ADD, IR_64, bit_pos, lowest, false);
                    result = emit(l, IR_CONVERT, node_ir_type(l, node), elem_val, IR_NO_VALUE, IR_NO_VALUE);
                    break;
                }
            }
            bool is_vol = lvalue_is_volatile(l, node);
            u32 addr = lower_address(l, node);
            result = load_from_volatile(l, addr, program->node_types[node], is_vol);
            break;
        }
        case NODE_COMPOUND:
            if (l->types->kinds[program->node_types[node]] == KIND_BIT_SET && type_wide(l->types, program->node_types[node])) {
                // A set of 128 bits: each bit goes to its word.
                u32 type = program->node_types[node];
                Wide bits;
                bits.low = constant(l, IR_64, 0);
                bits.high = constant(l, IR_64, 0);
                u32 elements = s->node_b[node];
                for (u32 i = 0; i < list_count(s, elements); i++) {
                    u32 value = lower_expression(l, list_items(s, elements)[i]);
                    u32 least = constant(l, IR_64, (i64)l->types->counts[type]);
                    u32 bit = binary_value(l, IR_SUBTRACT, IR_64, value, least, false);
                    u32 sixty_four = constant(l, IR_64, 64);
                    u32 upper = binary_value(l, IR_GREATER_EQUAL, IR_U8, bit, sixty_four, false);
                    u32 sixty_three = constant(l, IR_64, 63);
                    u32 in_word = binary_value(l, IR_AND, IR_64, bit, sixty_three, false);
                    u32 one = constant(l, IR_64, 1);
                    u32 mask = emit(l, IR_SHIFT_LEFT, IR_64, one, in_word, 64);
                    u32 zero = constant(l, IR_64, 0);
                    u32 low_mask = emit(l, IR_SELECT, IR_64, upper, zero, mask);
                    u32 high_mask = emit(l, IR_SELECT, IR_64, upper, mask, zero);
                    bits.low = binary_value(l, IR_OR, IR_64, bits.low, low_mask, false);
                    bits.high = binary_value(l, IR_OR, IR_64, bits.high, high_mask, false);
                }
                result = wide_store(l, bits);
            } else if (l->types->kinds[program->node_types[node]] == KIND_BIT_SET) {
                // The bits of the values: 1 << (value - least).
                u32 type = program->node_types[node];
                Ir_Type ir_type = ir_type_of(l->types, type);
                result = constant(l, ir_type, 0);
                u32 elements = s->node_b[node];
                for (u32 i = 0; i < list_count(s, elements); i++) {
                    u32 value = lower_expression(l, list_items(s, elements)[i]);
                    u32 least = constant(l, IR_64, (i64)l->types->counts[type]);
                    u32 bit = binary_value(l, IR_SUBTRACT, IR_64, value, least, false);
                    u32 one = constant(l, ir_type, 1);
                    u32 mask = emit(l, IR_SHIFT_LEFT, ir_type, one, bit, (u32)l->types->sizes[type] * 8);
                    result = binary_value(l, IR_OR, ir_type, result, mask, false);
                }
            } else if (!vector_constant(l, node, &result)) {
                result = lower_address(l, node);
            }
            break;
        case NODE_SLICE: {
            u32 slice_type = program->node_types[node];
            if (l->types->kinds[slice_type] == KIND_MULTI_POINTER) {
                // p[low:] of a multi-pointer: the pointer moved by low elements, with no check.
                u32 fields = s->node_a[node];
                u32 low_node = record_field(s, fields, 1);
                u32 data = lower_expression(l, record_field(s, fields, 0));
                if (low_node != 0) {
                    u32 low = lower_expression(l, low_node);
                    u32 size = constant(l, IR_64, (i64)l->types->sizes[l->types->elements[slice_type]]);
                    u32 offset = binary_value(l, IR_MULTIPLY, IR_64, low, size, false);
                    data = binary_value(l, IR_ADD, IR_64, data, offset, false);
                }
                result = data;
            } else {
                result = lower_address(l, node);
            }
            break;
        }
        case NODE_TAGGED: result = lower_expression(l, s->node_a[node]); break;
        case NODE_DIRECTIVE: result = place_value(l, node, program->node_types[node]); break;
        case NODE_PROCEDURE: {
            u32 procedure = NO_PROCEDURE;
            if (program->node_entities[node] > 0) {
                procedure = program->node_entities[node] - 1;
            } else {
                for (u32 p = 0; p < program->procedure_count; p++) {
                    if (program->procedure_nodes[p] == node) procedure = p;
                }
            }
            result = value_new(l, IR_PROCEDURE, IR_64, procedure, IR_NO_VALUE, IR_NO_VALUE, 0);
            break;
        }
        case NODE_TYPE_ASSERTION: result = lower_type_assertion(l, node, NULL); break;
        case NODE_OR_RETURN:
        case NODE_OR_ELSE:
        case NODE_OR_BRANCH: result = lower_or(l, node); break;
        default:
            lower_error(l, node, "this expression comes with a later layer of the compiler");
            break;
        }
    }
    if (result == IR_NO_VALUE) result = constant(l, IR_64, 0);
    return result;
}

// The tag value of a variant in a union: its index + 1, or its index for #no_nil.
static i64 variant_tag(Types *types, u32 union_type, u32 variant) {
    i64 result = 0;
    for (u32 i = 0; i < types->field_counts[union_type]; i++) {
        if (types->field_types[types->field_firsts[union_type] + i] == variant) result = (i64)i + ((types->flags[union_type] & TYPE_FLAG_NO_NIL) ? 0 : 1);
    }
    return result;
}

static Ir_Type tag_ir_type(Types *types, u32 union_type) {
    u32 tag = types->bases[union_type];
    Ir_Type result = tag == TYPE_U8 || tag == 0 ? IR_U8 : tag == TYPE_U16 ? IR_U16 : IR_U32;
    return result;
}

// A union that tells its variant: by a tag, or by its pointer against nil.
static bool union_has_tag(Types *types, u32 union_type) {
    return types->bases[union_type] != 0 || (types->flags[union_type] & TYPE_FLAG_NIL_TAG) != 0;
}

// The tag of a union in memory. A union of one pointer has 1 when the pointer is not nil.
static u32 union_tag(Lowerer *l, u32 address, u32 union_type) {
    u32 result;
    if (l->types->flags[union_type] & TYPE_FLAG_NIL_TAG) {
        u32 pointer = emit(l, IR_LOAD, IR_64, address, IR_NO_VALUE, IR_NO_VALUE);
        u32 zero = constant(l, IR_64, 0);
        result = binary_value(l, IR_NOT_EQUAL, IR_U8, pointer, zero, false);
    } else {
        u32 at = address_add(l, address, l->types->counts[union_type]);
        result = emit(l, IR_LOAD, tag_ir_type(l->types, union_type), at, IR_NO_VALUE, IR_NO_VALUE);
    }
    return result;
}

static u32 lower_expression(Lowerer *l, u32 node) {
    Program *program = l->program;
    Types *types = l->types;
    u32 result;
    u32 from = program->node_types[node];
    if (from == TYPE_UNTYPED_NIL || (node_names_entity(program, node) && program->entities.kinds[program->node_entities[node]] == ENTITY_NIL)) {
        // nil: zero, or zero bytes for a value in memory.
        u32 to = program->node_conversions[node] != 0 ? program->node_conversions[node] : from;
        if (type_in_memory(types, to)) {
            result = slot_new(l, types->sizes[to], types->aligns[to]);
            emit(l, IR_ZERO, IR_VOID, result, IR_NO_VALUE, (u32)types->sizes[to]);
        } else if (types->kinds[to] == KIND_ENUM || types->kinds[to] == KIND_BIT_SET) {
            // The zero of an enumeration or a bit set, at its width.
            result = constant(l, ir_type_of(types, to), 0);
        } else {
            result = constant(l, IR_64, 0);
        }
    } else if (program->node_conversions[node] != 0 && types->kinds[program->node_conversions[node]] == KIND_ANY && types->kinds[from] != KIND_ANY) {
        // Coerce concrete value to `any{data = &value, id = typeid(from)}`.
        u32 data_ptr;
        if (program->node_modes[node] == MODE_VARIABLE) {
            data_ptr = lower_address(l, node);
        } else {
            u32 value = lower_expression_inner(l, node);
            if (type_in_memory(types, from)) {
                data_ptr = value;
            } else {
                u64 v_size = types->sizes[from] == 0 ? 8 : types->sizes[from];
                u32 v_align = types->aligns[from] == 0 ? 8 : types->aligns[from];
                u32 val_slot = slot_new(l, v_size, v_align);
                store_to(l, val_slot, value, from);
                data_ptr = val_slot;
            }
        }
        u32 any_slot = slot_new(l, 16, 8);
        emit(l, IR_STORE, IR_VOID, any_slot, data_ptr, IR_NO_VALUE);
        u32 id_addr = address_add(l, any_slot, 8);
        u32 id_val = constant(l, IR_64, (i64)((u64)from + 1));
        emit(l, IR_STORE, IR_VOID, id_addr, id_val, IR_NO_VALUE);
        result = any_slot;
    } else {
        result = lower_expression_inner(l, node);
        u32 to = program->node_conversions[node];
        if (to != 0 && types->kinds[to] == KIND_UNION && types->kinds[from] != KIND_UNION) {
            // A variant to its union: the value at the offset 0, then the tag.
            u32 slot = slot_new(l, types->sizes[to], types->aligns[to]);
            emit(l, IR_ZERO, IR_VOID, slot, IR_NO_VALUE, (u32)types->sizes[to]);
            store_to(l, slot, result, from);
            if (types->bases[to] != 0) {
                u32 tag_address = address_add(l, slot, types->counts[to]);
                u32 tag = constant(l, tag_ir_type(types, to), variant_tag(types, to, from));
                emit(l, IR_STORE, IR_VOID, tag_address, tag, IR_NO_VALUE);
            }
            result = slot;
        } else if (to != 0 && (types->kinds[to] == KIND_SIMD || types->kinds[to] == KIND_ARRAY) && types->kinds[from] != types->kinds[to]) {
            // A constant to each element of an array or a vector.
            u32 slot = slot_new(l, types->sizes[to], types->aligns[to]);
            bool zero = l->ir->ops[result] == IR_CONSTANT && l->ir->constants[result] == 0;
            if (zero) emit(l, IR_ZERO, IR_VOID, slot, IR_NO_VALUE, (u32)types->sizes[to]);
            for (u32 i = 0; i < types->counts[to] && !zero; i++) lane_store(l, slot, types->elements[to], i, result);
            result = slot;
        }
    }
    return result;
}

// u.(T): a trap when the union does not hold T. With holds, no trap: holds
// gets whether it holds T, and the value is zero when it does not.
// The code goes on where the condition holds, and traps where it does not.
static void trap_unless(Lowerer *l, u32 condition) {
    u32 fail = block_new(l);
    u32 pass = block_new(l);
    branch(l, condition, pass, fail);
    seal_block(l, fail);
    seal_block(l, pass);
    l->block = fail;
    emit(l, IR_TRAP, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
    l->block = pass;
}

static u32 lower_type_assertion(Lowerer *l, u32 node, u32 *holds) {
    Source *s = l->s;
    Types *types = l->types;
    u32 operand = s->node_a[node];
    u32 union_type = l->program->node_types[operand];
    // p.(T) of a pointer to a union: the value of the pointer is the address of the union.
    if (types->kinds[union_type] == KIND_POINTER) union_type = types->elements[union_type];
    u32 variant = l->program->node_types[node];
    u32 address = lower_expression(l, operand);
    u32 result;
    if (!union_has_tag(types, union_type)) {
        // A #no_nil union of one variant has no tag.
        if (holds != NULL) *holds = constant(l, IR_U8, 1);
        result = load_from(l, address, variant);
    } else {
        u32 tag = union_tag(l, address, union_type);
        u32 expected = constant(l, IR_64, variant_tag(types, union_type, variant));
        u32 same = binary_value(l, IR_EQUAL, IR_U8, tag, expected, false);
        if (holds != NULL) {
            *holds = same;
            u32 value = load_from(l, address, variant);
            if (type_in_memory(types, variant)) {
                // The bytes of the variant, or zero bytes.
                u32 zero = slot_new(l, types->sizes[variant], types->aligns[variant]);
                emit(l, IR_ZERO, IR_VOID, zero, IR_NO_VALUE, (u32)types->sizes[variant]);
                result = emit(l, IR_SELECT, IR_64, same, value, zero);
            } else {
                u32 zero = constant(l, ir_type_of(types, variant), 0);
                result = emit(l, IR_SELECT, ir_type_of(types, variant), same, value, zero);
            }
        } else {
            trap_unless(l, same);
            result = load_from(l, address, variant);
        }
    }
    return result;
}

// &u.(T) or &m.?: the variant at offset 0 of the union in place. When holds is
// NULL, traps on mismatch; otherwise writes whether the union holds the variant
// into *holds and yields the address or nil (0).
static u32 type_assertion_address(Lowerer *l, u32 node, u32 *holds) {
    Types *types = l->types;
    u32 operand = l->s->node_a[node];
    u32 union_type = l->program->node_types[operand];
    u32 variant = l->program->node_types[node];
    bool through_pointer = types->kinds[union_type] == KIND_POINTER;
    if (through_pointer) union_type = types->elements[union_type];
    u32 address = through_pointer ? lower_expression(l, operand) : lower_address(l, operand);
    u32 result = address;
    if (!union_has_tag(types, union_type)) {
        if (holds != NULL) *holds = constant(l, IR_U8, 1);
    } else {
        u32 tag = union_tag(l, address, union_type);
        u32 expected = constant(l, IR_64, variant_tag(types, union_type, variant));
        u32 same = binary_value(l, IR_EQUAL, IR_U8, tag, expected, false);
        if (holds != NULL) {
            *holds = same;
            u32 zero = constant(l, IR_64, 0);
            result = emit(l, IR_SELECT, IR_64, same, address, zero);
        } else {
            trap_unless(l, same);
        }
    }
    return result;
}

// The length of a #soa value: its count, or the last word of a #soa slice.
static u32 soa_length(Lowerer *l, u32 soa, u32 base) {
    Types *types = l->types;
    u32 result;
    if (types->counts[soa] == 0) {
        u32 at = address_add(l, base, 8 * (u64)types->field_counts[types->elements[soa]]);
        result = emit(l, IR_LOAD, IR_64, at, IR_NO_VALUE, IR_NO_VALUE);
    } else {
        result = constant(l, IR_64, (i64)types->counts[soa]);
    }
    return result;
}

// The address of the array of a field: in place in a #soa array, or the
// pointer of the field in a #soa slice.
static u32 soa_array(Lowerer *l, u32 soa, u32 base, u32 field) {
    Types *types = l->types;
    u32 result;
    if (types->counts[soa] == 0) {
        u32 at = address_add(l, base, 8 * (u64)field);
        result = emit(l, IR_LOAD, IR_64, at, IR_NO_VALUE, IR_NO_VALUE);
    } else {
        result = address_add(l, base, soa_field_offset(types, soa, field));
    }
    return result;
}

// x[low:high] of a #soa value: the array of each field from low, and
// high - low, after the checks low <= high <= length.
static u32 soa_slice(Lowerer *l, u32 node, u32 type, u32 operand, u32 low_node, u32 high_node) {
    Types *types = l->types;
    u32 slice_type = l->program->node_types[node];
    u32 element = types->elements[type];
    u32 base = lower_expression(l, operand);
    u32 length = soa_length(l, type, base);
    u32 low = low_node != 0 ? lower_expression(l, low_node) : constant(l, IR_64, 0);
    u32 high = high_node != 0 ? lower_expression(l, high_node) : length;
    u32 one = constant(l, IR_64, 1);
    u32 length_plus = binary_value(l, IR_ADD, IR_64, length, one, false);
    bounds_check(l, node, high, length_plus, true);
    u32 high_plus = binary_value(l, IR_ADD, IR_64, high, one, false);
    bounds_check(l, node, low, high_plus, true);
    u32 result = slot_new(l, types->sizes[slice_type], 8);
    for (u32 f = 0; f < types->field_counts[element]; f++) {
        u32 field_type = types->field_types[types->field_firsts[element] + f];
        u32 array = soa_array(l, type, base, f);
        u32 size = constant(l, IR_64, (i64)types->sizes[field_type]);
        u32 skipped = binary_value(l, IR_MULTIPLY, IR_64, low, size, false);
        u32 start = binary_value(l, IR_ADD, IR_64, array, skipped, false);
        emit(l, IR_STORE, IR_VOID, address_add(l, result, 8 * (u64)f), start, IR_NO_VALUE);
    }
    u32 count = binary_value(l, IR_SUBTRACT, IR_64, high, low, false);
    emit(l, IR_STORE, IR_VOID, address_add(l, result, 8 * (u64)types->field_counts[element]), count, IR_NO_VALUE);
    return result;
}

// An index of a #soa value: its type, its address and the index, lowered.
// The element has no place of its own: each field is in its own array.
static bool soa_element(Lowerer *l, u32 node, u32 *soa, u32 *base, u32 *index) {
    Source *s = l->s;
    Types *types = l->types;
    bool result = false;
    if (s->node_kinds[node] == NODE_INDEX) {
        u32 operand = s->node_a[node];
        u32 type = l->program->node_types[operand];
        if (types->kinds[type] == KIND_POINTER) type = types->elements[type];
        if (types->kinds[type] == KIND_SOA) {
            result = true;
            *soa = type;
            *base = lower_expression(l, operand);
            *index = lower_expression(l, s->node_b[node]);
            if (types->counts[type] == 0) {
                u32 length = soa_length(l, type, *base);
                bounds_check(l, node, *index, length, false);
            } else if (l->program->node_modes[s->node_b[node]] != MODE_CONSTANT) {
                u32 length = constant(l, IR_64, (i64)types->counts[type]);
                bounds_check(l, node, *index, length, false);
            }
        }
    }
    return result;
}

// The address of a field of an element of a #soa: field counts from 0 in the record.
static u32 soa_field(Lowerer *l, u32 soa, u32 base, u32 index, u32 field) {
    Types *types = l->types;
    u32 element = types->elements[soa];
    u32 field_type = types->field_types[types->field_firsts[element] + field];
    u32 array = soa_array(l, soa, base, field);
    u32 size = constant(l, IR_64, (i64)types->sizes[field_type]);
    u32 scaled = binary_value(l, IR_MULTIPLY, IR_64, index, size, false);
    return binary_value(l, IR_ADD, IR_64, array, scaled, false);
}

// The element as a record: its fields gathered in a slot.
static u32 soa_gather(Lowerer *l, u32 soa, u32 base, u32 index) {
    Types *types = l->types;
    u32 element = types->elements[soa];
    u32 slot = slot_new(l, types->sizes[element], types->aligns[element]);
    for (u32 f = 0; f < types->field_counts[element]; f++) {
        u32 global = types->field_firsts[element] + f;
        u32 from = soa_field(l, soa, base, index, f);
        u32 value = load_from(l, from, types->field_types[global]);
        u32 to = address_add(l, slot, types->field_offsets[global]);
        store_to(l, to, value, types->field_types[global]);
    }
    return slot;
}

// A record into the element: each field to its array.
static void soa_scatter(Lowerer *l, u32 soa, u32 base, u32 index, u32 record) {
    Types *types = l->types;
    u32 element = types->elements[soa];
    for (u32 f = 0; f < types->field_counts[element]; f++) {
        u32 global = types->field_firsts[element] + f;
        u32 from = address_add(l, record, types->field_offsets[global]);
        u32 value = load_from(l, from, types->field_types[global]);
        u32 to = soa_field(l, soa, base, index, f);
        store_to(l, to, value, types->field_types[global]);
    }
}

// The address of a variable, a field, an element, the target of a pointer,
// or of a value in memory.
static u32 lower_address(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 result = IR_NO_VALUE;
    Node_Kind node_kind = node_names_entity(program, node) ? NODE_NAME : (Node_Kind)s->node_kinds[node];
    switch (node_kind) {
    case NODE_NAME: {
        u32 entity = program->node_entities[node];
        Entity_Kind kind = (Entity_Kind)program->entities.kinds[entity];
        if (program->entities.flags[entity] & ENTITY_ALIAS) {
            // A field that using names: the record of its variable, then the field.
            u32 base = program->entities.value_indexes[entity];
            u32 base_type = program->entities.types[base];
            u32 holder;
            if (entity_is_local(l, base)) {
                holder = local_read(l, base);
            } else {
                u32 place = global_address(l, base);
                holder = load_from(l, place, base_type);
            }
            result = address_add(l, holder, types->field_offsets[program->entities.constants[entity]]);
        } else if (entity_is_local(l, entity) && l->entity_slots[entity - l->entity_first] != 0) {
            result = l->entity_slots[entity - l->entity_first] - 1;
        } else if (kind == ENTITY_VARIABLE && (program->entities.flags[entity] & ENTITY_GLOBAL)) {
            result = global_address(l, entity);
        } else if (kind == ENTITY_CONSTANT) {
            if (program->entities.constants[entity] != 0) {
                result = lower_constant_value(l, program->entities.types[entity], program->entities.constants[entity]);
            } else {
                result = global_address(l, entity);
            }
        } else {
            lower_error(l, node, "this variable has no address in this layer of the compiler");
        }
        break;
    }
    case NODE_DEREFERENCE:
        result = lower_expression(l, s->node_a[node]);
        break;
    case NODE_TYPE_ASSERTION:
        result = type_assertion_address(l, node, NULL);
        break;
    case NODE_SELECTOR: {
        u32 field = program->node_entities[node];
        u32 soa;
        u32 soa_base;
        u32 soa_index;
        if (field == 0) {
            // A swizzle: one element in place, or the elements in a new array.
            u32 code = program->node_constants[node];
            u32 count = code & 15;
            u32 operand_type = program->node_types[s->node_a[node]];
            if (types->kinds[operand_type] == KIND_POINTER) operand_type = types->elements[operand_type];
            u32 element = types->elements[operand_type];
            u32 base = lower_expression(l, s->node_a[node]);
            if (count == 1) {
                result = lane_address(l, base, element, (code >> 4) & 3);
            } else {
                result = slot_new(l, types->sizes[element] * count, types->aligns[program->node_types[node]]);
                for (u32 i = 0; i < count; i++) {
                    u32 value = lane_load(l, base, element, (code >> (4 + 2 * i)) & 3);
                    lane_store(l, result, element, i, value);
                }
            }
        } else if (soa_element(l, s->node_a[node], &soa, &soa_base, &soa_index)) {
            // a[i].x of a #soa: the place of x in the array of its field.
            u32 element = types->elements[soa];
            if (field < types->field_firsts[element] || field >= types->field_firsts[element] + types->field_counts[element]) {
                lower_error(l, node, "a field that using brings is not in the arrays of a #soa: name the field of the record");
            } else {
                result = soa_field(l, soa, soa_base, soa_index, field - types->field_firsts[element]);
            }
        } else {
            // Through a pointer, the pointer is the address of the record; a
            // record in memory gives its address as its value.
            u32 base = lower_expression(l, s->node_a[node]);
            if ((program->node_constants[node] & 0x80000000u) != 0) {
                u32 rec_type = program->node_types[s->node_a[node]];
                if (types->kinds[rec_type] == KIND_POINTER) rec_type = types->elements[rec_type];
                u64 deref_offsets[16];
                u32 deref_count = 0;
                u64 final_offset = 0;
                field_using_path(types, rec_type, token_text(s, s->node_tokens[node]), true, deref_offsets, &deref_count, 16, &final_offset);
                u32 addr = base;
                for (u32 di = 0; di < deref_count; di++) {
                    u32 ptr_slot = address_add(l, addr, deref_offsets[di]);
                    addr = emit(l, IR_LOAD, IR_64, ptr_slot, IR_NO_VALUE, IR_NO_VALUE);
                }
                result = address_add(l, addr, final_offset);
            } else {
                result = address_add(l, base, types->field_offsets[field] + program->node_constants[node]);
            }
        }
        break;
    }
    case NODE_INDEX: {
        u32 operand = s->node_a[node];
        u32 type = program->node_types[operand];
        if (types->kinds[type] == KIND_POINTER) type = types->elements[type];
        if (types->kinds[type] == KIND_SOA) {
            // The element of a #soa as a record: a copy of its fields.
            u32 soa;
            u32 soa_base;
            u32 soa_index;
            soa_element(l, node, &soa, &soa_base, &soa_index);
            result = soa_gather(l, soa, soa_base, soa_index);
            break;
        }
        u32 base = lower_expression(l, operand);
        u32 element = program->node_types[node];
        u32 index_node = s->node_b[node];
        u32 index = lower_expression(l, index_node);
        if (type_in_memory(types, program->node_types[index_node])) {
            index = emit(l, IR_LOAD, IR_64, index, IR_NO_VALUE, IR_NO_VALUE);
        }
        if (types->kinds[type] == KIND_ARRAY || types->kinds[type] == KIND_SIMD) {
            // The bounds check: a constant index was checked by the typecheck.
            if (program->node_modes[index_node] != MODE_CONSTANT && types->bases[type] == 0) {
                u32 count = constant(l, IR_64, (i64)types->counts[type]);
                bounds_check(l, node, index, count, false);
            }
            if (types->bases[type] != 0) {
                // An enumerated array: the index counts from the least member.
                i64 lowest = (i64)type_enumerated_lowest(types, type);
                if (lowest != 0) index = binary_value(l, IR_SUBTRACT, IR_64, index, constant(l, IR_64, lowest), true);
            }
            u32 scaled = binary_value(l, IR_MULTIPLY, IR_64, index, constant(l, IR_64, (i64)types->sizes[element]), false);
            result = binary_value(l, IR_ADD, IR_64, base, scaled, false);
        } else if (types->kinds[type] == KIND_MULTI_POINTER) {
            u32 scaled = binary_value(l, IR_MULTIPLY, IR_64, index, constant(l, IR_64, (i64)types->sizes[element]), false);
            result = binary_value(l, IR_ADD, IR_64, base, scaled, false);
        } else {
            // A slice or a string: its data and its length in its first two words.
            u32 data = emit(l, IR_LOAD, IR_64, base, IR_NO_VALUE, IR_NO_VALUE);
            u32 length = emit(l, IR_LOAD, IR_64, address_add(l, base, 8), IR_NO_VALUE, IR_NO_VALUE);
            bounds_check(l, node, index, length, false);
            u32 scaled = binary_value(l, IR_MULTIPLY, IR_64, index, constant(l, IR_64, (i64)types->sizes[element]), false);
            result = binary_value(l, IR_ADD, IR_64, data, scaled, false);
        }
        break;
    }
    case NODE_SLICE: {
        // x[low:high] of an array, a slice, a string or a multi-pointer: a new
        // slice in a slot, after the checks low <= high <= length.
        u32 fields = s->node_a[node];
        u32 operand = record_field(s, fields, 0);
        u32 low_node = record_field(s, fields, 1);
        u32 high_node = record_field(s, fields, 2);
        u32 type = program->node_types[operand];
        if (types->kinds[type] == KIND_POINTER) type = types->elements[type];
        if (types->kinds[type] == KIND_SOA) {
            result = soa_slice(l, node, type, operand, low_node, high_node);
            break;
        }
        u32 result_type = program->node_types[node];
        u32 element = types->kinds[result_type] == KIND_STRING ? TYPE_U8 : types->elements[result_type];
        u32 base = lower_expression(l, operand);
        u32 data;
        u32 length = IR_NO_VALUE;
        if (types->kinds[type] == KIND_ARRAY) {
            data = base;
            length = constant(l, IR_64, (i64)types->counts[type]);
        } else if (types->kinds[type] == KIND_MULTI_POINTER) {
            data = base;
        } else {
            data = emit(l, IR_LOAD, IR_64, base, IR_NO_VALUE, IR_NO_VALUE);
            length = emit(l, IR_LOAD, IR_64, address_add(l, base, 8), IR_NO_VALUE, IR_NO_VALUE);
        }
        u32 low = low_node != 0 ? lower_expression(l, low_node) : constant(l, IR_64, 0);
        u32 high = high_node != 0 ? lower_expression(l, high_node) : length;
        if (length != IR_NO_VALUE) {
            // high <= length and low <= high: high < length + 1 and low < high + 1.
            u32 limit = binary_value(l, IR_ADD, IR_64, length, constant(l, IR_64, 1), false);
            bounds_check(l, node, high, limit, true);
        }
        u32 high_limit = binary_value(l, IR_ADD, IR_64, high, constant(l, IR_64, 1), false);
        bounds_check(l, node, low, high_limit, true);
        u32 slot = slot_new(l, 16, 8);
        u32 offset = binary_value(l, IR_MULTIPLY, IR_64, low, constant(l, IR_64, (i64)types->sizes[element]), false);
        u32 start = binary_value(l, IR_ADD, IR_64, data, offset, false);
        emit(l, IR_STORE, IR_VOID, slot, start, IR_NO_VALUE);
        u32 length_address = address_add(l, slot, 8);
        u32 count = binary_value(l, IR_SUBTRACT, IR_64, high, low, false);
        emit(l, IR_STORE, IR_VOID, length_address, count, IR_NO_VALUE);
        result = slot;
        break;
    }
    case NODE_COMPOUND: {
        u32 type = program->node_types[node];
        if (types->kinds[type] == KIND_SLICE) {
            result = slice_literal(l, node, type);
            break;
        }
        Type_Kind kind = (Type_Kind)types->kinds[type];
        bool address_like = kind == KIND_POINTER || kind == KIND_MULTI_POINTER || kind == KIND_RAWPTR || kind == KIND_PROCEDURE || kind == KIND_TYPEID || kind == KIND_CSTRING;
        if (address_like && !type_in_memory(types, type)) {
            // {} of a pointer or a procedure: zero.
            result = constant(l, ir_type_of(types, type), 0);
            break;
        }
        u32 slot = slot_new(l, types->sizes[type], types->aligns[type]);
        emit(l, IR_ZERO, IR_VOID, slot, IR_NO_VALUE, (u32)types->sizes[type]);
        u32 elements = s->node_b[node];
        // A named element holds its field or index on its node; a positional
        // one takes the place after the element before it.
        u64 next = 0;
        for (u32 i = 0; i < list_count(s, elements); i++) {
            u32 item = list_items(s, elements)[i];
            bool named = s->node_kinds[item] == NODE_FIELD_VALUE;
            u32 value_node = named ? s->node_b[item] : item;
            u32 address;
            u32 element_type;
            if (types->kinds[type] == KIND_STRUCT || types->kinds[type] == KIND_ANY) {
                u32 field = named ? program->node_entities[item] : types->field_firsts[type] + i;
                address = address_add(l, slot, types->field_offsets[field]);
                element_type = types->field_types[field];
            } else {
                if (named) next = program->constants.integers[program->node_constants[s->node_a[item]]].low - type_enumerated_lowest(types, type);
                element_type = types->elements[type];
                address = address_add(l, slot, next * types->sizes[element_type]);
                next++;
            }
            store_to(l, address, lower_expression(l, value_node), element_type);
        }
        result = slot;
        break;
    }
    default:
        if (type_in_memory(types, program->node_types[node])) {
            result = lower_expression(l, node);
        } else {
            lower_error(l, node, "this has no address");
        }
        break;
    }
    if (result == IR_NO_VALUE) result = constant(l, IR_64, 0);
    return result;
}

static Target *find_loop_target(Lowerer *l, u32 label_node) {
    Target *result = NULL;
    Source *s = l->s;
    for (u32 i = l->target_count; i > 0 && result == NULL; i--) {
        Target *t = &l->targets[i - 1];
        if (label_node != 0) {
            u32 label_entity = l->program->node_entities[label_node];
            (void)label_entity;
            Node_Kind kind = (Node_Kind)s->node_kinds[t->node];
            u32 label = 0;
            if (kind == NODE_FOR) label = record_field(s, s->node_a[t->node], 4);
            else if (kind == NODE_RANGE_FOR) label = record_field(s, s->node_a[t->node], 3);
            if (label != 0 && text_equal(token_text(s, s->node_tokens[label]), token_text(s, s->node_tokens[label_node]))) result = t;
        } else if (t->continue_block != NO_BLOCK) {
            result = t;
        }
    }
    return result;
}

// x or_return, x or_else y, x or_break: the call, its failure, and the values.
static u32 lower_or(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    Node_Kind kind = (Node_Kind)s->node_kinds[node];
    u32 call_node = s->node_a[node];
    u32 tuple = program->node_types[call_node];
    bool assertion = s->node_kinds[call_node] == NODE_TYPE_ASSERTION;
    bool addr_assertion = s->node_kinds[call_node] == NODE_ADDRESS && s->node_kinds[s->node_a[call_node]] == NODE_TYPE_ASSERTION;
    bool any_assertion = assertion || addr_assertion;
    // A call with one result: that result is the failure, and no value.
    bool single = types->kinds[tuple] != KIND_TUPLE && !any_assertion;
    u32 count = single ? 1 : any_assertion ? 2 : types->field_counts[tuple];
    u32 first = types->field_firsts[tuple];
    u32 callee_type = any_assertion ? TYPE_INVALID : tuple_source_type(l, call_node);
    u32 call;
    u32 last;
    u32 asserted = IR_NO_VALUE;
    if (assertion) {
        // u.(T): the variant, and whether the union holds it.
        asserted = lower_type_assertion(l, call_node, &last);
        call = asserted;
    } else if (addr_assertion) {
        // &u.(T) or &m.?: the variant address (or nil), and whether the union holds it.
        asserted = type_assertion_address(l, s->node_a[call_node], &last);
        call = asserted;
    } else {
        call = lower_expression(l, call_node);
        last = call_result(l, call, callee_type, count - 1);
    }
    u32 failure_type = any_assertion ? TYPE_BOOL : single ? tuple : types->field_types[first + count - 1];
    u32 failed;
    if (types->kinds[failure_type] == KIND_BOOLEAN) {
        failed = binary_value(l, IR_EQUAL, IR_U8, last, constant(l, IR_U8, 0), false);
    } else if (types->kinds[failure_type] == KIND_UNION) {
        u32 tag = union_tag(l, last, failure_type);
        u32 zero = constant(l, IR_64, 0);
        failed = binary_value(l, IR_NOT_EQUAL, IR_U8, tag, zero, false);
    } else {
        u32 zero = constant(l, ir_type_of(types, failure_type), 0);
        failed = binary_value(l, IR_NOT_EQUAL, IR_U8, last, zero, false);
    }
    u32 result = IR_NO_VALUE;
    if (kind == NODE_OR_ELSE) {
        u32 value_type = any_assertion ? tuple : types->field_types[first];
        u32 variable = variable_new(l, type_in_memory(types, value_type) ? IR_64 : ir_type_of(types, value_type));
        u32 fallback_block = block_new(l);
        u32 good_block = block_new(l);
        u32 join = block_new(l);
        branch(l, failed, fallback_block, good_block);
        seal_block(l, fallback_block);
        seal_block(l, good_block);
        l->block = fallback_block;
        u32 fallback = lower_expression(l, s->node_b[node]);
        if (l->block != NO_BLOCK) write_variable(l, variable, l->block, fallback);
        jump(l, join);
        l->block = good_block;
        write_variable(l, variable, good_block, any_assertion ? asserted : call_result(l, call, callee_type, 0));
        jump(l, join);
        seal_block(l, join);
        l->block = join;
        result = read_variable(l, variable, join);
    } else {
        u32 fail_block = block_new(l);
        u32 good_block = block_new(l);
        branch(l, failed, fail_block, good_block);
        seal_block(l, fail_block);
        seal_block(l, good_block);
        l->block = fail_block;
        if (kind == NODE_OR_RETURN) {
            // Zero values, or the named results, and the failure as the last result.
            u32 procedure_type = program->procedure_types[l->procedure];
            u32 result_count = types->result_counts[procedure_type];
            u32 result_first = types->field_firsts[procedure_type] + types->field_counts[procedure_type];
            Temp scratch = scratch_begin(&l->arena, 1);
            u32 *values = ARENA_PUSH_ARRAY(scratch.arena, u32, result_count + 1);
            for (u32 i = 0; i + 1 < result_count; i++) {
                u32 result_type = types->field_types[result_first + i];
                if (type_in_memory(types, result_type)) {
                    values[i] = slot_new(l, types->sizes[result_type], types->aligns[result_type]);
                    emit(l, IR_ZERO, IR_VOID, values[i], IR_NO_VALUE, (u32)types->sizes[result_type]);
                } else {
                    values[i] = constant(l, ir_type_of(types, result_type), 0);
                }
            }
            Entities *e = &program->entities;
            for (u32 entity = l->entity_first; entity < l->entity_end; entity++) {
                if ((e->flags[entity] & ENTITY_RESULT) && e->procedures[entity] == l->procedure) {
                    u32 index = e->value_indexes[entity] - types->field_counts[procedure_type];
                    if (index + 1 < result_count) values[index] = local_read(l, entity);
                }
            }
            values[result_count - 1] = types->kinds[failure_type] == KIND_BOOLEAN ? constant(l, IR_U8, 0) : last;
            return_values(l, values);
            scratch_end(scratch);
        } else {
            Token_Kind keyword = (Token_Kind)s->token_kinds[s->node_tokens[node]];
            Target *target = find_loop_target(l, s->node_b[node]);
            if (target != NULL) {
                run_defers(l, target->defer_count);
                jump(l, keyword == TOKEN_OR_BREAK ? target->break_block : target->continue_block);
            }
        }
        l->block = good_block;
        result = single ? IR_NO_VALUE : any_assertion ? asserted : count == 2 ? call_result(l, call, callee_type, 0) : call;
    }
    return result;
}

// The count of the set bits of a word, by SWAR popcount: the
// baseline of x86-64 has no popcnt.
static u32 bits_counted(Lowerer *l, u32 x) {
    u32 s1 = constant(l, IR_64, 1);
    u32 m1 = constant(l, IR_64, 0x5555555555555555);
    u32 sh1 = emit(l, IR_SHIFT_RIGHT, IR_64, x, s1, 64);
    u32 masked1 = binary_value(l, IR_AND, IR_64, sh1, m1, false);
    x = binary_value(l, IR_SUBTRACT, IR_64, x, masked1, false);

    u32 s2 = constant(l, IR_64, 2);
    u32 m2 = constant(l, IR_64, 0x3333333333333333);
    u32 sh2 = emit(l, IR_SHIFT_RIGHT, IR_64, x, s2, 64);
    u32 low2 = binary_value(l, IR_AND, IR_64, x, m2, false);
    u32 high2 = binary_value(l, IR_AND, IR_64, sh2, m2, false);
    x = binary_value(l, IR_ADD, IR_64, low2, high2, false);

    u32 s4 = constant(l, IR_64, 4);
    u32 m4 = constant(l, IR_64, 0x0F0F0F0F0F0F0F0F);
    u32 sh4 = emit(l, IR_SHIFT_RIGHT, IR_64, x, s4, 64);
    u32 sum4 = binary_value(l, IR_ADD, IR_64, x, sh4, false);
    x = binary_value(l, IR_AND, IR_64, sum4, m4, false);

    u32 spread = constant(l, IR_64, 0x0101010101010101);
    u32 product = binary_value(l, IR_MULTIPLY, IR_64, x, spread, false);
    u32 top = constant(l, IR_64, 56);
    return emit(l, IR_SHIFT_RIGHT, IR_64, product, top, 64);
}

// A shift of a word by a constant count; arithmetic gives the sign to a right shift.
static u32 word_shift(Lowerer *l, Ir_Op op, u32 x, u32 count, bool arithmetic) {
    u32 amount = constant(l, IR_64, count);
    u32 result = emit(l, op, IR_64, x, amount, 64);
    l->ir->b2[result] = arithmetic ? 1 : 0;
    return result;
}

// An integer of the bits as a word with zeros above them, whatever its sign.
static u32 word_unsigned(Lowerer *l, u32 value, u32 bits) {
    u32 result = emit(l, IR_CONVERT, IR_64, value, IR_NO_VALUE, IR_NO_VALUE);
    if (bits < 64) {
        u32 mask = constant(l, IR_64, (i64)(((u64)1 << bits) - 1));
        result = binary_value(l, IR_AND, IR_64, result, mask, false);
    }
    return result;
}

// The two results of overflow_add, overflow_sub and overflow_mul on a word:
// the wrapped value, and in *overflowed whether the exact one differs.
static u32 overflow_word(Lowerer *l, Builtin builtin, u32 a, u32 b, bool is_signed, u32 *overflowed) {
    Ir_Op op = builtin == BUILTIN_OVERFLOW_ADD ? IR_ADD : builtin == BUILTIN_OVERFLOW_SUB ? IR_SUBTRACT : IR_MULTIPLY;
    u32 result = binary_value(l, op, IR_64, a, b, is_signed);
    u32 zero = constant(l, IR_64, 0);
    if (builtin == BUILTIN_OVERFLOW_MUL) {
        // The high word of the product: the unsigned one, less b where a is
        // negative and a where b is negative for a signed product. It
        // overflowed when it is not the sign of the low word.
        u32 high = emit(l, IR_MULTIPLY_HIGH, IR_64, a, b, IR_NO_VALUE);
        u32 sign = zero;
        if (is_signed) {
            u32 a_negative = binary_value(l, IR_LESS, IR_U8, a, zero, true);
            u32 b_negative = binary_value(l, IR_LESS, IR_U8, b, zero, true);
            u32 less_b = emit(l, IR_SELECT, IR_64, a_negative, b, zero);
            u32 less_a = emit(l, IR_SELECT, IR_64, b_negative, a, zero);
            u32 partial = binary_value(l, IR_SUBTRACT, IR_64, high, less_b, false);
            high = binary_value(l, IR_SUBTRACT, IR_64, partial, less_a, false);
            sign = word_shift(l, IR_SHIFT_RIGHT, result, 63, true);
        }
        *overflowed = binary_value(l, IR_NOT_EQUAL, IR_U8, high, sign, false);
    } else if (is_signed) {
        // The sign of the result differs from the signs that the operation keeps.
        u32 left = binary_value(l, IR_XOR, IR_64, a, result, false);
        u32 right = op == IR_ADD ? binary_value(l, IR_XOR, IR_64, b, result, false) : binary_value(l, IR_XOR, IR_64, a, b, false);
        u32 both = binary_value(l, IR_AND, IR_64, left, right, false);
        *overflowed = binary_value(l, IR_LESS, IR_U8, both, zero, true);
    } else if (op == IR_ADD) {
        *overflowed = binary_value(l, IR_LESS, IR_U8, result, a, false);
    } else {
        *overflowed = binary_value(l, IR_LESS, IR_U8, a, b, false);
    }
    return result;
}

// count_ones, count_trailing_zeros, count_leading_zeros or byte_swap of the
// bits of a word that holds an unsigned value of the width, zeros above it.
static u32 bits_operation(Lowerer *l, Builtin builtin, u32 x, u32 bits) {
    u32 word = x;
    if (builtin == BUILTIN_COUNT_ONES) {
        word = bits_counted(l, x);
    } else if (builtin == BUILTIN_COUNT_TRAILING_ZEROS) {
        word = emit(l, IR_CTZ, IR_64, x, IR_NO_VALUE, bits);
    } else if (builtin == BUILTIN_COUNT_LEADING_ZEROS) {
        word = emit(l, IR_CLZ, IR_64, x, IR_NO_VALUE, bits);
    } else {
        word = emit(l, IR_BYTE_SWAP, IR_64, x, IR_NO_VALUE, bits);
    }
    return word;
}

static u32 lower_odin_intrinsic(Lowerer *l, u32 node, Builtin builtin) {
    Source *s = l->s;
    Types *types = l->types;
    Program *program = l->program;
    u32 *items = list_items(s, s->node_b[node]);
    u32 result = IR_NO_VALUE;
    switch (builtin) {
    case BUILTIN_COPY: {
        // The shorter count, then its bytes as one move that overlap keeps right.
        u64 size = types->sizes[types->elements[program->node_types[items[0]]]];
        u32 destination = lower_expression(l, items[0]);
        u32 source = lower_expression(l, items[1]);
        u32 destination_data = emit(l, IR_LOAD, IR_64, destination, IR_NO_VALUE, IR_NO_VALUE);
        u32 destination_place = address_add(l, destination, 8);
        u32 destination_count = emit(l, IR_LOAD, IR_64, destination_place, IR_NO_VALUE, IR_NO_VALUE);
        u32 source_data = emit(l, IR_LOAD, IR_64, source, IR_NO_VALUE, IR_NO_VALUE);
        u32 source_place = address_add(l, source, 8);
        u32 source_count = emit(l, IR_LOAD, IR_64, source_place, IR_NO_VALUE, IR_NO_VALUE);
        u32 shorter = binary_value(l, IR_LESS, IR_U8, source_count, destination_count, true);
        result = emit(l, IR_SELECT, IR_64, shorter, source_count, destination_count);
        u32 bytes = result;
        if (size != 1) {
            u32 element_size = constant(l, IR_64, (i64)size);
            bytes = binary_value(l, IR_MULTIPLY, IR_64, result, element_size, false);
        }
        emit(l, IR_MOVE, IR_VOID, destination_data, source_data, bytes);
        break;
    }
    case BUILTIN_MEM_COPY:
    case BUILTIN_MEM_COPY_NON_OVERLAPPING: {
        // One move for both: a copy that overlap keeps right is a copy.
        u32 destination = lower_expression(l, items[0]);
        u32 source = lower_expression(l, items[1]);
        u32 bytes = lower_expression(l, items[2]);
        emit(l, IR_MOVE, IR_VOID, destination, source, bytes);
        break;
    }
    case BUILTIN_MEM_ZERO:
    case BUILTIN_MEM_ZERO_VOLATILE: {
        u32 destination = lower_expression(l, items[0]);
        u32 bytes = lower_expression(l, items[1]);
        emit(l, IR_FILL, IR_VOID, destination, bytes, IR_NO_VALUE);
        break;
    }
    case BUILTIN_UNALIGNED_LOAD: {
        // x86-64 reads at any address: a load, or a copy of a value in memory.
        u32 type = program->node_types[node];
        u32 address = lower_expression(l, items[0]);
        if (type_in_memory(types, type)) {
            result = slot_new(l, types->sizes[type], types->aligns[type]);
            emit(l, IR_COPY, IR_VOID, result, address, (u32)types->sizes[type]);
        } else {
            result = load_from(l, address, type);
        }
        break;
    }
    case BUILTIN_UNALIGNED_STORE: {
        u32 type = types->elements[program->node_types[items[0]]];
        u32 address = lower_expression(l, items[0]);
        u32 value = lower_expression(l, items[1]);
        store_to(l, address, value, type);
        break;
    }
    case BUILTIN_CPU_RELAX:
        emit(l, IR_PAUSE, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
        break;
    case BUILTIN_COUNT_ONES:
    case BUILTIN_COUNT_TRAILING_ZEROS:
    case BUILTIN_COUNT_LEADING_ZEROS:
    case BUILTIN_BYTE_SWAP: {
        u32 type = program->node_types[node];
        u32 value = lower_expression(l, items[0]);
        if (type_wide(types, type)) {
            // 128 bits: the operation on each half of 64 bits, then the halves joined.
            Wide halves = wide_load(l, value);
            Wide joined;
            u32 zero = constant(l, IR_64, 0);
            if (builtin == BUILTIN_BYTE_SWAP) {
                joined.low = bits_operation(l, builtin, halves.high, 64);
                joined.high = bits_operation(l, builtin, halves.low, 64);
            } else if (builtin == BUILTIN_COUNT_ONES) {
                u32 low = bits_operation(l, builtin, halves.low, 64);
                u32 high = bits_operation(l, builtin, halves.high, 64);
                joined.low = binary_value(l, IR_ADD, IR_64, low, high, false);
                joined.high = zero;
            } else {
                // The half that the count starts from, or 64 and the other half when it is 0.
                bool trailing = builtin == BUILTIN_COUNT_TRAILING_ZEROS;
                u32 first = trailing ? halves.low : halves.high;
                u32 second = trailing ? halves.high : halves.low;
                u32 in_first = bits_operation(l, builtin, first, 64);
                u32 in_second = bits_operation(l, builtin, second, 64);
                u32 sixty_four = constant(l, IR_64, 64);
                u32 past = binary_value(l, IR_ADD, IR_64, in_second, sixty_four, false);
                u32 empty = binary_value(l, IR_EQUAL, IR_U8, first, zero, false);
                joined.low = emit(l, IR_SELECT, IR_64, empty, past, in_first);
                joined.high = zero;
            }
            result = wide_store(l, joined);
        } else {
            // On the bits of the type in a word with zeros above them.
            u32 bits = (u32)types->sizes[type] * 8;
            u32 x = word_unsigned(l, value, bits);
            u32 word = bits_operation(l, builtin, x, bits);
            result = emit(l, IR_CONVERT, node_ir_type(l, node), word, IR_NO_VALUE, IR_NO_VALUE);
        }
        break;
    }
    case BUILTIN_SQRT: {
        u32 value = lower_expression(l, items[0]);
        result = emit(l, IR_SQRT, node_ir_type(l, node), value, IR_NO_VALUE, IR_NO_VALUE);
        break;
    }
    case BUILTIN_OVERFLOW_ADD:
    case BUILTIN_OVERFLOW_SUB:
    case BUILTIN_OVERFLOW_MUL: {
        // A type of less than 64 bits: the exact result in a word, which
        // overflowed when the type does not hold it.
        u32 type = program->node_types[items[0]];
        u32 bits = (u32)types->sizes[type] * 8;
        bool is_signed = type_signed(types, type);
        Ir_Type ir_type = ir_type_of(types, type);
        u32 a = lower_expression(l, items[0]);
        u32 b = lower_expression(l, items[1]);
        u32 overflowed;
        if (bits == 64) {
            result = overflow_word(l, builtin, a, b, is_signed, &overflowed);
        } else {
            Ir_Op op = builtin == BUILTIN_OVERFLOW_ADD ? IR_ADD : builtin == BUILTIN_OVERFLOW_SUB ? IR_SUBTRACT : IR_MULTIPLY;
            u32 wide_a = emit(l, IR_CONVERT, IR_64, a, IR_NO_VALUE, IR_NO_VALUE);
            u32 wide_b = emit(l, IR_CONVERT, IR_64, b, IR_NO_VALUE, IR_NO_VALUE);
            u32 exact = binary_value(l, op, IR_64, wide_a, wide_b, is_signed);
            result = emit(l, IR_CONVERT, ir_type, exact, IR_NO_VALUE, IR_NO_VALUE);
            u32 back = emit(l, IR_CONVERT, IR_64, result, IR_NO_VALUE, IR_NO_VALUE);
            overflowed = binary_value(l, IR_NOT_EQUAL, IR_U8, exact, back, false);
        }
        l->pair_first = result + 1;
        l->pair_second = overflowed;
        break;
    }
    case BUILTIN_SIMD_EXTRACT_MSBS: {
        // Bit i of the set is the top bit of lane i.
        u32 vector = program->node_types[items[0]];
        u32 element = types->elements[vector];
        u32 lanes = (u32)types->counts[vector];
        u32 a = lower_expression(l, items[0]);
        if (lanes == 16 && types->sizes[element] == 1) {
            u32 word = emit(l, IR_VECTOR_MASK, IR_64, a, IR_NO_VALUE, 0);
            result = emit(l, IR_CONVERT, node_ir_type(l, node), word, IR_NO_VALUE, IR_NO_VALUE);
        } else {
            u32 top = (u32)types->sizes[element] * 8 - 1;
            u32 word = constant(l, IR_64, 0);
            for (u32 lane = 0; lane < lanes; lane++) {
                u32 x = lane_load(l, a, element, lane);
                u32 wide = emit(l, IR_CONVERT, IR_64, x, IR_NO_VALUE, IR_NO_VALUE);
                u32 shifted = word_shift(l, IR_SHIFT_RIGHT, wide, top, false);
                u32 one = constant(l, IR_64, 1);
                u32 bit = binary_value(l, IR_AND, IR_64, shifted, one, false);
                u32 placed = word_shift(l, IR_SHIFT_LEFT, bit, lane, false);
                word = binary_value(l, IR_OR, IR_64, word, placed, false);
            }
            result = emit(l, IR_CONVERT, node_ir_type(l, node), word, IR_NO_VALUE, IR_NO_VALUE);
        }
        break;
    }
    default:
        break;
    }
    return result;
}

static u32 lower_builtin(Lowerer *l, u32 node, Builtin builtin) {
    Source *s = l->s;
    u32 arguments = s->node_b[node];
    u32 count = list_count(s, arguments);
    u32 *items = list_items(s, arguments);
    u32 result = IR_NO_VALUE;
    switch (builtin) {
    case BUILTIN_ASSERT: {
        u32 fail = block_new(l);
        u32 pass = block_new(l);
        lower_condition_branch(l, items[0], pass, fail);
        seal_block(l, fail);
        seal_block(l, pass);
        l->block = fail;
        assertion_failed(l, node, count == 2 ? items[1] : 0);
        l->block = pass;
        break;
    }
    case BUILTIN_PANIC:
        assertion_failed(l, node, count == 1 ? items[0] : 0);
        break;
    case BUILTIN_UNREACHABLE:
        emit(l, IR_TRAP, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
        break;
    case BUILTIN_CONTEXT_DEFAULT:
        result = data_address(l, SECTION_RODATA, l->program->context_default_offset);
        break;
    case BUILTIN_SIMD_ADD: case BUILTIN_SIMD_SUB: case BUILTIN_SIMD_MUL: case BUILTIN_SIMD_DIV: case BUILTIN_SIMD_REM:
    case BUILTIN_SIMD_AND: case BUILTIN_SIMD_OR: case BUILTIN_SIMD_XOR: case BUILTIN_SIMD_AND_NOT: case BUILTIN_SIMD_SHL:
    case BUILTIN_SIMD_SHR: case BUILTIN_SIMD_NEG: case BUILTIN_SIMD_ABS: case BUILTIN_SIMD_MIN: case BUILTIN_SIMD_MAX:
    case BUILTIN_SIMD_CLAMP: case BUILTIN_SIMD_LANES_EQ: case BUILTIN_SIMD_LANES_NE: case BUILTIN_SIMD_LANES_LT:
    case BUILTIN_SIMD_LANES_LE: case BUILTIN_SIMD_LANES_GT: case BUILTIN_SIMD_LANES_GE: case BUILTIN_SIMD_EXTRACT:
    case BUILTIN_SIMD_REPLACE: case BUILTIN_SIMD_REDUCE_ADD: case BUILTIN_SIMD_REDUCE_MUL: case BUILTIN_SIMD_REDUCE_MIN:
    case BUILTIN_SIMD_REDUCE_MAX: case BUILTIN_SIMD_REDUCE_AND: case BUILTIN_SIMD_REDUCE_OR: case BUILTIN_SIMD_REDUCE_XOR:
    case BUILTIN_SIMD_SHUFFLE: case BUILTIN_SIMD_SELECT: case BUILTIN_SIMD_SATURATING_ADD: case BUILTIN_SIMD_SATURATING_SUB:
        result = lower_vector_intrinsic(l, node, builtin);
        break;
    case BUILTIN_ENUM_VALID: {
        // One comparison for each member, or one range check when the
        // members have each value from the least to the greatest.
        Types *types = l->types;
        u32 type = l->program->node_types[items[0]];
        Ir_Type ir_type = ir_type_of(types, type);
        bool is_signed = (types->flags[type] & TYPE_FLAG_SIGNED) != 0;
        u32 value = lower_expression(l, items[0]);
        u32 first = types->field_firsts[type];
        u32 member_count = types->field_counts[type];
        i64 least = 0;
        i64 greatest = 0;
        for (u32 i = 0; i < member_count; i++) {
            i64 member = (i64)types->field_values[first + i].low;
            if (i == 0 || member < least) least = member;
            if (i == 0 || member > greatest) greatest = member;
        }
        bool dense = member_count > 0 && (u64)(greatest - least) + 1 == member_count;
        for (u32 i = 0; dense && i < member_count; i++) {
            for (u32 j = 0; j < i; j++) {
                if (types->field_values[first + i].low == types->field_values[first + j].low) dense = false;
            }
        }
        if (member_count == 0) {
            result = constant(l, IR_U8, 0);
        } else if (dense) {
            u32 wide = emit(l, IR_CONVERT, IR_64, value, IR_NO_VALUE, IR_NO_VALUE);
            u32 low = constant(l, IR_64, least);
            u32 offset = binary_value(l, IR_SUBTRACT, IR_64, wide, low, false);
            u32 span = constant(l, IR_64, greatest - least);
            result = binary_value(l, IR_LESS_EQUAL, IR_U8, offset, span, false);
        } else {
            result = constant(l, IR_U8, 0);
            for (u32 i = 0; i < member_count; i++) {
                u32 member = constant(l, ir_type, (i64)types->field_values[first + i].low);
                u32 equal = binary_value(l, IR_EQUAL, IR_U8, value, member, is_signed);
                result = binary_value(l, IR_OR, IR_U8, result, equal, false);
            }
        }
        break;
    }
    case BUILTIN_ATOMIC_LOAD:
    case BUILTIN_VOLATILE_LOAD: {
        // A load of its width is atomic on x86-64, and acquires.
        u32 address = lower_expression(l, items[0]);
        u32 type = l->program->node_types[node];
        if (type_in_memory(l->types, type)) {
            // An array or a record: a copy of its bytes, taken now.
            result = slot_new(l, l->types->sizes[type], l->types->aligns[type]);
            u32 copy = emit(l, IR_COPY, IR_VOID, result, address, (u32)l->types->sizes[type]);
            l->ir->b2[copy] = COPY_VOLATILE;
        } else {
            result = emit(l, IR_LOAD, node_ir_type(l, node), address, IR_NO_VALUE, IR_NO_VALUE);
            l->ir->b2[result] = LOAD_VOLATILE;
        }
        break;
    }
    case BUILTIN_VOLATILE_STORE: {
        u32 address = lower_expression(l, items[0]);
        u32 value = lower_expression(l, items[1]);
        u32 element = l->types->elements[l->program->node_types[items[0]]];
        if (type_in_memory(l->types, element)) {
            u32 copy = emit(l, IR_COPY, IR_VOID, address, value, (u32)l->types->sizes[element]);
            l->ir->b2[copy] = COPY_VOLATILE;
        } else {
            u32 store = emit(l, IR_STORE, IR_VOID, address, value, IR_NO_VALUE);
            l->ir->b2[store] = STORE_VOLATILE;
        }
        break;
    }
    case BUILTIN_ATOMIC_STORE: case BUILTIN_ATOMIC_ADD: case BUILTIN_ATOMIC_SUBTRACT: case BUILTIN_ATOMIC_AND:
    case BUILTIN_ATOMIC_OR: case BUILTIN_ATOMIC_XOR: case BUILTIN_ATOMIC_NAND: case BUILTIN_ATOMIC_EXCHANGE:
    case BUILTIN_ATOMIC_CAS: {
        static const u8 kinds[] = {ATOMIC_STORE, ATOMIC_ADD, ATOMIC_SUBTRACT, ATOMIC_AND, ATOMIC_OR, ATOMIC_XOR, ATOMIC_NAND, ATOMIC_EXCHANGE, ATOMIC_CAS};
        u32 kind = kinds[builtin - BUILTIN_ATOMIC_STORE];
        u32 order_index = kind == ATOMIC_CAS ? 3 : 2;
        u32 order = order_index < count ? (u32)l->program->constants.integers[l->program->node_constants[items[order_index]]].low : ORDER_SEQUENTIAL;
        u32 element = l->types->elements[l->program->node_types[items[0]]];
        Ir_Type type = ir_type_of(l->types, element);
        u32 address = lower_expression(l, items[0]);
        u32 value = lower_expression(l, items[1]);
        u32 replacement = kind == ATOMIC_CAS ? lower_expression(l, items[2]) : IR_NO_VALUE;
        result = emit(l, IR_ATOMIC, kind == ATOMIC_STORE ? IR_VOID : type, address, value, replacement);
        l->ir->b2[result] = (u8)(kind | (order << 4));
        // The value of the type of the operation for a store too: the width.
        if (kind == ATOMIC_STORE) l->ir->types[result] = (u8)type;
        break;
    }
    case BUILTIN_ATOMIC_THREAD_FENCE: {
        u32 order = (u32)l->program->constants.integers[l->program->node_constants[items[0]]].low;
        u32 fence = emit(l, IR_FENCE, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
        l->ir->b2[fence] = (u8)order;
        break;
    }
    case BUILTIN_ATOMIC_SIGNAL_FENCE:
        // A fence for the compiler only: this compiler moves no access.
        break;
    case BUILTIN_READ_CYCLE_COUNTER:
        result = emit(l, IR_CYCLES, IR_64, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
        break;
    case BUILTIN_CPUID: {
        u32 leaf = lower_expression(l, items[0]);
        u32 subleaf = lower_expression(l, items[1]);
        result = emit(l, IR_CPUID, IR_U32, leaf, subleaf, IR_NO_VALUE);
        break;
    }
    case BUILTIN_XGETBV: {
        u32 number = lower_expression(l, items[0]);
        result = emit(l, IR_XGETBV, IR_U32, number, IR_NO_VALUE, IR_NO_VALUE);
        break;
    }
    case BUILTIN_RDRAND:
        result = emit(l, IR_RDRAND, IR_64, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
        break;
    case BUILTIN_RDSEED:
        result = emit(l, IR_RDSEED, IR_64, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
        break;
    case BUILTIN_X86_IN_8: case BUILTIN_X86_IN_16: case BUILTIN_X86_IN_32: case BUILTIN_X86_OUT_8: case BUILTIN_X86_OUT_16:
    case BUILTIN_X86_OUT_32: case BUILTIN_X86_RDMSR: case BUILTIN_X86_WRMSR: case BUILTIN_X86_XSETBV: case BUILTIN_X86_READ_CR:
    case BUILTIN_X86_WRITE_CR: case BUILTIN_X86_READ_DR: case BUILTIN_X86_WRITE_DR: case BUILTIN_X86_CLI: case BUILTIN_X86_STI:
    case BUILTIN_X86_STAC: case BUILTIN_X86_CLAC: case BUILTIN_X86_INVLPG: case BUILTIN_X86_CLFLUSH: case BUILTIN_X86_LIDT:
    case BUILTIN_X86_LTR: case BUILTIN_X86_GS_LOAD: case BUILTIN_X86_DIV: case BUILTIN_X86_REP_MOVSB: {
        // The register of x86_read_cr and its neighbours is a constant, not an operand.
        bool numbered = builtin == BUILTIN_X86_READ_CR || builtin == BUILTIN_X86_WRITE_CR || builtin == BUILTIN_X86_READ_DR || builtin == BUILTIN_X86_WRITE_DR;
        u32 first = numbered ? 1 : 0;
        u32 operands[3] = {IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE};
        for (u32 i = first; i < count && i - first < 3; i++) operands[i - first] = lower_expression(l, items[i]);
        Ir_Type type = IR_VOID;
        switch (builtin) {
        case BUILTIN_X86_IN_8: type = IR_U8; break;
        case BUILTIN_X86_IN_16: type = IR_U16; break;
        case BUILTIN_X86_IN_32: case BUILTIN_X86_RDMSR: type = IR_U32; break;
        case BUILTIN_X86_READ_CR: case BUILTIN_X86_READ_DR: case BUILTIN_X86_GS_LOAD: case BUILTIN_X86_DIV: case BUILTIN_X86_REP_MOVSB: type = IR_64; break;
        default: break;
        }
        u32 instruction = emit(l, IR_X86, type, operands[0], operands[1], operands[2]);
        l->ir->b2[instruction] = (u8)(builtin - BUILTIN_X86_FIRST);
        if (numbered) l->ir->constants[instruction] = (i64)l->program->constants.integers[l->program->node_constants[items[0]]].low;
        if (type != IR_VOID) result = instruction;
        break;
    }
    case BUILTIN_TRAP:
        emit(l, IR_TRAP, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
        break;
    case BUILTIN_DEBUG_TRAP:
        emit(l, IR_BREAKPOINT, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
        break;
    case BUILTIN_HOST_WORKSPACE_CREATE:
    case BUILTIN_HOST_WORKSPACE_COMPILE:
    case BUILTIN_HOST_OUTPUT_IMAGE:
    case BUILTIN_HOST_OUTPUT_REBASES:
    case BUILTIN_HOST_PROCEDURE_PLACE:
    case BUILTIN_HOST_RODATA_START:
    case BUILTIN_HOST_DATA_START:
    case BUILTIN_HOST_CONTEXT_PLACE:
    case BUILTIN_HOST_BYTES_NEW:
    case BUILTIN_HOST_OUTPUT_WRITE:
    case BUILTIN_HOST_WORKSPACE_CHECK:
    case BUILTIN_HOST_DECLARATION_COUNT:
    case BUILTIN_HOST_DECLARATION_NAME:
    case BUILTIN_HOST_DECLARATION_KIND:
    case BUILTIN_HOST_DECLARATION_TYPE:
    case BUILTIN_HOST_DECLARATION_ATTRIBUTE:
    case BUILTIN_HOST_CODE_ADD:
    case BUILTIN_HOST_WORKSPACE_BEGIN:
    case BUILTIN_HOST_MESSAGE_NEXT:
    case BUILTIN_HOST_MESSAGE_DECLARATION:
    case BUILTIN_HOST_MESSAGE_PHASE:
    case BUILTIN_HOST_WORKSPACE_FAILED:
    case BUILTIN_HOST_MESSAGE_CHECKED:
    case BUILTIN_HOST_PROCEDURE_COUNT:
    case BUILTIN_HOST_PROCEDURE_NAME:
    case BUILTIN_HOST_PROCEDURE_START:
    case BUILTIN_HOST_PROCEDURE_SIZE:
    case BUILTIN_HOST_GLOBAL_PLACE:
    case BUILTIN_HOST_DECLARATION_MODULE:
    case BUILTIN_HOST_FOREIGN_COUNT:
    case BUILTIN_HOST_FOREIGN_NAME:
    case BUILTIN_HOST_FOREIGN_PLACE:
    case BUILTIN_HOST_PROCEDURE_IS_FOREIGN:
    case BUILTIN_HOST_OUTPUT_CODE_REFERENCES: {
        // A procedure of the build program: the interpreter runs it.
        u32 values[8];
        for (u32 i = 0; i < count && i < 8; i++) values[i] = lower_expression(l, items[i]);
        u32 list = list_make(l, count, values);
        result = emit(l, IR_HOST, IR_64, (u32)builtin, IR_NO_VALUE, list);
        break;
    }
    case BUILTIN_PTR_OFFSET:
    case BUILTIN_PTR_SUB: {
        Types *types = l->types;
        u32 pointer_type = l->program->node_types[items[0]];
        u32 size = constant(l, IR_64, (i64)types->sizes[types->elements[pointer_type]]);
        u32 a = lower_expression(l, items[0]);
        u32 b = lower_expression(l, items[1]);
        if (builtin == BUILTIN_PTR_OFFSET) {
            u32 bytes = binary_value(l, IR_MULTIPLY, IR_64, b, size, true);
            result = binary_value(l, IR_ADD, IR_64, a, bytes, false);
        } else {
            u32 bytes = binary_value(l, IR_SUBTRACT, IR_64, a, b, true);
            result = binary_value(l, IR_DIVIDE, IR_64, bytes, size, true);
        }
        break;
    }
    case BUILTIN_SYSCALL: {
        u32 values[7];
        for (u32 i = 0; i < count && i < 7; i++) values[i] = lower_expression(l, items[i]);
        u32 list = list_make(l, count, values);
        result = emit(l, IR_SYSCALL, IR_64, IR_NO_VALUE, IR_NO_VALUE, list);
        break;
    }
    case BUILTIN_CARD: {
        u32 value = lower_expression(l, items[0]);
        if (type_wide(l->types, l->program->node_types[items[0]])) {
            Wide halves = wide_load(l, value);
            u32 low = bits_counted(l, halves.low);
            u32 high = bits_counted(l, halves.high);
            result = binary_value(l, IR_ADD, IR_64, low, high, false);
        } else {
            u32 x = emit(l, IR_CONVERT, IR_64, value, IR_NO_VALUE, IR_NO_VALUE);
            result = bits_counted(l, x);
        }
        break;
    }
    case BUILTIN_COPY: case BUILTIN_MEM_COPY: case BUILTIN_MEM_COPY_NON_OVERLAPPING: case BUILTIN_MEM_ZERO:
    case BUILTIN_MEM_ZERO_VOLATILE: case BUILTIN_UNALIGNED_LOAD: case BUILTIN_UNALIGNED_STORE: case BUILTIN_CPU_RELAX:
    case BUILTIN_COUNT_ONES: case BUILTIN_COUNT_TRAILING_ZEROS: case BUILTIN_COUNT_LEADING_ZEROS: case BUILTIN_BYTE_SWAP:
    case BUILTIN_SQRT: case BUILTIN_OVERFLOW_ADD: case BUILTIN_OVERFLOW_SUB: case BUILTIN_OVERFLOW_MUL:
    case BUILTIN_SIMD_EXTRACT_MSBS:
        result = lower_odin_intrinsic(l, node, builtin);
        break;
    case BUILTIN_LEN: {
        u32 header = lower_expression(l, items[0]);
        u32 length_type = l->program->node_types[items[0]];
        if (l->types->kinds[length_type] == KIND_POINTER) length_type = l->types->elements[length_type];
        if (l->types->kinds[l->program->node_types[items[0]]] == KIND_CSTRING) {
            result = cstring_length(l, header);
        } else if (l->types->kinds[length_type] == KIND_SOA) {
            result = soa_length(l, length_type, header);
        } else {
            // A slice or a string: the second word. An array has a constant length.
            result = emit(l, IR_LOAD, IR_64, address_add(l, header, 8), IR_NO_VALUE, IR_NO_VALUE);
        }
        break;
    }
    case BUILTIN_CLAMP: {
        Ir_Type type = node_ir_type(l, node);
        bool is_signed = type_signed(l->types, l->program->node_types[node]);
        if (type_wide(l->types, l->program->node_types[node])) {
            Wide value = wide_load(l, lower_expression(l, items[0]));
            Wide least = wide_load(l, lower_expression(l, items[1]));
            Wide greatest = wide_load(l, lower_expression(l, items[2]));
            u32 below = wide_compare(l, IR_LESS, value, least, is_signed);
            Wide raised = wide_select(l, below, least, value);
            u32 above = wide_compare(l, IR_GREATER, raised, greatest, is_signed);
            result = wide_store(l, wide_select(l, above, greatest, raised));
        } else {
            u32 value = lower_expression(l, items[0]);
            u32 least = lower_expression(l, items[1]);
            u32 greatest = lower_expression(l, items[2]);
            u32 below = binary_value(l, IR_LESS, IR_U8, value, least, is_signed);
            u32 raised = emit(l, IR_SELECT, type, below, least, value);
            u32 above = binary_value(l, IR_GREATER, IR_U8, raised, greatest, is_signed);
            result = emit(l, IR_SELECT, type, above, greatest, raised);
        }
        break;
    }
    case BUILTIN_RAW_DATA: {
        u32 type = l->program->node_types[items[0]];
        u32 value = lower_expression(l, items[0]);
        if (l->types->kinds[type] == KIND_POINTER) result = value;
        else if (l->types->kinds[type] == KIND_ARRAY) result = value;
        else result = emit(l, IR_LOAD, IR_64, value, IR_NO_VALUE, IR_NO_VALUE);
        break;
    }
    case BUILTIN_MIN:
    case BUILTIN_MAX: {
        if (count == 1 && l->types->kinds[l->program->node_types[items[0]]] == KIND_SIMD) {
            u32 vec_type = l->program->node_types[items[0]];
            u32 element = l->types->elements[vec_type];
            u64 lanes = l->types->counts[vec_type];
            u32 a = lower_expression(l, items[0]);
            result = lane_load(l, a, element, 0);
            for (u64 lane = 1; lane < lanes; lane++) {
                u32 x = lane_load(l, a, element, (u32)lane);
                result = lane_extreme(l, builtin == BUILTIN_MIN, element, result, x);
            }
        } else if (type_wide(l->types, l->program->node_types[node])) {
            bool is_signed = type_signed(l->types, l->program->node_types[node]);
            Wide acc = wide_load(l, lower_expression(l, items[0]));
            for (u32 i = 1; i < count; i++) {
                Wide next = wide_load(l, lower_expression(l, items[i]));
                u32 less = wide_compare(l, IR_LESS, next, acc, is_signed);
                acc = builtin == BUILTIN_MIN ? wide_select(l, less, next, acc) : wide_select(l, less, acc, next);
            }
            result = wide_store(l, acc);
        } else {
            Ir_Type type = node_ir_type(l, node);
            bool is_signed = type_signed(l->types, l->program->node_types[node]);
            result = lower_expression(l, items[0]);
            for (u32 i = 1; i < count; i++) {
                u32 next = lower_expression(l, items[i]);
                u32 less = binary_value(l, IR_LESS, IR_U8, next, result, is_signed);
                result = builtin == BUILTIN_MIN ? emit(l, IR_SELECT, type, less, next, result) : emit(l, IR_SELECT, type, less, result, next);
            }
        }
        break;
    }
    case BUILTIN_ABS: {
        Ir_Type type = node_ir_type(l, node);
        if (type_wide(l->types, l->program->node_types[node])) {
            Wide value = wide_load(l, lower_expression(l, items[0]));
            if (type_signed(l->types, l->program->node_types[node])) {
                Wide zero = { wide_zero(l), wide_zero(l) };
                u32 negative = wide_compare(l, IR_LESS, value, zero, true);
                Wide negated = wide_negate(l, value);
                result = wide_store(l, wide_select(l, negative, negated, value));
            } else {
                result = wide_store(l, value);
            }
        } else {
            u32 value = lower_expression(l, items[0]);
            if (type_signed(l->types, l->program->node_types[node]) || type_is_float(l->types, l->program->node_types[node])) {
                u32 negative = binary_value(l, IR_LESS, IR_U8, value, constant(l, type, 0), true);
                u32 negated = emit(l, IR_NEGATE, type, value, IR_NO_VALUE, IR_NO_VALUE);
                result = emit(l, IR_SELECT, type, negative, negated, value);
            } else {
                result = value;
            }
        }
        break;
    }
    case BUILTIN_READ: {
        Types *types = l->types;
        u32 bt = l->program->node_types[items[0]];
        u32 target = l->program->node_types[node];
        u64 size = types->sizes[target];
        u32 raw_bytes = lower_expression(l, items[0]);
        u32 data_ptr;
        u32 length;
        if (types->kinds[bt] == KIND_POINTER) {
            u32 arr = types->elements[bt];
            data_ptr = raw_bytes;
            length = constant(l, IR_64, (i64)types->counts[arr]);
        } else if (types->kinds[bt] == KIND_ARRAY) {
            data_ptr = raw_bytes;
            length = constant(l, IR_64, (i64)types->counts[bt]);
        } else {
            data_ptr = emit(l, IR_LOAD, IR_64, raw_bytes, IR_NO_VALUE, IR_NO_VALUE);
            u32 len_addr = address_add(l, raw_bytes, 8);
            length = emit(l, IR_LOAD, IR_64, len_addr, IR_NO_VALUE, IR_NO_VALUE);
        }
        u32 last_index = constant(l, IR_64, (i64)(size - 1));
        bounds_check(l, node, last_index, length, false);
        result = load_from(l, data_ptr, target);
        if ((types->flags[target] & TYPE_FLAG_BIG_ENDIAN) != 0 && size > 1) {
            u32 bits = (u32)size * 8;
            u32 u = word_unsigned(l, result, bits);
            u32 swapped = bits_operation(l, BUILTIN_BYTE_SWAP, u, bits);
            result = emit(l, IR_CONVERT, ir_type_of(types, target), swapped, IR_NO_VALUE, IR_NO_VALUE);
        }
        break;
    }
    case BUILTIN_WRITE: {
        Types *types = l->types;
        u32 bt = l->program->node_types[items[0]];
        u32 val_type = l->program->node_types[items[1]];
        u64 size = types->sizes[val_type];
        u32 raw_bytes = lower_expression(l, items[0]);
        u32 value = lower_expression(l, items[1]);
        u32 data_ptr;
        u32 length;
        if (types->kinds[bt] == KIND_POINTER) {
            u32 arr = types->elements[bt];
            data_ptr = raw_bytes;
            length = constant(l, IR_64, (i64)types->counts[arr]);
        } else if (types->kinds[bt] == KIND_ARRAY) {
            data_ptr = raw_bytes;
            length = constant(l, IR_64, (i64)types->counts[bt]);
        } else {
            data_ptr = emit(l, IR_LOAD, IR_64, raw_bytes, IR_NO_VALUE, IR_NO_VALUE);
            u32 len_addr = address_add(l, raw_bytes, 8);
            length = emit(l, IR_LOAD, IR_64, len_addr, IR_NO_VALUE, IR_NO_VALUE);
        }
        u32 last_index = constant(l, IR_64, (i64)(size - 1));
        bounds_check(l, node, last_index, length, false);
        if ((types->flags[val_type] & TYPE_FLAG_BIG_ENDIAN) != 0 && size > 1) {
            u32 bits = (u32)size * 8;
            u32 u = word_unsigned(l, value, bits);
            u32 swapped = bits_operation(l, BUILTIN_BYTE_SWAP, u, bits);
            value = emit(l, IR_CONVERT, ir_type_of(types, val_type), swapped, IR_NO_VALUE, IR_NO_VALUE);
        }
        store_to(l, data_ptr, value, val_type);
        break;
    }
    case BUILTIN_SELECT: {
        Types *types = l->types;
        u32 mask_type = l->program->node_types[items[0]];
        u32 mask_elem = types->elements[mask_type];
        Ir_Type mask_ir = ir_type_of(types, mask_elem);
        u32 vec_type = l->program->node_types[items[1]];
        u32 val_elem = types->elements[vec_type];
        Ir_Type val_ir = ir_type_of(types, val_elem);
        u64 lanes = types->counts[vec_type];
        u32 m = lower_expression(l, items[0]);
        u32 a = lower_expression(l, items[1]);
        u32 b = lower_expression(l, items[2]);
        result = vector_new(l, vec_type);
        for (u64 lane = 0; lane < lanes; lane++) {
            u32 cond = lane_load(l, m, mask_elem, (u32)lane);
            u32 zero = constant(l, mask_ir, 0);
            u32 holds = binary_value(l, IR_NOT_EQUAL, IR_U8, cond, zero, false);
            u32 first = lane_load(l, a, val_elem, (u32)lane);
            u32 second = lane_load(l, b, val_elem, (u32)lane);
            u32 chosen = emit(l, IR_SELECT, val_ir, holds, first, second);
            lane_store(l, result, val_elem, (u32)lane, chosen);
        }
        break;
    }
    case BUILTIN_REDUCE: {
        Types *types = l->types;
        Token_Kind rop = (Token_Kind)l->s->token_kinds[l->s->node_tokens[items[0]]];
        u32 vec_type = l->program->node_types[items[1]];
        u32 element = types->elements[vec_type];
        u64 lanes = types->counts[vec_type];
        u32 v = lower_expression(l, items[1]);
        result = lane_load(l, v, element, 0);
        for (u64 lane = 1; lane < lanes; lane++) {
            u32 x = lane_load(l, v, element, (u32)lane);
            result = lane_operation(l, rop, element, result, x);
        }
        break;
    }
    case BUILTIN_BITS: {
        Types *types = l->types;
        u32 mask_type = l->program->node_types[items[0]];
        u32 element = types->elements[mask_type];
        u64 lanes = types->counts[mask_type];
        bool is_bool = types->kinds[element] == KIND_BOOLEAN;
        u32 m = lower_expression(l, items[0]);
        if (lanes == 16 && types->sizes[element] == 1) {
            u32 word = emit(l, IR_VECTOR_MASK, IR_64, m, IR_NO_VALUE, is_bool ? 1 : 0);
            result = emit(l, IR_CONVERT, node_ir_type(l, node), word, IR_NO_VALUE, IR_NO_VALUE);
        } else {
            u32 top = (u32)types->sizes[element] * 8 - 1;
            u32 word = constant(l, IR_64, 0);
            for (u64 lane = 0; lane < lanes; lane++) {
                u32 x = lane_load(l, m, element, (u32)lane);
                u32 bit;
                if (is_bool) {
                    u32 wide = emit(l, IR_CONVERT, IR_64, x, IR_NO_VALUE, IR_NO_VALUE);
                    u32 zero = constant(l, IR_64, 0);
                    u32 nz = binary_value(l, IR_NOT_EQUAL, IR_U8, wide, zero, false);
                    bit = emit(l, IR_CONVERT, IR_64, nz, IR_NO_VALUE, IR_NO_VALUE);
                } else {
                    u32 wide = emit(l, IR_CONVERT, IR_64, x, IR_NO_VALUE, IR_NO_VALUE);
                    u32 shifted = word_shift(l, IR_SHIFT_RIGHT, wide, top, false);
                    u32 one = constant(l, IR_64, 1);
                    bit = binary_value(l, IR_AND, IR_64, shifted, one, false);
                }
                u32 placed = word_shift(l, IR_SHIFT_LEFT, bit, (u32)lane, false);
                word = binary_value(l, IR_OR, IR_64, word, placed, false);
            }
            result = emit(l, IR_CONVERT, node_ir_type(l, node), word, IR_NO_VALUE, IR_NO_VALUE);
        }
        break;
    }
    default:
        lower_error(l, node, "this built-in procedure comes with a later layer of the compiler");
        break;
    }
    return result;
}

// The length of a cstring: the bytes up to its 0, and 0 for nil.
static u32 cstring_length(Lowerer *l, u32 pointer) {
    u32 counter = variable_new(l, IR_64);
    ensure_block(l);
    u32 zero = constant(l, IR_64, 0);
    write_variable(l, counter, l->block, zero);
    u32 head = block_new(l);
    u32 body = block_new(l);
    u32 exit = block_new(l);
    u32 is_nil = binary_value(l, IR_EQUAL, IR_U8, pointer, zero, false);
    branch(l, is_nil, exit, head);
    l->block = head;
    u32 current = read_variable(l, counter, head);
    u32 at = binary_value(l, IR_ADD, IR_64, pointer, current, false);
    u32 byte = emit(l, IR_LOAD, IR_U8, at, IR_NO_VALUE, IR_NO_VALUE);
    u32 byte_zero = constant(l, IR_U8, 0);
    u32 more = binary_value(l, IR_NOT_EQUAL, IR_U8, byte, byte_zero, false);
    branch(l, more, body, exit);
    seal_block(l, body);
    l->block = body;
    u32 one = constant(l, IR_64, 1);
    u32 next = binary_value(l, IR_ADD, IR_64, current, one, false);
    write_variable(l, counter, body, next);
    jump(l, head);
    seal_block(l, head);
    seal_block(l, exit);
    l->block = exit;
    return read_variable(l, counter, exit);
}

// A Source_Place of a node: its file, line and column, and the procedure
// that holds it, in a slot.
static u32 place_value(Lowerer *l, u32 node, u32 place_type) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 file;
    u32 line;
    u32 column;
    source_place(s, s->token_starts[s->node_tokens[node]], &file, &line, &column);
    u32 slot = slot_new(l, types->sizes[place_type], types->aligns[place_type]);
    u32 first = types->field_firsts[place_type];
    Text procedure = l->procedure != NO_PROCEDURE ? procedure_name(program, l->procedure) : TEXT("");
    u32 file_data = string_bytes_address(l, s->file_paths[file]);
    u32 file_at = address_add(l, slot, types->field_offsets[first]);
    emit(l, IR_STORE, IR_VOID, file_at, file_data, IR_NO_VALUE);
    u32 file_len = constant(l, IR_64, (i64)s->file_paths[file].count);
    u32 file_len_at = address_add(l, file_at, 8);
    emit(l, IR_STORE, IR_VOID, file_len_at, file_len, IR_NO_VALUE);
    u32 line_value = constant(l, IR_S32, (i64)line);
    u32 line_at = address_add(l, slot, types->field_offsets[first + 1]);
    emit(l, IR_STORE, IR_VOID, line_at, line_value, IR_NO_VALUE);
    u32 column_value = constant(l, IR_S32, (i64)column);
    u32 column_at = address_add(l, slot, types->field_offsets[first + 2]);
    emit(l, IR_STORE, IR_VOID, column_at, column_value, IR_NO_VALUE);
    u32 proc_data = string_bytes_address(l, procedure);
    u32 proc_at = address_add(l, slot, types->field_offsets[first + 3]);
    emit(l, IR_STORE, IR_VOID, proc_at, proc_data, IR_NO_VALUE);
    u32 proc_len = constant(l, IR_64, (i64)procedure.count);
    u32 proc_len_at = address_add(l, proc_at, 8);
    emit(l, IR_STORE, IR_VOID, proc_len_at, proc_len, IR_NO_VALUE);
    return slot;
}

// A failed assert or a panic: the handler of the context, when the procedure
// has a context and the handler is not nil, with the message and the place;
// then a trap, since the handler does not return to the code.
static void assertion_failed(Lowerer *l, u32 node, u32 message_node) {
    Program *program = l->program;
    Types *types = l->types;
    // r15 holds a context: the procedure reads it at its entry, or the assert
    // is inside a push_context (an assert outside one marks the reading).
    bool keeps = l->procedure != NO_PROCEDURE && (program->procedure_context_uses[l->procedure] != 0 || program->procedure_context_pushes[l->procedure] != 0);
    bool has_context = keeps && types->call_forms[program->procedure_types[l->procedure]] == CALL_FORM_DEFAULT;
    if (has_context) {
        u32 context = program->context_type;
        u32 field = types->field_firsts[context];
        while (!text_equal(types->field_names[field], TEXT("assertion_failed"))) field++;
        u32 handler_type = types->field_types[field];
        u32 place_type = types->field_types[types->field_firsts[handler_type] + 1];
        u32 base = emit(l, IR_CONTEXT, IR_64, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
        u32 at = address_add(l, base, types->field_offsets[field]);
        u32 handler = emit(l, IR_LOAD, IR_64, at, IR_NO_VALUE, IR_NO_VALUE);
        u32 zero = constant(l, IR_64, 0);
        u32 present = binary_value(l, IR_NOT_EQUAL, IR_U8, handler, zero, false);
        u32 call_block = block_new(l);
        u32 trap_block = block_new(l);
        branch(l, present, call_block, trap_block);
        seal_block(l, call_block);
        l->block = call_block;
        u32 values[2];
        values[0] = message_node != 0 ? lower_expression(l, message_node) : string_value(l, TEXT(""));
        values[1] = place_value(l, node, place_type);
        u32 list = list_make(l, 2, values);
        emit(l, IR_CALL_INDIRECT, IR_VOID, handler, IR_NO_VALUE, list);
        jump(l, trap_block);
        seal_block(l, trap_block);
        l->block = trap_block;
    }
    emit(l, IR_TRAP, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
}

// Records raw UTF-8 file/procedure string offsets and source coordinates in
// ir->extra (6 words) so the cold bounds_failed stub constructs Source_Place
// on the stack with RIP-relative pointers and zero .rodata rebases.
static u32 bounds_place_meta(Lowerer *l, u32 node, Section *section) {
    Source *s = l->s;
    Program *program = l->program;
    u32 file;
    u32 line;
    u32 column;
    source_place(s, s->token_starts[s->node_tokens[node]], &file, &line, &column);
    Text procedure = l->procedure != NO_PROCEDURE ? procedure_name(program, l->procedure) : TEXT("");
    Section file_section;
    u64 file_bytes = lower_string_bytes(l, s->file_paths[file], &file_section);
    Section procedure_section;
    u64 procedure_bytes = lower_string_bytes(l, procedure, &procedure_section);
    *section = file_section;
    u32 meta = ir_list_add(l->ir, 6);
    l->ir->extra.items[meta + 1] = (u32)file_bytes;
    l->ir->extra.items[meta + 2] = (u32)s->file_paths[file].count;
    l->ir->extra.items[meta + 3] = line;
    l->ir->extra.items[meta + 4] = column;
    l->ir->extra.items[meta + 5] = (u32)procedure_bytes;
    l->ir->extra.items[meta + 6] = (u32)procedure.count;
    return meta;
}

// A bounds check: index < limit, unsigned. In a procedure that holds the
// context, a failure calls bounds_failed of the prelude with the index, the
// limit and the place, then traps; elsewhere it only traps. One instruction
// either way: the failure is cold code that the backend places after the
// body, so a check adds no block. bounds_failed checks its own indexes with
// traps, so it does not recurse.
static void bounds_check(Lowerer *l, u32 node, u32 index, u32 limit, bool slice) {
    // #no_bounds_check: no check.
    if (!l->bounds_off) {
        Program *program = l->program;
        Types *types = l->types;
        u32 callee = program->bounds_failed_procedure;
        bool keeps = l->procedure != NO_PROCEDURE && callee != NO_PROCEDURE && l->procedure != callee &&
                     (program->procedure_context_uses[l->procedure] != 0 || program->procedure_context_pushes[l->procedure] != 0) &&
                     types->call_forms[program->procedure_types[l->procedure]] == CALL_FORM_DEFAULT;
        u32 place = IR_NO_VALUE;
        Section section = SECTION_RODATA;
        if (keeps) {
            place = bounds_place_meta(l, node, &section);
        }
        u32 check = emit(l, IR_BOUNDS, IR_VOID, index, limit, place);
        // b2: 1 for a bound of a slice, 2 when the raw strings are in the piece of the procedure.
        l->ir->b2[check] = (u8)((slice ? 1 : 0) | (section == SECTION_PIECE ? 2 : 0));
    }
}

// []T{...}: an array of the procedure that holds the elements, its length
// the last index + 1, then the slice of it, in a slot of 16 bytes.
static u32 slice_literal(Lowerer *l, u32 node, u32 type) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 element = types->elements[type];
    u64 size = types->sizes[element];
    u32 elements = s->node_b[node];
    u32 count = list_count(s, elements);
    u64 length = 0;
    u64 next = 0;
    for (u32 i = 0; i < count; i++) {
        u32 item = list_items(s, elements)[i];
        if (s->node_kinds[item] == NODE_FIELD_VALUE) next = program->constants.integers[program->node_constants[s->node_a[item]]].low;
        next++;
        if (next > length) length = next;
    }
    u32 data = constant(l, IR_64, 0);
    if (length > 0) {
        u32 array = slot_new(l, size * length, types->aligns[element]);
        emit(l, IR_ZERO, IR_VOID, array, IR_NO_VALUE, (u32)(size * length));
        next = 0;
        for (u32 i = 0; i < count; i++) {
            u32 item = list_items(s, elements)[i];
            bool named = s->node_kinds[item] == NODE_FIELD_VALUE;
            if (named) next = program->constants.integers[program->node_constants[s->node_a[item]]].low;
            u32 value = lower_expression(l, named ? s->node_b[item] : item);
            store_to(l, address_add(l, array, next * size), value, element);
            next++;
        }
        data = array;
    }
    u32 result = slot_new(l, 16, 8);
    emit(l, IR_STORE, IR_VOID, result, data, IR_NO_VALUE);
    u32 length_value = constant(l, IR_64, (i64)length);
    emit(l, IR_STORE, IR_VOID, address_add(l, result, 8), length_value, IR_NO_VALUE);
    return result;
}

static u32 lower_atomic_method(Lowerer *l, u32 node, u32 callee, Builtin builtin) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 receiver = s->node_a[callee];
    u32 recv_type = program->node_types[receiver];
    u32 addr = types->kinds[recv_type] == KIND_POINTER ? lower_expression(l, receiver) : lower_address(l, receiver);
    u32 atomic_type = types->kinds[recv_type] == KIND_POINTER ? types->elements[recv_type] : recv_type;
    u32 inner = types->field_types[types->field_firsts[atomic_type]];
    Ir_Type ir_type = ir_type_of(types, inner);
    u32 arguments = s->node_b[node];
    u32 count = list_count(s, arguments);
    u32 *items = list_items(s, arguments);
    u32 result = IR_NO_VALUE;
    if (builtin == BUILTIN_ATOMIC_LOAD) {
        result = emit(l, IR_LOAD, ir_type, addr, IR_NO_VALUE, IR_NO_VALUE);
        l->ir->b2[result] = LOAD_VOLATILE;
    } else {
        static const u8 kinds[] = {ATOMIC_STORE, ATOMIC_ADD, ATOMIC_SUBTRACT, ATOMIC_AND, ATOMIC_OR, ATOMIC_XOR, ATOMIC_NAND, ATOMIC_EXCHANGE, ATOMIC_CAS};
        u32 kind = kinds[builtin - BUILTIN_ATOMIC_STORE];
        u32 order_index = kind == ATOMIC_CAS ? 2 : 1;
        u32 order = order_index < count ? (u32)program->constants.integers[program->node_constants[items[order_index]]].low : ORDER_SEQUENTIAL;
        u32 value = lower_expression(l, items[0]);
        u32 replacement = kind == ATOMIC_CAS ? lower_expression(l, items[1]) : IR_NO_VALUE;
        result = emit(l, IR_ATOMIC, kind == ATOMIC_STORE ? IR_VOID : ir_type, addr, value, replacement);
        l->ir->b2[result] = (u8)(kind | (order << 4));
        if (kind == ATOMIC_STORE) l->ir->types[result] = (u8)ir_type;
    }
    return result;
}

static u32 lower_call(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 callee = s->node_a[node];
    u32 result = IR_NO_VALUE;
    if (program->node_modes[callee] == MODE_BUILTIN) {
        if (s->node_kinds[callee] == NODE_SELECTOR && program->node_entities[callee] == 0) {
            result = lower_atomic_method(l, node, callee, (Builtin)program->node_constants[callee]);
        } else {
            u32 entity = program->node_entities[callee];
            result = lower_builtin(l, node, (Builtin)program->entities.procedures[entity]);
        }
    } else if (program->node_modes[callee] == MODE_TYPE) {
        result = lower_conversion(l, node, list_items(s, s->node_b[node])[0]);
    } else {
        bool direct = node_names_entity(program, callee) && program->entities.kinds[program->node_entities[callee]] == ENTITY_PROCEDURE;
        u32 entity = direct ? program->node_entities[callee] : 0;
        bool polymorphic = direct && (program->entities.flags[entity] & ENTITY_POLYMORPHIC);
        u32 target = polymorphic ? program->node_constants[callee] - 1 : direct ? program->entities.procedures[entity] : NO_PROCEDURE;
        u32 type = direct ? program->procedure_types[target] : program->node_types[callee];
        u32 callee_value = direct ? IR_NO_VALUE : lower_expression(l, callee);
        // The arguments of the parameters known at compile time are not passed.
        u32 call_arguments = s->node_b[node];
        u32 skip[256];
        u32 skip_count = 0;
        if (polymorphic) {
            u32 declaration_type = s->node_a[program->procedure_nodes[target]];
            u32 declared = record_field(s, s->node_a[declaration_type], 1);
            u32 flat = 0;
            for (u32 i = 0; i < list_count(s, declared); i++) {
                u32 field = list_items(s, declared)[i];
                u32 field_flags = record_field(s, s->node_a[field], 0);
                u32 names = record_field(s, s->node_a[field], 1);
                for (u32 n = 0; n < list_count(s, names); n++) {
                    if ((field_flags & FIELD_POLYMORPHIC_NAME) && skip_count < 256) skip[skip_count++] = flat;
                    flat++;
                }
            }
        }
        u32 first = types->field_firsts[type];
        u32 parameter_count = types->field_counts[type];
        Temp scratch = scratch_begin(&l->arena, 1);
        // The arguments that are passed: the ones of the parameters known at
        // compile time are left out, and the positions after them move down.
        u32 *passed = ARENA_PUSH_ARRAY(scratch.arena, u32, list_count(s, call_arguments) + 1);
        u32 count = 0;
        for (u32 i = 0; i < list_count(s, call_arguments); i++) {
            u32 argument = list_items(s, call_arguments)[i];
            bool left_out = false;
            for (u32 k = 0; k < skip_count; k++) {
                if (skip[k] == i && s->node_kinds[argument] != NODE_FIELD_VALUE) left_out = true;
            }
            if (s->node_kinds[argument] == NODE_FIELD_VALUE && program->node_modes[s->node_b[argument]] == MODE_TYPE) left_out = true;
            if (!left_out) passed[count++] = argument;
        }
        // The elements of a variadic parameter: the positional arguments from
        // its place on. They leave the list, and become one slice.
        u32 variadic_index = 0xFFFFFFFFu;
        if ((types->flags[type] & TYPE_FLAG_VARIADIC) != 0) {
            for (u32 p = 0; p < parameter_count; p++) {
                if ((types->field_flags[first + p] & FIELD_VARIADIC) != 0) {
                    variadic_index = p;
                    break;
                }
            }
        }
        bool variadic = variadic_index != 0xFFFFFFFFu;
        u32 *elements = ARENA_PUSH_ARRAY(scratch.arena, u32, count + 1);
        u32 element_count = 0;
        if (variadic) {
            u32 kept = 0;
            for (u32 i = 0; i < count; i++) {
                if (i >= variadic_index && s->node_kinds[passed[i]] != NODE_FIELD_VALUE) elements[element_count++] = passed[i];
                else passed[kept++] = passed[i];
            }
            count = kept;
        }
        u32 *nodes = ARENA_PUSH_ARRAY(scratch.arena, u32, parameter_count + 1);
        u32 *values = ARENA_PUSH_ARRAY(scratch.arena, u32, parameter_count + 1);
        // A call with several results as the one argument: its results are
        // the first arguments, and the defaults follow them.
        u32 first_default = count;
        bool spread_results = count == 1 && types->kinds[program->node_types[passed[0]]] == KIND_TUPLE;
        if (spread_results) {
            u32 inner = passed[0];
            u32 inner_call = lower_expression(l, inner);
            u32 inner_type = tuple_source_type(l, inner);
            first_default = types->field_counts[program->node_types[inner]];
            for (u32 i = 0; i < first_default; i++) values[i] = call_result(l, inner_call, inner_type, i);
            count = 0;
        }
        for (u32 i = 0; i < count; i++) {
            u32 argument = passed[i];
            u32 index = i;
            if (s->node_kinds[argument] == NODE_FIELD_VALUE) {
                Text name = token_text(s, s->node_tokens[s->node_a[argument]]);
                for (u32 p = 0; p < parameter_count; p++) {
                    if (text_equal(types->field_names[first + p], name)) index = p;
                }
                argument = s->node_b[argument];
            }
            nodes[index] = argument;
        }
        // The arguments run in the order of the source; the defaults after.
        for (u32 i = 0; i < count; i++) {
            u32 argument = passed[i];
            u32 index = i;
            if (s->node_kinds[argument] == NODE_FIELD_VALUE) {
                for (u32 p = 0; p < parameter_count; p++) {
                    if (nodes[p] == s->node_b[argument]) index = p;
                }
            }
            values[index] = lower_expression(l, nodes[index]);
        }
        u32 start_default = spread_results ? first_default : 0;
        for (u32 p = start_default; p < parameter_count; p++) {
            if (nodes[p] == 0) {
                // The default: a constant, or the place of this call.
                u32 default_node = types->field_nodes[first + p];
                u32 parameter_type = types->field_types[first + p];
                u32 default_constant = (u32)types->field_values[first + p].low;
                bool is_nil_default = default_node != 0 && node_names_entity(program, default_node) &&
                                      program->entities.kinds[program->node_entities[default_node]] == ENTITY_NIL;
                bool is_empty_default = default_node != 0 && s->node_kinds[default_node] == NODE_COMPOUND &&
                                        list_count(s, s->node_b[default_node]) == 0;
                // The variadic parameter has no default: its slice comes below.
                if (default_node == 0) values[p] = IR_NO_VALUE;
                else if (is_caller_location(s, default_node)) values[p] = place_value(l, node, parameter_type);
                else if (is_context_default(s, default_node)) {
                    // Lower context / context.<field> directly from the caller's context, independent of callee snapshots.
                    u32 chain[16];
                    u32 depth = 0;
                    u32 cur = default_node;
                    while (s->node_kinds[cur] == NODE_SELECTOR && depth < 16) {
                        chain[depth++] = cur;
                        cur = s->node_a[cur];
                    }
                    u32 addr = emit(l, IR_CONTEXT, IR_64, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
                    u32 cur_type = program->context_type;
                    for (u32 ci = depth; ci > 0; ci--) {
                        u32 sel = chain[ci - 1];
                        if (types->kinds[cur_type] == KIND_POINTER) {
                            addr = load_from(l, addr, TYPE_RAWPTR);
                            cur_type = types->elements[cur_type];
                        }
                        Text fname = token_text(s, s->node_tokens[sel]);
                        u32 ffirst = types->field_firsts[cur_type];
                        u32 fcount = types->field_counts[cur_type];
                        for (u32 fi = 0; fi < fcount; fi++) {
                            if (text_equal(types->field_names[ffirst + fi], fname)) {
                                addr = address_add(l, addr, types->field_offsets[ffirst + fi]);
                                cur_type = types->field_types[ffirst + fi];
                                break;
                            }
                        }
                    }
                    values[p] = type_in_memory(types, cur_type) ? addr : load_from(l, addr, cur_type);
                }
                else if (default_constant != 0) values[p] = lower_constant_value(l, parameter_type, default_constant - 1);
                else if (is_nil_default || is_empty_default) values[p] = lower_zero_value(l, parameter_type);
                else values[p] = lower_expression(l, default_node);
            }
        }
        if (variadic && nodes[variadic_index] == 0) {
            u32 slice_type = types->field_types[first + variadic_index];
            bool spread = element_count == 1 && s->node_kinds[elements[0]] == NODE_UNARY && s->token_kinds[s->node_tokens[elements[0]]] == TOKEN_ELLIPSIS;
            if (spread) {
                values[variadic_index] = lower_expression(l, s->node_a[elements[0]]);
            } else {
                // The elements in an array on the stack, and a slice of it.
                u32 element = types->elements[slice_type];
                u64 size = types->sizes[element];
                u32 array = slot_new(l, size * element_count, types->aligns[element]);
                for (u32 i = 0; i < element_count; i++) {
                    u32 value = lower_expression(l, elements[i]);
                    store_to(l, address_add(l, array, size * i), value, element);
                }
                u32 slice = slot_new(l, 16, 8);
                emit(l, IR_STORE, IR_VOID, slice, element_count == 0 ? constant(l, IR_64, 0) : array, IR_NO_VALUE);
                emit(l, IR_STORE, IR_VOID, address_add(l, slice, 8), constant(l, IR_64, (i64)element_count), IR_NO_VALUE);
                values[variadic_index] = slice;
            }
        }
        // The call form "win64" (and "c" on Windows): a value in memory of 1, 2, 4 or 8 bytes goes
        // as its bytes in a register; another one by the address of a copy,
        // which the callee may write, as the Microsoft convention says.
        bool win64 = type_call_is_win64(types, type);
        bool sysv_c = type_call_is_sysv_c(types, type);
        for (u32 p = 0; p < parameter_count && win64; p++) {
            u32 parameter_type = types->field_types[first + p];
            if (values[p] == IR_NO_VALUE || !type_in_memory(types, parameter_type)) continue;
            Ir_Type in_register = win64_register_type(types, parameter_type);
            if (in_register != IR_VOID) {
                values[p] = emit(l, IR_LOAD, in_register, values[p], IR_NO_VALUE, IR_NO_VALUE);
            } else {
                u32 copy = slot_new(l, types->sizes[parameter_type], types->aligns[parameter_type]);
                emit(l, IR_COPY, IR_VOID, copy, values[p], (u32)types->sizes[parameter_type]);
                values[p] = copy;
            }
        }
        u32 result_count = types->result_counts[type];
        u32 hidden = IR_NO_VALUE;
        u32 list;
        if (sysv_c) {
            Sysv_Param *plan = ARENA_PUSH_ARRAY(scratch.arena, Sysv_Param, parameter_count + 1);
            u32 ir_arg_count = sysv_plan_call(types, type, plan, NULL, NULL);
            u32 *expanded = ARENA_PUSH_ARRAY(scratch.arena, u32, ir_arg_count + 1);
            u32 at = 0;
            if (results_in_memory(types, type)) {
                u64 offsets[256];
                u32 align;
                u64 size = results_layout(types, type, offsets, &align);
                hidden = slot_new(l, size, align);
                expanded[at++] = hidden;
            }
            for (u32 p = 0; p < parameter_count; p++) {
                u32 parameter_type = types->field_types[first + p];
                if (plan[p].kind == SYSV_PARAM_EMPTY) continue;
                if (plan[p].kind == SYSV_PARAM_SCALAR) {
                    expanded[at++] = values[p];
                } else if (plan[p].kind == SYSV_PARAM_REG_AGGREGATE) {
                    for (u32 e = 0; e < plan[p].info.count; e++) {
                        expanded[at++] = sysv_load_eightbyte(l, values[p], (u64)e * 8, plan[p].info.sizes[e], plan[p].info.classes[e]);
                    }
                } else {
                    // SYSV_PARAM_MEMORY: pass address of a copy; x64_call_sysv copies it onto the stack.
                    u32 copy = slot_new(l, types->sizes[parameter_type], types->aligns[parameter_type]);
                    emit(l, IR_COPY, IR_VOID, copy, values[p], (u32)types->sizes[parameter_type]);
                    expanded[at++] = copy;
                }
            }
            list = list_make(l, at, expanded);
        } else if (results_in_memory(types, type)) {
            // The caller gives the memory of the results as a hidden first argument.
            u64 offsets[256];
            u32 align;
            u64 size = results_layout(types, type, offsets, &align);
            hidden = slot_new(l, size, align);
            u32 *with_hidden = ARENA_PUSH_ARRAY(scratch.arena, u32, parameter_count + 2);
            with_hidden[0] = hidden;
            for (u32 p = 0; p < parameter_count; p++) with_hidden[p + 1] = values[p];
            list = list_make(l, parameter_count + 1, with_hidden);
        } else {
            list = list_make(l, parameter_count, values);
        }
        scratch_end(scratch);
        Ir_Type result_type = result_count >= 1 && hidden == IR_NO_VALUE ? ir_type_of(types, types->field_types[first + parameter_count]) : IR_64;
        // A record result of "win64" in rax: its bytes go to a slot, which is its value.
        Ir_Type result_register = win64 && result_count == 1 && hidden == IR_NO_VALUE ? win64_register_type(types, types->field_types[first + parameter_count]) : IR_VOID;
        if (result_register != IR_VOID) result_type = result_register;
        bool sysv_reg_result = sysv_c && result_count == 1 && hidden == IR_NO_VALUE && type_in_memory(types, types->field_types[first + parameter_count]);
        Sysv_Type sysv_rt = {{SYSV_NO_CLASS, SYSV_NO_CLASS}, {0, 0}, 0};
        if (sysv_reg_result) {
            sysv_rt = sysv_classify_type(types, types->field_types[first + parameter_count]);
            result_type = sysv_rt.count > 0 ? sysv_eightbyte_ir_type(sysv_rt.classes[0], sysv_rt.sizes[0]) : IR_VOID;
        }
        if (direct) result = emit(l, IR_CALL, result_type, target, hidden, list);
        else result = emit(l, IR_CALL_INDIRECT, result_type, callee_value, hidden, list);
        if (win64) l->ir->b2[result] = CALL_WIN64;
        else if (sysv_c) {
            l->ir->b2[result] = CALL_SYSV_C;
            l->ir->constants[result] = (i64)type;
        }
        if (hidden != IR_NO_VALUE && result_count == 1) result = call_result(l, result, type, 0);
        if (result_register != IR_VOID) {
            u32 result_type_index = types->field_types[first + parameter_count];
            u32 slot = slot_new(l, types->sizes[result_type_index], types->aligns[result_type_index]);
            emit(l, IR_STORE, IR_VOID, slot, result, IR_NO_VALUE);
            result = slot;
        } else if (sysv_reg_result) {
            u32 result_type_index = types->field_types[first + parameter_count];
            // Capture IR_RESULT immediately after the call before any store clobbers result registers.
            u32 second = IR_NO_VALUE;
            if (sysv_rt.count == 2) {
                Ir_Type second_type = sysv_eightbyte_ir_type(sysv_rt.classes[1], sysv_rt.sizes[1]);
                second = emit(l, IR_RESULT, second_type, result, 1, IR_NO_VALUE);
            }
            u32 slot = slot_new(l, types->sizes[result_type_index], types->aligns[result_type_index]);
            if (sysv_rt.count >= 1) {
                sysv_store_eightbyte(l, slot, 0, sysv_rt.sizes[0], sysv_rt.classes[0], result);
            }
            if (sysv_rt.count == 2) {
                sysv_store_eightbyte(l, slot, 8, sysv_rt.sizes[1], sysv_rt.classes[1], second);
            }
            result = slot;
        }
        if (types->flags[type] & TYPE_FLAG_DIVERGING) emit(l, IR_TRAP, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
    }
    return result;
}

// The defers since the count, from the last one, as at the exit of their scopes.
static void run_defers(Lowerer *l, u32 down_to) {
    for (u32 i = l->defer_count; i > down_to; i--) {
        u32 saved = l->defer_count;
        // A defer inside a defer runs at the end of the inner one only.
        l->defer_count = i - 1;
        if (l->defer_slots[i - 1] != IR_NO_VALUE) {
            if (l->block != NO_BLOCK) emit(l, IR_SLOT_END, IR_VOID, l->defer_slots[i - 1], IR_NO_VALUE, IR_NO_VALUE);
        } else if (l->defer_contexts[i - 1] != IR_NO_VALUE) {
            emit(l, IR_SET_CONTEXT, IR_VOID, l->defer_contexts[i - 1], IR_NO_VALUE, IR_NO_VALUE);
        } else {
            lower_statement(l, l->defers[i - 1]);
        }
        l->defer_count = saved;
    }
}

// The new context is a copy on the stack; r15 points to it in the block,
// and each exit of the block gives r15 its value back, as a defer does.
static void lower_push_context(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 context = program->context_type;
    u32 size = (u32)types->sizes[context];
    u32 value = s->node_a[node];
    u32 slot = slot_new(l, size, types->aligns[context]);
    u32 saved = emit(l, IR_CONTEXT, IR_64, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
    if (push_context_short(s, node)) {
        emit(l, IR_COPY, IR_VOID, slot, saved, size);
        u32 elements = s->node_b[value];
        for (u32 i = 0; i < list_count(s, elements); i++) {
            u32 item = list_items(s, elements)[i];
            u32 field = program->node_entities[item];
            u32 field_value = lower_expression(l, s->node_b[item]);
            u32 address = address_add(l, slot, types->field_offsets[field]);
            store_to(l, address, field_value, types->field_types[field]);
        }
    } else {
        u32 source = lower_expression(l, value);
        emit(l, IR_COPY, IR_VOID, slot, source, size);
    }
    emit(l, IR_SET_CONTEXT, IR_VOID, slot, IR_NO_VALUE, IR_NO_VALUE);
    u32 defers = l->defer_count;
    if (l->defer_count == DEFER_MOST) fault_stop(__FILE__, __LINE__, "defers past their bound");
    l->defer_contexts[l->defer_count] = saved;
    l->defer_slots[l->defer_count] = IR_NO_VALUE;
    l->defers[l->defer_count++] = node;
    l->scope_depth++;
    lower_statement(l, s->node_b[node]);
    l->scope_depth--;
    if (l->block != NO_BLOCK) run_defers(l, defers);
    l->defer_count = defers;
}

static void lower_block(Lowerer *l, u32 list) {
    Source *s = l->s;
    u32 defers = l->defer_count;
    l->scope_depth++;
    for (u32 i = 0; i < list_count(s, list); i++) lower_statement(l, list_items(s, list)[i]);
    l->scope_depth--;
    if (l->block != NO_BLOCK) run_defers(l, defers);
    l->defer_count = defers;
}

static void lower_assign(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    Token_Kind op = (Token_Kind)s->token_kinds[s->node_tokens[node]];
    u32 targets = s->node_a[node];
    u32 values = s->node_b[node];
    u32 count = list_count(s, targets);
    Temp scratch = scratch_begin(&l->arena, 1);
    u32 *computed = ARENA_PUSH_ARRAY(scratch.arena, u32, count + 1);
    bool atomic_done = false;
    if (op != TOKEN_EQUAL) {
        u32 target = list_items(s, targets)[0];
        u32 value_node = list_items(s, values)[0];
        u32 type = program->node_types[target];
        if (types->kinds[type] == KIND_STRUCT && (types->flags[type] & TYPE_FLAG_ATOMIC) != 0) {
            u32 inner = types->field_types[types->field_firsts[type]];
            Ir_Type ir_type = ir_type_of(types, inner);
            u32 addr = lower_address(l, target);
            u32 rhs = lower_expression(l, value_node);
            u8 kind = op == TOKEN_PLUS_EQUAL ? ATOMIC_ADD : op == TOKEN_MINUS_EQUAL ? ATOMIC_SUBTRACT :
                      op == TOKEN_AND_EQUAL ? ATOMIC_AND : op == TOKEN_OR_EQUAL ? ATOMIC_OR : ATOMIC_XOR;
            u32 ins = emit(l, IR_ATOMIC, ir_type, addr, rhs, IR_NO_VALUE);
            l->ir->b2[ins] = (u8)(kind | (ORDER_SEQUENTIAL << 4));
            atomic_done = true;
        } else {
        Ir_Type ir_type = ir_type_of(types, type);
        bool is_signed = type_signed(types, type);
        u32 current = lower_expression(l, target);
        u32 operand = IR_NO_VALUE;
        u32 result = IR_NO_VALUE;
        switch (op) {
        case TOKEN_AND_AND_EQUAL:
        case TOKEN_OR_OR_EQUAL: {
            u32 right_block = block_new(l);
            u32 join = block_new(l);
            u32 variable = variable_new(l, IR_U8);
            ensure_block(l);
            write_variable(l, variable, l->block, current);
            if (op == TOKEN_AND_AND_EQUAL) branch(l, current, right_block, join);
            else branch(l, current, join, right_block);
            seal_block(l, right_block);
            l->block = right_block;
            u32 right = lower_expression(l, value_node);
            if (l->block != NO_BLOCK) write_variable(l, variable, l->block, right);
            jump(l, join);
            seal_block(l, join);
            l->block = join;
            result = read_variable(l, variable, join);
            break;
        }
        default: {
            operand = lower_expression(l, value_node);
            bool lanes = types->kinds[type] == KIND_SIMD || types->kinds[type] == KIND_ARRAY;
            if (type_wide(types, type) || lanes) {
                static const Token_Kind pairs[][2] = {
                    {TOKEN_PLUS_EQUAL, TOKEN_PLUS}, {TOKEN_MINUS_EQUAL, TOKEN_MINUS}, {TOKEN_STAR_EQUAL, TOKEN_STAR},
                    {TOKEN_SLASH_EQUAL, TOKEN_SLASH}, {TOKEN_PERCENT_EQUAL, TOKEN_PERCENT}, {TOKEN_PERCENT_PERCENT_EQUAL, TOKEN_PERCENT_PERCENT},
                    {TOKEN_AND_EQUAL, TOKEN_AND}, {TOKEN_OR_EQUAL, TOKEN_OR}, {TOKEN_TILDE_EQUAL, TOKEN_TILDE},
                    {TOKEN_AND_NOT_EQUAL, TOKEN_AND_NOT}, {TOKEN_SHIFT_LEFT_EQUAL, TOKEN_SHIFT_LEFT}, {TOKEN_SHIFT_RIGHT_EQUAL, TOKEN_SHIFT_RIGHT},
                };
                Token_Kind binary = TOKEN_PLUS;
                for (u32 i = 0; i < COUNT_OF(pairs); i++) {
                    if (pairs[i][0] == op) binary = pairs[i][1];
                }
                if (types->kinds[type] == KIND_SIMD) result = vector_binary(l, binary, type, current, operand);
                else if (lanes) result = array_binary(l, binary, type, current, operand, type, program->node_types[value_node]);
                else result = wide_operation(l, binary, type, current, operand, program->node_types[value_node]);
                break;
            }
            switch (op) {
            case TOKEN_PLUS_EQUAL:
                if (types->kinds[type] == KIND_BIT_SET) result = binary_value(l, IR_OR, ir_type, current, operand, false);
                else result = binary_value(l, IR_ADD, ir_type, current, operand, is_signed);
                break;
            case TOKEN_MINUS_EQUAL:
                if (types->kinds[type] == KIND_BIT_SET) {
                    u32 inverted = emit(l, IR_NOT, ir_type, operand, IR_NO_VALUE, IR_NO_VALUE);
                    result = binary_value(l, IR_AND, ir_type, current, inverted, false);
                } else {
                    result = binary_value(l, IR_SUBTRACT, ir_type, current, operand, is_signed);
                }
                break;
            case TOKEN_STAR_EQUAL: result = binary_value(l, IR_MULTIPLY, ir_type, current, operand, is_signed); break;
            case TOKEN_SLASH_EQUAL: result = binary_value(l, IR_DIVIDE, ir_type, current, operand, is_signed); break;
            case TOKEN_PERCENT_EQUAL: result = binary_value(l, IR_REMAINDER, ir_type, current, operand, is_signed); break;
            case TOKEN_PERCENT_PERCENT_EQUAL: {
                result = binary_value(l, IR_REMAINDER, ir_type, current, operand, is_signed);
                if (is_signed) {
                    // The sign of the divisor, as %%.
                    u32 zero = constant(l, ir_type, 0);
                    u32 nonzero = binary_value(l, IR_NOT_EQUAL, IR_U8, result, zero, true);
                    u32 signs = binary_value(l, IR_XOR, ir_type, result, operand, true);
                    u32 differ = binary_value(l, IR_LESS, IR_U8, signs, zero, true);
                    u32 both = binary_value(l, IR_AND, IR_U8, nonzero, differ, false);
                    u32 adjusted = binary_value(l, IR_ADD, ir_type, result, operand, true);
                    result = emit(l, IR_SELECT, ir_type, both, adjusted, result);
                }
                break;
            }
            case TOKEN_AND_EQUAL: result = binary_value(l, IR_AND, ir_type, current, operand, is_signed); break;
            case TOKEN_OR_EQUAL: result = binary_value(l, IR_OR, ir_type, current, operand, is_signed); break;
            case TOKEN_TILDE_EQUAL: result = binary_value(l, IR_XOR, ir_type, current, operand, is_signed); break;
            case TOKEN_AND_NOT_EQUAL: {
                u32 inverted = emit(l, IR_NOT, ir_type, operand, IR_NO_VALUE, IR_NO_VALUE);
                result = binary_value(l, IR_AND, ir_type, current, inverted, is_signed);
                break;
            }
            case TOKEN_SHIFT_LEFT_EQUAL:
            case TOKEN_SHIFT_RIGHT_EQUAL:
                result = emit(l, op == TOKEN_SHIFT_LEFT_EQUAL ? IR_SHIFT_LEFT : IR_SHIFT_RIGHT, ir_type, current, operand, (u32)types->sizes[type] * 8);
                l->ir->b2[result] = is_signed ? 1 : 0;
                break;
            default: break;
            }
            break;
        }
        }
        computed[0] = result;
        }
    } else if (list_count(s, values) == 1 && count == 2 && s->node_kinds[list_items(s, values)[0]] == NODE_TYPE_ASSERTION) {
        u32 holds;
        computed[0] = lower_type_assertion(l, list_items(s, values)[0], &holds);
        computed[1] = holds;
    } else if (list_count(s, values) == 1 && count == 2 &&
               s->node_kinds[list_items(s, values)[0]] == NODE_ADDRESS &&
               s->node_kinds[s->node_a[list_items(s, values)[0]]] == NODE_TYPE_ASSERTION) {
        u32 holds;
        computed[0] = type_assertion_address(l, s->node_a[list_items(s, values)[0]], &holds);
        computed[1] = holds;
    } else if (list_count(s, values) == 1 && count > 1) {
        u32 value_node = list_items(s, values)[0];
        u32 call_node = value_node;
        Node_Kind value_kind = (Node_Kind)s->node_kinds[value_node];
        if (value_kind == NODE_OR_RETURN || value_kind == NODE_OR_BRANCH) call_node = s->node_a[value_node];
        u32 call = lower_expression(l, value_node);
        u32 callee_type = tuple_source_type(l, call_node);
        for (u32 i = 0; i < count; i++) computed[i] = call_result(l, call, callee_type, i);
    } else {
        if (count == 1) {
            u32 target = list_items(s, targets)[0];
            u32 ttype = program->node_types[target];
            if (types->kinds[ttype] == KIND_STRUCT && (types->flags[ttype] & TYPE_FLAG_ATOMIC) != 0) {
                u32 inner = types->field_types[types->field_firsts[ttype]];
                Ir_Type ir_type = ir_type_of(types, inner);
                u32 addr = lower_address(l, target);
                u32 rhs = lower_expression(l, list_items(s, values)[0]);
                u32 ins = emit(l, IR_ATOMIC, IR_VOID, addr, rhs, IR_NO_VALUE);
                l->ir->b2[ins] = (u8)(ATOMIC_STORE | (ORDER_SEQUENTIAL << 4));
                l->ir->types[ins] = (u8)ir_type;
                atomic_done = true;
            }
        }
        // All values first, then the targets: a, b = b, a swaps. A value in
        // memory is copied first when several targets take values.
        for (u32 i = 0; !atomic_done && i < count; i++) {
            u32 value_node = list_items(s, values)[i];
            u32 type = program->node_types[list_items(s, targets)[i]];
            computed[i] = lower_expression(l, value_node);
            if (count > 1 && type_in_memory(types, type)) {
                u32 copy = slot_new(l, types->sizes[type], types->aligns[type]);
                store_to(l, copy, computed[i], type);
                computed[i] = copy;
            }
        }
    }
    for (u32 i = 0; !atomic_done && i < count; i++) {
        u32 target = list_items(s, targets)[i];
        if (s->node_kinds[target] == NODE_NAME && text_equal(token_text(s, s->node_tokens[target]), TEXT("_"))) continue;
        u32 entity = s->node_kinds[target] == NODE_NAME ? program->node_entities[target] : 0;
        u32 soa;
        u32 soa_base;
        u32 soa_index;
        if (entity != 0 && entity_is_local(l, entity) && l->entity_slots[entity - l->entity_first] == 0) {
            local_write(l, entity, computed[i]);
        } else if (soa_element(l, target, &soa, &soa_base, &soa_index)) {
            soa_scatter(l, soa, soa_base, soa_index, computed[i]);
        } else {
            u32 addr = lower_address(l, target);
            store_to_volatile(l, addr, computed[i], program->node_types[target], lvalue_is_volatile(l, target));
        }
    }
    scratch_end(scratch);
}

static void lower_declaration(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 declaration_record = s->node_a[node];
    u32 flags = record_field(s, declaration_record, 0);
    u32 names = record_field(s, declaration_record, 1);
    u32 values = record_field(s, declaration_record, 3);
    bool is_static = declaration_attribute(s, node, TEXT("static")) != 0 || declaration_attribute(s, node, TEXT("thread_local")) != 0;
    if (!(flags & DECLARATION_CONSTANT) && !is_static) {
        u32 name_count = list_count(s, names);
        u32 value_count = list_count(s, values);
        Temp scratch = scratch_begin(&l->arena, 1);
        u32 *computed = ARENA_PUSH_ARRAY(scratch.arena, u32, name_count + 1);
        if (value_count == 1 && name_count == 2 && s->node_kinds[list_items(s, values)[0]] == NODE_TYPE_ASSERTION) {
            u32 holds;
            computed[0] = lower_type_assertion(l, list_items(s, values)[0], &holds);
            computed[1] = holds;
        } else if (value_count == 1 && name_count == 2 &&
                   s->node_kinds[list_items(s, values)[0]] == NODE_ADDRESS &&
                   s->node_kinds[s->node_a[list_items(s, values)[0]]] == NODE_TYPE_ASSERTION) {
            u32 holds;
            computed[0] = type_assertion_address(l, s->node_a[list_items(s, values)[0]], &holds);
            computed[1] = holds;
        } else if (value_count == 1 && name_count > 1) {
            u32 value_node = list_items(s, values)[0];
            u32 call_node = value_node;
            Node_Kind value_kind = (Node_Kind)s->node_kinds[value_node];
            if (value_kind == NODE_OR_RETURN || value_kind == NODE_OR_BRANCH) call_node = s->node_a[value_node];
            u32 call = lower_expression(l, value_node);
            u32 callee_type = tuple_source_type(l, call_node);
            for (u32 i = 0; i < name_count; i++) computed[i] = call_result(l, call, callee_type, i);
        } else {
            for (u32 i = 0; i < name_count; i++) {
                u32 entity = program->node_entities[list_items(s, names)[i]];
                Ir_Type type = ir_type_of(types, program->entities.types[entity]);
                if (i < value_count && s->node_kinds[list_items(s, values)[i]] != NODE_UNDEFINED) {
                    computed[i] = lower_expression(l, list_items(s, values)[i]);
                } else if (type_in_memory(types, program->entities.types[entity])) {
                    // Defer zeroing directly into the local's own slot instead of
                    // allocating a second full-size temporary slot + IR_COPY.
                    computed[i] = i >= value_count ? IR_NO_VALUE : (IR_NO_VALUE - 1);
                } else {
                    // The zero value; --- leaves the bits, and 0 is a choice of those.
                    computed[i] = constant(l, type, 0);
                }
            }
        }
        for (u32 i = 0; i < name_count; i++) {
            u32 entity = program->node_entities[list_items(s, names)[i]];
            local_create(l, entity);
            u32 entity_type = program->entities.types[entity];
            if (ir_type_of(types, entity_type) == IR_VOID && !type_in_memory(types, entity_type)) lower_error(l, list_items(s, names)[i], "variables of this type come with a later layer of the compiler");
            if (computed[i] == IR_NO_VALUE) {
                u32 slot = l->entity_slots[entity - l->entity_first] - 1;
                if (types->sizes[entity_type] > 0) emit(l, IR_ZERO, IR_VOID, slot, IR_NO_VALUE, (u32)types->sizes[entity_type]);
            } else if (computed[i] == IR_NO_VALUE - 1) {
                // Uninitialized (---): leave the slot bytes as-is.
            } else {
                local_write(l, entity, computed[i]);
            }
        }
        scratch_end(scratch);
    }
}

static void lower_target_push(Lowerer *l, u32 node, u32 break_block, u32 continue_block) {
    if (l->target_count == TARGET_MOST) fault_stop(__FILE__, __LINE__, "loops nest past their bound");
    Target *t = &l->targets[l->target_count++];
    t->node = node;
    t->break_block = break_block;
    t->continue_block = continue_block;
    t->defer_count = l->defer_count;
    t->next_case_block = NO_BLOCK;
}

static void lower_if(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    u32 fields = s->node_a[node];
    u32 init = record_field(s, fields, 0);
    u32 condition = record_field(s, fields, 1);
    u32 then_body = record_field(s, fields, 2);
    u32 else_body = record_field(s, fields, 3);
    u32 defers = l->defer_count;
    l->scope_depth++;
    if (init != 0) lower_statement(l, init);
    if (program->node_modes[condition] == MODE_CONSTANT) {
        // A constant condition, and each when: only the taken branch.
        bool taken = program->constants.integers[program->node_constants[condition]].low != 0;
        if (taken) lower_statement(l, then_body);
        else if (else_body != 0) lower_statement(l, else_body);
    } else {
        u32 then_block = block_new(l);
        u32 else_block = else_body != 0 ? block_new(l) : NO_BLOCK;
        u32 join = block_new(l);
        lower_condition_branch(l, condition, then_block, else_body != 0 ? else_block : join);
        seal_block(l, then_block);
        l->block = then_block;
        lower_statement(l, then_body);
        jump(l, join);
        if (else_body != 0) {
            seal_block(l, else_block);
            l->block = else_block;
            lower_statement(l, else_body);
            jump(l, join);
        }
        seal_block(l, join);
        l->block = l->ir->block_predecessors[join].count > 0 ? join : NO_BLOCK;
    }
    l->scope_depth--;
    if (l->block != NO_BLOCK) run_defers(l, defers);
    l->defer_count = defers;
}

static void lower_for(Lowerer *l, u32 node) {
    Source *s = l->s;
    u32 fields = s->node_a[node];
    u32 init = record_field(s, fields, 0);
    u32 condition = record_field(s, fields, 1);
    u32 post = record_field(s, fields, 2);
    u32 body = record_field(s, fields, 3);
    u32 defers = l->defer_count;
    l->scope_depth++;
    if (init != 0) lower_statement(l, init);
    u32 head = block_new(l);
    u32 body_block = block_new(l);
    u32 continue_block = block_new(l);
    u32 exit = block_new(l);
    jump(l, head);
    l->block = head;
    if (condition != 0) lower_condition_branch(l, condition, body_block, exit);
    else jump(l, body_block);
    seal_block(l, body_block);
    l->block = body_block;
    lower_target_push(l, node, exit, continue_block);
    lower_statement(l, body);
    l->target_count--;
    jump(l, continue_block);
    seal_block(l, continue_block);
    l->block = continue_block;
    if (post != 0) lower_statement(l, post);
    jump(l, head);
    seal_block(l, head);
    seal_block(l, exit);
    l->block = l->ir->block_predecessors[exit].count > 0 ? exit : NO_BLOCK;
    l->scope_depth--;
    if (l->block != NO_BLOCK) run_defers(l, defers);
    l->defer_count = defers;
}

// The rune at the byte index of a string, and the count of its bytes. A
// sequence that is not UTF-8 gives U+FFFD and one byte, as in Odin.
static void decode_rune(Lowerer *l, u32 data, u32 index, u32 length, u32 *rune, u32 *width) {
    u32 rune_variable = variable_new(l, IR_S32);
    u32 width_variable = variable_new(l, IR_64);
    u32 join = block_new(l);
    u32 first = emit(l, IR_LOAD, IR_U8, binary_value(l, IR_ADD, IR_64, data, index, false), IR_NO_VALUE, IR_NO_VALUE);
    u32 left = binary_value(l, IR_SUBTRACT, IR_64, length, index, false);
    // The forms: 0xxxxxxx, 110xxxxx, 1110xxxx, 11110xxx, each with its count of bytes.
    static const i64 masks[4] = {0x80, 0xE0, 0xF0, 0xF8};
    static const i64 heads[4] = {0x00, 0xC0, 0xE0, 0xF0};
    static const i64 payloads[4] = {0x7F, 0x1F, 0x0F, 0x07};
    for (u32 form = 0; form < 4; form++) {
        u32 matched_block = block_new(l);
        u32 next_block = block_new(l);
        u32 head = binary_value(l, IR_AND, IR_64, first, constant(l, IR_64, masks[form]), false);
        u32 matched = binary_value(l, IR_EQUAL, IR_U8, head, constant(l, IR_64, heads[form]), false);
        u32 fits = binary_value(l, IR_GREATER, IR_U8, left, constant(l, IR_64, form), false);
        branch(l, binary_value(l, IR_AND, IR_U8, matched, fits, false), matched_block, next_block);
        seal_block(l, matched_block);
        l->block = matched_block;
        u32 value = binary_value(l, IR_AND, IR_64, first, constant(l, IR_64, payloads[form]), false);
        for (u32 k = 1; k <= form; k++) {
            u32 at = binary_value(l, IR_ADD, IR_64, data, binary_value(l, IR_ADD, IR_64, index, constant(l, IR_64, k), false), false);
            u32 byte = emit(l, IR_LOAD, IR_U8, at, IR_NO_VALUE, IR_NO_VALUE);
            u32 bits = binary_value(l, IR_AND, IR_64, byte, constant(l, IR_64, 0x3F), false);
            u32 shifted = emit(l, IR_SHIFT_LEFT, IR_64, value, constant(l, IR_64, 6), 64);
            value = binary_value(l, IR_OR, IR_64, shifted, bits, false);
        }
        write_variable(l, rune_variable, l->block, emit(l, IR_CONVERT, IR_S32, value, IR_NO_VALUE, IR_NO_VALUE));
        write_variable(l, width_variable, l->block, constant(l, IR_64, form + 1));
        jump(l, join);
        seal_block(l, next_block);
        l->block = next_block;
    }
    write_variable(l, rune_variable, l->block, constant(l, IR_S32, 0xFFFD));
    write_variable(l, width_variable, l->block, constant(l, IR_64, 1));
    jump(l, join);
    seal_block(l, join);
    l->block = join;
    *rune = read_variable(l, rune_variable, join);
    *width = read_variable(l, width_variable, join);
}

// for x, i in collection: an array, a slice or a string.
static void lower_collection_for(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 fields = s->node_a[node];
    u32 values = record_field(s, fields, 0);
    u32 expression = record_field(s, fields, 1);
    u32 body = record_field(s, fields, 2);
    u32 flags = record_field(s, fields, 4);
    u32 type = program->node_types[expression];
    if (types->kinds[type] == KIND_POINTER) type = types->elements[type];
    bool is_string = types->kinds[type] == KIND_STRING;
    bool reverse = (flags & LOOP_REVERSE) != 0;
    bool members = program->node_modes[expression] == MODE_TYPE && types->kinds[type] == KIND_ENUM;
    u32 element = is_string ? TYPE_U8 : members ? type : types->elements[type];
    u32 data;
    u32 length;
    if (members) {
        // for m in E: the members in an array of the procedure.
        u32 count = types->field_counts[type];
        u32 first = types->field_firsts[type];
        u64 size = types->sizes[type];
        data = slot_new(l, size * (count > 0 ? count : 1), types->aligns[type]);
        for (u32 m = 0; m < count; m++) {
            u32 value = constant(l, ir_type_of(types, type), (i64)types->field_values[first + m].low);
            store_to(l, address_add(l, data, m * size), value, type);
        }
        length = constant(l, IR_64, (i64)count);
    } else if (types->kinds[type] == KIND_ARRAY) {
        u32 base = lower_expression(l, expression);
        data = base;
        length = constant(l, IR_64, (i64)types->counts[type]);
    } else {
        u32 base = lower_expression(l, expression);
        data = emit(l, IR_LOAD, IR_64, base, IR_NO_VALUE, IR_NO_VALUE);
        length = emit(l, IR_LOAD, IR_64, address_add(l, base, 8), IR_NO_VALUE, IR_NO_VALUE);
    }
    u32 counter = variable_new(l, IR_64);
    ensure_block(l);
    write_variable(l, counter, l->block, reverse ? binary_value(l, IR_SUBTRACT, IR_64, length, constant(l, IR_64, 1), false) : constant(l, IR_64, 0));
    u32 head = block_new(l);
    u32 body_block = block_new(l);
    u32 continue_block = block_new(l);
    u32 exit = block_new(l);
    jump(l, head);
    l->block = head;
    u32 current = read_variable(l, counter, head);
    u32 condition = reverse ? binary_value(l, IR_GREATER_EQUAL, IR_U8, current, constant(l, IR_64, 0), true)
                            : binary_value(l, IR_LESS, IR_U8, current, length, false);
    branch(l, condition, body_block, exit);
    seal_block(l, body_block);
    l->block = body_block;
    u32 index = read_variable(l, counter, body_block);
    u32 step = constant(l, IR_64, 1);
    u32 value_count = list_count(s, values);
    if (is_string) {
        u32 rune;
        if (reverse) {
            // The last byte of a rune: back over its continuation bytes, at
            // most 3, to its first byte. The step back is its width.
            u32 start = index;
            for (u32 k = 0; k < 3; k++) {
                u32 at = binary_value(l, IR_ADD, IR_64, data, start, false);
                u32 byte = emit(l, IR_LOAD, IR_U8, at, IR_NO_VALUE, IR_NO_VALUE);
                u32 mask = constant(l, IR_U8, 0xC0);
                u32 top = binary_value(l, IR_AND, IR_U8, byte, mask, false);
                u32 continuation = constant(l, IR_U8, 0x80);
                u32 is_continuation = binary_value(l, IR_EQUAL, IR_U8, top, continuation, false);
                u32 zero = constant(l, IR_64, 0);
                u32 after_first = binary_value(l, IR_GREATER, IR_U8, start, zero, false);
                u32 back = binary_value(l, IR_AND, IR_U8, is_continuation, after_first, false);
                u32 one = constant(l, IR_64, 1);
                u32 earlier = binary_value(l, IR_SUBTRACT, IR_64, start, one, false);
                start = emit(l, IR_SELECT, IR_64, back, earlier, start);
            }
            u32 forward_step;
            decode_rune(l, data, start, length, &rune, &forward_step);
            u32 span = binary_value(l, IR_SUBTRACT, IR_64, index, start, false);
            u32 one = constant(l, IR_64, 1);
            step = binary_value(l, IR_ADD, IR_64, span, one, false);
            index = start;
        } else {
            decode_rune(l, data, index, length, &rune, &step);
        }
        // The width goes to the continue block through a variable of its own.
        u32 step_variable = variable_new(l, IR_64);
        write_variable(l, step_variable, l->block, step);
        if (value_count > 0) {
            u32 entity = program->node_entities[list_items(s, values)[0]];
            local_create(l, entity);
            local_write(l, entity, rune);
        }
        step = step_variable;
    } else if (value_count > 0) {
        u32 entity = program->node_entities[list_items(s, values)[0]];
        u32 scaled = binary_value(l, IR_MULTIPLY, IR_64, index, constant(l, IR_64, (i64)types->sizes[element]), false);
        u32 address = binary_value(l, IR_ADD, IR_64, data, scaled, false);
        if (flags & LOOP_REFERENCE) {
            // The name is the element itself: its address for this turn.
            l->entity_slots[entity - l->entity_first] = address + 1;
        } else {
            local_create(l, entity);
            local_write(l, entity, load_from(l, address, element));
        }
    }
    if (value_count > 1) {
        u32 entity = program->node_entities[list_items(s, values)[1]];
        local_create(l, entity);
        u32 loop_index = index;
        if (types->kinds[type] == KIND_ARRAY && types->bases[type] != 0) {
            // Enumerated array keys start at the lowest enum member, not 0.
            i64 lowest = (i64)type_enumerated_lowest(types, type);
            if (lowest != 0) loop_index = binary_value(l, IR_ADD, IR_64, loop_index, constant(l, IR_64, lowest), true);
            Ir_Type target_ir = ir_type_of(types, types->bases[type]);
            if (target_ir != IR_64) loop_index = emit(l, IR_CONVERT, target_ir, loop_index, IR_NO_VALUE, IR_NO_VALUE);
        }
        local_write(l, entity, loop_index);
    }
    u32 defers = l->defer_count;
    lower_target_push(l, node, exit, continue_block);
    lower_statement(l, body);
    l->target_count--;
    l->defer_count = defers;
    jump(l, continue_block);
    seal_block(l, continue_block);
    l->block = continue_block;
    u32 value = read_variable(l, counter, continue_block);
    u32 width = is_string ? read_variable(l, step, continue_block) : step;
    u32 next = binary_value(l, reverse ? IR_SUBTRACT : IR_ADD, IR_64, value, width, false);
    write_variable(l, counter, continue_block, next);
    jump(l, head);
    seal_block(l, head);
    seal_block(l, exit);
    l->block = l->ir->block_predecessors[exit].count > 0 ? exit : NO_BLOCK;
}

// for x, i in f(): the call runs before each turn; its last result ends the loop when false.
static void lower_iterator_for(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 fields = s->node_a[node];
    u32 values = record_field(s, fields, 0);
    u32 expression = record_field(s, fields, 1);
    u32 body = record_field(s, fields, 2);
    u32 count = types->field_counts[program->node_types[expression]];
    u32 callee_type = program->node_types[s->node_a[expression]];
    u32 head = block_new(l);
    u32 body_block = block_new(l);
    u32 exit = block_new(l);
    ensure_block(l);
    jump(l, head);
    l->block = head;
    u32 call = lower_expression(l, expression);
    u32 more = call_result(l, call, callee_type, count - 1);
    u32 zero = constant(l, IR_U8, 0);
    u32 condition = binary_value(l, IR_NOT_EQUAL, IR_U8, more, zero, false);
    branch(l, condition, body_block, exit);
    seal_block(l, body_block);
    l->block = body_block;
    for (u32 i = 0; i < list_count(s, values) && i + 1 < count; i++) {
        u32 name_node = list_items(s, values)[i];
        if (text_equal(token_text(s, s->node_tokens[name_node]), TEXT("_"))) continue;
        u32 entity = program->node_entities[name_node];
        local_create(l, entity);
        local_write(l, entity, call_result(l, call, callee_type, i));
    }
    u32 defers = l->defer_count;
    lower_target_push(l, node, exit, head);
    lower_statement(l, body);
    l->target_count--;
    l->defer_count = defers;
    jump(l, head);
    seal_block(l, head);
    seal_block(l, exit);
    l->block = l->ir->block_predecessors[exit].count > 0 ? exit : NO_BLOCK;
}

// for e in set: each bit of the set from the lowest; a turn for each bit that is on.
static void lower_bit_set_for(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 fields = s->node_a[node];
    u32 values = record_field(s, fields, 0);
    u32 expression = record_field(s, fields, 1);
    u32 body = record_field(s, fields, 2);
    u32 type = program->node_types[expression];
    u32 element = types->elements[type];
    u32 set = lower_expression(l, expression);
    bool halves = type_wide(types, type);
    Wide words = {0, 0};
    u32 bits = IR_NO_VALUE;
    if (halves) {
        words = wide_load(l, set);
    } else {
        Ir_Type set_type = ir_type_of(types, type);
        Ir_Type wide = ir_type_of(types, TYPE_U64);
        bits = set_type == wide ? set : emit(l, IR_CONVERT, wide, set, IR_NO_VALUE, IR_NO_VALUE);
    }
    u32 counter = variable_new(l, IR_64);
    ensure_block(l);
    write_variable(l, counter, l->block, constant(l, IR_64, 0));
    u32 head = block_new(l);
    u32 test_block = block_new(l);
    u32 body_block = block_new(l);
    u32 continue_block = block_new(l);
    u32 exit = block_new(l);
    jump(l, head);
    l->block = head;
    u32 current = read_variable(l, counter, head);
    u32 width = constant(l, IR_64, (i64)types->sizes[type] * 8);
    u32 inside = binary_value(l, IR_LESS, IR_U8, current, width, false);
    branch(l, inside, test_block, exit);
    seal_block(l, test_block);
    l->block = test_block;
    u32 bit = read_variable(l, counter, test_block);
    u32 in_word = bit;
    u32 word = halves ? wide_bit_word(l, words, bit, &in_word) : bits;
    u32 shifted = emit(l, IR_SHIFT_RIGHT, IR_64, word, in_word, 64);
    u32 one = constant(l, IR_64, 1);
    u32 held = binary_value(l, IR_AND, IR_64, shifted, one, false);
    u32 zero = constant(l, IR_64, 0);
    u32 on = binary_value(l, IR_NOT_EQUAL, IR_U8, held, zero, false);
    branch(l, on, body_block, continue_block);
    seal_block(l, body_block);
    l->block = body_block;
    if (list_count(s, values) > 0) {
        u32 entity = program->node_entities[list_items(s, values)[0]];
        u32 least = constant(l, IR_64, (i64)types->counts[type]);
        u32 value = binary_value(l, IR_ADD, IR_64, read_variable(l, counter, body_block), least, false);
        Ir_Type element_type = ir_type_of(types, element);
        if (element_type != IR_64) value = emit(l, IR_CONVERT, element_type, value, IR_NO_VALUE, IR_NO_VALUE);
        local_create(l, entity);
        local_write(l, entity, value);
    }
    u32 defers = l->defer_count;
    lower_target_push(l, node, exit, continue_block);
    lower_statement(l, body);
    l->target_count--;
    l->defer_count = defers;
    jump(l, continue_block);
    seal_block(l, continue_block);
    l->block = continue_block;
    u32 next = binary_value(l, IR_ADD, IR_64, read_variable(l, counter, continue_block), constant(l, IR_64, 1), false);
    write_variable(l, counter, continue_block, next);
    jump(l, head);
    seal_block(l, head);
    seal_block(l, exit);
    l->block = l->ir->block_predecessors[exit].count > 0 ? exit : NO_BLOCK;
}

// for i in a..<b: the integers of the range.
static void lower_integer_for(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 fields = s->node_a[node];
    u32 values = record_field(s, fields, 0);
    u32 expression = record_field(s, fields, 1);
    u32 body = record_field(s, fields, 2);
    u32 flags = record_field(s, fields, 4);
    u32 type = program->node_types[expression];
    Ir_Type ir_type = ir_type_of(types, type);
    bool is_signed = type_signed(types, type);
    bool inclusive = s->token_kinds[s->node_tokens[expression]] == TOKEN_RANGE_FULL;
    u32 low = lower_expression(l, s->node_a[expression]);
    u32 high = lower_expression(l, s->node_b[expression]);
    // The counter is a variable of its own; the name of the loop reads it.
    u32 counter = variable_new(l, ir_type);
    bool reverse = (flags & LOOP_REVERSE) != 0;
    ensure_block(l);
    if (reverse) {
        // From the last value down to the first.
        u32 last = inclusive ? high : binary_value(l, IR_SUBTRACT, ir_type, high, constant(l, ir_type, 1), is_signed);
        write_variable(l, counter, l->block, last);
    } else {
        write_variable(l, counter, l->block, low);
    }
    u32 head = block_new(l);
    u32 body_block = block_new(l);
    u32 continue_block = block_new(l);
    u32 exit = block_new(l);
    jump(l, head);
    l->block = head;
    u32 current = read_variable(l, counter, head);
    u32 condition;
    if (reverse) condition = binary_value(l, IR_GREATER_EQUAL, IR_U8, current, low, is_signed);
    else condition = binary_value(l, inclusive ? IR_LESS_EQUAL : IR_LESS, IR_U8, current, high, is_signed);
    branch(l, condition, body_block, exit);
    seal_block(l, body_block);
    l->block = body_block;
    if (list_count(s, values) > 0) {
        u32 entity = program->node_entities[list_items(s, values)[0]];
        local_create(l, entity);
        local_write(l, entity, read_variable(l, counter, body_block));
    }
    u32 defers = l->defer_count;
    lower_target_push(l, node, exit, continue_block);
    lower_statement(l, body);
    l->target_count--;
    l->defer_count = defers;
    jump(l, continue_block);
    seal_block(l, continue_block);
    l->block = continue_block;
    u32 value = read_variable(l, counter, continue_block);
    u32 next = binary_value(l, reverse ? IR_SUBTRACT : IR_ADD, ir_type, value, constant(l, ir_type, 1), is_signed);
    write_variable(l, counter, continue_block, next);
    if (inclusive && !reverse) {
        // a..=max(T) ends at the last value, not after a wrap.
        u32 at_end = binary_value(l, IR_EQUAL, IR_U8, value, high, is_signed);
        branch(l, at_end, exit, head);
    } else if (reverse) {
        u32 at_end = binary_value(l, IR_EQUAL, IR_U8, value, low, is_signed);
        branch(l, at_end, exit, head);
    } else {
        jump(l, head);
    }
    seal_block(l, head);
    seal_block(l, exit);
    l->block = l->ir->block_predecessors[exit].count > 0 ? exit : NO_BLOCK;
}

// The patterns of a switch and of x is P (src/md/features/match.md). A
// place is the address of the part that a pattern tests, or its value when
// it has no address.
typedef struct Pattern_Place {
    u32 address;
    u32 value;
    u32 type;
} Pattern_Place;

static u32 pattern_read(Lowerer *l, Pattern_Place place) {
    return place.value != IR_NO_VALUE ? place.value : load_from(l, place.address, place.type);
}

// A test: the code goes on in a new block when it holds, else to fail.
static void pattern_test(Lowerer *l, u32 holds, u32 fail) {
    u32 next = block_new(l);
    branch(l, holds, next, fail);
    seal_block(l, next);
    l->block = next;
}

// The place of a part at an offset of a place in memory.
static Pattern_Place pattern_part(Lowerer *l, Pattern_Place place, u64 offset, u32 type) {
    Pattern_Place result;
    result.address = address_add(l, place.address, offset);
    result.value = IR_NO_VALUE;
    result.type = type;
    return result;
}

// The place == the constant of the node.
static u32 pattern_equal(Lowerer *l, Pattern_Place place, u32 node) {
    Types *types = l->types;
    u32 type = place.type;
    Type_Kind kind = (Type_Kind)types->kinds[type];
    u32 have = pattern_read(l, place);
    u32 want = lower_expression(l, node);
    u32 result;
    if (kind == KIND_STRUCT || kind == KIND_ARRAY) result = lower_equal(l, type, have, want);
    else if (kind == KIND_STRING) result = lower_string_compare(l, TOKEN_EQUAL_EQUAL, have, want);
    else if (type_wide(types, type)) result = wide_operation(l, TOKEN_EQUAL_EQUAL, type, have, want, type);
    else result = binary_value(l, IR_EQUAL, IR_U8, have, want, type_signed(types, type));
    return result;
}

// One end of a range: the place op the constant.
static u32 pattern_compare(Lowerer *l, Token_Kind op, Pattern_Place place, u32 node) {
    Types *types = l->types;
    u32 have = pattern_read(l, place);
    u32 want = lower_expression(l, node);
    u32 result;
    if (type_wide(types, place.type)) result = wide_operation(l, op, place.type, have, want, place.type);
    else result = binary_value(l, comparison_op(op), IR_U8, have, want, type_signed(types, place.type));
    return result;
}

static void lower_pattern(Lowerer *l, u32 node, Pattern_Place place, u32 fail);

// T{f = p, ...} or T{p, ...} on a place of the type T: the fields in the
// order of the declaration, so the order of the tests is fixed by the type.
static void lower_pattern_compound(Lowerer *l, u32 node, Pattern_Place place, u32 fail) {
    Source *s = l->s;
    Types *types = l->types;
    u32 type = place.type;
    u32 elements = s->node_b[node];
    u32 count = list_count(s, elements);
    if (types->kinds[type] == KIND_STRUCT) {
        u32 first = types->field_firsts[type];
        for (u32 f = 0; f < types->field_counts[type]; f++) {
            for (u32 i = 0; i < count; i++) {
                u32 element = list_items(s, elements)[i];
                u32 name_node = s->node_kinds[element] == NODE_FIELD_VALUE ? s->node_a[element] : element;
                if (!text_equal(token_text(s, s->node_tokens[name_node]), types->field_names[first + f])) continue;
                u32 pattern = s->node_kinds[element] == NODE_FIELD_VALUE ? s->node_b[element] : element;
                if (s->node_kinds[pattern] == NODE_NAME && text_equal(token_text(s, s->node_tokens[pattern]), TEXT("_"))) continue;
                Pattern_Place part = pattern_part(l, place, types->field_offsets[first + f], types->field_types[first + f]);
                lower_pattern(l, pattern, part, fail);
            }
        }
    } else {
        u32 element_type = types->elements[type];
        for (u32 i = 0; i < count; i++) {
            u32 pattern = list_items(s, elements)[i];
            if (s->node_kinds[pattern] == NODE_NAME && text_equal(token_text(s, s->node_tokens[pattern]), TEXT("_"))) continue;
            Pattern_Place part = pattern_part(l, place, (u64)i * types->sizes[element_type], element_type);
            lower_pattern(l, pattern, part, fail);
        }
    }
}

// The tests of the pattern at the place: a test that fails goes to fail,
// and the code goes on where each test holds. The bindings take their values.
static void lower_pattern(Lowerer *l, u32 node, Pattern_Place place, u32 fail) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    Node_Kind kind = (Node_Kind)s->node_kinds[node];
    Mode mode = (Mode)program->node_modes[node];
    bool is_union = types->kinds[place.type] == KIND_UNION;
    bool is_nil = program->node_types[node] == TYPE_UNTYPED_NIL;
    if (kind == NODE_NAME && text_equal(token_text(s, s->node_tokens[node]), TEXT("_"))) {
        // Each value.
    } else if (kind == NODE_ADDRESS) {
        // &name: the address of the place, carried to the body by a variable.
        u32 entity = program->node_entities[s->node_a[node]];
        ensure_block(l);
        write_variable(l, l->entity_variables[entity - l->entity_first] - 1, l->block, place.address);
    } else if (kind == NODE_NAME && mode == MODE_VARIABLE) {
        local_write(l, program->node_entities[node], pattern_read(l, place));
    } else if (is_union && (mode == MODE_TYPE || is_nil)) {
        u32 variant = is_nil ? TYPE_INVALID : program->node_types[node];
        if (union_has_tag(types, place.type)) {
            u32 tag = union_tag(l, place.address, place.type);
            u32 expected = constant(l, IR_64, is_nil ? 0 : variant_tag(types, place.type, variant));
            u32 same = binary_value(l, IR_EQUAL, IR_U8, tag, expected, false);
            pattern_test(l, same, fail);
        }
        // The variant is at the offset 0 of the union.
        Pattern_Place inner = {place.address, IR_NO_VALUE, variant};
        if (kind == NODE_COMPOUND) lower_pattern_compound(l, node, inner, fail);
        else if (kind == NODE_CALL) lower_pattern(l, list_items(s, s->node_b[node])[0], inner, fail);
    } else if (kind == NODE_COMPOUND) {
        lower_pattern_compound(l, node, place, fail);
    } else if (kind == NODE_RANGE) {
        bool inclusive = s->token_kinds[s->node_tokens[node]] == TOKEN_RANGE_FULL;
        u32 above = pattern_compare(l, TOKEN_GREATER_EQUAL, place, s->node_a[node]);
        pattern_test(l, above, fail);
        u32 below = pattern_compare(l, inclusive ? TOKEN_LESS_EQUAL : TOKEN_LESS, place, s->node_b[node]);
        pattern_test(l, below, fail);
    } else {
        u32 same = pattern_equal(l, place, node);
        pattern_test(l, same, fail);
    }
}

// The bindings of a pattern, before its tests: a local for each copy, and
// a variable of the address for each reference. With finish, after the
// tests, in the block where they all held: each reference names its address.
static void pattern_bindings(Lowerer *l, u32 node, bool finish) {
    Source *s = l->s;
    Program *program = l->program;
    Node_Kind kind = (Node_Kind)s->node_kinds[node];
    if (kind == NODE_ADDRESS) {
        u32 entity = program->node_entities[s->node_a[node]];
        u32 index = entity - l->entity_first;
        if (!finish) {
            l->entity_variables[index] = variable_new(l, IR_64) + 1;
        } else {
            u32 address = read_variable(l, l->entity_variables[index] - 1, l->block);
            l->entity_variables[index] = 0;
            l->entity_slots[index] = address + 1;
        }
    } else if (kind == NODE_NAME && program->node_modes[node] == MODE_VARIABLE) {
        if (!finish) local_create(l, program->node_entities[node]);
    } else if (kind == NODE_COMPOUND) {
        u32 elements = s->node_b[node];
        for (u32 i = 0; i < list_count(s, elements); i++) {
            u32 element = list_items(s, elements)[i];
            pattern_bindings(l, s->node_kinds[element] == NODE_FIELD_VALUE ? s->node_b[element] : element, finish);
        }
    } else if (kind == NODE_CALL && program->node_modes[node] == MODE_TYPE) {
        pattern_bindings(l, list_items(s, s->node_b[node])[0], finish);
    }
}

// The name of switch v in u in a case: the variant, or the union.
static void switch_name_bind(Lowerer *l, u32 clause, u32 union_type, u32 union_address, bool reference) {
    Program *program = l->program;
    u32 entity = program->node_entities[clause];
    u32 value_type = program->entities.types[entity];
    if (reference) {
        l->entity_slots[entity - l->entity_first] = union_address + 1;
    } else {
        if (l->entity_slots[entity - l->entity_first] == 0 && l->entity_variables[entity - l->entity_first] == 0) local_create(l, entity);
        local_write(l, entity, value_type == union_type ? union_address : load_from(l, union_address, value_type));
    }
}

// A switch with patterns: for each case in order, the tests of each of its
// patterns, then its guard, then a jump to its body. A body is one block,
// so the size of the code grows with the tests and not with the bodies.
static void lower_switch_patterns(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 fields = s->node_a[node];
    u32 init = record_field(s, fields, 0);
    u32 tag_node = record_field(s, fields, 1);
    u32 clauses = record_field(s, fields, 2);
    u32 flags = record_field(s, fields, 4);
    u32 defers = l->defer_count;
    if (init != 0) lower_statement(l, init);
    bool type_switch = (flags & SWITCH_TYPE) != 0;
    bool reference = (flags & SWITCH_REFERENCE) != 0;
    u32 value_node = type_switch ? s->node_b[tag_node] : tag_node;
    u32 type = program->node_types[node];
    u32 needs = program->node_constants[node];
    Pattern_Place place = {IR_NO_VALUE, IR_NO_VALUE, type};
    if (reference || (needs & 1)) {
        place.address = lower_address(l, value_node);
    } else {
        u32 value = lower_expression(l, value_node);
        if (type_in_memory(types, type) && (needs & 2)) {
            // A guard runs code between the tests: the tests read a copy.
            u32 copy = slot_new(l, types->sizes[type], types->aligns[type]);
            store_to(l, copy, value, type);
            value = copy;
        }
        if (type_in_memory(types, type)) place.address = value;
        else place.value = value;
    }
    u32 clause_count = list_count(s, clauses);
    u32 exit = block_new(l);
    Temp scratch = scratch_begin(&l->arena, 1);
    u32 *bodies = ARENA_PUSH_ARRAY(scratch.arena, u32, clause_count + 1);
    u32 default_clause = clause_count;
    for (u32 i = 0; i < clause_count; i++) {
        bodies[i] = block_new(l);
        if (list_count(s, record_field(s, s->node_a[list_items(s, clauses)[i]], 0)) == 0) default_clause = i;
    }
    for (u32 i = 0; i < clause_count; i++) {
        u32 clause = list_items(s, clauses)[i];
        u32 patterns = record_field(s, s->node_a[clause], 0);
        u32 guard = record_field(s, s->node_a[clause], 1);
        u32 count = list_count(s, patterns);
        if (count == 0) continue;
        pattern_bindings(l, list_items(s, patterns)[0], false);
        u32 matched = block_new(l);
        for (u32 j = 0; j < count; j++) {
            u32 fail = block_new(l);
            lower_pattern(l, list_items(s, patterns)[j], place, fail);
            jump(l, matched);
            seal_block(l, fail);
            l->block = fail;
        }
        u32 unmatched = l->block;
        seal_block(l, matched);
        l->block = matched;
        pattern_bindings(l, list_items(s, patterns)[0], true);
        if (guard != 0) {
            // The guard sees the name of the switch: it is bound here, and again in the body for a fallthrough.
            if (type_switch) switch_name_bind(l, clause, type, place.address, reference);
            u32 next = block_new(l);
            lower_condition_branch(l, guard, bodies[i], next);
            l->block = unmatched;
            jump(l, next);
            seal_block(l, next);
            l->block = next;
        } else {
            jump(l, bodies[i]);
            l->block = unmatched;
        }
    }
    jump(l, default_clause < clause_count ? bodies[default_clause] : exit);
    for (u32 i = 0; i < clause_count; i++) {
        u32 clause = list_items(s, clauses)[i];
        seal_block(l, bodies[i]);
        l->block = bodies[i];
        if (type_switch) switch_name_bind(l, clause, type, place.address, reference);
        lower_target_push(l, node, exit, NO_BLOCK);
        l->targets[l->target_count - 1].next_case_block = i + 1 < clause_count ? bodies[i + 1] : NO_BLOCK;
        lower_block(l, s->node_b[clause]);
        l->target_count--;
        jump(l, exit);
    }
    scratch_end(scratch);
    seal_block(l, exit);
    l->block = l->ir->block_predecessors[exit].count > 0 ? exit : NO_BLOCK;
    if (l->block != NO_BLOCK) run_defers(l, defers);
    l->defer_count = defers;
}

// x is P: a switch with two cases, as a value.
static u32 lower_is(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    u32 value_node = s->node_a[node];
    u32 type = program->node_types[value_node];
    u32 value = lower_expression(l, value_node);
    Pattern_Place place = {IR_NO_VALUE, IR_NO_VALUE, type};
    if (type_in_memory(l->types, type)) place.address = value;
    else place.value = value;
    u32 fail = block_new(l);
    u32 join = block_new(l);
    u32 variable = variable_new(l, IR_U8);
    lower_pattern(l, s->node_b[node], place, fail);
    ensure_block(l);
    u32 yes = constant(l, IR_U8, 1);
    write_variable(l, variable, l->block, yes);
    jump(l, join);
    seal_block(l, fail);
    l->block = fail;
    u32 no = constant(l, IR_U8, 0);
    write_variable(l, variable, fail, no);
    jump(l, join);
    seal_block(l, join);
    l->block = join;
    u32 result = read_variable(l, variable, join);
    return result;
}

static void lower_switch_plain(Lowerer *l, u32 node);

// The checker marks a switch with patterns by the mode of its node.
static void lower_switch(Lowerer *l, u32 node) {
    l->scope_depth++;
    if (l->program->node_modes[node] == MODE_VALUE) lower_switch_patterns(l, node);
    else lower_switch_plain(l, node);
    l->scope_depth--;
}

// A switch of today: a test for each value of each case, in their order.
static void lower_switch_plain(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 fields = s->node_a[node];
    u32 init = record_field(s, fields, 0);
    u32 tag_node = record_field(s, fields, 1);
    u32 clauses = record_field(s, fields, 2);
    u32 defers = l->defer_count;
    if (init != 0) lower_statement(l, init);
    u32 tag = IR_NO_VALUE;
    u32 tag_type = TYPE_BOOL;
    u32 flags = record_field(s, fields, 4);
    u32 union_address = IR_NO_VALUE;
    u32 union_type = TYPE_INVALID;
    if (flags & SWITCH_TYPE) {
        // switch v in u: the tag of the union decides.
        u32 value_node = s->node_b[tag_node];
        union_type = program->node_types[value_node];
        union_address = (flags & SWITCH_REFERENCE) ? lower_address(l, value_node) : lower_expression(l, value_node);
        tag = union_has_tag(types, union_type) ? union_tag(l, union_address, union_type) : constant(l, IR_64, 0);
        tag_type = TYPE_U32;
    } else if (tag_node != 0) {
        tag = lower_expression(l, tag_node);
        tag_type = program->node_types[tag_node];
    }
    bool is_signed = type_signed(types, tag_type);
    Ir_Type ir_type = ir_type_of(types, tag_type);
    u32 clause_count = list_count(s, clauses);
    u32 exit = block_new(l);
    Temp scratch = scratch_begin(&l->arena, 1);
    u32 *bodies = ARENA_PUSH_ARRAY(scratch.arena, u32, clause_count + 1);
    u32 default_body = NO_BLOCK;
    for (u32 i = 0; i < clause_count; i++) {
        bodies[i] = block_new(l);
        if (list_count(s, record_field(s, s->node_a[list_items(s, clauses)[i]], 0)) == 0) default_body = bodies[i];
    }
    // The tests, in the order of the cases; the default after all of them.
    for (u32 i = 0; i < clause_count; i++) {
        u32 clause = list_items(s, clauses)[i];
        u32 expressions = record_field(s, s->node_a[clause], 0);
        for (u32 j = 0; j < list_count(s, expressions); j++) {
            u32 expression = list_items(s, expressions)[j];
            u32 matched;
            if (s->node_kinds[expression] == NODE_RANGE) {
                u32 low = lower_expression(l, s->node_a[expression]);
                u32 high = lower_expression(l, s->node_b[expression]);
                bool inclusive = s->token_kinds[s->node_tokens[expression]] == TOKEN_RANGE_FULL;
                u32 above = type_wide(types, tag_type)
                    ? wide_operation(l, TOKEN_GREATER_EQUAL, tag_type, tag, low, tag_type)
                    : binary_value(l, IR_GREATER_EQUAL, IR_U8, tag, low, is_signed);
                u32 below = type_wide(types, tag_type)
                    ? wide_operation(l, inclusive ? TOKEN_LESS_EQUAL : TOKEN_LESS, tag_type, tag, high, tag_type)
                    : binary_value(l, inclusive ? IR_LESS_EQUAL : IR_LESS, IR_U8, tag, high, is_signed);
                matched = binary_value(l, IR_AND, IR_U8, above, below, false);
            } else if (tag == IR_NO_VALUE) {
                matched = lower_expression(l, expression);
            } else if (union_type != TYPE_INVALID) {
                u32 variant = program->node_types[expression];
                i64 tag_value = variant == TYPE_UNTYPED_NIL ? 0 : variant_tag(types, union_type, variant);
                matched = binary_value(l, IR_EQUAL, IR_U8, tag, constant(l, IR_64, tag_value), false);
            } else if (types->kinds[tag_type] == KIND_STRING) {
                u32 value = lower_expression(l, expression);
                matched = lower_string_compare(l, TOKEN_EQUAL_EQUAL, tag, value);
            } else if (type_wide(types, tag_type)) {
                u32 value = lower_expression(l, expression);
                matched = wide_operation(l, TOKEN_EQUAL_EQUAL, tag_type, tag, value, tag_type);
            } else {
                u32 value = lower_expression(l, expression);
                matched = binary_value(l, IR_EQUAL, IR_U8, tag, value, is_signed);
            }
            (void)ir_type;
            u32 next = block_new(l);
            branch(l, matched, bodies[i], next);
            seal_block(l, next);
            l->block = next;
        }
    }
    jump(l, default_body != NO_BLOCK ? default_body : exit);
    for (u32 i = 0; i < clause_count; i++) {
        u32 clause = list_items(s, clauses)[i];
        seal_block(l, bodies[i]);
        l->block = bodies[i];
        if (union_type != TYPE_INVALID) {
            // The name of the switch: the variant read from the union, or the union.
            u32 entity = program->node_entities[clause];
            u32 value_type = program->entities.types[entity];
            if (flags & SWITCH_REFERENCE) {
                // The name is the variant in the union itself, at its offset 0.
                l->entity_slots[entity - l->entity_first] = union_address + 1;
            } else {
                local_create(l, entity);
                local_write(l, entity, value_type == union_type ? union_address : load_from(l, union_address, value_type));
            }
        }
        lower_target_push(l, node, exit, NO_BLOCK);
        l->targets[l->target_count - 1].next_case_block = i + 1 < clause_count ? bodies[i + 1] : NO_BLOCK;
        lower_block(l, s->node_b[clause]);
        l->target_count--;
        jump(l, exit);
    }
    scratch_end(scratch);
    seal_block(l, exit);
    l->block = l->ir->block_predecessors[exit].count > 0 ? exit : NO_BLOCK;
    if (l->block != NO_BLOCK) run_defers(l, defers);
    l->defer_count = defers;
}

static void lower_branch(Lowerer *l, u32 node) {
    Source *s = l->s;
    Token_Kind kind = (Token_Kind)s->token_kinds[s->node_tokens[node]];
    u32 target_node = l->program->node_entities[node];
    Target *target = NULL;
    for (u32 i = l->target_count; i > 0 && target == NULL; i--) {
        if (l->targets[i - 1].node == target_node) target = &l->targets[i - 1];
    }
    ASSERT(target != NULL);
    if (kind == TOKEN_FALLTHROUGH) {
        run_defers(l, target->defer_count);
        jump(l, target->next_case_block);
    } else {
        run_defers(l, target->defer_count);
        jump(l, kind == TOKEN_BREAK ? target->break_block : target->continue_block);
    }
}

static void return_values(Lowerer *l, u32 *computed);

static void lower_return(Lowerer *l, u32 node) {
    Source *s = l->s;
    Program *program = l->program;
    Types *types = l->types;
    u32 values = s->node_a[node];
    u32 count = list_count(s, values);
    u32 type = program->procedure_types[l->procedure];
    u32 result_count = types->result_counts[type];
    Temp scratch = scratch_begin(&l->arena, 1);
    u32 *computed = ARENA_PUSH_ARRAY(scratch.arena, u32, result_count + 1);
    if (count == 1 && result_count > 1) {
        u32 value_node = list_items(s, values)[0];
        u32 call = lower_expression(l, value_node);
        u32 callee_type = tuple_source_type(l, value_node);
        for (u32 i = 0; i < result_count; i++) computed[i] = call_result(l, call, callee_type, i);
    } else if (count == 0 && result_count > 0) {
        // Named results: their values now.
        Entities *e = &program->entities;
        for (u32 i = 0; i < result_count; i++) computed[i] = constant(l, IR_64, 0);
        for (u32 entity = l->entity_first; entity < l->entity_end; entity++) {
            if ((e->flags[entity] & ENTITY_RESULT) && e->procedures[entity] == l->procedure) {
                u32 index = e->value_indexes[entity] - types->field_counts[type];
                computed[index] = local_read(l, entity);
            }
        }
    } else {
        // A call with several results gives the next ones.
        u32 at = 0;
        for (u32 i = 0; i < count; i++) {
            u32 value_node = list_items(s, values)[i];
            if (types->kinds[program->node_types[value_node]] == KIND_TUPLE) {
                u32 call = lower_expression(l, value_node);
                u32 callee_type = tuple_source_type(l, value_node);
                u32 tuple = program->node_types[value_node];
                for (u32 r = 0; r < types->field_counts[tuple]; r++) computed[at++] = call_result(l, call, callee_type, r);
            } else {
                computed[at++] = lower_expression(l, value_node);
            }
        }
    }
    return_values(l, computed);
    scratch_end(scratch);
}

// Returns the values, one for each result: the defers run after the values
// are taken, as in Odin.
static void return_values(Lowerer *l, u32 *computed) {
    Program *program = l->program;
    Types *types = l->types;
    u32 type = program->procedure_types[l->procedure];
    u32 result_count = types->result_counts[type];
    // A value in memory is copied before the defers run: they can change or free it.
    u32 first = types->field_firsts[type] + types->field_counts[type];
    if (l->hidden_results != IR_NO_VALUE) {
        u64 offsets[256];
        u32 align;
        results_layout(types, type, offsets, &align);
        for (u32 i = 0; i < result_count; i++) store_to(l, address_add(l, l->hidden_results, offsets[i]), computed[i], types->field_types[first + i]);
    } else {
        for (u32 i = 0; i < result_count; i++) {
            u32 result_type = types->field_types[first + i];
            if (type_in_memory(types, result_type)) {
                u32 copy = slot_new(l, types->sizes[result_type], types->aligns[result_type]);
                store_to(l, copy, computed[i], result_type);
                computed[i] = copy;
            }
        }
    }
    // Named results receive the returned values before defers run so
    // `defer if err != .None { ... }` observes the value returned by `return .Err` or `or_return`.
    if (l->defer_count > 0 && result_count > 0) {
        Entities *e = &program->entities;
        for (u32 entity = l->entity_first; entity < l->entity_end; entity++) {
            if ((e->flags[entity] & ENTITY_RESULT) && e->procedures[entity] == l->procedure) {
                u32 index = e->value_indexes[entity] - types->field_counts[type];
                if (index < result_count) local_write(l, entity, computed[index]);
            }
        }
    }
    // The values are taken before the defers run, as in Odin.
    run_defers(l, 0);
    // A record result of "win64" (or "c" on Windows) in rax: its bytes, from its copy.
    bool win64 = type_call_is_win64(types, type);
    bool sysv_c = type_call_is_sysv_c(types, type);
    if (l->hidden_results == IR_NO_VALUE && win64 && result_count == 1) {
        Ir_Type in_register = win64_register_type(types, types->field_types[first]);
        if (in_register != IR_VOID) computed[0] = emit(l, IR_LOAD, in_register, computed[0], IR_NO_VALUE, IR_NO_VALUE);
    }
    u32 list;
    if (l->hidden_results != IR_NO_VALUE) {
        u32 hidden_list[1] = {l->hidden_results};
        list = list_make(l, 1, hidden_list);
    } else if (sysv_c && result_count == 1 && type_in_memory(types, types->field_types[first])) {
        Sysv_Type rt = sysv_classify_type(types, types->field_types[first]);
        u32 packed[2] = {0, 0};
        for (u32 e = 0; e < rt.count; e++) {
            packed[e] = sysv_load_eightbyte(l, computed[0], (u64)e * 8, rt.sizes[e], rt.classes[e]);
        }
        list = list_make(l, rt.count, packed);
    } else {
        list = list_make(l, result_count, computed);
    }
    emit(l, IR_RETURN, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, list);
}

static void lower_statement(Lowerer *l, u32 node) {
    Source *s = l->s;
    switch ((Node_Kind)s->node_kinds[node]) {
    case NODE_EXPRESSION_STATEMENT: {
        u32 expression = s->node_a[node];
        bool insert = s->node_kinds[expression] == NODE_TAGGED && text_equal(token_text(s, s->node_tokens[expression]), TEXT("insert"));
        if (insert) {
            // The inserted statements share the scope and the defers of the insert.
            u32 list = s->node_a[l->program->node_entities[expression]];
            for (u32 i = 0; i < list_count(s, list) && l->block != NO_BLOCK; i++) lower_statement(l, list_items(s, list)[i]);
        } else if (s->node_kinds[expression] != NODE_DIRECTIVE) {
            lower_expression(l, expression);
        }
        break;
    }
    case NODE_DECLARATION: lower_declaration(l, node); break;
    case NODE_ASSIGN: lower_assign(l, node); break;
    case NODE_BLOCK: {
        if (s->node_b[node] != 0) {
            // A labelled block: break leaves it.
            u32 exit = block_new(l);
            lower_target_push(l, node, exit, NO_BLOCK);
            lower_block(l, s->node_a[node]);
            l->target_count--;
            jump(l, exit);
            seal_block(l, exit);
            l->block = l->ir->block_predecessors[exit].count > 0 ? exit : NO_BLOCK;
        } else {
            lower_block(l, s->node_a[node]);
        }
        break;
    }
    case NODE_IF: lower_if(l, node); break;
    case NODE_FOR: lower_for(l, node); break;
    case NODE_RANGE_FOR:
        if (s->node_kinds[record_field(s, s->node_a[node], 1)] == NODE_RANGE) lower_integer_for(l, node);
        else if (l->types->kinds[l->program->node_types[record_field(s, s->node_a[node], 1)]] == KIND_TUPLE) lower_iterator_for(l, node);
        else if (l->types->kinds[l->program->node_types[record_field(s, s->node_a[node], 1)]] == KIND_BIT_SET) lower_bit_set_for(l, node);
        else lower_collection_for(l, node);
        break;
    case NODE_SWITCH: lower_switch(l, node); break;
    case NODE_DEFER:
        if (l->defer_count == DEFER_MOST) fault_stop(__FILE__, __LINE__, "defers past their bound");
        l->defer_contexts[l->defer_count] = IR_NO_VALUE;
        l->defer_slots[l->defer_count] = IR_NO_VALUE;
        l->defers[l->defer_count++] = s->node_a[node];
        break;
    case NODE_PUSH_CONTEXT: lower_push_context(l, node); break;
    case NODE_USING: break; // Its names are fields of their variable: nothing runs.
    case NODE_RETURN: lower_return(l, node); break;
    case NODE_BRANCH: lower_branch(l, node); break;
    case NODE_TAGGED: {
        // #no_bounds_check, #bounds_check, #secure, and #reduce.
        Text name = token_text(s, s->node_tokens[node]);
        if (text_equal(name, TEXT("secure"))) {
            u32 assign = s->node_a[node];
            u32 target = list_items(s, s->node_a[assign])[0];
            u32 val_node = list_items(s, s->node_b[assign])[0];
            u32 type = l->program->node_types[target];
            u32 addr = lower_address(l, target);
            bool zero_lit = s->node_kinds[val_node] == NODE_COMPOUND && list_count(s, s->node_b[val_node]) == 0;
            if (zero_lit) {
                u32 bytes = constant(l, IR_64, (i64)l->types->sizes[type]);
                emit(l, IR_FILL, IR_VOID, addr, bytes, IR_NO_VALUE);
            } else {
                u32 val = lower_expression(l, val_node);
                store_to_volatile(l, addr, val, type, true);
            }
        } else if (text_equal(name, TEXT("reduce"))) {
            // Contract marker checked in check_statement; body already updates target.
        } else {
            bool saved = l->bounds_off;
            if (text_equal(name, TEXT("no_bounds_check"))) l->bounds_off = true;
            if (text_equal(name, TEXT("bounds_check"))) l->bounds_off = false;
            lower_statement(l, s->node_a[node]);
            l->bounds_off = saved;
        }
        break;
    }
    default:
        lower_error(l, node, "this statement comes with a later layer of the compiler");
        break;
    }
}


// The IR of an expression of a #run: a procedure with no parameter that
// returns the value, or its address when it lives in memory.
void lower_run(Arena *arena, Program *program, u32 expression, Ir *ir) {
    memset(ir, 0, sizeof(*ir));
    ir->arena = arena;
    u32_array_push(arena, &ir->extra, 0);
    Lowerer lowerer = {0};
    Lowerer *l = &lowerer;
    l->program = program;
    l->s = &program->source;
    l->types = &program->types;
    l->ir = ir;
    l->arena = arena;
    l->procedure = NO_PROCEDURE;
    l->entity_variables = ARENA_PUSH_ARRAY(arena, u32, 1);
    l->entity_slots = ARENA_PUSH_ARRAY(arena, u32, 1);
    definitions_grow(l);
    u32 entry = block_new(l);
    seal_block(l, entry);
    l->block = entry;
    l->hidden_results = IR_NO_VALUE;
    u32 value = lower_expression(l, expression);
    if (l->block != NO_BLOCK) {
        u32 count = program->node_modes[expression] == MODE_NO_VALUE ? 0 : 1;
        u32 values[1] = {value};
        emit(l, IR_RETURN, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, list_make(l, count, values));
    }
    ir_resolve_operands(ir);
}

void lower(Arena *arena, Program *program, u32 procedure, Ir *ir, Data_Piece *piece) {
    Source *s = &program->source;
    Types *types = &program->types;
    u32 node = program->procedure_nodes[procedure];
    u32 type = program->procedure_types[procedure];
    memset(ir, 0, sizeof(*ir));
    ir->arena = arena;
    u32_array_push(arena, &ir->extra, 0);
    // An instance: the facts of its nodes, from the check of its body.
    Snapshot *snapshot = program->procedure_snapshots[procedure];
    if (snapshot != NULL) {
        memcpy(program->node_types + snapshot->first, snapshot->types, sizeof(u32) * snapshot->count);
        memcpy(program->node_modes + snapshot->first, snapshot->modes, snapshot->count);
        memcpy(program->node_constants + snapshot->first, snapshot->constants, sizeof(u32) * snapshot->count);
        memcpy(program->node_entities + snapshot->first, snapshot->entities, sizeof(u32) * snapshot->count);
        memcpy(program->node_conversions + snapshot->first, snapshot->conversions, sizeof(u32) * snapshot->count);
    }

    Lowerer lowerer;
    Lowerer *l = &lowerer;
    memset(l, 0, (u64)((u8 *)&l->targets[0] - (u8 *)l));
    l->program = program;
    l->piece = piece;
    l->s = s;
    l->types = types;
    l->ir = ir;
    l->arena = arena;
    l->procedure = procedure;
    l->entity_first = program->procedure_entity_firsts[procedure];
    l->entity_end = program->procedure_entity_ends[procedure];
    u32 entity_vars_buf[16];
    u32 entity_slots_buf[16];
    if (l->entity_end > l->entity_first) {
        u32 span = l->entity_end - l->entity_first + 1;
        if (span <= 16) {
            for (u32 i = 0; i < span; i++) {
                entity_vars_buf[i] = 0;
                entity_slots_buf[i] = 0;
            }
            l->entity_variables = entity_vars_buf;
            l->entity_slots = entity_slots_buf;
        } else {
            l->entity_variables = ARENA_PUSH_ARRAY(arena, u32, span);
            l->entity_slots = ARENA_PUSH_ARRAY(arena, u32, span);
        }
    }
    u32 body = record_field(s, s->node_b[node], 0);
    u32 tags = record_field(s, s->node_b[node], 1);
    for (u32 i = 0; i < list_count(s, tags); i++) {
        if (text_equal(token_text(s, s->node_tokens[list_items(s, tags)[i]]), TEXT("no_bounds_check"))) l->bounds_off = true;
    }
    bool imported = program->procedure_imports[procedure] != 0;

    u32 entry = block_new(l);
    seal_block(l, entry);
    l->block = entry;
    l->hidden_results = IR_NO_VALUE;
    u32 shift = 0;
    if (results_in_memory(types, type)) {
        l->hidden_results = emit(l, IR_PARAMETER, IR_64, 0, IR_NO_VALUE, IR_NO_VALUE);
        shift = 1;
    }
    // The parameters: each is a value at the start, then a variable.
    u32 parameter_count = types->field_counts[type];
    u32 result_count = types->result_counts[type];
    Entities *e = &program->entities;
    for (u32 i = 0; i < parameter_count; i++) {
        u32 parameter_type = types->field_types[types->field_firsts[type] + i];
        if (ir_type_of(types, parameter_type) == IR_VOID && !type_in_memory(types, parameter_type)) lower_error(l, node, "parameters of this type come with a later layer of the compiler");
    }
    bool win64 = type_call_is_win64(types, type);
    bool sysv_c = type_call_is_sysv_c(types, type);
    Temp sysv_scratch = {0};
    Sysv_Param *sysv_plan = NULL;
    if (sysv_c) {
        sysv_scratch = scratch_begin(&l->arena, 1);
        sysv_plan = ARENA_PUSH_ARRAY(sysv_scratch.arena, Sysv_Param, parameter_count + 1);
        sysv_plan_call(types, type, sysv_plan, NULL, NULL);
    }
    for (u32 entity = l->entity_first; entity < l->entity_end; entity++) {
        if (e->procedures[entity] == procedure && (e->flags[entity] & (ENTITY_PARAMETER | ENTITY_RESULT)) && e->kinds[entity] == ENTITY_VARIABLE) {
            u32 index = e->value_indexes[entity];
            u32 entity_type = e->types[entity];
            if (index < parameter_count && sysv_c) {
                Sysv_Param sp = sysv_plan[index];
                if (sp.kind == SYSV_PARAM_EMPTY) {
                    u32 slot = slot_new(l, 1, 1);
                    l->entity_slots[entity - l->entity_first] = slot + 1;
                } else if (sp.kind == SYSV_PARAM_REG_AGGREGATE) {
                    u32 slot = slot_new(l, types->sizes[entity_type], types->aligns[entity_type]);
                    for (u32 eb = 0; eb < sp.info.count; eb++) {
                        Ir_Type eb_type = sysv_eightbyte_ir_type(sp.info.classes[eb], sp.info.sizes[eb]);
                        u32 bits = emit(l, IR_PARAMETER, eb_type, sp.ir_first + eb, IR_NO_VALUE, IR_NO_VALUE);
                        sysv_store_eightbyte(l, slot, (u64)eb * 8, sp.info.sizes[eb], sp.info.classes[eb], bits);
                    }
                    l->entity_slots[entity - l->entity_first] = slot + 1;
                } else if (sp.kind == SYSV_PARAM_MEMORY) {
                    u32 value = emit(l, IR_PARAMETER, IR_64, sp.ir_first, IR_NO_VALUE, IR_NO_VALUE);
                    if (!(e->flags[entity] & ENTITY_ADDRESS_TAKEN)) {
                        l->ir->b2[value] = PARAMETER_IN_MEMORY;
                    } else {
                        u32 copy = slot_new(l, types->sizes[entity_type], types->aligns[entity_type]);
                        emit(l, IR_COPY, IR_VOID, copy, value, (u32)types->sizes[entity_type]);
                        value = copy;
                    }
                    l->entity_slots[entity - l->entity_first] = value + 1;
                } else {
                    local_create(l, entity);
                    Ir_Type ir_type = ir_type_of(types, entity_type);
                    u32 value = emit(l, IR_PARAMETER, ir_type, sp.ir_first, IR_NO_VALUE, IR_NO_VALUE);
                    local_write(l, entity, value);
                }
            } else if (index < parameter_count && win64 && win64_register_type(types, entity_type) != IR_VOID) {
                // A record of "win64" in a register: its bytes go to a slot, its place.
                u32 bits = emit(l, IR_PARAMETER, win64_register_type(types, entity_type), index + shift, IR_NO_VALUE, IR_NO_VALUE);
                u32 slot = slot_new(l, types->sizes[entity_type], types->aligns[entity_type]);
                emit(l, IR_STORE, IR_VOID, slot, bits, IR_NO_VALUE);
                l->entity_slots[entity - l->entity_first] = slot + 1;
            } else if (index < parameter_count && type_in_memory(types, entity_type)) {
                // A parameter in memory arrives as its address, and is read in
                // place. A parameter takes no assignment, so a body that never
                // takes its address never writes there: its loads are pure.
                // A body that takes its address writes a copy, as a parameter
                // is a value: no body writes the memory of an argument, which
                // the caller then reads as unchanged across the call (pure_loads_find).
                u32 value = emit(l, IR_PARAMETER, IR_64, index + shift, IR_NO_VALUE, IR_NO_VALUE);
                if (!(e->flags[entity] & ENTITY_ADDRESS_TAKEN)) {
                    l->ir->b2[value] = PARAMETER_IN_MEMORY;
                } else {
                    u32 copy = slot_new(l, types->sizes[entity_type], types->aligns[entity_type]);
                    emit(l, IR_COPY, IR_VOID, copy, value, (u32)types->sizes[entity_type]);
                    value = copy;
                }
                l->entity_slots[entity - l->entity_first] = value + 1;
            } else {
                local_create(l, entity);
                Ir_Type ir_type = type_in_memory(types, entity_type) ? IR_64 : ir_type_of(types, entity_type);
                u32 value;
                if (index < parameter_count) {
                    value = emit(l, IR_PARAMETER, ir_type, index + shift, IR_NO_VALUE, IR_NO_VALUE);
                } else if (type_in_memory(types, entity_type)) {
                    value = slot_new(l, types->sizes[entity_type], types->aligns[entity_type]);
                    emit(l, IR_ZERO, IR_VOID, value, IR_NO_VALUE, (u32)types->sizes[entity_type]);
                } else {
                    value = constant(l, ir_type, 0);
                }
                local_write(l, entity, value);
            }
        }
    }
    if (sysv_c) scratch_end(sysv_scratch);
    // An import or inline asm procedure has no statement body to lower.
    if (imported || (body != 0 && s->node_kinds[body] == NODE_ASM_BODY)) {
        emit(l, IR_TRAP, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
    } else {
        lower_block(l, s->node_a[body]);
    }
    if (l->block != NO_BLOCK) {
        // The end of a body with no result returns; a body with one cannot reach here.
        u32 values[1] = {0};
        if (result_count == 0) emit(l, IR_RETURN, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, list_make(l, 0, values));
        else emit(l, IR_TRAP, IR_VOID, IR_NO_VALUE, IR_NO_VALUE, IR_NO_VALUE);
    }
    ir_resolve_operands(ir);
}
