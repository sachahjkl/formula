// The units of the typecheck and their waits (src/md/infrastructure/units.md,
// layer 3). A unit is a declaration of a file, a body that no other body
// holds, or a directive statement of a file. In the rounds of a workspace, a
// missing name makes its unit wait instead of failing; a unit that reads a
// waiting unit waits on it. A round that adds declarations wakes the units
// whose waits it satisfies, and only those check again, from their start.
#include "checker.h"

// The state before the unit goes to *saved: a struct of more than 16 bytes
// is no return value (bootstrap.md, "The C of the compiler").
void unit_enter(Checker *c, Unit_Kind kind, u32 unit, u32 file, Unit_Save *saved) {
    Unit_Save result = {c->unit_kind, c->unit, c->unit_file, c->unit_waits, c->diagnostics};
    c->unit_kind = (u8)kind;
    c->unit = unit;
    c->unit_file = file;
    c->unit_waits = false;
    // The unit around may wait and write nowhere; this one writes its own diagnostics.
    if (!c->speculative) c->diagnostics = c->source->diagnostics;
    c->units_checked++;
    *saved = result;
}

void unit_leave(Checker *c, Unit_Save saved) {
    Unit_Kind kind = (Unit_Kind)c->unit_kind;
    u32 unit = c->unit;
    bool waited = c->unit_waits;
    if (waited && kind == UNIT_ENTITY) c->program->entities.states[unit] = ENTITY_WAITING;
    if (waited && kind == UNIT_BODY) {
        c->procedure_waiting[unit] = 1;
        c->procedure_complete[unit] = 0;
    }
    c->unit_kind = saved.kind;
    c->unit = saved.unit;
    c->unit_file = saved.file;
    c->unit_waits = saved.waits;
    c->diagnostics = saved.diagnostics;
    // The unit around read what this one makes: it waits on it.
    if (waited && kind == UNIT_ENTITY) unit_wait(c, WAIT_ENTITY, unit, (Text){NULL, 0}, 0);
    if (waited && kind == UNIT_BODY) unit_wait(c, WAIT_BODY, unit, (Text){NULL, 0}, 0);
}

// The offset of the first token of a unit.
static u32 unit_place(Checker *c, Unit_Kind kind, u32 unit) {
    Source *s = c->source;
    Program *program = c->program;
    u32 node = kind == UNIT_ENTITY ? program->entities.nodes[unit] : kind == UNIT_BODY ? program->procedure_nodes[unit] : unit;
    u32 result = s->token_starts[s->node_tokens[node]];
    return result;
}

void unit_wait(Checker *c, Wait_Kind kind, u32 target, Text name, u32 node) {
    if (c->unit_kind != UNIT_NONE) {
        if (!c->unit_waits) {
            // The unit checks again from its start: what it says until then goes nowhere.
            c->unit_waits = true;
            c->discard.count = 0;
            c->discard.stream = -1;
            c->diagnostics = &c->discard;
        }
        if (c->wait_count == c->wait_capacity) {
            u32 capacity = c->wait_capacity == 0 ? 64 : c->wait_capacity * 2;
            Wait *waits = ARENA_PUSH_ARRAY(c->arena, Wait, capacity);
            if (c->wait_count > 0) memcpy(waits, c->waits, sizeof(Wait) * c->wait_count);
            c->waits = waits;
            c->wait_capacity = capacity;
        }
        Wait *w = &c->waits[c->wait_count++];
        w->unit_kind = c->unit_kind;
        w->kind = (u8)kind;
        w->unit = c->unit;
        w->unit_file = c->unit_file;
        w->target = target;
        w->name = name;
        w->place = node != 0 ? c->source->token_starts[c->source->node_tokens[node]] : unit_place(c, (Unit_Kind)c->unit_kind, c->unit);
    }
}

void check_body_unit(Checker *c, u32 procedure) {
    Program *program = c->program;
    Unit_Save saved;
    unit_enter(c, UNIT_BODY, procedure, 0, &saved);
    u32 entity = program->procedure_entities[procedure];
    if (entity != 0 && program->entities.states[entity] == ENTITY_WAITING) {
        // Its signature waits: the body checks when its declaration does.
        c->procedure_done[procedure] = 1;
        unit_wait(c, WAIT_ENTITY, entity, (Text){NULL, 0}, 0);
    } else {
        check_procedure_body(c, procedure);
    }
    unit_leave(c, saved);
}

void check_statement_unit(Checker *c, u32 node, u32 file) {
    Unit_Save saved;
    unit_enter(c, UNIT_STATEMENT, node, file, &saved);
    c->current_file = file;
    check_expression(c, c->source->node_a[node], TYPE_INVALID);
    unit_leave(c, saved);
}

// The scope of the file has the name now: a round declared it.
static bool name_declared(Checker *c, u32 file, Text name) {
    u32 saved_file = c->current_file;
    u32 saved_locals = c->local_count;
    c->current_file = file;
    c->local_count = 0;
    bool result = scope_lookup(c, name) != 0;
    c->current_file = saved_file;
    c->local_count = saved_locals;
    return result;
}

// A declaration of a file, as before its first resolution. A record keeps
// its type, which units read while it waited.
static void entity_reset(Checker *c, u32 entity) {
    Entities *e = &c->program->entities;
    Source *s = c->source;
    Types *types = c->types;
    u32 flags = record_field(s, s->node_a[e->nodes[entity]], 0);
    u32 type = e->types[entity];
    bool record = e->kinds[entity] == ENTITY_TYPE && type != TYPE_INVALID && (types->kinds[type] == KIND_STRUCT || types->kinds[type] == KIND_UNION);
    e->states[entity] = ENTITY_UNRESOLVED;
    e->kinds[entity] = (flags & DECLARATION_CONSTANT) ? ENTITY_CONSTANT : ENTITY_VARIABLE;
    e->flags[entity] &= ~(u32)(ENTITY_POLYMORPHIC | ENTITY_GROUP);
    if (!record) e->types[entity] = TYPE_INVALID;
    e->constants[entity] = 0;
    e->procedures[entity] = NO_PROCEDURE;
}

static void body_reset(Checker *c, u32 procedure) {
    Program *program = c->program;
    c->procedure_done[procedure] = 0;
    c->procedure_complete[procedure] = 0;
    c->procedure_waiting[procedure] = 0;
    program->procedure_context_uses[procedure] = 0;
    program->procedure_context_pushes[procedure] = 0;
}

// Marks of the units, by their kind.
typedef struct Unit_Marks {
    u8 *entities;
    u8 *bodies;
    u8 *statements;   // by node
} Unit_Marks;

static u8 *unit_mark(Unit_Marks *marks, Unit_Kind kind, u32 unit) {
    u8 *result = kind == UNIT_ENTITY ? &marks->entities[unit] : kind == UNIT_BODY ? &marks->bodies[unit] : &marks->statements[unit];
    return result;
}

static bool wait_satisfied(Checker *c, Wait *w, Unit_Marks *ready) {
    bool result = false;
    switch ((Wait_Kind)w->kind) {
    case WAIT_NAME: result = name_declared(c, w->target, w->name); break;
    case WAIT_ENTITY: result = c->program->entities.states[w->target] != ENTITY_WAITING || ready->entities[w->target] != 0; break;
    case WAIT_BODY: result = !c->procedure_waiting[w->target] || ready->bodies[w->target] != 0; break;
    }
    return result;
}

void units_wake(Checker *c, bool every) {
    Program *program = c->program;
    Source *s = c->source;
    Temp scratch = scratch_begin(&c->arena, 1);
    // 1: ready, 2: reset.
    Unit_Marks ready;
    ready.entities = ARENA_PUSH_ARRAY(scratch.arena, u8, program->entities.count + 1);
    ready.bodies = ARENA_PUSH_ARRAY(scratch.arena, u8, program->procedure_count + 1);
    ready.statements = ARENA_PUSH_ARRAY(scratch.arena, u8, s->node_count + 1);
    Unit_Marks blocked;
    blocked.entities = ARENA_PUSH_ARRAY(scratch.arena, u8, program->entities.count + 1);
    blocked.bodies = ARENA_PUSH_ARRAY(scratch.arena, u8, program->procedure_count + 1);
    blocked.statements = ARENA_PUSH_ARRAY(scratch.arena, u8, s->node_count + 1);
    // Ready: each wait of the unit is a name that the scope has now, or a
    // unit that is ready. Until no unit becomes ready.
    bool changed = true;
    while (changed) {
        changed = false;
        for (u32 i = 0; i < c->wait_count; i++) *unit_mark(&blocked, (Unit_Kind)c->waits[i].unit_kind, c->waits[i].unit) = 0;
        for (u32 i = 0; i < c->wait_count; i++) {
            Wait *w = &c->waits[i];
            if (!every && !wait_satisfied(c, w, &ready)) *unit_mark(&blocked, (Unit_Kind)w->unit_kind, w->unit) = 1;
        }
        for (u32 i = 0; i < c->wait_count; i++) {
            Wait *w = &c->waits[i];
            u8 *mark = unit_mark(&ready, (Unit_Kind)w->unit_kind, w->unit);
            if (*mark == 0 && *unit_mark(&blocked, (Unit_Kind)w->unit_kind, w->unit) == 0) {
                *mark = 1;
                changed = true;
            }
        }
    }
    // The ready units drop their waits and become as before their first check.
    u32 kept = 0;
    for (u32 i = 0; i < c->wait_count; i++) {
        Wait w = c->waits[i];
        u8 *mark = unit_mark(&ready, (Unit_Kind)w.unit_kind, w.unit);
        if (*mark == 0) {
            c->waits[kept++] = w;
        } else if (*mark == 1) {
            *mark = 2;
            if (w.unit_kind == UNIT_ENTITY) {
                entity_reset(c, w.unit);
            } else if (w.unit_kind == UNIT_BODY) {
                body_reset(c, w.unit);
            } else {
                u32_array_push(c->arena, &c->statement_rechecks, w.unit);
                u32_array_push(c->arena, &c->statement_rechecks, w.unit_file);
            }
        }
    }
    c->wait_count = kept;
    scratch_end(scratch);
}

bool units_waiting(Checker *c) {
    return c->wait_count > 0;
}

bool declaration_waits(Checker *c, u32 entity) {
    bool result = false;
    if (c->wait_count > 0) {
        // Its text: from its first token to the next declaration of its file.
        Source *s = c->source;
        Entities *e = &c->program->entities;
        u32 file = file_of_node(s, e->nodes[entity]);
        u32 start = s->token_starts[s->node_tokens[e->nodes[entity]]];
        u32 end = s->file_ends[file];
        for (u32 other = 0; other < e->count; other++) {
            if (!(e->flags[other] & ENTITY_GLOBAL) || e->nodes[other] == 0 || file_of_node(s, e->nodes[other]) != file) continue;
            u32 other_start = s->token_starts[s->node_tokens[e->nodes[other]]];
            if (other_start > start && other_start < end) end = other_start;
        }
        for (u32 i = 0; i < c->wait_count && !result; i++) result = c->waits[i].place >= start && c->waits[i].place < end;
    }
    return result;
}
