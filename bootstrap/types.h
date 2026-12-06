// The types of a program: one table of arrays, with the structural types
// interned, so two equal shapes have one index and a comparison of types is
// a comparison of integers. The layout of each type is the layout of Odin.
#ifndef FORMULA_TYPES_H
#define FORMULA_TYPES_H

#include "arena.h"
#include "int128.h"
#include "output.h"

typedef enum Type_Kind {
    KIND_INVALID = 0,
    KIND_VOID,             // no value: the result of a procedure with none
    KIND_BOOLEAN,
    KIND_INTEGER,
    KIND_FLOAT,
    KIND_RAWPTR,
    KIND_POINTER,          // element
    KIND_MULTI_POINTER,    // element
    KIND_ARRAY,            // element, count; index_type for an enumerated array
    KIND_SLICE,            // element
    KIND_STRING,
    KIND_CSTRING,
    KIND_STRUCT,           // fields
    KIND_UNION,            // fields: the variants
    KIND_ENUM,             // base: the backing type; fields: the members
    KIND_BIT_SET,          // element; base: the backing type; count: the lowest bit value
    KIND_PROCEDURE,        // fields: parameters, then results
    KIND_SIMD,             // element, count
    KIND_SOA,              // element: a record; count: each field in an array of count values
    KIND_TYPEID,
    KIND_ANY,
    KIND_TUPLE,            // fields: the results of a call with several
    KIND_UNTYPED_INTEGER,
    KIND_UNTYPED_FLOAT,
    KIND_UNTYPED_BOOLEAN,
    KIND_UNTYPED_STRING,
    KIND_UNTYPED_RUNE,
    KIND_UNTYPED_NIL,
    KIND_POLYMORPHIC,      // $T before an instance: name
} Type_Kind;

enum {
    TYPE_FLAG_SIGNED = 1,
    TYPE_FLAG_RUNE = 2,
    TYPE_FLAG_VARIADIC = 4,      // a procedure whose last parameter is ..T
    TYPE_FLAG_DIVERGING = 8,     // a procedure that never returns
    TYPE_FLAG_PACKED = 16,
    TYPE_FLAG_RAW_UNION = 32,
    TYPE_FLAG_NO_NIL = 64,
    TYPE_FLAG_SHARED_NIL = 128,
    TYPE_FLAG_NIL_TAG = 256,     // a union of one pointer: nil is no value, any other pointer the variant
    TYPE_FLAG_VOLATILE = 512,    // ^volatile T or [^]volatile T: every access is volatile
    TYPE_FLAG_ATOMIC = 1024,     // Atomic(T) prelude record: accesses are atomic only
    TYPE_FLAG_BIG_ENDIAN = 2048, // u16be..i64be prelude distinct integers: big-endian byte order
};

// The call forms of a procedure type.
typedef enum Call_Form {
    CALL_FORM_DEFAULT = 0,
    CALL_FORM_CONTEXTLESS = 1,
    CALL_FORM_C = 2,
    CALL_FORM_WIN64 = 3,  // the Microsoft x64 convention: UEFI (src/md/features/language.md, "Procedures")
} Call_Form;

// The types that exist before any declaration, at fixed indexes.
enum {
    TYPE_INVALID = 0,
    TYPE_VOID,
    TYPE_BOOL, TYPE_B8, TYPE_B16, TYPE_B32, TYPE_B64,
    TYPE_I8, TYPE_I16, TYPE_I32, TYPE_I64, TYPE_I128,
    TYPE_U8, TYPE_U16, TYPE_U32, TYPE_U64, TYPE_U128,
    TYPE_INT, TYPE_UINT, TYPE_UINTPTR,
    TYPE_RUNE,
    TYPE_F32, TYPE_F64,
    TYPE_RAWPTR,
    TYPE_STRING,
    TYPE_CSTRING,
    TYPE_TYPEID,
    TYPE_ANY,
    TYPE_UNTYPED_INTEGER,
    TYPE_UNTYPED_FLOAT,
    TYPE_UNTYPED_BOOLEAN,
    TYPE_UNTYPED_STRING,
    TYPE_UNTYPED_RUNE,
    TYPE_UNTYPED_NIL,
    TYPE_BUILTIN_COUNT,
};

typedef struct Types {
    Arena *arena;
    u8 *kinds;
    u16 *flags;
    u8 *call_forms;
    u64 *sizes;
    u32 *aligns;
    u32 *elements;
    u64 *counts;
    u32 *bases;
    u32 *distinct_of;
    u32 *field_firsts;
    u32 *field_counts;   // the parameters of a procedure
    u32 *result_counts;  // the results of a procedure, after its parameters
    Text *names;         // the name of a named type, for diagnostics
    u32 count;
    u32 capacity;

    // The fields of records, unions, enumerations, procedures and tuples.
    Text *field_names;
    Text *field_tags;
    u32 *field_types;
    u64 *field_offsets;
    u32 *field_flags;
    Int128 *field_values; // the value of a member of an enumeration
    u32 *field_nodes;     // the node of a default value, or 0
    u32 field_count;
    u32 field_capacity;

    // The interned structural types: open addressing on a hash of the shape.
    u32 *intern_slots;
    u32 intern_capacity;
    u32 intern_count;
    // The speculative check of bodies runs: a new type or a new field fails the
    // speculation of its thread and gives the last type or the last fields,
    // which nothing reads.
    bool frozen;
    // True when TARGET_OS is Windows, so CALL_FORM_C uses Win64 ABI rules.
    bool target_windows;
} Types;

static inline bool type_call_is_win64(const Types *types, u32 procedure_type) {
    u8 form = types->call_forms[procedure_type];
    return form == CALL_FORM_WIN64 || (form == CALL_FORM_C && types->target_windows);
}

static inline bool type_call_is_sysv_c(const Types *types, u32 procedure_type) {
    return types->call_forms[procedure_type] == CALL_FORM_C && !types->target_windows;
}

// The structural types that a speculative check makes on a thread
// (src/md/infrastructure/units.md, layer 1): ranges of the arrays of the
// types and of the fields that the thread owns, and an intern table of the
// unit, which each unit clears. A named type (a record, a union, an
// enumeration, a distinct type) still fails the speculation.
typedef struct Types_Pending {
    u32 type_next;
    u32 type_limit;
    u32 field_next;
    u32 field_limit;
    u32 *slots;        // the pending type + 1, by the hash of its shape
    u32 capacity;
    u32 *used;         // the slots that the unit filled
    u32 used_count;
} Types_Pending;

// The pending tables of the calling thread, or NULL.
void types_pending_select(Types_Pending *pending);
// Where the next field of type_field_add goes: the end of the fields, or the
// next pending field in a speculation. The first field of a list of fields.
u32 type_fields_next(Types *types);
// The intern table of a new unit, empty.
void types_pending_unit(Types_Pending *pending);
// The pending types first to end, in their order, into the shared table:
// map[t - map_base] takes the final index of each. A pending type reads
// only shared types and pending types before it.
void types_pending_join(Types *types, u32 first, u32 end, u32 *map, u32 map_base, u32 map_end);

// The bound of the types and of the fields comes from the count of nodes:
// each node makes a few of each at most.
bool types_create(Types *types, Arena *arena, u32 node_count);

// The structural types: the same shape gives the same index.
u32 type_pointer(Types *types, u32 element);
u32 type_pointer_volatile(Types *types, u32 element);
u32 type_multi_pointer(Types *types, u32 element);
u32 type_multi_pointer_volatile(Types *types, u32 element);
u32 type_slice(Types *types, u32 element);
u32 type_array(Types *types, u32 element, u64 count, u32 index_type);
u32 type_simd(Types *types, u32 element, u64 count);
// #soa[N]T: the arrays of the fields of T, one after the other.
u32 type_soa(Types *types, u32 element, u64 count);
// The offset of the array of the field (an index from 0 in T) in a #soa value.
u64 soa_field_offset(Types *types, u32 soa, u32 field);
// #soa[]T: the layout of Odin, one [^]F for each field F of T, then len: int.
u32 type_soa_slice(Types *types, u32 element);
u32 type_bit_set(Types *types, u32 element, u32 backing, u64 lowest, u64 bits);
// A procedure type or a tuple from fields that the caller added with
// type_field_add: the shape is interned, and the fields of an equal shape
// that exists are reused.
u32 type_procedure(Types *types, u32 first_field, u32 parameter_count, u32 result_count, u8 flags, u8 call_form);
u32 type_tuple(Types *types, u32 first_field, u32 count);
// An unnamed record type, interned by its fields, flags (#packed, #raw_union,
// using) and #align override. Named records use type_new and remain nominal.
u32 type_struct(Types *types, u32 first_field, u32 field_count, u8 flags, u32 align_override);

// A type with a name of its own: a record, a union, an enumeration, a
// distinct type. Each call gives a new type; the caller fills its fields.
u32 type_new(Types *types, Type_Kind kind);
// A distinct copy of a type, with its layout.
u32 type_distinct(Types *types, u32 of);
u32 type_field_add(Types *types, Text name, u32 type);

// The layout of a record or a union, by the rules of Odin. Its fields have
// their types. Gives false when a field has no size yet.
void type_layout_struct(Types *types, u32 type, u32 align_override);
void type_layout_union(Types *types, u32 type, u32 align_override);

bool type_is_integer(Types *types, u32 type);
bool type_is_signed(Types *types, u32 type);
bool type_is_float(Types *types, u32 type);
bool type_is_boolean(Types *types, u32 type);
bool type_is_numeric(Types *types, u32 type);
bool type_is_untyped(Types *types, u32 type);
u64 type_enumerated_lowest(Types *types, u32 array_type);
bool type_is_pointer_like(Types *types, u32 type);
// The type that an untyped constant takes with no other type: int, f64, bool, string, rune.
u32 type_default(Types *types, u32 type);

void type_print(Types *types, u32 type, Output *output);

#endif
