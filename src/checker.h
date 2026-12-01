// The state of the typecheck, shared by its files: declarations,
// expressions and statements.
#ifndef FORMULA_CHECKER_H
#define FORMULA_CHECKER_H

#include "program.h"

typedef struct Operand {
    Mode mode;
    u32 type;
    u32 constant;
} Operand;

// A loop or a switch that a break, a continue or a fallthrough can reach.
typedef struct Branch_Target {
    u32 label_entity;
    bool is_loop;
} Branch_Target;

typedef struct Checker {
    Arena *arena;
    Program *program;
    Source *source;
    Types *types;

    // The scope of each source module and the scope of the language: open
    // addressing on the hash of the name. The imports of each file are a list.
    u32 **module_slots;
    u32 *module_capacities;
    u32 *module_counts;
    U32_Array file_lists;   // pairs: file, list of declarations at the level of the file
    u32 *universe_slots;
    u32 universe_capacity;
    U32_Array imports;      // the import entities, by file in order
    u32 *file_import_firsts;
    u32 *file_import_counts;
    // The file whose code is checked: its imports and its module are in scope.
    u32 current_file;

    // The local scopes: a stack of entities. A block keeps the count at its
    // start and cuts the stack back at its end.
    u32 *locals;
    u32 local_count;
    u32 local_capacity;

    // The procedure whose body is checked.
    u32 procedure;
    u32 procedure_type;
    u32 procedure_first_local;

    Branch_Target targets[256];
    u32 target_nodes[256];
    u32 target_count;
    u32 defer_depth;
    u32 push_depth;     // the push_context blocks around the code that is checked

    // For each procedure: its body is checked.
    u8 *procedure_done;      // its check started
    u8 *procedure_complete;  // its check ended: a #run can call it
    struct Interpreter *interpreter; // NULL until the first #run
    // Inside the check of an instance: the bodies take snapshots of their facts.
    u32 instance_depth;
    // The type of an instance leaves out the parameters known at compile time.
    bool skip_compile_time_parameters;
    // For each node of a loop or a switch: a break leaves it.
    u8 *node_broken;

    // Where the notes of diagnostics go: the diagnostics of the source, or
    // nowhere in a speculative check.
    Output *diagnostics;
    // The speculative check of one body on a thread: its entities and its
    // constants go to ranges of their own; each write to shared state fails
    // the speculation instead (speculation_fail), and the body is checked
    // again on one thread.
    bool speculative;
    u32 job_procedure;
    u32 entity_first;
    u32 entity_next;
    u32 entity_limit;
    u32 constant_next;
    u32 constant_limit;
    U32_Array *context_calls; // where context_call writes
} Checker;

// Diagnostics. Each one names the place of the token of the node.
void error_at(Checker *c, u32 node, const char *message);
bool entity_owned(Checker *c, u32 entity);
void error_with_type(Checker *c, u32 node, const char *message, u32 type);
// The help after a diagnostic on a name: the closest name in scope, or the
// closest field of the record, when one is close enough.
void suggest_name(Checker *c, Text name);
// assert, panic and the bounds checks read the context in a procedure of the
// default call form, for its assertion handler.
void assertion_context(Checker *c, u32 node);
void suggest_field(Checker *c, u32 type, Text name);

// Entities and constants.
u32 entity_add(Checker *c, Entity_Kind kind, Text name, u32 node);
u32 constant_integer(Checker *c, Int128 value);
u32 constant_float(Checker *c, double value);
u32 constant_boolean(Checker *c, bool value);
u32 constant_string(Checker *c, Text value);
u32 constant_bytes(Checker *c, Text value);

// Scopes.
u32 scope_lookup(Checker *c, Text name);
// The code reads the context: the procedure keeps it, unless a push_context gives it.
void context_read(Checker *c, u32 node);
// A call from the procedure that is checked: the callee may read the context.
void context_call(Checker *c, u32 callee_procedure, u32 node);
void context_create(Checker *c);
void context_close(Checker *c);
void check_push_context(Checker *c, u32 node);
void check_statement(Checker *c, u32 node);
// Runs the expression of a #run and gives its value as a constant.
Operand run_expression(Checker *c, u32 node, u32 expression, u32 type);
void interpreter_destroy(Checker *c);
// The source of an #insert: a constant string (text), or a Code (block).
bool insert_source(Checker *c, u32 tagged, Text *text, u32 *block);
void generated_imports(Checker *c, u32 generated, u32 origin);
bool table_insert(Checker *c, u32 *slots, u32 capacity, u32 entity);
u32 module_lookup(Checker *c, u32 module, Text name);
u32 place_type(Checker *c);
u32 prelude_type(Checker *c, Text name);

Operand operand_of_entity(Checker *c, u32 node, u32 entity);
void scope_declare_local(Checker *c, u32 entity, u32 node);
void resolve_entity(Checker *c, u32 entity);

// Expressions. expected is the type that the place of the expression gives,
// or TYPE_INVALID.
Operand check_expression(Checker *c, u32 node, u32 expected);
// Checks the expression and converts it to the type, or names the fault.
Operand check_value_of_type(Checker *c, u32 node, u32 type, const char *place);
// Converts an operand that is checked to a type; false and a diagnostic when it cannot.
bool convert_to(Checker *c, u32 node, Operand *operand, u32 type, const char *place);
u32 check_type(Checker *c, u32 node);
bool constant_tree(Checker *c, u32 node);
bool types_identical(Checker *c, u32 a, u32 b);
void record(Checker *c, u32 node, Operand operand);

// Memory.
u32 field_find(Types *types, u32 type, Text name);
Operand check_selector(Checker *c, u32 node);
Operand check_implicit_selector(Checker *c, u32 node, u32 expected);
Operand check_index(Checker *c, u32 node);
Operand check_compound(Checker *c, u32 node, u32 expected);
Operand check_slice(Checker *c, u32 node);
Operand check_type_assertion(Checker *c, u32 node);
Operand check_or(Checker *c, u32 node, u32 expected);

// Polymorphism.
bool signature_polymorphic(Source *s, u32 procedure_node);
u32 instantiate_procedure(Checker *c, u32 call, u32 callee, u32 entity, Operand *result);
u32 instantiate_record(Checker *c, u32 call, u32 entity);
void snapshot_take(Checker *c, u32 procedure);
void check_record_instance(Checker *c, u32 node, u32 type);

// Procedures.
u32 procedure_register(Checker *c, u32 node, u32 entity, u32 type);
u32 check_procedure_type(Checker *c, u32 node);
void check_procedure_body(Checker *c, u32 procedure);

#endif
