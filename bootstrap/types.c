#include "types.h"
#include "arena.h"
#include "system.h"


// The last type and the last fields take the writes of a speculation that failed.
#define TYPES_TRASH_FIELDS 1024

static u32 type_raw(Types *types, Type_Kind kind, u64 size, u32 align, u16 flags) {
    u32 result;
    if (types->frozen) {
        speculation_fail();
        result = types->capacity - 1;
    } else {
        if (types->count == types->capacity - 1) fault_stop(__FILE__, __LINE__, "the types passed their bound");
        result = types->count++;
    }
    types->kinds[result] = (u8)kind;
    types->sizes[result] = size;
    types->aligns[result] = align;
    types->flags[result] = flags;
    return result;
}

static void builtin(Types *types, u32 expected, const char *name, Type_Kind kind, u64 size, u32 align, u16 flags) {
    u32 type = type_raw(types, kind, size, align, flags);
    ASSERT(type == expected);
    types->names[type] = text_of_c(name);
}

bool types_create(Types *types, Arena *arena, u32 node_count) {
    u32 TYPES_CAPACITY = node_count * 2 + TYPE_BUILTIN_COUNT + 64;
    u32 FIELDS_CAPACITY = node_count * 4 + 64 + TYPES_TRASH_FIELDS;
    memset(types, 0, sizeof(*types));
    types->arena = arena;
    types->capacity = TYPES_CAPACITY;
    types->kinds = ARENA_PUSH_ARRAY(arena, u8, TYPES_CAPACITY);
    types->flags = ARENA_PUSH_ARRAY(arena, u16, TYPES_CAPACITY);
    types->call_forms = ARENA_PUSH_ARRAY(arena, u8, TYPES_CAPACITY);
    types->sizes = ARENA_PUSH_ARRAY(arena, u64, TYPES_CAPACITY);
    types->aligns = ARENA_PUSH_ARRAY(arena, u32, TYPES_CAPACITY);
    types->elements = ARENA_PUSH_ARRAY(arena, u32, TYPES_CAPACITY);
    types->counts = ARENA_PUSH_ARRAY(arena, u64, TYPES_CAPACITY);
    types->bases = ARENA_PUSH_ARRAY(arena, u32, TYPES_CAPACITY);
    types->distinct_of = ARENA_PUSH_ARRAY(arena, u32, TYPES_CAPACITY);
    types->field_firsts = ARENA_PUSH_ARRAY(arena, u32, TYPES_CAPACITY);
    types->field_counts = ARENA_PUSH_ARRAY(arena, u32, TYPES_CAPACITY);
    types->result_counts = ARENA_PUSH_ARRAY(arena, u32, TYPES_CAPACITY);
    types->names = ARENA_PUSH_ARRAY(arena, Text, TYPES_CAPACITY);
    types->field_capacity = FIELDS_CAPACITY;
    types->field_names = ARENA_PUSH_ARRAY(arena, Text, FIELDS_CAPACITY);
    types->field_tags = ARENA_PUSH_ARRAY(arena, Text, FIELDS_CAPACITY);
    types->field_types = ARENA_PUSH_ARRAY(arena, u32, FIELDS_CAPACITY);
    types->field_offsets = ARENA_PUSH_ARRAY(arena, u64, FIELDS_CAPACITY);
    types->field_flags = ARENA_PUSH_ARRAY(arena, u32, FIELDS_CAPACITY);
    types->field_values = ARENA_PUSH_ARRAY(arena, Int128, FIELDS_CAPACITY);
    types->field_nodes = ARENA_PUSH_ARRAY(arena, u32, FIELDS_CAPACITY);
    // Start the shape intern table small (L1-hot) and double on demand instead
    // of reserving 2*TYPES_CAPACITY upfront, since most programs intern few types.
    types->intern_capacity = 1024;
    types->intern_slots = ARENA_PUSH_ARRAY(arena, u32, types->intern_capacity);
    // The field 0 is "no field".
    types->field_count = 1;

    builtin(types, TYPE_INVALID, "invalid", KIND_INVALID, 0, 1, 0);
    builtin(types, TYPE_VOID, "void", KIND_VOID, 0, 1, 0);
    builtin(types, TYPE_BOOL, "bool", KIND_BOOLEAN, 1, 1, 0);
    builtin(types, TYPE_B8, "b8", KIND_BOOLEAN, 1, 1, 0);
    builtin(types, TYPE_B16, "b16", KIND_BOOLEAN, 2, 2, 0);
    builtin(types, TYPE_B32, "b32", KIND_BOOLEAN, 4, 4, 0);
    builtin(types, TYPE_B64, "b64", KIND_BOOLEAN, 8, 8, 0);
    builtin(types, TYPE_I8, "i8", KIND_INTEGER, 1, 1, TYPE_FLAG_SIGNED);
    builtin(types, TYPE_I16, "i16", KIND_INTEGER, 2, 2, TYPE_FLAG_SIGNED);
    builtin(types, TYPE_I32, "i32", KIND_INTEGER, 4, 4, TYPE_FLAG_SIGNED);
    builtin(types, TYPE_I64, "i64", KIND_INTEGER, 8, 8, TYPE_FLAG_SIGNED);
    builtin(types, TYPE_I128, "i128", KIND_INTEGER, 16, 16, TYPE_FLAG_SIGNED);
    builtin(types, TYPE_U8, "u8", KIND_INTEGER, 1, 1, 0);
    builtin(types, TYPE_U16, "u16", KIND_INTEGER, 2, 2, 0);
    builtin(types, TYPE_U32, "u32", KIND_INTEGER, 4, 4, 0);
    builtin(types, TYPE_U64, "u64", KIND_INTEGER, 8, 8, 0);
    builtin(types, TYPE_U128, "u128", KIND_INTEGER, 16, 16, 0);
    builtin(types, TYPE_INT, "int", KIND_INTEGER, 8, 8, TYPE_FLAG_SIGNED);
    builtin(types, TYPE_UINT, "uint", KIND_INTEGER, 8, 8, 0);
    builtin(types, TYPE_UINTPTR, "uintptr", KIND_INTEGER, 8, 8, 0);
    builtin(types, TYPE_RUNE, "rune", KIND_INTEGER, 4, 4, TYPE_FLAG_SIGNED | TYPE_FLAG_RUNE);
    builtin(types, TYPE_F32, "f32", KIND_FLOAT, 4, 4, 0);
    builtin(types, TYPE_F64, "f64", KIND_FLOAT, 8, 8, 0);
    builtin(types, TYPE_RAWPTR, "rawptr", KIND_RAWPTR, 8, 8, 0);
    builtin(types, TYPE_STRING, "string", KIND_STRING, 16, 8, 0);
    builtin(types, TYPE_CSTRING, "cstring", KIND_CSTRING, 8, 8, 0);
    builtin(types, TYPE_TYPEID, "typeid", KIND_TYPEID, 8, 8, 0);
    builtin(types, TYPE_ANY, "any", KIND_ANY, 16, 8, 0);
    u32 any_first = types->field_count;
    u32 any_data = type_field_add(types, TEXT("data"), TYPE_RAWPTR);
    u32 any_id = type_field_add(types, TEXT("id"), TYPE_TYPEID);
    types->field_offsets[any_data] = 0;
    types->field_offsets[any_id] = 8;
    types->field_firsts[TYPE_ANY] = any_first;
    types->field_counts[TYPE_ANY] = 2;
    builtin(types, TYPE_UNTYPED_INTEGER, "untyped integer", KIND_UNTYPED_INTEGER, 0, 1, TYPE_FLAG_SIGNED);
    builtin(types, TYPE_UNTYPED_FLOAT, "untyped float", KIND_UNTYPED_FLOAT, 0, 1, 0);
    builtin(types, TYPE_UNTYPED_BOOLEAN, "untyped boolean", KIND_UNTYPED_BOOLEAN, 0, 1, 0);
    builtin(types, TYPE_UNTYPED_STRING, "untyped string", KIND_UNTYPED_STRING, 0, 1, 0);
    builtin(types, TYPE_UNTYPED_RUNE, "untyped rune", KIND_UNTYPED_RUNE, 0, 1, 0);
    builtin(types, TYPE_UNTYPED_NIL, "untyped nil", KIND_UNTYPED_NIL, 0, 1, 0);
    return types->kinds != NULL;
}

static u64 align_forward(u64 value, u64 align) {
    return (value + align - 1) & ~(align - 1);
}

static u32 hash_mix32(u32 h, u32 v) {
    h ^= v;
    h *= 0x9E3779B1u;
    h ^= h >> 16;
    return h;
}

// The hash of a structural shape: word-level mixing over the shape fields.
static u32 shape_hash(Types *types, Type_Kind kind, u32 element, u64 count, u32 base, u32 first, u32 field_count, u32 result_count, u16 flags, u8 call_form) {
    u32 hash = 2166136261u;
    hash = hash_mix32(hash, (u32)kind | ((u32)call_form << 8) | ((u32)flags << 16));
    hash = hash_mix32(hash, element);
    hash = hash_mix32(hash, (u32)count);
    hash = hash_mix32(hash, (u32)(count >> 32));
    hash = hash_mix32(hash, base);
    hash = hash_mix32(hash, field_count | (result_count << 16));
    // The names and the default values are a part of the shape: a body reads
    // its parameters by these names, and a call takes these defaults.
    u32 total_fields = field_count + result_count;
    for (u32 i = 0; i < total_fields; i++) {
        u32 idx = first + i;
        hash = hash_mix32(hash, types->field_types[idx]);
        u32 f = types->field_flags[idx];
        u32 n = types->field_nodes[idx];
        u64 v = types->field_values[idx].low;
        if (f != 0) hash = hash_mix32(hash, f);
        if (n != 0) hash = hash_mix32(hash, n);
        if (v != 0) {
            hash = hash_mix32(hash, (u32)v);
            hash = hash_mix32(hash, (u32)(v >> 32));
        }
        Text name = types->field_names[idx];
        if (name.count > 0) hash = hash_mix32(hash, text_hash(name));
    }
    return hash;
}

static bool shape_equal(Types *types, u32 type, Type_Kind kind, u32 element, u64 count, u32 base, u32 first, u32 field_count, u32 result_count, u16 flags, u8 call_form) {
    bool result = types->kinds[type] == kind && types->elements[type] == element && types->counts[type] == count &&
                  types->bases[type] == base && types->field_counts[type] == field_count &&
                  types->result_counts[type] == result_count && types->flags[type] == flags &&
                  types->call_forms[type] == call_form;
    for (u32 i = 0; result && i < field_count + result_count; i++) {
        u32 a = types->field_firsts[type] + i;
        u32 b = first + i;
        if (types->field_types[a] != types->field_types[b] || types->field_flags[a] != types->field_flags[b] ||
            types->field_nodes[a] != types->field_nodes[b] || types->field_values[a].low != types->field_values[b].low ||
            !text_equal(types->field_names[a], types->field_names[b])) {
            result = false;
        }
    }
    return result;
}

// Finds the shape, or makes it. A new shape takes the fields at first.
static bool shape_equal(Types *types, u32 type, Type_Kind kind, u32 element, u64 count, u32 base, u32 first, u32 field_count, u32 result_count, u16 flags, u8 call_form);

static Types_Pending *pending_of(void) {
    return (Types_Pending *)((Thread_Context *)system_thread_pointer())->pending_types;
}

void types_pending_select(Types_Pending *pending) {
    ((Thread_Context *)system_thread_pointer())->pending_types = pending;
}

u32 type_fields_next(Types *types) {
    Types_Pending *pending = types->frozen ? pending_of() : NULL;
    return pending != NULL ? pending->field_next : types->field_count;
}

void types_pending_unit(Types_Pending *pending) {
    for (u32 i = 0; i < pending->used_count; i++) pending->slots[pending->used[i]] = 0;
    pending->used_count = 0;
}

// A structural type that the shared table does not hold, in a speculation:
// the pending one of the unit with this shape, or a new one in the range of
// the thread; with no room, the speculation fails.
static u32 pending_intern(Types *types, u32 hash, Type_Kind kind, u32 element, u64 count, u32 base, u32 first, u32 field_count, u32 result_count, u16 flags, u8 call_form, bool *created) {
    Types_Pending *p = pending_of();
    u32 result = types->capacity - 1;
    *created = false;
    if (p == NULL || p->used_count * 2 >= p->capacity) {
        speculation_fail();
    } else {
        u32 mask = p->capacity - 1;
        u32 slot = hash & mask;
        bool found = false;
        while (!found && p->slots[slot] != 0) {
            u32 held = p->slots[slot] - 1;
            if (shape_equal(types, held, kind, element, count, base, first, field_count, result_count, flags, call_form)) {
                result = held;
                found = true;
            } else {
                slot = (slot + 1) & mask;
            }
        }
        if (!found && p->type_next < p->type_limit) {
            result = p->type_next++;
            types->kinds[result] = (u8)kind;
            types->sizes[result] = 0;
            types->aligns[result] = 1;
            types->flags[result] = flags;
            types->names[result] = (Text){NULL, 0};
            types->elements[result] = element;
            types->counts[result] = count;
            types->bases[result] = base;
            types->field_firsts[result] = first;
            types->field_counts[result] = field_count;
            types->result_counts[result] = result_count;
            types->call_forms[result] = call_form;
            p->slots[slot] = result + 1;
            p->used[p->used_count++] = slot;
            *created = true;
        } else if (!found) {
            speculation_fail();
        }
    }
    return result;
}

static void intern_grow(Types *types) {
    u32 old_cap = types->intern_capacity;
    if (old_cap >= (1u << 29)) fault_stop(__FILE__, __LINE__, "the interned types passed their bound");
    u32 new_cap = old_cap * 2;
    u32 *old_slots = types->intern_slots;
    u32 *new_slots = ARENA_PUSH_ARRAY(types->arena, u32, new_cap);
    u32 mask = new_cap - 1;
    for (u32 i = 0; i < old_cap; i++) {
        u32 t = old_slots[i];
        if (t == 0) continue;
        u32 h = shape_hash(types, (Type_Kind)types->kinds[t], types->elements[t], types->counts[t], types->bases[t],
                           types->field_firsts[t], types->field_counts[t], types->result_counts[t], types->flags[t], types->call_forms[t]);
        u32 s = h & mask;
        while (new_slots[s] != 0) s = (s + 1) & mask;
        new_slots[s] = t;
    }
    types->intern_slots = new_slots;
    types->intern_capacity = new_cap;
}

static u32 shape_intern(Types *types, Type_Kind kind, u32 element, u64 count, u32 base, u32 first, u32 field_count, u32 result_count, u16 flags, u8 call_form, bool *created) {
    if (!types->frozen && types->intern_count * 2 >= types->intern_capacity) intern_grow(types);
    u32 mask = types->intern_capacity - 1;
    u32 hash = shape_hash(types, kind, element, count, base, first, field_count, result_count, flags, call_form);
    u32 slot = hash & mask;
    u32 result = 0;
    *created = false;
    while (result == 0) {
        u32 held = types->intern_slots[slot];
        if (held == 0 && types->frozen) {
            result = pending_intern(types, hash, kind, element, count, base, first, field_count, result_count, flags, call_form, created);
            break;
        } else if (held == 0) {
            result = type_raw(types, kind, 0, 1, flags);
            types->elements[result] = element;
            types->counts[result] = count;
            types->bases[result] = base;
            types->field_firsts[result] = first;
            types->field_counts[result] = field_count;
            types->result_counts[result] = result_count;
            types->call_forms[result] = call_form;
            types->intern_slots[slot] = result;
            types->intern_count++;
            *created = true;
        } else if (shape_equal(types, held, kind, element, count, base, first, field_count, result_count, flags, call_form)) {
            result = held;
        } else {
            slot = (slot + 1) & mask;
        }
    }
    return result;
}

u32 type_pointer(Types *types, u32 element) {
    bool created;
    u32 result = shape_intern(types, KIND_POINTER, element, 0, 0, 0, 0, 0, 0, 0, &created);
    if (created) {
        types->sizes[result] = 8;
        types->aligns[result] = 8;
    }
    return result;
}

u32 type_pointer_volatile(Types *types, u32 element) {
    bool created;
    u32 result = shape_intern(types, KIND_POINTER, element, 0, 0, 0, 0, 0, TYPE_FLAG_VOLATILE, 0, &created);
    if (created) {
        types->sizes[result] = 8;
        types->aligns[result] = 8;
    }
    return result;
}

u32 type_multi_pointer(Types *types, u32 element) {
    bool created;
    u32 result = shape_intern(types, KIND_MULTI_POINTER, element, 0, 0, 0, 0, 0, 0, 0, &created);
    if (created) {
        types->sizes[result] = 8;
        types->aligns[result] = 8;
    }
    return result;
}

u32 type_multi_pointer_volatile(Types *types, u32 element) {
    bool created;
    u32 result = shape_intern(types, KIND_MULTI_POINTER, element, 0, 0, 0, 0, 0, TYPE_FLAG_VOLATILE, 0, &created);
    if (created) {
        types->sizes[result] = 8;
        types->aligns[result] = 8;
    }
    return result;
}

u32 type_slice(Types *types, u32 element) {
    bool created;
    u32 result = shape_intern(types, KIND_SLICE, element, 0, 0, 0, 0, 0, 0, 0, &created);
    if (created) {
        types->sizes[result] = 16;
        types->aligns[result] = 8;
    }
    return result;
}

u32 type_array(Types *types, u32 element, u64 count, u32 index_type) {
    bool created;
    u32 result = shape_intern(types, KIND_ARRAY, element, count, index_type, 0, 0, 0, 0, 0, &created);
    if (created || (count > 0 && types->sizes[result] == 0 && types->sizes[element] != 0)) {
        types->sizes[result] = types->sizes[element] * count;
        types->aligns[result] = types->aligns[element];
    }
    return result;
}

u32 type_simd(Types *types, u32 element, u64 count) {
    bool created;
    u32 result = shape_intern(types, KIND_SIMD, element, count, 0, 0, 0, 0, 0, 0, &created);
    if (created) {
        types->sizes[result] = types->sizes[element] * count;
        types->aligns[result] = (u32)types->sizes[result];
    }
    return result;
}

u64 soa_field_offset(Types *types, u32 soa, u32 field) {
    u32 element = types->elements[soa];
    u64 count = types->counts[soa];
    u64 offset = 0;
    u64 result = 0;
    for (u32 i = 0; i <= field && i < types->field_counts[element]; i++) {
        u32 type = types->field_types[types->field_firsts[element] + i];
        u64 align = types->aligns[type] == 0 ? 1 : types->aligns[type];
        offset = (offset + align - 1) & ~(align - 1);
        result = offset;
        offset += types->sizes[type] * count;
    }
    return result;
}

u32 type_soa(Types *types, u32 element, u64 count) {
    bool created;
    u32 result = shape_intern(types, KIND_SOA, element, count, 0, 0, 0, 0, 0, 0, &created);
    if (created || (types->sizes[result] == 0 && types->sizes[element] != 0)) {
        u32 fields = types->field_counts[element];
        u32 align = 1;
        u64 end = 0;
        for (u32 i = 0; i < fields; i++) {
            u32 type = types->field_types[types->field_firsts[element] + i];
            if (types->aligns[type] > align) align = types->aligns[type];
        }
        if (fields > 0) {
            u32 last = types->field_types[types->field_firsts[element] + fields - 1];
            end = soa_field_offset(types, result, fields - 1) + types->sizes[last] * count;
        }
        types->aligns[result] = align;
        types->sizes[result] = (end + align - 1) & ~((u64)align - 1);
    }
    return result;
}

u32 type_soa_slice(Types *types, u32 element) {
    bool created;
    // The count 0 marks the slice: a #soa array has a count of 1 or more.
    u32 result = shape_intern(types, KIND_SOA, element, 0, 0, 0, 0, 0, 0, 0, &created);
    if (created || (types->sizes[result] == 8 && types->field_counts[element] > 0)) {
        types->sizes[result] = 8 * ((u64)types->field_counts[element] + 1);
        types->aligns[result] = 8;
    }
    return result;
}

u32 type_bit_set(Types *types, u32 element, u32 backing, u64 lowest, u64 bits) {
    bool created;
    u32 result = shape_intern(types, KIND_BIT_SET, element, lowest, backing, 0, 0, 0, 0, 0, &created);
    if (created) {
        u32 size = backing != 0 ? (u32)types->sizes[backing] : bits <= 8 ? 1 : bits <= 16 ? 2 : bits <= 32 ? 4 : bits <= 64 ? 8 : 16;
        types->sizes[result] = size;
        types->aligns[result] = size;
    }
    return result;
}

// The pending fields that an equal shape made useless go back to the range.
static void pending_fields_back(Types *types, u32 first_field, u32 count, bool created) {
    Types_Pending *pending = types->frozen ? pending_of() : NULL;
    if (pending != NULL && !created && first_field + count == pending->field_next) pending->field_next = first_field;
}

u32 type_procedure(Types *types, u32 first_field, u32 parameter_count, u32 result_count, u8 flags, u8 call_form) {
    bool created;
    u32 result = shape_intern(types, KIND_PROCEDURE, 0, 0, 0, first_field, parameter_count, result_count, flags, call_form, &created);
    if (created) {
        types->sizes[result] = 8;
        types->aligns[result] = 8;
    }
    // An equal shape exists: the new fields are not needed.
    if (!created && !types->frozen && first_field + parameter_count + result_count == types->field_count) types->field_count = first_field;
    pending_fields_back(types, first_field, parameter_count + result_count, created);
    return result;
}

// A tuple names fields that a procedure type or another tuple holds: an
// equal shape gives them back to no one, as they stay the fields of their owner.
u32 type_tuple(Types *types, u32 first_field, u32 count) {
    bool created;
    u32 result = shape_intern(types, KIND_TUPLE, 0, 0, 0, first_field, count, 0, 0, 0, &created);
    return result;
}

u32 type_struct(Types *types, u32 first_field, u32 field_count, u8 flags, u32 align_override) {
    bool created;
    u32 result = shape_intern(types, KIND_STRUCT, 0, align_override, 0, first_field, field_count, 0, flags, 0, &created);
    if (created) type_layout_struct(types, result, align_override);
    if (!created && !types->frozen && first_field + field_count == types->field_count) types->field_count = first_field;
    pending_fields_back(types, first_field, field_count, created);
    return result;
}

u32 type_new(Types *types, Type_Kind kind) {
    u32 result = type_raw(types, kind, 0, 1, 0);
    types->field_firsts[result] = types->field_count;
    return result;
}

u32 type_distinct(Types *types, u32 of) {
    u32 result = type_raw(types, (Type_Kind)types->kinds[of], types->sizes[of], types->aligns[of], types->flags[of]);
    types->call_forms[result] = types->call_forms[of];
    types->elements[result] = types->elements[of];
    types->counts[result] = types->counts[of];
    types->bases[result] = types->bases[of];
    types->distinct_of[result] = of;
    types->field_firsts[result] = types->field_firsts[of];
    types->field_counts[result] = types->field_counts[of];
    types->result_counts[result] = types->result_counts[of];
    return result;
}

u32 type_field_add(Types *types, Text name, u32 type) {
    u32 result;
    Types_Pending *pending = types->frozen ? pending_of() : NULL;
    if (pending != NULL && pending->field_next < pending->field_limit) {
        // A field of a pending procedure or tuple type, in the range of the thread.
        result = pending->field_next++;
    } else if (types->frozen) {
        speculation_fail();
        result = types->field_capacity - TYPES_TRASH_FIELDS;
    } else {
        if (types->field_count == types->field_capacity - TYPES_TRASH_FIELDS) fault_stop(__FILE__, __LINE__, "the fields passed their bound");
        result = types->field_count++;
    }
    types->field_names[result] = name;
    types->field_types[result] = type;
    types->field_offsets[result] = 0;
    types->field_flags[result] = 0;
    types->field_nodes[result] = 0;
    types->field_values[result] = int128_from_u64(0);
    return result;
}

void type_layout_struct(Types *types, u32 type, u32 align_override) {
    bool packed = (types->flags[type] & TYPE_FLAG_PACKED) != 0;
    bool raw_union = (types->flags[type] & TYPE_FLAG_RAW_UNION) != 0;
    u64 offset = 0;
    u64 size = 0;
    u32 align = 1;
    u32 first = types->field_firsts[type];
    for (u32 i = 0; i < types->field_counts[type]; i++) {
        u32 field_type = types->field_types[first + i];
        u32 field_align = packed ? 1 : types->aligns[field_type];
        if (field_align > align) align = field_align;
        if (raw_union) {
            types->field_offsets[first + i] = 0;
            if (types->sizes[field_type] > size) size = types->sizes[field_type];
        } else {
            offset = align_forward(offset, field_align);
            types->field_offsets[first + i] = offset;
            offset += types->sizes[field_type];
            size = offset;
        }
    }
    if (align_override != 0) align = align_override;
    types->aligns[type] = align;
    types->sizes[type] = align_forward(size, align);
}

void type_layout_union(Types *types, u32 type, u32 align_override) {
    // The layout of Odin: the data of the largest variant at the offset 0,
    // then the tag, the smallest unsigned integer that counts the variants
    // and the nil value. A #no_nil union with one variant has no tag.
    u64 data_size = 0;
    u32 align = 1;
    u32 first = types->field_firsts[type];
    u32 variants = types->field_counts[type];
    for (u32 i = 0; i < variants; i++) {
        u32 variant = types->field_types[first + i];
        if (types->sizes[variant] > data_size) data_size = types->sizes[variant];
        if (types->aligns[variant] > align) align = types->aligns[variant];
    }
    bool no_nil = (types->flags[type] & TYPE_FLAG_NO_NIL) != 0;
    u64 tag_values = variants + (no_nil ? 0 : 1);
    u32 tag_size = 0;
    // A union of one pointer needs no tag either: nil is its nil, as in Odin.
    Type_Kind only = variants == 1 ? (Type_Kind)types->kinds[types->field_types[first]] : KIND_INVALID;
    bool nil_tag = !no_nil && (only == KIND_POINTER || only == KIND_MULTI_POINTER || only == KIND_RAWPTR || only == KIND_CSTRING || only == KIND_PROCEDURE);
    if (nil_tag) types->flags[type] |= TYPE_FLAG_NIL_TAG;
    if (!(no_nil && variants == 1) && !nil_tag && variants > 0) tag_size = tag_values <= 0xFF ? 1 : tag_values <= 0xFFFF ? 2 : 4;
    if (tag_size > align) align = tag_size;
    if (align_override != 0) align = align_override;
    u64 tag_offset = tag_size == 0 ? data_size : align_forward(data_size, tag_size);
    types->counts[type] = tag_offset;
    types->bases[type] = tag_size == 1 ? TYPE_U8 : tag_size == 2 ? TYPE_U16 : tag_size == 4 ? TYPE_U32 : 0;
    types->aligns[type] = align;
    types->sizes[type] = align_forward(tag_offset + tag_size, align);
}

bool type_is_integer(Types *types, u32 type) {
    Type_Kind kind = (Type_Kind)types->kinds[type];
    return kind == KIND_INTEGER || kind == KIND_UNTYPED_INTEGER || kind == KIND_UNTYPED_RUNE;
}

bool type_is_signed(Types *types, u32 type) {
    return (types->flags[type] & TYPE_FLAG_SIGNED) != 0 || types->kinds[type] == KIND_FLOAT || types->kinds[type] == KIND_UNTYPED_FLOAT;
}

bool type_is_float(Types *types, u32 type) {
    return types->kinds[type] == KIND_FLOAT || types->kinds[type] == KIND_UNTYPED_FLOAT;
}

bool type_is_boolean(Types *types, u32 type) {
    return types->kinds[type] == KIND_BOOLEAN || types->kinds[type] == KIND_UNTYPED_BOOLEAN;
}

bool type_is_numeric(Types *types, u32 type) {
    return type_is_integer(types, type) || type_is_float(types, type);
}

// The least member of the enumeration that indexes an enumerated array, or
// 0 for another array: element i of the array holds the member lowest + i.
u64 type_enumerated_lowest(Types *types, u32 array_type) {
    u64 result = 0;
    u32 index_type = types->bases[array_type];
    if (index_type != 0 && types->field_counts[index_type] > 0) {
        bool is_signed = type_is_signed(types, index_type);
        u32 first = types->field_firsts[index_type];
        Int128 least = types->field_values[first];
        for (u32 m = 1; m < types->field_counts[index_type]; m++) {
            if (int128_compare(types->field_values[first + m], least, is_signed) < 0) least = types->field_values[first + m];
        }
        result = least.low;
    }
    return result;
}

bool type_is_untyped(Types *types, u32 type) {
    Type_Kind kind = (Type_Kind)types->kinds[type];
    return kind >= KIND_UNTYPED_INTEGER && kind <= KIND_UNTYPED_NIL;
}

bool type_is_pointer_like(Types *types, u32 type) {
    Type_Kind kind = (Type_Kind)types->kinds[type];
    return kind == KIND_POINTER || kind == KIND_MULTI_POINTER || kind == KIND_RAWPTR || kind == KIND_PROCEDURE || kind == KIND_CSTRING;
}

u32 type_default(Types *types, u32 type) {
    u32 result = type;
    switch ((Type_Kind)types->kinds[type]) {
    case KIND_UNTYPED_INTEGER: result = TYPE_INT; break;
    case KIND_UNTYPED_FLOAT: result = TYPE_F64; break;
    case KIND_UNTYPED_BOOLEAN: result = TYPE_BOOL; break;
    case KIND_UNTYPED_STRING: result = TYPE_STRING; break;
    case KIND_UNTYPED_RUNE: result = TYPE_RUNE; break;
    default: break;
    }
    return result;
}

void type_print(Types *types, u32 type, Output *output) {
    Type_Kind kind = (Type_Kind)types->kinds[type];
    if (types->names[type].count > 0) {
        output_text(output, types->names[type]);
    } else {
        switch (kind) {
        case KIND_POINTER:
            output_c(output, (types->flags[type] & TYPE_FLAG_VOLATILE) ? "^volatile " : "^");
            type_print(types, types->elements[type], output);
            break;
        case KIND_MULTI_POINTER:
            output_c(output, (types->flags[type] & TYPE_FLAG_VOLATILE) ? "[^]volatile " : "[^]");
            type_print(types, types->elements[type], output);
            break;
        case KIND_SLICE:
            output_c(output, "[]");
            type_print(types, types->elements[type], output);
            break;
        case KIND_ARRAY:
            output_c(output, "[");
            if (types->bases[type] != 0) type_print(types, types->bases[type], output);
            else output_u64(output, types->counts[type]);
            output_c(output, "]");
            type_print(types, types->elements[type], output);
            break;
        case KIND_SOA:
            output_c(output, "#soa[");
            if (!(types->counts[type] == 0)) output_u64(output, types->counts[type]);
            output_c(output, "]");
            type_print(types, types->elements[type], output);
            break;
        case KIND_SIMD:
            output_c(output, "#simd[");
            output_u64(output, types->counts[type]);
            output_c(output, "]");
            type_print(types, types->elements[type], output);
            break;
        case KIND_BIT_SET:
            output_c(output, "bit_set[");
            type_print(types, types->elements[type], output);
            output_c(output, "]");
            break;
        case KIND_PROCEDURE:
        case KIND_TUPLE: {
            u32 first = types->field_firsts[type];
            output_c(output, kind == KIND_PROCEDURE ? "proc(" : "(");
            for (u32 i = 0; i < types->field_counts[type]; i++) {
                if (i > 0) output_c(output, ", ");
                type_print(types, types->field_types[first + i], output);
            }
            output_c(output, ")");
            u32 results = types->result_counts[type];
            if (results > 0) {
                output_c(output, " -> ");
                if (results > 1) output_c(output, "(");
                for (u32 i = 0; i < results; i++) {
                    if (i > 0) output_c(output, ", ");
                    type_print(types, types->field_types[first + types->field_counts[type] + i], output);
                }
                if (results > 1) output_c(output, ")");
            }
            break;
        }
        case KIND_STRUCT: {
            output_c(output, "struct");
            if (types->flags[type] & TYPE_FLAG_PACKED) output_c(output, " #packed");
            if (types->flags[type] & TYPE_FLAG_RAW_UNION) output_c(output, " #raw_union");
            if (types->counts[type] != 0) {
                output_c(output, " #align(");
                output_u64(output, types->counts[type]);
                output_c(output, ")");
            }
            output_c(output, " {");
            u32 first = types->field_firsts[type];
            for (u32 i = 0; i < types->field_counts[type]; i++) {
                output_c(output, i == 0 ? " " : ", ");
                output_text(output, types->field_names[first + i]);
                output_c(output, ": ");
                type_print(types, types->field_types[first + i], output);
            }
            output_c(output, types->field_counts[type] > 0 ? " }" : "}");
            break;
        }
        case KIND_UNION: output_c(output, "union"); break;
        case KIND_ENUM: output_c(output, "enum"); break;
        default: output_c(output, "?"); break;
        }
    }
}

void types_pending_join(Types *types, u32 first, u32 end, u32 *map, u32 map_base, u32 map_end) {
    for (u32 t = first; t < end; t++) {
        // The parts of the type, through the pending types before it.
        u32 element = types->elements[t];
        u32 base = types->bases[t];
        if (element >= map_base && element < map_end) element = map[element - map_base];
        if (base >= map_base && base < map_end) base = map[base - map_base];
        u32 count = types->field_counts[t] + types->result_counts[t];
        u32 fields = types->field_firsts[t];
        if (count > 0) {
            fields = types->field_count;
            for (u32 i = 0; i < count; i++) {
                u32 from = types->field_firsts[t] + i;
                u32 field_type = types->field_types[from];
                if (field_type >= map_base && field_type < map_end) field_type = map[field_type - map_base];
                u32 field = type_field_add(types, types->field_names[from], field_type);
                types->field_offsets[field] = types->field_offsets[from];
                types->field_flags[field] = types->field_flags[from];
                types->field_values[field] = types->field_values[from];
                types->field_nodes[field] = types->field_nodes[from];
            }
        }
        bool created;
        u32 result = shape_intern(types, (Type_Kind)types->kinds[t], element, types->counts[t], base, fields, types->field_counts[t], types->result_counts[t],
                                  types->flags[t], types->call_forms[t], &created);
        if (created) {
            types->sizes[result] = types->sizes[t];
            types->aligns[result] = types->aligns[t];
            types->names[result] = types->names[t];
        } else if (count > 0 && fields + count == types->field_count) {
            types->field_count = fields;
        }
        map[t - map_base] = result;
    }
}
