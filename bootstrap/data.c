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

bool data_global_is_zero(Program *program, u32 entity) {
    Source *s = &program->source;
    Entities *e = &program->entities;
    bool result = false;
    bool is_rodata = e->kinds[entity] == ENTITY_CONSTANT || (e->flags[entity] & ENTITY_RODATA) != 0;
    if (!is_rodata) {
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

bool data_image(Arena *arena, Program *program) {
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
