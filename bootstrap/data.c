#include "data.h"

static Arena *section_arena(Program *program, Section section) {
    return section == SECTION_RODATA ? &program->rodata : &program->data;
}

void data_create(Arena *arena, Program *program) {
    if (!arena_create(&program->rodata, (u64)1 << 32) || !arena_create(&program->data, (u64)1 << 32)) {
        fault_stop(__FILE__, __LINE__, "the system refused to reserve the data");
    }
    program->lists = arena;
    program->string_capacity = 1024;
    program->string_slots = ARENA_PUSH_ARRAY(arena, u32, program->string_capacity);
    program->strings = (U32_Array){0};
    program->data_pointers = (U32_Array){0};
    program->code_references = (U32_Array){0};
    program->rebases = (U32_Array){0};
    u32_array_push(arena, &program->strings, 0);
    u32_array_push(arena, &program->strings, 0);
    // One word for each entity: its offset + 1, or 0 before its first use.
    program->global_offsets = ARENA_PUSH_ARRAY(arena, u64, program->entities.capacity + 1);
    program->global_placed = (U32_Array){0};
}

u64 data_reserve(Program *program, Section section, u64 size, u32 align) {
    Arena *a = section_arena(program, section);
    u8 *memory = arena_push(a, size == 0 ? 1 : size, align == 0 ? 1 : align);
    u64 result = (u64)(memory - a->base);
    return result;
}

void data_pointer(Program *program, Section section, u64 offset, Section target, u64 target_offset) {
    Arena *lists = program->lists;
    // The word holds the address of the interpreter until the image replaces it.
    u64 address = target == SECTION_PROCEDURE ? VIRTUAL_CODE + target_offset * 16 : (target == SECTION_RODATA ? VIRTUAL_RODATA : VIRTUAL_DATA) + target_offset;
    memcpy(section_arena(program, section)->base + offset, &address, 8);
    u32_array_push(lists, &program->data_pointers, section);
    u32_array_push(lists, &program->data_pointers, (u32)offset);
    u32_array_push(lists, &program->data_pointers, target);
    u32_array_push(lists, &program->data_pointers, (u32)target_offset);
}

u64 data_string_bytes(Program *program, Text bytes) {
    // The interned strings: open addressing on the hash of the bytes. A slot
    // holds the index of the string + 1.
    if ((program->strings.count / 2) * 2 >= program->string_capacity) {
        u32 capacity = program->string_capacity * 2;
        u32 *slots = ARENA_PUSH_ARRAY(program->lists, u32, capacity);
        for (u32 i = 1; i < program->strings.count / 2; i++) {
            u32 offset = program->strings.items[2 * i];
            u32 count = program->strings.items[2 * i + 1];
            u32 slot = text_hash((Text){program->rodata.base + offset, count}) & (capacity - 1);
            while (slots[slot] != 0) slot = (slot + 1) & (capacity - 1);
            slots[slot] = i;
        }
        program->string_slots = slots;
        program->string_capacity = capacity;
    }
    u32 mask = program->string_capacity - 1;
    u32 slot = text_hash(bytes) & mask;
    u64 result = 0;
    bool found = false;
    while (!found && program->string_slots[slot] != 0) {
        u32 index = program->string_slots[slot];
        u32 offset = program->strings.items[2 * index];
        u32 count = program->strings.items[2 * index + 1];
        if (count == bytes.count && memcmp(program->rodata.base + offset, bytes.bytes, count) == 0) {
            result = offset;
            found = true;
        } else {
            slot = (slot + 1) & mask;
        }
    }
    if (!found) {
        // The bytes, then a 0, so a cstring of the same bytes is the same offset.
        result = data_reserve(program, SECTION_RODATA, bytes.count + 1, 1);
        memcpy(program->rodata.base + result, bytes.bytes, bytes.count);
        u32 index = program->strings.count / 2;
        u32_array_push(program->lists, &program->strings, (u32)result);
        u32_array_push(program->lists, &program->strings, (u32)bytes.count);
        program->string_slots[slot] = index;
    }
    return result;
}

// The value node of a constant aggregate, through the names of constants and
// the constant indexes of arrays; 0 for an element that its literal leaves out.
static u32 constant_value(Program *program, u32 node) {
    Source *s = &program->source;
    Constants *k = &program->constants;
    Entities *e = &program->entities;
    u32 result = node;
    bool scalar = node == 0 || program->node_modes[node] == MODE_CONSTANT;
    if (!scalar && node_names_entity(program, node) && e->kinds[program->node_entities[node]] == ENTITY_CONSTANT) {
        u32 entity = program->node_entities[node];
        u32 values = record_field(s, s->node_a[e->nodes[entity]], 3);
        u32 value = list_items(s, values)[e->value_indexes[entity]];
        while (s->node_kinds[value] == NODE_TAGGED) value = s->node_a[value];
        result = constant_value(program, value);
    } else if (!scalar && s->node_kinds[node] == NODE_INDEX) {
        u32 base = constant_value(program, s->node_a[node]);
        // The keys and the index of an enumerated array count from its least member.
        u64 lowest = type_enumerated_lowest(&program->types, program->node_types[s->node_a[node]]);
        u64 wanted = k->integers[program->node_constants[s->node_b[node]]].low - lowest;
        u32 found = 0;
        if (base != 0 && s->node_kinds[base] == NODE_COMPOUND) {
            u32 elements = s->node_b[base];
            u64 next = 0;
            for (u32 i = 0; i < list_count(s, elements); i++) {
                u32 item = list_items(s, elements)[i];
                bool named = s->node_kinds[item] == NODE_FIELD_VALUE;
                if (named) next = k->integers[program->node_constants[s->node_a[item]]].low - lowest;
                if (next == wanted) found = named ? s->node_b[item] : item;
                next++;
            }
        }
        result = constant_value(program, found);
    } else if (!scalar && s->node_kinds[node] == NODE_CAST && s->token_kinds[s->node_tokens[node]] == TOKEN_TRANSMUTE) {
        result = constant_value(program, s->node_b[node]);
    }
    return result;
}

void data_write(Program *program, Section section, u64 offset, u32 type, u32 node) {
    Source *s = &program->source;
    Types *types = &program->types;
    Constants *k = &program->constants;
    node = constant_value(program, node);
    u8 *at = section_arena(program, section)->base + offset;
    u32 named = node != 0 && node_names_entity(program, node) ? program->node_entities[node] : 0xFFFFFFFFu;
    Entity_Kind named_kind = named != 0xFFFFFFFFu ? (Entity_Kind)program->entities.kinds[named] : ENTITY_NONE;
    if (node == 0 || named_kind == ENTITY_NIL || program->node_types[node] == TYPE_UNTYPED_NIL) {
        // Zero, or nil: the bytes are zero already.
    } else if (types->kinds[type] == KIND_UNION && types->kinds[program->node_types[node]] != KIND_UNION) {
        u32 from = program->node_types[node];
        data_write(program, section, offset, from, node);
        if (types->bases[type] != 0) {
            u64 tag = 0;
            u32 first = types->field_firsts[type];
            u32 count = types->field_counts[type];
            bool no_nil = (types->flags[type] & TYPE_FLAG_NO_NIL) != 0;
            for (u32 i = 0; i < count; i++) {
                if (types->field_types[first + i] == from) {
                    tag = no_nil ? i : i + 1;
                    break;
                }
            }
            u8 *tag_at = section_arena(program, section)->base + offset + types->counts[type];
            for (u64 b = 0; b < types->bases[type] && b < 8; b++) tag_at[b] = (u8)(tag >> (8 * b));
        }
    } else if (named_kind == ENTITY_PROCEDURE) {
        // The address of a procedure: the image gives its place.
        data_pointer(program, section, offset, SECTION_PROCEDURE, named_procedure(program, node));
    } else if (s->node_kinds[node] == NODE_PROCEDURE) {
        u32 procedure = NO_PROCEDURE;
        for (u32 p = 0; p < program->procedure_count; p++) {
            if (program->procedure_nodes[p] == node) procedure = p;
        }
        if (procedure != NO_PROCEDURE) data_pointer(program, section, offset, SECTION_PROCEDURE, procedure);
    } else if (program->node_modes[node] == MODE_CONSTANT) {
        u32 constant = program->node_constants[node];
        Type_Kind kind = (Type_Kind)types->kinds[type];
        if (k->kinds[constant] == CONSTANT_BYTES) {
            memcpy(at, k->strings[constant].bytes, k->strings[constant].count);
        } else if (k->kinds[constant] == CONSTANT_STRING) {
            Text bytes = k->strings[constant];
            u64 data = data_string_bytes(program, bytes);
            data_pointer(program, section, offset, SECTION_RODATA, data);
            if (kind == KIND_STRING || kind == KIND_SLICE) {
                // A slice from #load(name, []T) counts its elements.
                u64 count = kind == KIND_SLICE ? bytes.count / types->sizes[types->elements[type]] : bytes.count;
                memcpy(at + 8, &count, 8);
            }
        } else if (k->kinds[constant] == CONSTANT_FLOAT) {
            double value = k->floats[constant];
            if (types->sizes[type] == 4) {
                float narrow = (float)value;
                memcpy(at, &narrow, 4);
            } else {
                memcpy(at, &value, 8);
            }
        } else {
            Int128 value = k->integers[constant];
            u64 size = types->sizes[type];
            for (u64 b = 0; b < size && b < 16; b++) at[b] = (u8)((b < 8 ? value.low >> (8 * b) : value.high >> (8 * (b - 8))));
        }
    } else if (s->node_kinds[node] == NODE_ADDRESS) {
        u32 target = s->node_a[node];
        if (s->node_kinds[target] == NODE_COMPOUND) {
            u32 elem_type = program->node_types[target];
            u64 elem_off = data_reserve(program, section, types->sizes[elem_type], types->aligns[elem_type]);
            data_write(program, section, elem_off, elem_type, target);
            data_pointer(program, section, offset, section, elem_off);
        } else if (node_names_entity(program, target)) {
            u32 entity = program->node_entities[target];
            Section target_sec = (program->entities.kinds[entity] == ENTITY_CONSTANT || (program->entities.flags[entity] & ENTITY_RODATA)) ? SECTION_RODATA : SECTION_DATA;
            u64 target_off = data_global(program, entity);
            data_pointer(program, section, offset, target_sec, target_off);
        }
    } else if (s->node_kinds[node] == NODE_COMPOUND && types->kinds[type] == KIND_SLICE) {
        // A slice literal of the file: its elements in an array of the same
        // section, then the address and the length of that array.
        u32 elements = s->node_b[node];
        u32 element = types->elements[type];
        u64 size = types->sizes[element];
        u64 length = 0;
        u64 next = 0;
        for (u32 i = 0; i < list_count(s, elements); i++) {
            u32 item = list_items(s, elements)[i];
            if (s->node_kinds[item] == NODE_FIELD_VALUE) next = k->integers[program->node_constants[s->node_a[item]]].low;
            next++;
            if (next > length) length = next;
        }
        if (length > 0) {
            u64 array = data_reserve(program, section, size * length, types->aligns[element]);
            next = 0;
            for (u32 i = 0; i < list_count(s, elements); i++) {
                u32 item = list_items(s, elements)[i];
                bool named = s->node_kinds[item] == NODE_FIELD_VALUE;
                if (named) next = k->integers[program->node_constants[s->node_a[item]]].low;
                data_write(program, section, array + next * size, element, named ? s->node_b[item] : item);
                next++;
            }
            data_pointer(program, section, offset, section, array);
            // The place of the slice, after the reserve of its array.
            u8 *place = section_arena(program, section)->base + offset;
            memcpy(place + 8, &length, 8);
        }
    } else if (s->node_kinds[node] == NODE_COMPOUND) {
        u32 elements = s->node_b[node];
        u64 next = 0;
        for (u32 i = 0; i < list_count(s, elements); i++) {
            u32 item = list_items(s, elements)[i];
            bool named = s->node_kinds[item] == NODE_FIELD_VALUE;
            u32 value = named ? s->node_b[item] : item;
            if (types->kinds[type] == KIND_STRUCT) {
                u32 field = named ? program->node_entities[item] : types->field_firsts[type] + i;
                data_write(program, section, offset + types->field_offsets[field], types->field_types[field], value);
            } else {
                // The key of an enumerated array counts from its least member.
                if (named) next = k->integers[program->node_constants[s->node_a[item]]].low - type_enumerated_lowest(types, type);
                u32 element = types->elements[type];
                data_write(program, section, offset + next * types->sizes[element], element, value);
                next++;
            }
        }
    }
}

static bool data_node_is_zero(Program *program, u32 type, u32 node) {
    Source *s = &program->source;
    Types *types = &program->types;
    Constants *k = &program->constants;
    bool result = true;
    node = constant_value(program, node);
    u32 named = node != 0 && node_names_entity(program, node) ? program->node_entities[node] : 0xFFFFFFFFu;
    Entity_Kind named_kind = named != 0xFFFFFFFFu ? (Entity_Kind)program->entities.kinds[named] : ENTITY_NONE;
    if (node == 0 || named_kind == ENTITY_NIL || program->node_types[node] == TYPE_UNTYPED_NIL) {
        result = true;
    } else if (types->kinds[type] == KIND_UNION && types->kinds[program->node_types[node]] != KIND_UNION) {
        result = false;
    } else if (named_kind == ENTITY_PROCEDURE) {
        result = false;
    } else if (s->node_kinds[node] == NODE_PROCEDURE) {
        for (u32 p = 0; p < program->procedure_count; p++) {
            if (program->procedure_nodes[p] == node) result = false;
        }
    } else if (program->node_modes[node] == MODE_CONSTANT) {
        u32 constant = program->node_constants[node];
        if (k->kinds[constant] == CONSTANT_BYTES) {
            Text bytes = k->strings[constant];
            for (u64 b = 0; b < bytes.count; b++) {
                if (bytes.bytes[b] != 0) {
                    result = false;
                    break;
                }
            }
        } else if (k->kinds[constant] == CONSTANT_STRING) {
            // Even an empty string literal emits a data_pointer rebase to rodata.
            result = false;
        } else if (k->kinds[constant] == CONSTANT_FLOAT) {
            double value = k->floats[constant];
            if (types->sizes[type] == 4) {
                float narrow = (float)value;
                u32 bits = 0;
                memcpy(&bits, &narrow, 4);
                result = bits == 0;
            } else {
                u64 bits = 0;
                memcpy(&bits, &value, 8);
                result = bits == 0;
            }
        } else {
            Int128 value = k->integers[constant];
            u64 size = types->sizes[type];
            for (u64 b = 0; b < size && b < 16; b++) {
                u8 byte = (u8)(b < 8 ? value.low >> (8 * b) : value.high >> (8 * (b - 8)));
                if (byte != 0) {
                    result = false;
                    break;
                }
            }
        }
    } else if (s->node_kinds[node] == NODE_ADDRESS) {
        result = false;
    } else if (s->node_kinds[node] == NODE_COMPOUND && types->kinds[type] == KIND_SLICE) {
        u32 elements = s->node_b[node];
        u64 length = 0;
        u64 next = 0;
        for (u32 i = 0; i < list_count(s, elements); i++) {
            u32 item = list_items(s, elements)[i];
            if (s->node_kinds[item] == NODE_FIELD_VALUE) next = k->integers[program->node_constants[s->node_a[item]]].low;
            next++;
            if (next > length) length = next;
        }
        // Any non-empty slice literal writes a backing array pointer and length.
        result = length == 0;
    } else if (s->node_kinds[node] == NODE_COMPOUND) {
        u32 elements = s->node_b[node];
        for (u32 i = 0; i < list_count(s, elements); i++) {
            u32 item = list_items(s, elements)[i];
            bool is_named = s->node_kinds[item] == NODE_FIELD_VALUE;
            u32 value = is_named ? s->node_b[item] : item;
            u32 child_type = types->elements[type];
            if (types->kinds[type] == KIND_STRUCT) {
                u32 field = is_named ? program->node_entities[item] : types->field_firsts[type] + i;
                child_type = types->field_types[field];
            }
            if (!data_node_is_zero(program, child_type, value)) {
                result = false;
                break;
            }
        }
    }
    return result;
}

static bool entity_is_reflect_rtti_table(Program *program, u32 entity) {
    Source *s = &program->source;
    Entities *e = &program->entities;
    bool result = false;
    if (e->kinds[entity] == ENTITY_VARIABLE && e->nodes[entity] != 0 && text_equal(e->names[entity], TEXT("__compiler_type_infos"))) {
        u32 file = file_of_node(s, e->nodes[entity]);
        u32 mod = s->file_modules[file];
        if (text_equal(s->module_names[mod], TEXT("reflect"))) result = true;
    }
    return result;
}

bool data_global_is_zero(Program *program, u32 entity) {
    Source *s = &program->source;
    Entities *e = &program->entities;
    bool result = false;
    bool is_rodata = e->kinds[entity] == ENTITY_CONSTANT || (e->flags[entity] & ENTITY_RODATA) != 0;
    if (!is_rodata && !entity_is_reflect_rtti_table(program, entity)) {
        u32 declaration = e->nodes[entity];
        u32 values = record_field(s, s->node_a[declaration], 3);
        u32 index = e->value_indexes[entity];
        u32 value = index < list_count(s, values) ? list_items(s, values)[index] : 0;
        if (value == 0 || s->node_kinds[value] == NODE_UNDEFINED) {
            result = true;
        } else {
            result = data_node_is_zero(program, e->types[entity], value);
        }
    }
    return result;
}

u64 data_global(Program *program, u32 entity) {
    Source *s = &program->source;
    Types *types = &program->types;
    Entities *e = &program->entities;
    if (program->global_offsets[entity] == 0) {
        // The parallel lowering only reads the places that the generator gave first.
        if (program->data_frozen) fault_stop(__FILE__, __LINE__, "a global has no place before the parallel lowering");
        // A constant in memory gets its bytes in rodata, a variable in data.
        u32 type = e->types[entity];
        Section section = e->kinds[entity] == ENTITY_CONSTANT || (e->flags[entity] & ENTITY_RODATA) ? SECTION_RODATA : SECTION_DATA;
        u64 offset = data_reserve(program, section, types->sizes[type], types->aligns[type]);
        program->global_offsets[entity] = offset + 1;
        u32_array_push(program->lists, &program->global_placed, entity);
        u32 declaration = e->nodes[entity];
        u32 values = record_field(s, s->node_a[declaration], 3);
        u32 index = e->value_indexes[entity];
        u32 value = index < list_count(s, values) ? list_items(s, values)[index] : 0;
        if (value != 0 && s->node_kinds[value] != NODE_UNDEFINED) data_write(program, section, offset, type, value);
    }
    return program->global_offsets[entity] - 1;
}

u64 data_bytes(Program *program, u32 constant, u32 align) {
    Constants *k = &program->constants;
    // The offset + 1 is kept in the integer of the constant.
    if (k->integers[constant].low == 0) {
        Text bytes = k->strings[constant];
        u64 offset = data_reserve(program, SECTION_RODATA, bytes.count, align);
        memcpy(program->rodata.base + offset, bytes.bytes, bytes.count);
        k->integers[constant].low = offset + 1;
    }
    return k->integers[constant].low - 1;
}

void data_context_default(Program *program) {
    Types *types = &program->types;
    u32 context = program->context_type;
    program->context_default_offset = data_reserve(program, SECTION_RODATA, types->sizes[context], types->aligns[context]);
    for (u32 i = 0; i + 1 < program->context_defaults.count; i += 2) {
        u32 field = program->context_defaults.items[i];
        u64 offset = program->context_default_offset + types->field_offsets[field];
        data_write(program, SECTION_RODATA, offset, types->field_types[field], program->context_defaults.items[i + 1]);
    }
}

void data_reset_for_generate(Program *program) {
    arena_reset(&program->rodata);
    arena_reset(&program->data);
    if (program->strings.count > 2) {
        memset(program->string_slots, 0, sizeof(u32) * program->string_capacity);
    }
    program->strings = (U32_Array){0};
    u32_array_push(program->lists, &program->strings, 0);
    u32_array_push(program->lists, &program->strings, 0);
    program->data_pointers = (U32_Array){0};
    program->code_references = (U32_Array){0};
    program->rebases = (U32_Array){0};
    for (u32 i = 0; i < program->global_placed.count; i++) {
        program->global_offsets[program->global_placed.items[i]] = 0;
    }
    program->global_placed.count = 0;
    data_context_default(program);
}

void data_collect_procedures(Program *program, u32 type, u32 node, Arena *arena, U32_Array *out) {
    Source *s = &program->source;
    Types *types = &program->types;
    node = constant_value(program, node);
    u32 named = node != 0 && node_names_entity(program, node) ? program->node_entities[node] : 0xFFFFFFFFu;
    Entity_Kind named_kind = named != 0xFFFFFFFFu ? (Entity_Kind)program->entities.kinds[named] : ENTITY_NONE;
    if (node == 0 || named_kind == ENTITY_NIL || program->node_types[node] == TYPE_UNTYPED_NIL) {
        // Zero or nil.
    } else if (named_kind == ENTITY_PROCEDURE) {
        u32 proc = named_procedure(program, node);
        if (proc != NO_PROCEDURE) u32_array_push(arena, out, proc);
    } else if (s->node_kinds[node] == NODE_PROCEDURE) {
        u32 procedure = NO_PROCEDURE;
        for (u32 p = 0; p < program->procedure_count; p++) {
            if (program->procedure_nodes[p] == node) procedure = p;
        }
        if (procedure != NO_PROCEDURE) u32_array_push(arena, out, procedure);
    } else if (program->node_modes[node] == MODE_CONSTANT) {
        // Scalar/string/bytes constant: no procedure reference.
    } else if (s->node_kinds[node] == NODE_COMPOUND && types->kinds[type] == KIND_SLICE) {
        u32 elements = s->node_b[node];
        u32 element = types->elements[type];
        for (u32 i = 0; i < list_count(s, elements); i++) {
            u32 item = list_items(s, elements)[i];
            bool is_named = s->node_kinds[item] == NODE_FIELD_VALUE;
            data_collect_procedures(program, element, is_named ? s->node_b[item] : item, arena, out);
        }
    } else if (s->node_kinds[node] == NODE_COMPOUND) {
        u32 elements = s->node_b[node];
        for (u32 i = 0; i < list_count(s, elements); i++) {
            u32 item = list_items(s, elements)[i];
            bool is_named = s->node_kinds[item] == NODE_FIELD_VALUE;
            u32 value = is_named ? s->node_b[item] : item;
            if (types->kinds[type] == KIND_STRUCT) {
                u32 field = is_named ? program->node_entities[item] : types->field_firsts[type] + i;
                data_collect_procedures(program, types->field_types[field], value, arena, out);
            } else {
                u32 element = types->elements[type];
                data_collect_procedures(program, element, value, arena, out);
            }
        }
    }
}

// The rebases in increasing order, by four passes of a radix sort on their
// bytes: a writer of a format groups them by page (the base relocations of
// PE, the rebase words of a module).
static void rebases_sort(Arena *arena, u32 *items, u32 count) {
    Temp scratch = scratch_begin(&arena, 1);
    u32 *other = ARENA_PUSH_ARRAY(scratch.arena, u32, count + 1);
    u32 *from = items;
    u32 *to = other;
    for (u32 shift = 0; shift < 32; shift += 8) {
        u32 starts[257];
        for (u32 b = 0; b < 257; b++) starts[b] = 0;
        for (u32 i = 0; i < count; i++) starts[((from[i] >> shift) & 255) + 1]++;
        for (u32 b = 0; b < 256; b++) starts[b + 1] += starts[b];
        for (u32 i = 0; i < count; i++) to[starts[(from[i] >> shift) & 255]++] = from[i];
        u32 *swap = from;
        from = to;
        to = swap;
    }
    // Four passes: the last one wrote items.
    scratch_end(scratch);
}

static u64 page_forward(u64 value) {
    return (value + 4095) & ~(u64)4095;
}

typedef struct Rtti_Layout {
    u64 ti_size;
    u32 ti_align;
    u64 ti_off_size;
    u64 ti_off_align;
    u64 ti_off_id;
    u64 ti_off_var;
    u64 var_tag_off;
    u64 var_tag_size;

    u64 tag_named;
    u64 tag_integer;
    u64 tag_float;
    u64 tag_boolean;
    u64 tag_string;
    u64 tag_enum;
    u64 tag_array;
    u64 tag_slice;
    u64 tag_struct;
    u64 tag_pointer;
    u64 tag_union;
    u64 tag_bit_set;

    u64 named_off_name;
    u64 named_off_base;
    u64 int_off_signed;
    u64 str_off_is_cstring;
    u64 enum_off_base;
    u64 enum_off_names;
    u64 enum_off_values;
    u64 arr_off_elem;
    u64 arr_off_elem_size;
    u64 arr_off_count;
    u64 slice_off_elem;
    u64 slice_off_esize;
    u64 struct_off_types;
    u64 struct_off_names;
    u64 struct_off_offsets;
    u64 struct_off_tags;
    u64 struct_off_count;
    u64 ptr_off_elem;
    u64 union_off_variants;
    u64 union_off_tag_off;
    u64 union_off_tag_type;
    u64 bs_off_elem;
    u64 bs_off_underlying;
    u64 bs_off_lower;
    u64 bs_off_upper;
} Rtti_Layout;

static u32 rtti_find_module_type(Program *program, u32 reflect_mod, Text name) {
    Source *s = &program->source;
    Entities *e = &program->entities;
    u32 result = TYPE_INVALID;
    for (u32 ent = 0; ent < e->count && result == TYPE_INVALID; ent++) {
        if (e->kinds[ent] == ENTITY_TYPE && e->nodes[ent] != 0 && text_equal(e->names[ent], name)) {
            u32 file = file_of_node(s, e->nodes[ent]);
            if (s->file_modules[file] == reflect_mod) result = e->types[ent];
        }
    }
    return result;
}

static bool rtti_field_offset(Types *types, u32 struct_type, Text name, u64 *out_off, u32 *out_type) {
    bool found = false;
    u32 first = types->field_firsts[struct_type];
    u32 count = types->field_counts[struct_type];
    for (u32 i = 0; i < count && !found; i++) {
        if (text_equal(types->field_names[first + i], name)) {
            if (out_off != NULL) *out_off = types->field_offsets[first + i];
            if (out_type != NULL) *out_type = types->field_types[first + i];
            found = true;
        }
    }
    return found;
}

static bool rtti_variant_info(Program *program, u32 reflect_mod, u32 union_type, Text name, u32 *out_type, u64 *out_tag) {
    Types *types = &program->types;
    u32 vtype = rtti_find_module_type(program, reflect_mod, name);
    bool found = false;
    if (vtype != TYPE_INVALID) {
        u32 first = types->field_firsts[union_type];
        u32 count = types->field_counts[union_type];
        bool no_nil = (types->flags[union_type] & TYPE_FLAG_NO_NIL) != 0;
        for (u32 i = 0; i < count && !found; i++) {
            if (types->field_types[first + i] == vtype) {
                *out_type = vtype;
                *out_tag = no_nil ? (u64)i : (u64)(i + 1);
                found = true;
            }
        }
    }
    return found;
}

static bool rtti_resolve_layout(Program *program, u32 reflect_mod, Rtti_Layout *layout) {
    Types *types = &program->types;
    memset(layout, 0, sizeof(*layout));
    u32 ti_type = rtti_find_module_type(program, reflect_mod, TEXT("Type_Info"));
    bool ok = ti_type != TYPE_INVALID && types->kinds[ti_type] == KIND_STRUCT;
    u32 var_type = TYPE_INVALID;
    if (ok) {
        layout->ti_size = types->sizes[ti_type];
        layout->ti_align = types->aligns[ti_type] >= 1 ? types->aligns[ti_type] : 8;
        ok = rtti_field_offset(types, ti_type, TEXT("size"), &layout->ti_off_size, NULL) &&
             rtti_field_offset(types, ti_type, TEXT("align"), &layout->ti_off_align, NULL) &&
             rtti_field_offset(types, ti_type, TEXT("id"), &layout->ti_off_id, NULL) &&
             rtti_field_offset(types, ti_type, TEXT("variant"), &layout->ti_off_var, &var_type);
    }
    if (ok) {
        ok = var_type != TYPE_INVALID && types->kinds[var_type] == KIND_UNION && types->bases[var_type] != 0;
    }
    u32 t_named = 0, t_int = 0, t_flt = 0, t_bool = 0, t_str = 0, t_enum = 0;
    u32 t_arr = 0, t_slice = 0, t_struct = 0, t_ptr = 0, t_union = 0, t_bs = 0;
    if (ok) {
        layout->var_tag_off = types->counts[var_type];
        layout->var_tag_size = types->sizes[types->bases[var_type]];
        ok = rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_Named"), &t_named, &layout->tag_named) &&
             rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_Integer"), &t_int, &layout->tag_integer) &&
             rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_Float"), &t_flt, &layout->tag_float) &&
             rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_Boolean"), &t_bool, &layout->tag_boolean) &&
             rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_String"), &t_str, &layout->tag_string) &&
             rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_Enum"), &t_enum, &layout->tag_enum) &&
             rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_Array"), &t_arr, &layout->tag_array) &&
             rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_Slice"), &t_slice, &layout->tag_slice) &&
             rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_Struct"), &t_struct, &layout->tag_struct) &&
             rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_Pointer"), &t_ptr, &layout->tag_pointer) &&
             rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_Union"), &t_union, &layout->tag_union) &&
             rtti_variant_info(program, reflect_mod, var_type, TEXT("Type_Info_Bit_Set"), &t_bs, &layout->tag_bit_set);
    }
    if (ok) {
        rtti_field_offset(types, t_named, TEXT("name"), &layout->named_off_name, NULL);
        rtti_field_offset(types, t_named, TEXT("base"), &layout->named_off_base, NULL);
        rtti_field_offset(types, t_int, TEXT("signed"), &layout->int_off_signed, NULL);
        rtti_field_offset(types, t_str, TEXT("is_cstring"), &layout->str_off_is_cstring, NULL);
        rtti_field_offset(types, t_enum, TEXT("base"), &layout->enum_off_base, NULL);
        rtti_field_offset(types, t_enum, TEXT("names"), &layout->enum_off_names, NULL);
        rtti_field_offset(types, t_enum, TEXT("values"), &layout->enum_off_values, NULL);
        rtti_field_offset(types, t_arr, TEXT("elem"), &layout->arr_off_elem, NULL);
        rtti_field_offset(types, t_arr, TEXT("elem_size"), &layout->arr_off_elem_size, NULL);
        rtti_field_offset(types, t_arr, TEXT("count"), &layout->arr_off_count, NULL);
        rtti_field_offset(types, t_slice, TEXT("elem"), &layout->slice_off_elem, NULL);
        rtti_field_offset(types, t_slice, TEXT("elem_size"), &layout->slice_off_esize, NULL);
        rtti_field_offset(types, t_struct, TEXT("types"), &layout->struct_off_types, NULL);
        rtti_field_offset(types, t_struct, TEXT("names"), &layout->struct_off_names, NULL);
        rtti_field_offset(types, t_struct, TEXT("offsets"), &layout->struct_off_offsets, NULL);
        rtti_field_offset(types, t_struct, TEXT("tags"), &layout->struct_off_tags, NULL);
        rtti_field_offset(types, t_struct, TEXT("field_count"), &layout->struct_off_count, NULL);
        rtti_field_offset(types, t_ptr, TEXT("elem"), &layout->ptr_off_elem, NULL);
        rtti_field_offset(types, t_union, TEXT("variants"), &layout->union_off_variants, NULL);
        rtti_field_offset(types, t_union, TEXT("tag_offset"), &layout->union_off_tag_off, NULL);
        rtti_field_offset(types, t_union, TEXT("tag_type"), &layout->union_off_tag_type, NULL);
        rtti_field_offset(types, t_bs, TEXT("elem"), &layout->bs_off_elem, NULL);
        rtti_field_offset(types, t_bs, TEXT("underlying"), &layout->bs_off_underlying, NULL);
        rtti_field_offset(types, t_bs, TEXT("lower"), &layout->bs_off_lower, NULL);
        rtti_field_offset(types, t_bs, TEXT("upper"), &layout->bs_off_upper, NULL);
    }
    return ok;
}

static bool rtti_mark_type(u8 *marked, Types *types, u32 tid) {
    bool added = false;
    if (tid > 0 && tid < types->count && !marked[tid]) {
        Type_Kind k = (Type_Kind)types->kinds[tid];
        bool skip = k == KIND_INVALID || k == KIND_VOID || k == KIND_TUPLE || k == KIND_POLYMORPHIC ||
                    k == KIND_UNTYPED_INTEGER || k == KIND_UNTYPED_FLOAT || k == KIND_UNTYPED_BOOLEAN ||
                    k == KIND_UNTYPED_STRING || k == KIND_UNTYPED_RUNE || k == KIND_UNTYPED_NIL;
        if (!skip) {
            marked[tid] = 1;
            added = true;
        }
    }
    return added;
}

static bool rtti_is_named_wrapper(Types *types, u32 tid) {
    Type_Kind k = (Type_Kind)types->kinds[tid];
    bool result = types->distinct_of[tid] == 0 && types->names[tid].count > 0 &&
                  (k == KIND_STRUCT || k == KIND_UNION || k == KIND_ENUM || k == KIND_BIT_SET);
    return result;
}

static void rtti_write_u64(Program *program, u64 offset, u64 value) {
    memcpy(program->rodata.base + offset, &value, 8);
}

static void rtti_write_scalar(Program *program, u64 offset, u64 size, u64 value) {
    if (size >= 1 && size <= 8) memcpy(program->rodata.base + offset, &value, size);
}

static void rtti_write_string(Program *program, u64 offset, Text text) {
    if (text.count > 0) {
        u64 str_off = data_string_bytes(program, text);
        data_pointer(program, SECTION_RODATA, offset, SECTION_RODATA, str_off);
        rtti_write_u64(program, offset + 8, text.count);
    }
}

void data_emit_compiler_rtti(Program *program) {
    Source *s = &program->source;
    Types *types = &program->types;
    Entities *e = &program->entities;
    Constants *k = &program->constants;

    u32 rtti_entity = 0xFFFFFFFFu;
    u32 reflect_mod = 0;
    for (u32 ent = 0; ent < e->count && rtti_entity == 0xFFFFFFFFu; ent++) {
        if (entity_is_reflect_rtti_table(program, ent)) {
            rtti_entity = ent;
            reflect_mod = s->file_modules[file_of_node(s, e->nodes[ent])];
        }
    }
    if (rtti_entity == 0xFFFFFFFFu || program->global_offsets[rtti_entity] == 0) return;

    u64 global_off = program->global_offsets[rtti_entity] - 1;
    u64 existing_len = 0;
    memcpy(&existing_len, program->data.base + global_off + 8, 8);
    if (existing_len != 0) return;

    Rtti_Layout layout;
    if (!rtti_resolve_layout(program, reflect_mod, &layout)) return;

    u32 tc = types->count;
    if (tc <= 1) return;

    Arena *conflicts[1] = {program->lists};
    Temp scratch = scratch_begin(conflicts, 1);
    u8 *marked = ARENA_PUSH_ARRAY(scratch.arena, u8, tc);
    u64 *outer_off = ARENA_PUSH_ARRAY(scratch.arena, u64, tc);
    u64 *inner_off = ARENA_PUSH_ARRAY(scratch.arena, u64, tc);

    // Collect root types from `any` coercions and `typeid` constants across AST nodes, snapshots, and constant entities.
    for (u32 n = 1; n < s->node_count; n++) {
        if (program->node_conversions[n] == TYPE_ANY) {
            rtti_mark_type(marked, types, program->node_types[n]);
        }
        if (program->node_types[n] == TYPE_TYPEID && program->node_modes[n] == MODE_CONSTANT) {
            u64 raw_id = k->integers[program->node_constants[n]].low;
            if (raw_id > 0 && raw_id - 1 < tc) rtti_mark_type(marked, types, (u32)(raw_id - 1));
        }
    }
    for (u32 p = 0; p < program->procedure_count; p++) {
        Snapshot *snap = program->procedure_snapshots[p];
        if (snap == NULL) continue;
        for (u32 i = 0; i < snap->count; i++) {
            if (snap->conversions[i] == TYPE_ANY) {
                rtti_mark_type(marked, types, snap->types[i]);
            }
            if (snap->types[i] == TYPE_TYPEID && snap->modes[i] == MODE_CONSTANT) {
                u64 raw_id = k->integers[snap->constants[i]].low;
                if (raw_id > 0 && raw_id - 1 < tc) rtti_mark_type(marked, types, (u32)(raw_id - 1));
            }
        }
    }
    for (u32 ent = 0; ent < e->count; ent++) {
        if (e->kinds[ent] == ENTITY_CONSTANT && e->types[ent] == TYPE_TYPEID) {
            u64 raw_id = k->integers[e->constants[ent]].low;
            if (raw_id > 0 && raw_id - 1 < tc) rtti_mark_type(marked, types, (u32)(raw_id - 1));
        }
    }

    // Transitive closure over distinct bases, element types, struct fields, union variants, enum/bit_set backings.
    bool progress = true;
    while (progress) {
        progress = false;
        for (u32 tid = 1; tid < tc; tid++) {
            if (!marked[tid]) continue;
            if (types->distinct_of[tid] != 0) {
                if (rtti_mark_type(marked, types, types->distinct_of[tid])) progress = true;
                continue;
            }
            Type_Kind kind = (Type_Kind)types->kinds[tid];
            if (kind == KIND_POINTER || kind == KIND_MULTI_POINTER || kind == KIND_SLICE || kind == KIND_ARRAY || kind == KIND_SIMD) {
                if (rtti_mark_type(marked, types, types->elements[tid])) progress = true;
            } else if (kind == KIND_ENUM) {
                u32 backing = types->bases[tid] != 0 ? types->bases[tid] : TYPE_INT;
                if (rtti_mark_type(marked, types, backing)) progress = true;
            } else if (kind == KIND_STRUCT) {
                u32 first = types->field_firsts[tid];
                u32 count = types->field_counts[tid];
                for (u32 i = 0; i < count; i++) {
                    if (rtti_mark_type(marked, types, types->field_types[first + i])) progress = true;
                }
            } else if (kind == KIND_UNION) {
                u32 first = types->field_firsts[tid];
                u32 count = types->field_counts[tid];
                for (u32 i = 0; i < count; i++) {
                    if (rtti_mark_type(marked, types, types->field_types[first + i])) progress = true;
                }
                if (types->bases[tid] != 0) {
                    if (rtti_mark_type(marked, types, types->bases[tid])) progress = true;
                }
            } else if (kind == KIND_BIT_SET) {
                if (rtti_mark_type(marked, types, types->elements[tid])) progress = true;
                if (types->bases[tid] != 0 && rtti_mark_type(marked, types, types->bases[tid])) progress = true;
            }
        }
    }

    // Pass A: reserve `.rodata` storage for every descriptor so cyclic pointers resolve in Pass B.
    u32 count = 0;
    for (u32 tid = 1; tid < tc; tid++) {
        if (!marked[tid]) continue;
        outer_off[tid] = data_reserve(program, SECTION_RODATA, layout.ti_size, layout.ti_align);
        if (rtti_is_named_wrapper(types, tid)) {
            inner_off[tid] = data_reserve(program, SECTION_RODATA, layout.ti_size, layout.ti_align);
        }
        count++;
    }

    if (count > 0) {
        // Pass B: populate every descriptor and its static arrays.
        for (u32 tid = 1; tid < tc; tid++) {
            if (!marked[tid]) continue;
            u64 out = outer_off[tid];
            u64 align_val = types->aligns[tid] >= 1 ? (u64)types->aligns[tid] : 1;
            u64 type_id_val = (u64)tid + 1;
            rtti_write_u64(program, out + layout.ti_off_size, types->sizes[tid]);
            rtti_write_u64(program, out + layout.ti_off_align, align_val);
            rtti_write_u64(program, out + layout.ti_off_id, type_id_val);

            if (types->distinct_of[tid] != 0) {
                u64 vbase = out + layout.ti_off_var;
                rtti_write_string(program, vbase + layout.named_off_name, types->names[tid]);
                u32 base_tid = types->distinct_of[tid];
                if (base_tid > 0 && base_tid < tc && marked[base_tid]) {
                    data_pointer(program, SECTION_RODATA, vbase + layout.named_off_base, SECTION_RODATA, outer_off[base_tid]);
                }
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_named);
                continue;
            }

            u64 dst = out;
            if (rtti_is_named_wrapper(types, tid)) {
                u64 vbase = out + layout.ti_off_var;
                rtti_write_string(program, vbase + layout.named_off_name, types->names[tid]);
                data_pointer(program, SECTION_RODATA, vbase + layout.named_off_base, SECTION_RODATA, inner_off[tid]);
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_named);

                dst = inner_off[tid];
                rtti_write_u64(program, dst + layout.ti_off_size, types->sizes[tid]);
                rtti_write_u64(program, dst + layout.ti_off_align, align_val);
                rtti_write_u64(program, dst + layout.ti_off_id, type_id_val);
            }

            u64 vbase = dst + layout.ti_off_var;
            Type_Kind kind = (Type_Kind)types->kinds[tid];
            if (kind == KIND_INTEGER) {
                u64 is_signed = (types->flags[tid] & TYPE_FLAG_SIGNED) != 0 ? 1 : 0;
                rtti_write_scalar(program, vbase + layout.int_off_signed, 1, is_signed);
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_integer);
            } else if (kind == KIND_FLOAT) {
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_float);
            } else if (kind == KIND_BOOLEAN) {
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_boolean);
            } else if (kind == KIND_STRING || kind == KIND_CSTRING) {
                rtti_write_scalar(program, vbase + layout.str_off_is_cstring, 1, kind == KIND_CSTRING ? 1 : 0);
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_string);
            } else if (kind == KIND_RAWPTR) {
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_pointer);
            } else if (kind == KIND_POINTER || kind == KIND_MULTI_POINTER) {
                u32 elem = types->elements[tid];
                if (elem > 0 && elem < tc && marked[elem]) {
                    data_pointer(program, SECTION_RODATA, vbase + layout.ptr_off_elem, SECTION_RODATA, outer_off[elem]);
                }
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_pointer);
            } else if (kind == KIND_SLICE) {
                u32 elem = types->elements[tid];
                if (elem > 0 && elem < tc && marked[elem]) {
                    data_pointer(program, SECTION_RODATA, vbase + layout.slice_off_elem, SECTION_RODATA, outer_off[elem]);
                    rtti_write_u64(program, vbase + layout.slice_off_esize, types->sizes[elem]);
                }
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_slice);
            } else if (kind == KIND_ARRAY || kind == KIND_SIMD) {
                u32 elem = types->elements[tid];
                if (elem > 0 && elem < tc && marked[elem]) {
                    data_pointer(program, SECTION_RODATA, vbase + layout.arr_off_elem, SECTION_RODATA, outer_off[elem]);
                    rtti_write_u64(program, vbase + layout.arr_off_elem_size, types->sizes[elem]);
                }
                rtti_write_u64(program, vbase + layout.arr_off_count, types->counts[tid]);
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_array);
            } else if (kind == KIND_ENUM) {
                u32 backing = types->bases[tid] != 0 ? types->bases[tid] : TYPE_INT;
                if (backing > 0 && backing < tc && marked[backing]) {
                    data_pointer(program, SECTION_RODATA, vbase + layout.enum_off_base, SECTION_RODATA, outer_off[backing]);
                }
                u32 mc = types->field_counts[tid];
                u32 first = types->field_firsts[tid];
                if (mc > 0) {
                    u64 names_arr = data_reserve(program, SECTION_RODATA, (u64)mc * 16, 8);
                    u64 vals_arr = data_reserve(program, SECTION_RODATA, (u64)mc * 8, 8);
                    for (u32 ei = 0; ei < mc; ei++) {
                        rtti_write_string(program, names_arr + (u64)ei * 16, types->field_names[first + ei]);
                        rtti_write_u64(program, vals_arr + (u64)ei * 8, types->field_values[first + ei].low);
                    }
                    data_pointer(program, SECTION_RODATA, vbase + layout.enum_off_names, SECTION_RODATA, names_arr);
                    rtti_write_u64(program, vbase + layout.enum_off_names + 8, mc);
                    data_pointer(program, SECTION_RODATA, vbase + layout.enum_off_values, SECTION_RODATA, vals_arr);
                    rtti_write_u64(program, vbase + layout.enum_off_values + 8, mc);
                }
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_enum);
            } else if (kind == KIND_STRUCT) {
                u32 fc = types->field_counts[tid];
                u32 first = types->field_firsts[tid];
                if (fc > 0) {
                    u64 types_arr = data_reserve(program, SECTION_RODATA, (u64)fc * 8, 8);
                    u64 names_arr = data_reserve(program, SECTION_RODATA, (u64)fc * 16, 8);
                    u64 offs_arr = data_reserve(program, SECTION_RODATA, (u64)fc * 8, 8);
                    u64 tags_arr = data_reserve(program, SECTION_RODATA, (u64)fc * 16, 8);
                    for (u32 fi = 0; fi < fc; fi++) {
                        u32 ftid = types->field_types[first + fi];
                        if (ftid > 0 && ftid < tc && marked[ftid]) {
                            data_pointer(program, SECTION_RODATA, types_arr + (u64)fi * 8, SECTION_RODATA, outer_off[ftid]);
                        }
                        rtti_write_string(program, names_arr + (u64)fi * 16, types->field_names[first + fi]);
                        rtti_write_u64(program, offs_arr + (u64)fi * 8, types->field_offsets[first + fi]);
                        rtti_write_string(program, tags_arr + (u64)fi * 16, types->field_tags[first + fi]);
                    }
                    data_pointer(program, SECTION_RODATA, vbase + layout.struct_off_types, SECTION_RODATA, types_arr);
                    rtti_write_u64(program, vbase + layout.struct_off_types + 8, fc);
                    data_pointer(program, SECTION_RODATA, vbase + layout.struct_off_names, SECTION_RODATA, names_arr);
                    rtti_write_u64(program, vbase + layout.struct_off_names + 8, fc);
                    data_pointer(program, SECTION_RODATA, vbase + layout.struct_off_offsets, SECTION_RODATA, offs_arr);
                    rtti_write_u64(program, vbase + layout.struct_off_offsets + 8, fc);
                    data_pointer(program, SECTION_RODATA, vbase + layout.struct_off_tags, SECTION_RODATA, tags_arr);
                    rtti_write_u64(program, vbase + layout.struct_off_tags + 8, fc);
                }
                rtti_write_scalar(program, vbase + layout.struct_off_count, 4, fc);
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_struct);
            } else if (kind == KIND_UNION) {
                u32 vc = types->field_counts[tid];
                u32 first = types->field_firsts[tid];
                if (vc > 0) {
                    u64 vars_arr = data_reserve(program, SECTION_RODATA, (u64)vc * 8, 8);
                    for (u32 vi = 0; vi < vc; vi++) {
                        u32 vtid = types->field_types[first + vi];
                        if (vtid > 0 && vtid < tc && marked[vtid]) {
                            data_pointer(program, SECTION_RODATA, vars_arr + (u64)vi * 8, SECTION_RODATA, outer_off[vtid]);
                        }
                    }
                    data_pointer(program, SECTION_RODATA, vbase + layout.union_off_variants, SECTION_RODATA, vars_arr);
                    rtti_write_u64(program, vbase + layout.union_off_variants + 8, vc);
                }
                rtti_write_u64(program, vbase + layout.union_off_tag_off, types->counts[tid]);
                u32 tag_tid = types->bases[tid];
                if (tag_tid > 0 && tag_tid < tc && marked[tag_tid]) {
                    data_pointer(program, SECTION_RODATA, vbase + layout.union_off_tag_type, SECTION_RODATA, outer_off[tag_tid]);
                }
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_union);
            } else if (kind == KIND_BIT_SET) {
                u32 elem = types->elements[tid];
                if (elem > 0 && elem < tc && marked[elem]) {
                    data_pointer(program, SECTION_RODATA, vbase + layout.bs_off_elem, SECTION_RODATA, outer_off[elem]);
                }
                u32 backing = types->bases[tid];
                if (backing > 0 && backing < tc && marked[backing]) {
                    data_pointer(program, SECTION_RODATA, vbase + layout.bs_off_underlying, SECTION_RODATA, outer_off[backing]);
                }
                i64 low = (i64)types->counts[tid];
                rtti_write_u64(program, vbase + layout.bs_off_lower, (u64)low);
                i64 upper = low + (i64)(types->sizes[tid] * 8) - 1;
                rtti_write_u64(program, vbase + layout.bs_off_upper, (u64)upper);
                rtti_write_scalar(program, vbase + layout.var_tag_off, layout.var_tag_size, layout.tag_bit_set);
            }
        }

        u64 table_off = data_reserve(program, SECTION_RODATA, (u64)count * 8, 8);
        u32 idx = 0;
        for (u32 tid = 1; tid < tc; tid++) {
            if (!marked[tid]) continue;
            data_pointer(program, SECTION_RODATA, table_off + (u64)idx * 8, SECTION_RODATA, outer_off[tid]);
            idx++;
        }
        data_pointer(program, SECTION_DATA, global_off, SECTION_RODATA, table_off);
        u64 count_u64 = (u64)count;
        memcpy(program->data.base + global_off + 8, &count_u64, 8);
    }

    scratch_end(scratch);
}

bool data_image(Arena *arena, Program *program) {
    data_emit_compiler_rtti(program);
    u64 code_size = program->code_size;
    u64 rodata_size = program->rodata.used;
    u64 data_size = program->data.used;
    program->rodata_start = page_forward(code_size);
    program->data_start = program->rodata_start + page_forward(rodata_size);
    program->image_size = program->data_start + page_forward(data_size);
    if (program->image_size == 0) program->image_size = 4096;
    u8 *image = arena_push(arena, program->image_size, 4096);
    memcpy(image, program->code, code_size);
    if (rodata_size > 0) memcpy(image + program->rodata_start, program->rodata.base, rodata_size);
    if (data_size > 0) memcpy(image + program->data_start, program->data.base, data_size);
    u64 starts[3] = {0, program->rodata_start, program->data_start};
    // The pointers inside the data: their place in the image, and a rebase.
    for (u32 i = 0; i + 3 < program->data_pointers.count; i += 4) {
        u32 section = program->data_pointers.items[i];
        u64 place = starts[section] + program->data_pointers.items[i + 1];
        u32 target_section = program->data_pointers.items[i + 2];
        u32 target_offset = program->data_pointers.items[i + 3];
        u64 target = target_section == SECTION_PROCEDURE ? program->code_starts[target_offset] : starts[target_section] + target_offset;
        memcpy(image + place, &target, 8);
        u32_array_push(arena, &program->rebases, (u32)place);
    }
    rebases_sort(arena, program->rebases.items, program->rebases.count);
    // The references of the code: a displacement relative to the next instruction.
    for (u32 i = 0; i + 2 < program->code_references.count; i += 3) {
        u64 place = program->code_references.items[i];
        u64 target = starts[program->code_references.items[i + 1]] + program->code_references.items[i + 2];
        i32 relative = (i32)(target - (place + 4));
        memcpy(image + place, &relative, 4);
    }
    program->image = image;
    program->code = image;
    bool result = program->image_size < ((u64)1 << 31);
    return result;
}
