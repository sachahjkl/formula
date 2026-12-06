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

// The units of the typecheck (src/md/infrastructure/units.md, layer 3): a
// declaration of a file, a body, or a directive statement of a file.
typedef enum Unit_Kind {
    UNIT_NONE = 0,
    UNIT_ENTITY,     // the resolution of a declaration of a file: its entity
    UNIT_BODY,       // the body of a procedure that no other body holds
    UNIT_STATEMENT,  // a directive statement of a file, as #assert: its node
} Unit_Kind;

// What a unit waits on: a name that no scope has, or another unit that waits.
typedef enum Wait_Kind {
    WAIT_NAME = 0,   // target: the file whose scope lacks the name
    WAIT_ENTITY,     // target: the entity
    WAIT_BODY,       // target: the procedure
} Wait_Kind;

// One wait of a unit. A unit can hold many; a unit that checks again drops them.
typedef struct Wait {
    u8 unit_kind;    // UNIT_NONE: the wait was dropped
    u8 kind;
    u32 unit;
    u32 unit_file;   // the file of a statement unit
    u32 target;
    Text name;
    u32 place;       // an offset in the text of the unit, for the declaration that holds it
} Wait;

// The unit around the code that is checked, saved when another unit starts inside it.
typedef struct Unit_Save {
    u8 kind;
    u32 unit;
    u32 file;
    bool waits;
    Output *diagnostics;
} Unit_Save;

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
    // The declarations @(private="file") of each file: a table of the file,
    // made at its first one. They shadow the declarations of the source
    // module, as in Odin, so two files may each have one of a name.
    u32 **file_slots;
    u32 *file_capacities;
    u32 *file_counts;
    // Whether a module or file declared any name that also lives in universe_slots:
    // when 0, scope_lookup probes L1-hot universe_slots before the large module table.
    u8 *module_shadows_universe;
    u8 *file_shadows_universe;
    // The file whose code is checked: its imports and its module are in scope.
    u32 current_file;

    // The local scopes: a stack of entities. A block keeps the count at its
    // start and cuts the stack back at its end.
    u32 *locals;
    u32 local_count;
    // The first local that names see: a declaration of a file checked inside
    // a body hides the locals below and keeps them, as its own go above.
    u32 local_first;
    u32 local_capacity;

    // The procedure whose body is checked.
    u32 procedure;
    u32 procedure_type;
    u32 procedure_first_local;

    Branch_Target targets[256];
    u32 target_nodes[256];
    u32 target_count;
    u32 target_first;   // the first target of the body that is checked: a body inside another one keeps the targets below
    u32 defer_depth;
    u32 push_depth;     // the push_context blocks around the code that is checked
    u32 simd_loop_depth;// nested for #simd contract loops
    bool bounds_off;    // #no_bounds_check holds: no index check reads the context
    bool in_default_parameter; // checking a procedure parameter default expression (allows context.<field>)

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

    // The units and their waits. With waits_enabled (the rounds of the
    // messages of a workspace), a missing name makes the unit wait instead of
    // failing: the unit checks again when a round declares the name.
    bool waits_enabled;
    u8 unit_kind;
    u32 unit;
    u32 unit_file;
    bool unit_waits;          // the unit waits: its diagnostics go to discard
    Output discard;
    u8 *procedure_waiting;    // for each procedure: its body waits
    Wait *waits;
    u32 wait_count;
    u32 wait_capacity;
    U32_Array statement_rechecks; // pairs: node, file of the statements that check again
    u32 units_checked;        // the units that the last round checked
    bool rechecking;          // a round checks units again: a literal takes its procedure back
    u32 module_scope_count;   // the source modules that have a scope
    u32 file_list_done;       // the lists of file_lists whose statements are checked
    bool has_file_expansions; // any file-level when or #insert seen in collect_list
    bool has_file_expressions;// any file-level expression statement (#assert/#add_context/#insert)

    // Cyclic struct/union layout deferral: a pointed-to record seen while
    // laying out another record keeps its shell type until record_depth == 0.
    u32 record_depth;
    u32 pointer_depth;
    bool draining_deferred;
    U32_Array deferred_records;
    U32_Array deferred_arrays;
    U32_Array deferred_relayouts; // pairs: (type, align) for polymorphic structs laid out while an enclosing record/union was still incomplete
    // Active enumeration whose members are being evaluated: earlier members are in scope.
    u32 current_enum_type;
    u32 current_enum_entity;
} Checker;

// Diagnostics. Each one names the place of the token of the node.
u32 error_node_start(Source *s, u32 node);
u32 error_node_end(Source *s, u32 node);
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
// The local scopes of statements: a block opens one and cuts the stack back at its end.
void scope_open(Checker *c);
void scope_close(Checker *c, u32 mark);
u32 local_variable(Checker *c, Text name, u32 node, u32 type);
// Patterns (check_pattern.c, src/md/features/match.md).
bool switch_has_patterns(Checker *c, u32 node, u32 tag_type, bool type_switch);
void check_switch_patterns(Checker *c, u32 node, u32 type, bool addressable, u32 switch_name, u32 flags);
Operand check_is(Checker *c, u32 node);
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
void ensure_type_resolved(Checker *c, u32 type);

// Expressions. expected is the type that the place of the expression gives,
// or TYPE_INVALID.
Operand check_expression(Checker *c, u32 node, u32 expected);
// Checks the expression and converts it to the type, or names the fault.
Operand check_value_of_type(Checker *c, u32 node, u32 type, const char *place);
// Converts an operand that is checked to a type; false and a diagnostic when it cannot.
bool convert_to(Checker *c, u32 node, Operand *operand, u32 type, const char *place);
// The type of a variable with no declared type: the default type of its value,
// and []u8 for #load(name), as in Odin.
u32 variable_type_default(Checker *c, u32 node, u32 type);
u32 check_type(Checker *c, u32 node);
bool constant_tree(Checker *c, u32 node);
bool types_identical(Checker *c, u32 a, u32 b);
void record(Checker *c, u32 node, Operand operand);
void mark_address_taken(Checker *c, u32 node);

// Memory.
u32 field_find(Types *types, u32 type, Text name);
u32 field_find_reachable(Types *types, u32 type, Text name);
Operand check_selector(Checker *c, u32 node);
Operand check_implicit_selector(Checker *c, u32 node, u32 expected);
Operand check_index(Checker *c, u32 node);
Operand check_compound(Checker *c, u32 node, u32 expected);
Operand check_slice(Checker *c, u32 node);
bool pointer_reaches_sequence(Types *types, u32 pointer);
bool names_procedure(Checker *c, u32 node);
Operand check_type_assertion(Checker *c, u32 node);
Operand check_or(Checker *c, u32 node, u32 expected);

// Polymorphism.
bool signature_polymorphic(Source *s, u32 procedure_node);
u32 instantiate_procedure(Checker *c, u32 call, u32 callee, u32 entity, Operand *result);
bool polymorphic_fits(Checker *c, u32 entity, u32 arguments, const Operand *operands, u32 count);
void instantiate_procedure_value(Checker *c, u32 node, u32 entity, u32 expected, Operand *result);
u32 instantiate_record(Checker *c, u32 call, u32 entity);
void snapshot_take(Checker *c, u32 procedure);
void check_record_instance(Checker *c, u32 node, u32 type);

// Units and waits (check_unit.c).
void unit_enter(Checker *c, Unit_Kind kind, u32 unit, u32 file, Unit_Save *saved);
void unit_leave(Checker *c, Unit_Save saved);
// The unit that is checked waits: on a name of the scope of the file, on an
// entity or on a body. The node, or 0, places the wait in the unit's text.
void unit_wait(Checker *c, Wait_Kind kind, u32 target, Text name, u32 node);
// A body as a unit: it waits on the declaration of its procedure when that one waits.
void check_body_unit(Checker *c, u32 procedure);
void check_statement_unit(Checker *c, u32 node, u32 file);
// The waiting units whose waits a round satisfies, made ready to check again
// (all of them with every): their entities unresolved, their bodies not done.
void units_wake(Checker *c, bool every);
bool units_waiting(Checker *c);
// A declaration whose text holds a wait: its Typechecked message waits.
bool declaration_waits(Checker *c, u32 entity);

// The check in rounds (check_declaration.c). check is check_begin then
// check_end. With waits, a round leaves its waiting units; check_continue
// adds texts to the root module and checks their units and the waiting units
// that they wake; check_fail_waits checks the waiting units again with no
// waits, so their names give their diagnostics.
Checker *check_begin(Arena *arena, Program *program, bool waits);
void check_continue(Checker *c, const Text *texts, u32 count);
void check_fail_waits(Checker *c);
bool check_end(Checker *c);

// Procedures.
u32 procedure_register(Checker *c, u32 node, u32 entity, u32 type);
u32 check_procedure_type(Checker *c, u32 node);
void check_procedure_body(Checker *c, u32 procedure);
void asm_check_procedure(Checker *c, u32 procedure, u32 body_node);

#endif
