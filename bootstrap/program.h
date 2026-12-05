// A program through the whole compiler: the source, its types, its
// entities, the facts of the typecheck on each node, and the machine code.
#ifndef FORMULA_PROGRAM_H
#define FORMULA_PROGRAM_H

#include "source.h"
#include "types.h"

typedef enum Entity_Kind {
    ENTITY_NONE = 0,
    ENTITY_CONSTANT,
    ENTITY_TYPE,
    ENTITY_VARIABLE,
    ENTITY_PROCEDURE,
    ENTITY_BUILTIN,
    ENTITY_LABEL,
    ENTITY_NIL,
    ENTITY_MODULE,  // an import: procedures holds the source module
} Entity_Kind;

// The state machine of the resolution of an entity at the level of a file
// (src/md/infrastructure/state_machines.md, "1. The unit").
typedef enum Entity_State {
    ENTITY_UNRESOLVED = 0,
    ENTITY_RESOLVING = 1,
    ENTITY_RESOLVED = 2,
    ENTITY_WAITING = 3,   // its unit waits on a name: a later round resolves it again
} Entity_State;

enum {
    ENTITY_GLOBAL = 1,
    ENTITY_PARAMETER = 2,
    ENTITY_ADDRESS_TAKEN = 4,
    ENTITY_RESULT = 8,     // a named result
    ENTITY_USING = 16,
    ENTITY_READ_ONLY = 32, // a value of a loop or of a switch on a type: it takes no assignment
    ENTITY_POLYMORPHIC = 64, // a procedure with type parameters: each call makes an instance
    ENTITY_GROUP = 128,      // a procedure group proc{a, b}: constants holds its node
    ENTITY_PRIVATE = 256,          // @(private): no other source module sees it
    ENTITY_FILE_PRIVATE = 512,     // @(private="file"): no other file sees it
    ENTITY_EXPORT = 1024,          // @(export): an export of the module
    ENTITY_REQUIRE_RESULTS = 2048, // @(require_results): a call uses its results
    ENTITY_RODATA = 4096,          // @(rodata): a variable of the file in constant data
    ENTITY_ALIAS = 8192,           // a field that using names: value_indexes holds the variable, constants the field
    ENTITY_FORCE_INLINE = 16384,   // #force_inline on a procedure declaration
    ENTITY_FORCE_NO_INLINE = 32768,// #force_no_inline on a procedure declaration
};

// The facts of the nodes of one procedure checked as an instance: one body
// node is checked once for each instance, so each keeps its own facts, and
// the lowering of an instance loads them back.
typedef struct Snapshot {
    u32 first;
    u32 count;
    u32 *types;
    u8 *modes;
    u32 *constants;
    u32 *entities;
    u32 *conversions;
} Snapshot;

typedef enum Builtin {
    BUILTIN_NONE = 0,
    BUILTIN_LEN,
    BUILTIN_CAP,
    BUILTIN_SIZE_OF,
    BUILTIN_ALIGN_OF,
    BUILTIN_OFFSET_OF,
    BUILTIN_TYPE_OF,
    BUILTIN_MIN,
    BUILTIN_MAX,
    BUILTIN_ABS,
    BUILTIN_CLAMP,
    BUILTIN_RAW_DATA,
    BUILTIN_CARD,
    BUILTIN_ASSERT,
    BUILTIN_PANIC,
    BUILTIN_UNREACHABLE,
    BUILTIN_CONTEXT_DEFAULT,
    BUILTIN_ENUM_VALID,
    BUILTIN_TYPEID_OF,
    BUILTIN_READ,
    BUILTIN_WRITE,
    BUILTIN_SELECT,
    BUILTIN_REDUCE,
    BUILTIN_BITS,
    // base:intrinsics
    BUILTIN_TYPE_IS_INTEGER,
    BUILTIN_TYPE_IS_NUMERIC,
    BUILTIN_TYPE_IS_FLOAT,
    BUILTIN_TYPE_IS_UNSIGNED,
    BUILTIN_TYPE_IS_SIGNED,
    BUILTIN_TYPE_IS_BOOLEAN,
    BUILTIN_TYPE_IS_ENUM,
    BUILTIN_TYPE_IS_STRUCT,
    BUILTIN_TYPE_IS_UNION,
    BUILTIN_TYPE_IS_BIT_SET,
    BUILTIN_TYPE_IS_POINTER,
    BUILTIN_TYPE_IS_MULTI_POINTER,
    BUILTIN_TYPE_IS_SLICE,
    BUILTIN_TYPE_IS_ARRAY,
    BUILTIN_TYPE_IS_STRING,
    BUILTIN_TYPE_IS_PROC,
    BUILTIN_TYPE_IS_ORDERED,
    BUILTIN_TYPE_IS_SIMD_VECTOR,
    BUILTIN_TYPE_IS_SIMPLE_COMPARE,
    BUILTIN_TYPE_STRUCT_HAS_IMPLICIT_PADDING,
    BUILTIN_TYPE_PROC_PARAM_COUNT,
    BUILTIN_TYPE_PROC_RETURN_COUNT,
    BUILTIN_TYPE_PROC_PARAM_TYPE,
    BUILTIN_TYPE_ELEM_TYPE,
    BUILTIN_ATOMIC_LOAD,
    BUILTIN_ATOMIC_STORE,
    BUILTIN_ATOMIC_ADD,
    BUILTIN_ATOMIC_SUBTRACT,
    BUILTIN_ATOMIC_AND,
    BUILTIN_ATOMIC_OR,
    BUILTIN_ATOMIC_XOR,
    BUILTIN_ATOMIC_NAND,
    BUILTIN_ATOMIC_EXCHANGE,
    BUILTIN_ATOMIC_CAS,
    BUILTIN_ATOMIC_THREAD_FENCE,
    BUILTIN_ATOMIC_SIGNAL_FENCE,
    BUILTIN_VOLATILE_LOAD,
    BUILTIN_VOLATILE_STORE,
    BUILTIN_READ_CYCLE_COUNTER,
    BUILTIN_CPUID,
    BUILTIN_XGETBV,
    BUILTIN_RDRAND,
    BUILTIN_RDSEED,
    // The instructions of x86-64 that a kernel runs, each one an IR_X86 whose
    // b2 is its distance from BUILTIN_X86_FIRST: keep them in one run.
    BUILTIN_X86_IN_8,
    BUILTIN_X86_IN_16,
    BUILTIN_X86_IN_32,
    BUILTIN_X86_OUT_8,
    BUILTIN_X86_OUT_16,
    BUILTIN_X86_OUT_32,
    BUILTIN_X86_RDMSR,
    BUILTIN_X86_WRMSR,
    BUILTIN_X86_XSETBV,
    BUILTIN_X86_READ_CR,
    BUILTIN_X86_WRITE_CR,
    BUILTIN_X86_READ_DR,
    BUILTIN_X86_WRITE_DR,
    BUILTIN_X86_CLI,
    BUILTIN_X86_STI,
    BUILTIN_X86_STAC,
    BUILTIN_X86_CLAC,
    BUILTIN_X86_INVLPG,
    BUILTIN_X86_CLFLUSH,
    BUILTIN_X86_LIDT,
    BUILTIN_X86_LTR,
    BUILTIN_X86_GS_LOAD,
    BUILTIN_X86_DIV,
    BUILTIN_X86_REP_MOVSB,
    BUILTIN_TRAP,
    BUILTIN_DEBUG_TRAP,
    BUILTIN_SYSCALL,
    BUILTIN_PTR_OFFSET,
    BUILTIN_PTR_SUB,
    // base:compiler: run by the interpreter only
    BUILTIN_HOST_WORKSPACE_CREATE,
    BUILTIN_HOST_WORKSPACE_COMPILE,
    BUILTIN_HOST_OUTPUT_IMAGE,
    BUILTIN_HOST_OUTPUT_REBASES,
    BUILTIN_HOST_PROCEDURE_PLACE,
    BUILTIN_HOST_RODATA_START,
    BUILTIN_HOST_DATA_START,
    BUILTIN_HOST_CONTEXT_PLACE,
    BUILTIN_HOST_BYTES_NEW,
    BUILTIN_HOST_OUTPUT_WRITE,
    BUILTIN_HOST_WORKSPACE_CHECK,
    BUILTIN_HOST_DECLARATION_COUNT,
    BUILTIN_HOST_DECLARATION_NAME,
    BUILTIN_HOST_DECLARATION_KIND,
    BUILTIN_HOST_DECLARATION_TYPE,
    BUILTIN_HOST_DECLARATION_ATTRIBUTE,
    BUILTIN_HOST_CODE_ADD,
    BUILTIN_HOST_WORKSPACE_BEGIN,
    BUILTIN_HOST_MESSAGE_NEXT,
    BUILTIN_HOST_MESSAGE_DECLARATION,
    BUILTIN_HOST_MESSAGE_PHASE,
    BUILTIN_HOST_WORKSPACE_FAILED,
    BUILTIN_HOST_MESSAGE_CHECKED,
    BUILTIN_HOST_PROCEDURE_COUNT,
    BUILTIN_HOST_PROCEDURE_NAME,
    BUILTIN_HOST_PROCEDURE_START,
    BUILTIN_HOST_PROCEDURE_SIZE,
    BUILTIN_HOST_GLOBAL_PLACE,
    BUILTIN_HOST_DECLARATION_MODULE,
    BUILTIN_HOST_FOREIGN_COUNT,
    BUILTIN_HOST_FOREIGN_NAME,
    BUILTIN_HOST_FOREIGN_PLACE,
    BUILTIN_HOST_PROCEDURE_IS_FOREIGN,
    BUILTIN_HOST_OUTPUT_CODE_REFERENCES,
    BUILTIN_SIMD_ADD,
    BUILTIN_SIMD_SUB,
    BUILTIN_SIMD_MUL,
    BUILTIN_SIMD_DIV,
    BUILTIN_SIMD_REM,
    BUILTIN_SIMD_AND,
    BUILTIN_SIMD_OR,
    BUILTIN_SIMD_XOR,
    BUILTIN_SIMD_AND_NOT,
    BUILTIN_SIMD_SHL,
    BUILTIN_SIMD_SHR,
    BUILTIN_SIMD_NEG,
    BUILTIN_SIMD_ABS,
    BUILTIN_SIMD_MIN,
    BUILTIN_SIMD_MAX,
    BUILTIN_SIMD_CLAMP,
    BUILTIN_SIMD_LANES_EQ,
    BUILTIN_SIMD_LANES_NE,
    BUILTIN_SIMD_LANES_LT,
    BUILTIN_SIMD_LANES_LE,
    BUILTIN_SIMD_LANES_GT,
    BUILTIN_SIMD_LANES_GE,
    BUILTIN_SIMD_EXTRACT,
    BUILTIN_SIMD_REPLACE,
    BUILTIN_SIMD_REDUCE_ADD,
    BUILTIN_SIMD_REDUCE_MUL,
    BUILTIN_SIMD_REDUCE_MIN,
    BUILTIN_SIMD_REDUCE_MAX,
    BUILTIN_SIMD_REDUCE_AND,
    BUILTIN_SIMD_REDUCE_OR,
    BUILTIN_SIMD_REDUCE_XOR,
    BUILTIN_SIMD_SHUFFLE,
    BUILTIN_SIMD_SELECT,
    BUILTIN_SIMD_SATURATING_ADD,
    BUILTIN_SIMD_SATURATING_SUB,
    BUILTIN_COPY,
    BUILTIN_MEM_COPY,
    BUILTIN_MEM_COPY_NON_OVERLAPPING,
    BUILTIN_MEM_ZERO,
    BUILTIN_MEM_ZERO_VOLATILE,
    BUILTIN_UNALIGNED_LOAD,
    BUILTIN_UNALIGNED_STORE,
    BUILTIN_CPU_RELAX,
    BUILTIN_HAS_TARGET_FEATURE,
    BUILTIN_COUNT_ONES,
    BUILTIN_COUNT_TRAILING_ZEROS,
    BUILTIN_COUNT_LEADING_ZEROS,
    BUILTIN_BYTE_SWAP,
    BUILTIN_SQRT,
    BUILTIN_OVERFLOW_ADD,
    BUILTIN_OVERFLOW_SUB,
    BUILTIN_OVERFLOW_MUL,
    BUILTIN_SIMD_EXTRACT_MSBS,
} Builtin;

#define BUILTIN_X86_FIRST BUILTIN_X86_IN_8

typedef struct Entities {
    u8 *kinds;
    u8 *states;
    Text *names;
    u32 *nodes;         // the declaration, the parameter field or the loop
    u32 *value_indexes; // the place of the name in its declaration
    u32 *types;
    u32 *constants;
    u32 *flags;
    u32 *procedures;    // the procedure of a procedure entity; the procedure that owns a local
    u32 count;
    u32 capacity;
} Entities;

typedef enum Constant_Kind {
    CONSTANT_NONE = 0,
    CONSTANT_INTEGER,
    CONSTANT_FLOAT,
    CONSTANT_BOOLEAN,
    CONSTANT_STRING,
    CONSTANT_BYTES,   // the bytes of a value in memory, from a #run: in strings
} Constant_Kind;

typedef struct Constants {
    u8 *kinds;
    Int128 *integers; // the integer, or the boolean as 0 and 1
    double *floats;
    Text *strings;
    u32 count;
    u32 capacity;
} Constants;

// What a node is, after the typecheck.
typedef enum Mode {
    MODE_INVALID = 0,
    MODE_NO_VALUE,  // a call of a procedure with no result
    MODE_VALUE,
    MODE_VARIABLE,  // a value with an address
    MODE_CONSTANT,
    MODE_TYPE,
    MODE_BUILTIN,
    MODE_PROCEDURE_GROUP,
} Mode;

typedef struct Program {
    Source source;
    Types types;
    Entities entities;
    Constants constants;

    // For each node.
    u32 *node_types;
    u8 *node_modes;
    u32 *node_constants;
    u32 *node_entities;
    // The target of an implicit conversion that changes the representation
    // (a variant to its union, a pointer to rawptr), or 0. The node keeps
    // the type of its own value.
    u32 *node_conversions;

    // The procedures with a body, in the order of their check.
    u32 procedure_count;
    u32 procedure_capacity;
    u32 *procedure_nodes;
    u32 *procedure_entities;
    u32 *procedure_types;
    // The entities that the check of each body made: its locals are among them.
    u32 *procedure_entity_firsts;
    u32 *procedure_entity_ends;
    Snapshot **procedure_snapshots;   // NULL, or the facts of an instance
    u8 *procedure_imports;            // 1: a declaration with no body, which the build binds
    void **procedure_asms;            // NULL, or Asm_Proc * for an inline asm(...) procedure
    // The instances of polymorphic procedures: four words each: entity,
    // first word of the key, count of words, procedure. The keys are in instance_keys.
    U32_Array instances;
    U32_Array instance_keys;

    // The context: its record, the defaults of the fields that #add_context
    // gives (pairs: field, node of the value), and the offset of its default
    // value in rodata.
    u32 context_type;
    u32 order_type;   // Atomic_Memory_Order of base:intrinsics
    U32_Array context_defaults;
    u64 context_default_offset;
    // bounds_failed of the prelude, which the failed bounds checks call, or NO_PROCEDURE.
    u32 bounds_failed_procedure;
    // The places of the globals are fixed: the parallel lowering reads them.
    bool data_frozen;
    // For each procedure: the node + 1 of its first read of the context
    // outside a push_context, after the closure over the calls; and whether
    // it changes r15 by a push_context. A procedure with either keeps r15.
    u32 *procedure_context_uses;
    u8 *procedure_context_pushes;
    U32_Array context_calls;   // three words each: caller, callee, node of the call
    // The release mode: for each procedure, its direct calls in the program,
    // from context_calls (a call inside a push_context is not there). NULL
    // until the code: the inlining copies a procedure called once.
    u32 *procedure_call_counts;
    // Pre-lowered, optimized IR of small polymorphic instances that carry no
    // piece-local data, so inline_calls can inline them safely on worker threads.
    void **procedure_inlines;

    // The machine code of all procedures, one after the other.
    u8 *code;
    u32 code_size;
    u32 *code_starts;
    u32 *code_ends;

    // The constant data and the variables of the file, while the procedures
    // are generated: see data.h.
    Arena rodata;
    Arena data;
    Arena *lists;              // the arena of the lists below
    U32_Array data_pointers;   // four words each: section, offset, target section, target offset
    U32_Array code_references; // three words each: offset in the code, section, offset
    u64 *global_offsets;       // for each entity of the file in data or rodata: its offset + 1, or 0
    U32_Array global_placed;   // entities with non-zero global_offsets, for O(placed) reset
    U32_Array global_variables; // file-level variable entities, for O(globals) reachability seeding
    u32 *string_slots;         // the interned strings of rodata, by hash of their bytes
    u32 string_capacity;
    U32_Array strings;         // two words each: offset in rodata, count of bytes

    // The image: the code, then the constant data, then the data, each on its
    // own pages, as the segments of a module. The rebases are the offsets of
    // the words of the image that hold an address inside it.
    u8 *image;
    u64 image_size;
    u64 rodata_start;
    u64 data_start;
    U32_Array rebases;
    U32_Array foreign_procedures; // referenced foreign procedure indices in code order
} Program;

// The procedure that a name at the level of the file declares, or NO_PROCEDURE.
#define NO_PROCEDURE 0xFFFFFFFFu
u32 procedure_find(Program *program, Text name);
Text procedure_name(Program *program, u32 procedure);

bool check(Arena *arena, Program *program);
bool generate(Arena *arena, Program *program);

// Resolves a field through recursive `using` struct fields (value structs and,
// when allow_pointer is true, pointer-to-struct fields such as COM vtables).
u32 field_using_path(Types *types, u32 type, Text name, bool allow_pointer, u64 *deref_offsets, u32 *deref_count, u32 max_derefs, u64 *final_offset);
// True when sub_struct embeds base_struct via recursive `using` value-struct fields at offset 0.
bool type_struct_has_using_base(Types *types, u32 sub_struct, u32 base_struct);

// A push_context of the short form (field = value): the current context with
// changed fields. Not an assignment context = value, whose value is whole.
bool push_context_short(Source *s, u32 node);

// Loads the root (a file or the folder of a source module) and its imports,
// checks and generates. Diagnostics go to the output.
bool compile(Arena *arena, Text root, const Compile_Options *options, Output *diagnostics, Program *program);
// The first part of compile: the sources of the root, its imports and the added texts.
bool compile_load(Arena *arena, Text root, const Compile_Options *options, Output *diagnostics, Program *program);

// A name, or module.name: node_entities of the node holds the named entity.
static inline bool node_names_entity(Program *program, u32 node) {
    Source *s = &program->source;
    u32 kind = s->node_kinds[node];
    bool result = kind == NODE_NAME;
    if (kind == NODE_SELECTOR) {
        u32 operand = s->node_a[node];
        result = s->node_kinds[operand] == NODE_NAME && program->entities.kinds[program->node_entities[operand]] == ENTITY_MODULE;
    }
    return result;
}

// The procedure that a name of a procedure gives as a value: the instance
// that the checker chose for a polymorphic one (node_constants), else its own.
static inline u32 named_procedure(Program *program, u32 node) {
    u32 entity = program->node_entities[node];
    bool instance = (program->entities.flags[entity] & ENTITY_POLYMORPHIC) && program->node_constants[node] != 0;
    return instance ? program->node_constants[node] - 1 : program->entities.procedures[entity];
}

static inline bool procedure_is_asm(const Program *program, u32 procedure) {
    return program->procedure_asms != NULL && procedure < program->procedure_count && program->procedure_asms[procedure] != NULL;
}

bool procedure_asm_clobbers_memory(const Program *program, u32 procedure);

#endif
