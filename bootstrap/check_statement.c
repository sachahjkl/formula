// The typecheck of procedure bodies and statements.
#include "checker.h"

void check_statement(Checker *c, u32 node);
static void check_body(Checker *c, u32 procedure);

void scope_open(Checker *c) {
    // The entity 0 marks the start of a block.
    if (c->local_count == c->local_capacity) fault_stop(__FILE__, __LINE__, "the local scopes passed their bound");
    c->locals[c->local_count++] = 0;
}

void scope_close(Checker *c, u32 mark) {
    c->local_count = mark;
}

static void check_statement_list(Checker *c, u32 list) {
    Source *s = c->source;
    for (u32 i = 0; i < list_count(s, list); i++) check_statement(c, list_items(s, list)[i]);
}

u32 local_variable(Checker *c, Text name, u32 node, u32 type) {
    u32 result = entity_add(c, ENTITY_VARIABLE, name, node);
    Entities *e = &c->program->entities;
    e->states[result] = ENTITY_RESOLVED;
    e->types[result] = type;
    e->procedures[result] = c->procedure;
    return result;
}

// using x: each field of the record of x, or of the record that x points
// to, becomes a name of the scope that stands for x.field.
static void using_declare(Checker *c, u32 base, u32 node) {
    Types *types = c->types;
    Entities *e = &c->program->entities;
    u32 type = e->types[base];
    if (types->kinds[type] == KIND_POINTER) type = types->elements[type];
    if (types->kinds[type] != KIND_STRUCT) {
        error_with_type(c, node, "using takes a record or a pointer to a record, not", e->types[base]);
    } else {
        for (u32 i = 0; i < types->field_counts[type]; i++) {
            u32 field = types->field_firsts[type] + i;
            u32 alias = local_variable(c, types->field_names[field], node, types->field_types[field]);
            e->flags[alias] |= ENTITY_ALIAS;
            e->value_indexes[alias] = base;
            e->constants[alias] = field;
            scope_declare_local(c, alias, node);
        }
    }
}

static void check_using(Checker *c, u32 node) {
    Source *s = c->source;
    u32 list = s->node_a[node];
    for (u32 i = 0; i < list_count(s, list); i++) {
        u32 item = list_items(s, list)[i];
        Operand operand = check_expression(c, item, TYPE_INVALID);
        u32 entity = node_names_entity(c->program, item) ? c->program->node_entities[item] : 0;
        if (operand.mode == MODE_INVALID) {
            // A diagnostic exists.
        } else if (entity == 0 || c->program->entities.kinds[entity] != ENTITY_VARIABLE) {
            error_at(c, item, "using takes the name of a variable");
        } else {
            using_declare(c, entity, item);
        }
    }
}

// A local declaration: constants and types resolve as at the level of the
// file; variables take their values here, then their names.
static void check_local_declaration(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    Entities *e = &c->program->entities;
    u32 declaration_record = s->node_a[node];
    u32 flags = record_field(s, declaration_record, 0);
    u32 names = record_field(s, declaration_record, 1);
    u32 type_node = record_field(s, declaration_record, 2);
    u32 values = record_field(s, declaration_record, 3);
    u32 name_count = list_count(s, names);
    u32 value_count = list_count(s, values);
    if (flags & DECLARATION_USING) error_at(c, node, "using of a declaration comes with records in this compiler");
    if (flags & DECLARATION_CONSTANT) {
        if (value_count != name_count) error_at(c, node, "a constant declaration needs a value for each name");
        for (u32 n = 0; n < name_count; n++) {
            u32 name_node = list_items(s, names)[n];
            u32 entity = entity_add(c, ENTITY_CONSTANT, token_text(s, s->node_tokens[name_node]), node);
            e->value_indexes[entity] = n;
            e->procedures[entity] = c->procedure;
            c->program->node_entities[name_node] = entity;
            // Declared before its value, so a local procedure calls itself.
            scope_declare_local(c, entity, name_node);
            resolve_entity(c, entity);
            // A polymorphic procedure or a group has no body of its own: each
            // call makes or picks one.
            if (e->kinds[entity] == ENTITY_PROCEDURE && e->procedures[entity] != NO_PROCEDURE) {
                u32 procedure = e->procedures[entity];
                if (!c->procedure_done[procedure]) check_procedure_body(c, procedure);
            }
        }
    } else {
        u32 type = type_node != 0 ? check_type(c, type_node) : TYPE_INVALID;
        u32 value_types[256];
        bool ok = name_count <= 256;
        if (!ok) error_at(c, node, "a declaration has 256 names at most");
        if (ok && value_count == 0) {
            if (type == TYPE_INVALID) {
                error_at(c, node, "a variable needs a type or a value");
                ok = false;
            }
            for (u32 n = 0; n < name_count; n++) value_types[n] = type;
        } else if (ok && value_count == 1 && name_count == 2 &&
                   (s->node_kinds[list_items(s, values)[0]] == NODE_TYPE_ASSERTION ||
                    (s->node_kinds[list_items(s, values)[0]] == NODE_ADDRESS && s->node_kinds[s->node_a[list_items(s, values)[0]]] == NODE_TYPE_ASSERTION))) {
            // v, ok := u.(T), v, ok := m.?, or p, ok := &m.?: the value (or pointer), and whether the union holds it.
            Operand operand = check_expression(c, list_items(s, values)[0], TYPE_INVALID);
            ok = operand.mode != MODE_INVALID;
            value_types[0] = operand.type;
            value_types[1] = TYPE_BOOL;
        } else if (ok && value_count == 1 && name_count > 1) {
            // a, b := f(): the results of one call.
            u32 value = list_items(s, values)[0];
            Operand operand = check_expression(c, value, TYPE_INVALID);
            if (operand.mode == MODE_INVALID) {
                ok = false;
            } else if (types->kinds[operand.type] != KIND_TUPLE || types->field_counts[operand.type] != name_count) {
                error_at(c, value, "the count of values is not the count of names");
                ok = false;
            } else {
                u32 first = types->field_firsts[operand.type];
                for (u32 n = 0; n < name_count; n++) {
                    value_types[n] = types->field_types[first + n];
                    if (type != TYPE_INVALID && value_types[n] != type) {
                        error_with_type(c, value, "a result has another type than the declared one", value_types[n]);
                        ok = false;
                    }
                }
            }
        } else if (ok && value_count != name_count) {
            error_at(c, node, "the count of values is not the count of names");
            ok = false;
        } else if (ok) {
            for (u32 n = 0; n < name_count; n++) {
                u32 value = list_items(s, values)[n];
                if (s->node_kinds[value] == NODE_UNDEFINED) {
                    if (type == TYPE_INVALID) error_at(c, value, "--- needs a declared type");
                    value_types[n] = type;
                    Operand operand = {MODE_VALUE, type, 0};
                    record(c, value, operand);
                    continue;
                }
                Operand operand = check_expression(c, value, type);
                u32 to = type != TYPE_INVALID ? type : variable_type_default(c, value, operand.type);
                if (operand.mode != MODE_INVALID && type == TYPE_INVALID && operand.type == TYPE_UNTYPED_NIL) {
                    error_at(c, value, "nil has no type: give the variable a type");
                    to = TYPE_INVALID;
                }
                if (operand.mode == MODE_INVALID || !convert_to(c, value, &operand, to, "the value has the type")) to = TYPE_INVALID;
                if (operand.mode == MODE_VALUE && types->kinds[operand.type] == KIND_TUPLE) {
                    error_at(c, value, "this call gives several values: declare a name for each");
                    to = TYPE_INVALID;
                }
                value_types[n] = to;
            }
        }
        // @(static) and @(thread_local): persistent storage in data/TLS, set once by its constant value.
        bool is_static = declaration_attribute(s, node, TEXT("static")) != 0 || declaration_attribute(s, node, TEXT("thread_local")) != 0;
        for (u32 n = 0; is_static && n < value_count; n++) {
            u32 value = list_items(s, values)[n];
            if (s->node_kinds[value] != NODE_UNDEFINED && !constant_tree(c, value)) error_at(c, value, "the value of a @(static) variable is a constant");
        }
        for (u32 n = 0; n < name_count && n < 256; n++) {
            u32 name_node = list_items(s, names)[n];
            u32 entity = local_variable(c, token_text(s, s->node_tokens[name_node]), node, ok ? value_types[n] : TYPE_INVALID);
            e->value_indexes[entity] = n;
            if (is_static) e->flags[entity] |= ENTITY_GLOBAL;
            c->program->node_entities[name_node] = entity;
            scope_declare_local(c, entity, name_node);
        }
    }
}

// The target of an assignment: a variable, or _.
static bool check_target(Checker *c, u32 node, Operand *operand) {
    Source *s = c->source;
    bool result = true;
    if (s->node_kinds[node] == NODE_NAME && text_equal(token_text(s, s->node_tokens[node]), TEXT("_"))) {
        operand->mode = MODE_VARIABLE;
        operand->type = TYPE_INVALID;
        record(c, node, *operand);
    } else {
        *operand = check_expression(c, node, TYPE_INVALID);
        // The root name of x.f[i]: a parameter takes no value, as in Odin.
        u32 root = node;
        while (s->node_kinds[root] == NODE_SELECTOR || s->node_kinds[root] == NODE_INDEX) {
            if (s->node_kinds[root] == NODE_SELECTOR && (c->program->node_constants[root] & 0x80000000u) != 0) break;
            u32 inner = s->node_a[root];
            u32 inner_type = c->program->node_types[inner];
            if (c->types->kinds[inner_type] == KIND_POINTER || c->types->kinds[inner_type] == KIND_SLICE || c->types->kinds[inner_type] == KIND_MULTI_POINTER) break;
            root = inner;
        }
        u32 entity = s->node_kinds[root] == NODE_NAME ? c->program->node_entities[root] : 0;
        if (operand->mode == MODE_INVALID) {
            result = false;
        } else if (operand->mode != MODE_VARIABLE) {
            error_at(c, node, "this is no variable: it takes no value");
            result = false;
        } else if (entity != 0 && (c->program->entities.flags[entity] & ENTITY_PARAMETER)) {
            error_at(c, node, "a parameter takes no value: copy it to a variable");
            result = false;
        } else if (entity != 0 && (c->program->entities.flags[entity] & ENTITY_READ_ONLY)) {
            error_at(c, node, "the value of a loop or of a switch takes no value: copy it to a variable");
            result = false;
        }
    }
    return result;
}

static Token_Kind compound_operator(Token_Kind kind) {
    Token_Kind result = TOKEN_END;
    switch (kind) {
    case TOKEN_PLUS_EQUAL: result = TOKEN_PLUS; break;
    case TOKEN_MINUS_EQUAL: result = TOKEN_MINUS; break;
    case TOKEN_STAR_EQUAL: result = TOKEN_STAR; break;
    case TOKEN_SLASH_EQUAL: result = TOKEN_SLASH; break;
    case TOKEN_PERCENT_EQUAL: result = TOKEN_PERCENT; break;
    case TOKEN_PERCENT_PERCENT_EQUAL: result = TOKEN_PERCENT_PERCENT; break;
    case TOKEN_AND_EQUAL: result = TOKEN_AND; break;
    case TOKEN_OR_EQUAL: result = TOKEN_OR; break;
    case TOKEN_TILDE_EQUAL: result = TOKEN_TILDE; break;
    case TOKEN_AND_NOT_EQUAL: result = TOKEN_AND_NOT; break;
    case TOKEN_SHIFT_LEFT_EQUAL: result = TOKEN_SHIFT_LEFT; break;
    case TOKEN_SHIFT_RIGHT_EQUAL: result = TOKEN_SHIFT_RIGHT; break;
    case TOKEN_AND_AND_EQUAL: result = TOKEN_AND_AND; break;
    case TOKEN_OR_OR_EQUAL: result = TOKEN_OR_OR; break;
    default: break;
    }
    return result;
}

static void check_assign(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    Token_Kind op = (Token_Kind)s->token_kinds[s->node_tokens[node]];
    u32 targets = s->node_a[node];
    u32 values = s->node_b[node];
    u32 target_count = list_count(s, targets);
    u32 value_count = list_count(s, values);
    if (op != TOKEN_EQUAL) {
        // x op= y: one target, one value; the operator checks the types.
        if (target_count != 1 || value_count != 1) {
            error_at(c, node, "an assignment with an operator takes one target and one value");
        } else {
            u32 target = list_items(s, targets)[0];
            u32 value = list_items(s, values)[0];
            Operand left;
            if (check_target(c, target, &left) && left.type != TYPE_INVALID) {
                Token_Kind binary = compound_operator(op);
                if (types->kinds[left.type] == KIND_STRUCT && (types->flags[left.type] & TYPE_FLAG_ATOMIC) != 0) {
                    u32 inner = types->field_types[types->field_firsts[left.type]];
                    Operand right = check_value_of_type(c, value, inner, "the value has the type");
                    bool valid_op = binary == TOKEN_PLUS || binary == TOKEN_MINUS || binary == TOKEN_AND || binary == TOKEN_OR || binary == TOKEN_TILDE;
                    if (!valid_op) {
                        error_at(c, node, "Atomic(T) compound assignment supports +=, -=, &=, |= and ~=");
                    } else if (types->kinds[inner] != KIND_INTEGER) {
                        error_with_type(c, node, "Atomic(T) compound assignment requires an integer Atomic(T), not", inner);
                    }
                    (void)right;
                } else {
                    bool shift = binary == TOKEN_SHIFT_LEFT || binary == TOKEN_SHIFT_RIGHT;
                    bool logical = binary == TOKEN_AND_AND || binary == TOKEN_OR_OR;
                    Operand right = shift ? check_expression(c, value, TYPE_INVALID)
                                  : check_value_of_type(c, value, left.type, "the value has the type");
                    Type_Kind kind = (Type_Kind)types->kinds[left.type];
                    bool is_integer = kind == KIND_INTEGER;
                    bool allowed = false;
                    // A vector or an array: the operator on each lane, as for a op b.
                    bool lanes = (kind == KIND_SIMD || (kind == KIND_ARRAY && types->bases[left.type] == 0)) && !shift && !logical;
                    if (lanes) {
                        u32 element = types->elements[left.type];
                        is_integer = type_is_integer(types, element);
                        kind = type_is_float(types, element) ? KIND_FLOAT : is_integer ? KIND_INTEGER : KIND_INVALID;
                    }
                    switch (binary) {
                    case TOKEN_PLUS: case TOKEN_MINUS:
                        allowed = is_integer || kind == KIND_FLOAT || kind == KIND_BIT_SET;
                        break;
                    case TOKEN_STAR: case TOKEN_SLASH:
                        allowed = is_integer || kind == KIND_FLOAT;
                        break;
                    case TOKEN_PERCENT: case TOKEN_PERCENT_PERCENT:
                        allowed = is_integer;
                        break;
                    case TOKEN_AND: case TOKEN_OR: case TOKEN_TILDE: case TOKEN_AND_NOT:
                        allowed = is_integer || kind == KIND_BIT_SET || kind == KIND_BOOLEAN;
                        break;
                    case TOKEN_SHIFT_LEFT: case TOKEN_SHIFT_RIGHT:
                        allowed = is_integer && right.mode != MODE_INVALID && type_is_integer(types, right.type) &&
                                  (!type_is_signed(types, right.type) || type_is_untyped(types, right.type));
                        if (allowed && type_is_untyped(types, right.type)) convert_to(c, value, &right, TYPE_UINT, "the count of the shift");
                        break;
                    case TOKEN_AND_AND: case TOKEN_OR_OR:
                        allowed = kind == KIND_BOOLEAN;
                        break;
                    default: break;
                    }
                    (void)logical;
                    if (!allowed && right.mode != MODE_INVALID) error_with_type(c, node, "this operator does not take values of the type", left.type);
                }
            }
        }
    } else if (value_count == 1 && target_count == 2 &&
               (s->node_kinds[list_items(s, values)[0]] == NODE_TYPE_ASSERTION ||
                (s->node_kinds[list_items(s, values)[0]] == NODE_ADDRESS && s->node_kinds[s->node_a[list_items(s, values)[0]]] == NODE_TYPE_ASSERTION))) {
        u32 value = list_items(s, values)[0];
        Operand operand = check_expression(c, value, TYPE_INVALID);
        if (operand.mode != MODE_INVALID) {
            u32 pair[2];
            pair[0] = operand.type;
            pair[1] = TYPE_BOOL;
            for (u32 i = 0; i < 2; i++) {
                u32 target = list_items(s, targets)[i];
                Operand left;
                if (check_target(c, target, &left) && left.type != TYPE_INVALID && left.type != pair[i]) {
                    error_with_type(c, target, "the result has another type than the target", pair[i]);
                }
            }
        }
    } else if (value_count == 1 && target_count > 1) {
        u32 value = list_items(s, values)[0];
        Operand operand = check_expression(c, value, TYPE_INVALID);
        if (operand.mode != MODE_INVALID) {
            if (types->kinds[operand.type] != KIND_TUPLE || types->field_counts[operand.type] != target_count) {
                error_at(c, value, "the count of values is not the count of targets");
            } else {
                u32 first = types->field_firsts[operand.type];
                for (u32 i = 0; i < target_count; i++) {
                    u32 target = list_items(s, targets)[i];
                    Operand left;
                    if (check_target(c, target, &left) && left.type != TYPE_INVALID && left.type != types->field_types[first + i]) {
                        error_with_type(c, target, "the result has another type than the target", types->field_types[first + i]);
                    }
                }
            }
        }
    } else if (value_count != target_count) {
        error_at(c, node, "the count of values is not the count of targets");
    } else {
        for (u32 i = 0; i < target_count; i++) {
            u32 target = list_items(s, targets)[i];
            u32 value = list_items(s, values)[i];
            Operand left;
            if (check_target(c, target, &left)) {
                if (left.type == TYPE_INVALID) {
                    Operand right = check_expression(c, value, TYPE_INVALID);
                    convert_to(c, value, &right, type_default(types, right.type), "the value");
                } else if (types->kinds[left.type] == KIND_STRUCT && (types->flags[left.type] & TYPE_FLAG_ATOMIC) != 0) {
                    u32 inner = types->field_types[types->field_firsts[left.type]];
                    check_value_of_type(c, value, inner, "the value has the type");
                } else {
                    check_value_of_type(c, value, left.type, "the value has the type");
                }
            }
        }
    }
}

static u32 label_entity_of(Checker *c, u32 label_node) {
    u32 result = 0;
    if (label_node != 0) {
        Source *s = c->source;
        result = entity_add(c, ENTITY_LABEL, token_text(s, s->node_tokens[label_node]), label_node);
        c->program->node_entities[label_node] = result;
    }
    return result;
}

static void target_push(Checker *c, u32 node, u32 label_entity, bool is_loop) {
    if (c->target_count == 256) fault_stop(__FILE__, __LINE__, "loops nest past 256");
    c->targets[c->target_count].label_entity = label_entity;
    c->targets[c->target_count].is_loop = is_loop;
    c->target_nodes[c->target_count] = node;
    c->target_count++;
}

static void check_branch(Checker *c, u32 node) {
    Source *s = c->source;
    Token_Kind kind = (Token_Kind)s->token_kinds[s->node_tokens[node]];
    u32 label = s->node_a[node];
    u32 found = 0xFFFFFFFFu;
    Text label_name = label != 0 ? token_text(s, s->node_tokens[label]) : (Text){NULL, 0};
    for (u32 i = c->target_count; i > c->target_first && found == 0xFFFFFFFFu; i--) {
        Branch_Target *t = &c->targets[i - 1];
        if (label != 0) {
            if (t->label_entity != 0 && text_equal(c->program->entities.names[t->label_entity], label_name)) found = i - 1;
        } else if (kind == TOKEN_BREAK || (kind == TOKEN_CONTINUE && t->is_loop) || (kind == TOKEN_FALLTHROUGH && !t->is_loop)) {
            found = i - 1;
        }
    }
    if (c->defer_depth > 0) {
        error_at(c, node, "a defer runs at the end of its block: it holds no break, continue or fallthrough");
    } else if (found == 0xFFFFFFFFu) {
        if (label != 0) error_at(c, label, "no loop or switch around has this label");
        else if (kind == TOKEN_FALLTHROUGH) error_at(c, node, "fallthrough is in a case of a switch");
        else error_at(c, node, kind == TOKEN_BREAK ? "break is in a loop or a switch" : "continue is in a loop");
    } else if (kind == TOKEN_CONTINUE && !c->targets[found].is_loop) {
        error_at(c, node, "continue goes to a loop, and this label names a switch");
    } else {
        if (kind == TOKEN_BREAK) c->node_broken[c->target_nodes[found]] = 1;
        c->program->node_entities[node] = c->target_nodes[found];
    }
}

static void check_return(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    u32 values = s->node_a[node];
    u32 count = list_count(s, values);
    u32 type = c->procedure_type;
    u32 first = types->field_firsts[type] + types->field_counts[type];
    u32 result_count = types->result_counts[type];
    bool named = result_count > 0 && types->field_names[first].count > 0;
    if (c->defer_depth > 0) {
        error_at(c, node, "a defer holds no return");
    } else if (count == 0 && result_count > 0 && !named) {
        error_at(c, node, "this return needs a value for each result");
    } else if (count == 1 && result_count > 1) {
        // return f(): a call that gives each result.
        Operand operand = check_expression(c, list_items(s, values)[0], TYPE_INVALID);
        if (operand.mode != MODE_INVALID && (types->kinds[operand.type] != KIND_TUPLE || types->field_counts[operand.type] != result_count)) {
            error_at(c, node, "this return needs a value for each result");
        }
    } else if (count != 0 && result_count == 0) {
        error_at(c, node, "this procedure has no result, so its return gives no value");
    } else {
        // Each value gives the next result; a call with several results gives
        // the next ones, as in Odin: return nil, f().
        u32 at = 0;
        bool ok = true;
        for (u32 i = 0; i < count; i++) {
            u32 value = list_items(s, values)[i];
            u32 expected = at < result_count ? types->field_types[first + at] : TYPE_INVALID;
            Operand operand = check_expression(c, value, expected);
            if (operand.mode == MODE_INVALID) {
                ok = false;
                at++;
            } else if (s->node_kinds[value] == NODE_CALL && operand.mode == MODE_VALUE && types->kinds[operand.type] == KIND_TUPLE) {
                u32 tuple_first = types->field_firsts[operand.type];
                for (u32 r = 0; r < types->field_counts[operand.type]; r++) {
                    bool same = at < result_count && types->field_types[tuple_first + r] == types->field_types[first + at];
                    if (!same && at < result_count && ok) {
                        error_with_type(c, value, "a result of the call has another type than its result of the procedure:", types->field_types[tuple_first + r]);
                        ok = false;
                    }
                    at++;
                }
            } else {
                if (at < result_count && !convert_to(c, value, &operand, expected, "the value has the type")) ok = false;
                at++;
            }
        }
        // A bare return of named results gives their values.
        if (count > 0 && at != result_count && ok) error_at(c, node, "this return needs a value for each result");
    }
}

static void check_if(Checker *c, u32 node) {
    Source *s = c->source;
    Constants *k = &c->program->constants;
    u32 fields = s->node_a[node];
    u32 init = record_field(s, fields, 0);
    u32 condition = record_field(s, fields, 1);
    u32 then_body = record_field(s, fields, 2);
    u32 else_body = record_field(s, fields, 3);
    bool is_when = s->token_kinds[s->node_tokens[node]] == TOKEN_HASH;
    u32 mark = c->local_count;
    // #if opens no scope: the declarations of its branch belong
    // to the block around it.
    if (!is_when) scope_open(c);
    if (init != 0) {
        if (is_when) error_at(c, init, "#if has no init statement");
        check_statement(c, init);
    }
    Operand operand = check_value_of_type(c, condition, TYPE_BOOL, "the condition has the type");
    if (is_when) {
        if (operand.mode != MODE_CONSTANT) {
            if (operand.mode != MODE_INVALID) error_at(c, condition, "the condition of #if is a constant");
        } else {
            u32 taken = k->integers[operand.constant].low != 0 ? then_body : else_body;
            if (taken != 0 && s->node_kinds[taken] == NODE_BLOCK) check_statement_list(c, s->node_a[taken]);
            else if (taken != 0) check_statement(c, taken);
        }
    } else {
        check_statement(c, then_body);
        if (else_body != 0) check_statement(c, else_body);
    }
    if (!is_when) scope_close(c, mark);
}

static void check_for(Checker *c, u32 node) {
    Source *s = c->source;
    u32 fields = s->node_a[node];
    u32 init = record_field(s, fields, 0);
    u32 condition = record_field(s, fields, 1);
    u32 post = record_field(s, fields, 2);
    u32 body = record_field(s, fields, 3);
    u32 label = record_field(s, fields, 4);
    u32 mark = c->local_count;
    scope_open(c);
    if (init != 0) check_statement(c, init);
    if (condition != 0) check_value_of_type(c, condition, TYPE_BOOL, "the condition has the type");
    if (post != 0) {
        if (s->node_kinds[post] == NODE_DECLARATION) error_at(c, post, "the post statement of a loop declares nothing");
        check_statement(c, post);
    }
    target_push(c, node, label_entity_of(c, label), true);
    check_statement(c, body);
    c->target_count--;
    scope_close(c, mark);
}

static void check_simd_contract_stmt(Checker *c, u32 node);

static void check_range_for(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    u32 fields = s->node_a[node];
    u32 values = record_field(s, fields, 0);
    u32 expression = record_field(s, fields, 1);
    u32 body = record_field(s, fields, 2);
    u32 label = record_field(s, fields, 3);
    u32 flags = record_field(s, fields, 4);
    u32 mark = c->local_count;
    scope_open(c);
    u32 value_types[2] = {TYPE_INVALID, TYPE_INVALID};
    u32 value_count = list_count(s, values);
    if (value_count > 2) error_at(c, node, "a range loop names a value and an index at most");
    if (s->node_kinds[expression] == NODE_RANGE) {
        // for i in a..<b: the integers of the range.
        u32 low = s->node_a[expression];
        u32 high = s->node_b[expression];
        Operand a = check_expression(c, low, TYPE_INVALID);
        Operand b = check_expression(c, high, a.mode != MODE_INVALID && !type_is_untyped(types, a.type) ? a.type : TYPE_INVALID);
        if (a.mode != MODE_INVALID && b.mode != MODE_INVALID) {
            u32 type = !type_is_untyped(types, a.type) ? a.type : !type_is_untyped(types, b.type) ? b.type : TYPE_INT;
            convert_to(c, low, &a, type, "the start of the range");
            convert_to(c, high, &b, type, "the end of the range");
            if (!type_is_integer(types, type) && types->kinds[type] != KIND_ENUM) error_with_type(c, expression, "a range loop counts integers, not", type);
            Operand range = {MODE_VALUE, type, 0};
            record(c, expression, range);
            value_types[0] = type;
            value_types[1] = TYPE_INT;
            if (s->token_kinds[s->node_tokens[expression]] == TOKEN_ELLIPSIS) error_at(c, expression, "a range is a..<b or a..=b");
            if (value_count == 2) error_at(c, node, "a range of integers gives one value");
        }
    } else {
        Operand operand = check_expression(c, expression, TYPE_INVALID);
        if (operand.mode != MODE_INVALID) {
            u32 type = operand.type;
            if (types->kinds[type] == KIND_POINTER && types->kinds[types->elements[type]] == KIND_ARRAY) type = types->elements[type];
            if (type_is_untyped(types, type)) {
                convert_to(c, expression, &operand, TYPE_STRING, "the value");
                type = TYPE_STRING;
            }
            Type_Kind kind = (Type_Kind)types->kinds[type];
            if (operand.mode == MODE_TYPE && kind == KIND_ENUM) {
                // for m in E: the members in the order of the declaration, as in Odin.
                value_types[0] = type;
                value_types[1] = TYPE_INT;
                if (flags & LOOP_REFERENCE) error_at(c, node, "for &x does not take an enumeration: its members are no variables");
            } else if (operand.mode == MODE_TYPE) {
                error_with_type(c, expression, "a range loop takes an array, a slice, a string, a range or an enumeration, not the type", type);
            } else if (kind == KIND_ARRAY || kind == KIND_SLICE) {
                value_types[0] = types->elements[type];
                value_types[1] = TYPE_INT;
                if (kind == KIND_ARRAY && types->bases[type] != 0) value_types[1] = types->bases[type];
                if ((flags & LOOP_REFERENCE) && kind == KIND_ARRAY && operand.mode != MODE_VARIABLE && types->kinds[operand.type] != KIND_POINTER) {
                    error_at(c, expression, "for &x takes an array with an address: a variable");
                }
            } else if (kind == KIND_TUPLE && s->node_kinds[expression] == NODE_CALL && (types->field_counts[type] == 2 || types->field_counts[type] == 3) &&
                       type_is_boolean(types, types->field_types[types->field_firsts[type] + types->field_counts[type] - 1])) {
                // for x, i in f(): an iterator, called before each turn until its last result is false, as in Odin.
                u32 first = types->field_firsts[type];
                value_types[0] = types->field_types[first];
                if (types->field_counts[type] == 3) value_types[1] = types->field_types[first + 1];
                else if (value_count == 2) error_at(c, node, "an iterator of two results gives one value: give it a third result for the index");
                if (flags & LOOP_REFERENCE) error_at(c, node, "for &x does not take an iterator: its values are no variables");
            } else if (kind == KIND_BIT_SET) {
                // The elements of the set, from the least, as in Odin.
                value_types[0] = types->elements[type];
                if (value_count == 2) error_at(c, node, "a range loop on a bit set gives one value: its element");
                if (flags & LOOP_REFERENCE) error_at(c, node, "for &x does not take a bit set: its elements are no variables");
                if (flags & LOOP_REVERSE) error_at(c, node, "#reverse does not take a bit set");
            } else if (kind == KIND_STRING) {
                // The runes of the string, and the byte index of each.
                value_types[0] = TYPE_RUNE;
                value_types[1] = TYPE_INT;
                if (flags & LOOP_REFERENCE) error_at(c, node, "for &x does not take a string: its runes are no variables");
            } else {
                error_with_type(c, expression, "a range loop takes an array, a slice, a string or a range, not", operand.type);
            }
        }
    }
    for (u32 i = 0; i < value_count && i < 2; i++) {
        u32 name_node = list_items(s, values)[i];
        u32 entity = local_variable(c, token_text(s, s->node_tokens[name_node]), name_node, value_types[i]);
        // The values of a loop are no variables to assign, as in Odin; with &, the first is the element.
        if (!(i == 0 && (flags & LOOP_REFERENCE))) c->program->entities.flags[entity] |= ENTITY_READ_ONLY;
        c->program->node_entities[name_node] = entity;
        scope_declare_local(c, entity, name_node);
    }
    if ((flags & LOOP_SIMD) != 0) {
        if (s->node_kinds[expression] != NODE_RANGE) {
            error_at(c, expression, "for #simd requires a counted integer range (a..<b or a..=b)");
        } else if (flags & LOOP_REVERSE) {
            error_at(c, node, "for #simd cannot be combined with #reverse");
        }
    }
    target_push(c, node, label_entity_of(c, label), true);
    if ((flags & LOOP_SIMD) != 0) c->simd_loop_depth++;
    check_statement(c, body);
    if ((flags & LOOP_SIMD) != 0) {
        c->simd_loop_depth--;
        check_simd_contract_stmt(c, body);
    }
    c->target_count--;
    scope_close(c, mark);
}

// Validates the contract of `for #simd`: no opaque calls, no nested loops,
// no early exits (`break`/`continue`/`return`/`defer`), and no non-select branches.
static void check_simd_contract_expr(Checker *c, u32 node) {
    Source *s = c->source;
    if (node != 0) {
        switch ((Node_Kind)s->node_kinds[node]) {
        case NODE_CALL: {
            u32 callee = s->node_a[node];
            u8 mode = c->program->node_modes[callee];
            if (mode != MODE_BUILTIN && mode != MODE_TYPE) {
                error_at(c, node, "for #simd refuses calls to non-builtin procedures");
            }
            u32 args = s->node_b[node];
            for (u32 i = 0; i < list_count(s, args); i++) check_simd_contract_expr(c, list_items(s, args)[i]);
            break;
        }
        case NODE_UNARY:
        case NODE_ADDRESS:
        case NODE_DEREFERENCE:
        case NODE_AUTO_CAST:
        case NODE_SELECTOR:
            check_simd_contract_expr(c, s->node_a[node]);
            break;
        case NODE_BINARY:
        case NODE_INDEX:
        case NODE_CAST:
            check_simd_contract_expr(c, s->node_a[node]);
            check_simd_contract_expr(c, s->node_b[node]);
            break;
        case NODE_TERNARY: {
            u32 f = s->node_a[node];
            check_simd_contract_expr(c, record_field(s, f, 0));
            check_simd_contract_expr(c, record_field(s, f, 1));
            check_simd_contract_expr(c, record_field(s, f, 2));
            break;
        }
        default: break;
        }
    }
}

static void check_simd_contract_stmt(Checker *c, u32 node) {
    Source *s = c->source;
    if (node != 0) {
        switch ((Node_Kind)s->node_kinds[node]) {
        case NODE_BLOCK: {
            u32 stmts = s->node_a[node];
            for (u32 i = 0; i < list_count(s, stmts); i++) check_simd_contract_stmt(c, list_items(s, stmts)[i]);
            break;
        }
        case NODE_EXPRESSION_STATEMENT:
            check_simd_contract_expr(c, s->node_a[node]);
            break;
        case NODE_ASSIGN: {
            u32 targets = s->node_a[node];
            u32 values = s->node_b[node];
            for (u32 i = 0; i < list_count(s, targets); i++) check_simd_contract_expr(c, list_items(s, targets)[i]);
            for (u32 i = 0; i < list_count(s, values); i++) check_simd_contract_expr(c, list_items(s, values)[i]);
            break;
        }
        case NODE_DECLARATION: {
            u32 values = record_field(s, s->node_a[node], 3);
            for (u32 i = 0; i < list_count(s, values); i++) check_simd_contract_expr(c, list_items(s, values)[i]);
            break;
        }
        case NODE_TAGGED: {
            Text name = token_text(s, s->node_tokens[node]);
            if (!text_equal(name, TEXT("reduce"))) check_simd_contract_stmt(c, s->node_a[node]);
            break;
        }
        case NODE_IF:
            if (s->token_kinds[s->node_tokens[node]] == TOKEN_HASH) {
                u32 f = s->node_a[node];
                if (c->program->constants.integers[c->program->node_constants[record_field(s, f, 1)]].low != 0) {
                    check_simd_contract_stmt(c, record_field(s, f, 2));
                } else {
                    check_simd_contract_stmt(c, record_field(s, f, 3));
                }
            } else {
                error_at(c, node, "for #simd refuses branches: use a ternary or select instead");
            }
            break;
        case NODE_FOR:
        case NODE_RANGE_FOR:
            error_at(c, node, "for #simd refuses nested loops");
            break;
        case NODE_SWITCH:
            error_at(c, node, "for #simd refuses switch statements");
            break;
        case NODE_BRANCH:
        case NODE_RETURN:
        case NODE_DEFER:
            error_at(c, node, "for #simd refuses early exits and defer");
            break;
        default: break;
        }
    }
}

static void check_switch_cases(Checker *c, u32 node, u32 tag, u32 tag_type, bool tag_ok, u32 union_type);

static void check_switch(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    u32 fields = s->node_a[node];
    u32 init = record_field(s, fields, 0);
    u32 tag = record_field(s, fields, 1);
    u32 clauses = record_field(s, fields, 2);
    u32 label = record_field(s, fields, 3);
    u32 flags = record_field(s, fields, 4);
    u32 mark = c->local_count;
    scope_open(c);
    if (init != 0) check_statement(c, init);
    u32 tag_type = TYPE_BOOL;
    bool tag_ok = true;
    bool addressable = false;
    u32 union_type = TYPE_INVALID;
    if (flags & SWITCH_TYPE) {
        // switch v in u: the value node is the right of the tag.
        Operand operand = check_expression(c, s->node_b[tag], TYPE_INVALID);
        addressable = operand.mode == MODE_VARIABLE;
        tag_ok = false;
        if (operand.mode != MODE_INVALID && types->kinds[operand.type] != KIND_UNION) {
            error_with_type(c, s->node_b[tag], "switch v in takes a union, not", operand.type);
        } else if (operand.mode != MODE_INVALID && (flags & SWITCH_REFERENCE) && operand.mode != MODE_VARIABLE) {
            error_at(c, s->node_b[tag], "switch &v in takes a variable: v is the variant in it");
        } else if (operand.mode != MODE_INVALID) {
            union_type = operand.type;
        }
    } else if (tag != 0) {
        Operand operand = check_expression(c, tag, TYPE_INVALID);
        tag_ok = operand.mode != MODE_INVALID;
        addressable = operand.mode == MODE_VARIABLE;
        if (tag_ok) {
            tag_type = type_default(types, operand.type);
            convert_to(c, tag, &operand, tag_type, "the value of the switch");
        }
    }
    target_push(c, node, label_entity_of(c, label), false);
    // A switch with patterns (src/md/features/match.md); the switches of
    // today keep their check and their lowering.
    bool type_switch = union_type != TYPE_INVALID;
    bool patterns = (type_switch || (tag_ok && tag != 0)) && switch_has_patterns(c, node, type_switch ? union_type : tag_type, type_switch);
    Operand plain = {MODE_INVALID, TYPE_INVALID, 0};
    record(c, node, plain);
    for (u32 i = 0; i < list_count(s, clauses) && tag == 0; i++) {
        u32 guard = record_field(s, s->node_a[list_items(s, clauses)[i]], 1);
        if (guard != 0) error_at(c, guard, "a switch with no value has no guard: its case is a condition");
    }
    if (patterns) check_switch_patterns(c, node, type_switch ? union_type : tag_type, addressable, type_switch ? s->node_a[tag] : 0, flags);
    else check_switch_cases(c, node, tag, tag_type, tag_ok, union_type);
    c->target_count--;
    scope_close(c, mark);
}

// The cases of a switch of today: constants, ranges, the types of a union, nil.
static void check_switch_cases(Checker *c, u32 node, u32 tag, u32 tag_type, bool tag_ok, u32 union_type) {
    Source *s = c->source;
    Types *types = c->types;
    Constants *k = &c->program->constants;
    u32 fields = s->node_a[node];
    u32 clauses = record_field(s, fields, 2);
    u32 flags = record_field(s, fields, 4);
    u32 defaults = 0;
    u32 clause_count = list_count(s, clauses);
    // The constant values of the cases, to find one twice.
    Temp scratch = scratch_begin(&c->arena, 1);
    Int128 *seen = ARENA_PUSH_ARRAY(scratch.arena, Int128, 4096);
    u32 seen_count = 0;
    u32 *seen_variants = ARENA_PUSH_ARRAY(scratch.arena, u32, 4096);
    u32 seen_variant_count = 0;
    bool any_range = false;
    for (u32 i = 0; i < clause_count; i++) {
        u32 clause = list_items(s, clauses)[i];
        u32 expressions = record_field(s, s->node_a[clause], 0);
        u32 statements = s->node_b[clause];
        if (list_count(s, expressions) == 0) {
            defaults++;
            if (defaults == 2) error_at(c, clause, "a switch has one default case");
        }
        // The cases of a switch on a type: variants, or nil.
        u32 single = TYPE_INVALID;
        for (u32 j = 0; j < list_count(s, expressions) && union_type != TYPE_INVALID; j++) {
            u32 expression = list_items(s, expressions)[j];
            bool is_nil = s->node_kinds[expression] == NODE_NAME && text_equal(token_text(s, s->node_tokens[expression]), TEXT("nil"));
            u32 variant = TYPE_INVALID;
            if (!is_nil) {
                variant = check_type(c, expression);
                bool found = false;
                for (u32 v = 0; v < types->field_counts[union_type]; v++) {
                    if (types->field_types[types->field_firsts[union_type] + v] == variant) found = true;
                }
                if (variant != TYPE_INVALID && !found) error_with_type(c, expression, "the union has no variant of this type", variant);
                for (u32 m = 0; m < seen_variant_count && variant != TYPE_INVALID; m++) {
                    if (seen_variants[m] == variant) error_at(c, expression, "another case has this variant");
                }
                if (seen_variant_count < 4096) seen_variants[seen_variant_count++] = variant;
            } else {
                Operand nil_operand = {MODE_VALUE, TYPE_UNTYPED_NIL, 0};
                record(c, expression, nil_operand);
            }
            single = list_count(s, expressions) == 1 && !is_nil ? variant : TYPE_INVALID;
        }
        for (u32 j = 0; j < list_count(s, expressions) && tag_ok; j++) {
            u32 expression = list_items(s, expressions)[j];
            if (s->node_kinds[expression] == NODE_RANGE) {
                any_range = true;
                Operand low = check_value_of_type(c, s->node_a[expression], tag_type, "the start of the range has the type");
                Operand high = check_value_of_type(c, s->node_b[expression], tag_type, "the end of the range has the type");
                if (low.mode != MODE_INVALID && high.mode != MODE_INVALID) {
                    if (low.mode != MODE_CONSTANT || high.mode != MODE_CONSTANT) error_at(c, expression, "a range of a case is two constants");
                    Operand range = {MODE_VALUE, tag_type, 0};
                    record(c, expression, range);
                }
            } else {
                Operand value = check_value_of_type(c, expression, tag_type, "the value of the case has the type");
                if (value.mode == MODE_CONSTANT && k->kinds[value.constant] == CONSTANT_INTEGER) {
                    Int128 v = k->integers[value.constant];
                    for (u32 m = 0; m < seen_count; m++) {
                        if (int128_equal(seen[m], v)) error_at(c, expression, "another case has this value");
                    }
                    if (seen_count < 4096) seen[seen_count++] = v;
                }
            }
        }
        u32 clause_mark = c->local_count;
        scope_open(c);
        if (union_type != TYPE_INVALID) {
            // The name of the switch: the variant in a case of one type, else the union.
            u32 name_node = s->node_a[tag];
            u32 value_type = single != TYPE_INVALID ? single : union_type;
            u32 entity = local_variable(c, token_text(s, s->node_tokens[name_node]), name_node, value_type);
            if (!(flags & SWITCH_REFERENCE)) c->program->entities.flags[entity] |= ENTITY_READ_ONLY;
            c->program->node_entities[clause] = entity;
            scope_declare_local(c, entity, name_node);
        }
        for (u32 j = 0; j < list_count(s, statements); j++) {
            u32 statement = list_items(s, statements)[j];
            bool is_fallthrough = s->node_kinds[statement] == NODE_BRANCH && s->token_kinds[s->node_tokens[statement]] == TOKEN_FALLTHROUGH;
            if (is_fallthrough && (j + 1 != list_count(s, statements) || i + 1 == clause_count)) {
                error_at(c, statement, "fallthrough ends a case that another case follows");
            }
            check_statement(c, statement);
        }
        scope_close(c, clause_mark);
    }
    // A switch on an enumeration or on the type of a union handles each
    // member or variant, or has a default case, or says #partial.
    bool partial = (flags & SWITCH_PARTIAL) != 0 || defaults > 0;
    if (!partial && tag_ok && !any_range && types->kinds[tag_type] == KIND_ENUM) {
        u32 first = types->field_firsts[tag_type];
        for (u32 m = 0; m < types->field_counts[tag_type]; m++) {
            bool handled = false;
            for (u32 i = 0; i < seen_count && !handled; i++) handled = int128_equal(seen[i], types->field_values[first + m]);
            if (!handled) {
                Output *out = c->diagnostics;
                error_at(c, node, "the switch does not handle a member: add a case, a default case, or #partial");
                output_c(out, "    member: ");
                output_text(out, types->field_names[first + m]);
                output_c(out, "\n");
                break;
            }
        }
    }
    if (!partial && union_type != TYPE_INVALID) {
        u32 first = types->field_firsts[union_type];
        for (u32 v = 0; v < types->field_counts[union_type]; v++) {
            bool handled = false;
            for (u32 i = 0; i < seen_variant_count && !handled; i++) handled = seen_variants[i] == types->field_types[first + v];
            if (!handled) {
                error_with_type(c, node, "the switch does not handle a variant: add a case, a default case, or #partial; the variant is", types->field_types[first + v]);
                break;
            }
        }
    }
    scratch_end(scratch);
}

// A statement after which the code of its block does not go on.
static bool terminates(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    Constants *k = &c->program->constants;
    bool result = false;
    if (node != 0) {
        switch ((Node_Kind)s->node_kinds[node]) {
        case NODE_RETURN:
            result = true;
            break;
        case NODE_BLOCK: {
            u32 list = s->node_a[node];
            u32 count = list_count(s, list);
            result = count > 0 && terminates(c, list_items(s, list)[count - 1]);
            break;
        }
        case NODE_EXPRESSION_STATEMENT: {
            u32 call = s->node_a[node];
            if (s->node_kinds[call] == NODE_CALL) {
                u32 callee = s->node_a[call];
                u32 entity = c->program->node_entities[callee];
                Entities *e = &c->program->entities;
                if (c->program->node_modes[callee] == MODE_BUILTIN) {
                    Builtin builtin = (Builtin)e->procedures[entity];
                    result = builtin == BUILTIN_PANIC || builtin == BUILTIN_UNREACHABLE || builtin == BUILTIN_TRAP;
                } else {
                    u32 type = c->program->node_types[callee];
                    result = types->kinds[type] == KIND_PROCEDURE && (types->flags[type] & TYPE_FLAG_DIVERGING);
                }
            }
            break;
        }
        case NODE_IF: {
            u32 fields = s->node_a[node];
            u32 condition = record_field(s, fields, 1);
            u32 else_body = record_field(s, fields, 3);
            bool is_when = s->token_kinds[s->node_tokens[node]] == TOKEN_HASH;
            if (is_when && c->program->node_modes[condition] == MODE_CONSTANT) {
                bool taken = k->integers[c->program->node_constants[condition]].low != 0;
                result = taken ? terminates(c, record_field(s, fields, 2)) : terminates(c, else_body);
            } else {
                result = else_body != 0 && terminates(c, record_field(s, fields, 2)) && terminates(c, else_body);
            }
            break;
        }
        case NODE_FOR:
            result = record_field(s, s->node_a[node], 1) == 0 && !c->node_broken[node];
            break;
        case NODE_SWITCH: {
            u32 clauses = record_field(s, s->node_a[node], 2);
            bool has_default = false;
            bool all = !c->node_broken[node];
            for (u32 i = 0; i < list_count(s, clauses); i++) {
                u32 clause = list_items(s, clauses)[i];
                u32 statements = s->node_b[clause];
                u32 count = list_count(s, statements);
                if (list_count(s, record_field(s, s->node_a[clause], 0)) == 0) has_default = true;
                u32 last = count > 0 ? list_items(s, statements)[count - 1] : 0;
                bool falls = last != 0 && s->node_kinds[last] == NODE_BRANCH && s->token_kinds[s->node_tokens[last]] == TOKEN_FALLTHROUGH;
                if (!falls && !terminates(c, last)) all = false;
            }
            result = has_default && all;
            break;
        }
        case NODE_TAGGED:
            result = terminates(c, s->node_a[node]);
            break;
        case NODE_PUSH_CONTEXT:
            // context = value nests the rest of its block here: a return at
            // the end of the rest ends the block.
            result = terminates(c, s->node_b[node]);
            break;
        default:
            break;
        }
    }
    return result;
}

void check_statement(Checker *c, u32 node) {
    Source *s = c->source;
    switch ((Node_Kind)s->node_kinds[node]) {
    case NODE_EXPRESSION_STATEMENT: {
        u32 expression = s->node_a[node];
        Node_Kind kind = (Node_Kind)s->node_kinds[expression];
        if (kind == NODE_TAGGED && c->speculative && text_equal(token_text(s, s->node_tokens[expression]), TEXT("insert"))) {
            // New nodes and a run: on one thread.
            speculation_fail();
        } else if (kind == NODE_TAGGED && text_equal(token_text(s, s->node_tokens[expression]), TEXT("insert"))) {
            // The statements of the text, in the scope of the insert. The
            // block of each check is new, so each instance has its own nodes.
            Text text;
            u32 code;
            if (insert_source(c, expression, &text, &code)) {
                u32 block = 0;
                if (code != 0) {
                    // A Code: its statements, parsed again with their places.
                    block = parse_block_again(c->arena, s, code, true);
                } else {
                    u32 file = source_add_generated(c->arena, s, s->token_starts[s->node_tokens[expression]], text, s->file_modules[c->current_file], true);
                    if (file != FILE_MOST) {
                        block = s->file_roots[file];
                        generated_imports(c, file, c->current_file);
                    }
                }
                if (block != 0) {
                    c->program->node_entities[expression] = block;
                    check_statement_list(c, s->node_a[block]);
                }
            }
            break;
        }
        Operand operand = check_expression(c, expression, TYPE_INVALID);
        // #force_inline f() and #force_no_inline f() are calls, as in Odin.
        u32 call = expression;
        if (kind == NODE_TAGGED && s->node_kinds[s->node_a[expression]] == NODE_CALL) {
            Text tag = token_text(s, s->node_tokens[expression]);
            if (text_equal(tag, TEXT("force_inline")) || text_equal(tag, TEXT("force_no_inline"))) {
                call = s->node_a[expression];
                kind = NODE_CALL;
            }
        }
        if (kind == NODE_CALL && operand.mode == MODE_VALUE) {
            u32 callee = s->node_a[call];
            u32 entity = node_names_entity(c->program, callee) ? c->program->node_entities[callee] : 0;
            if (entity != 0 && (c->program->entities.flags[entity] & ENTITY_REQUIRE_RESULTS)) error_at(c, call, "the procedure has @(require_results): use the results of this call");
        }
        if (kind != NODE_CALL && kind != NODE_DIRECTIVE && kind != NODE_OR_RETURN && kind != NODE_OR_BRANCH && operand.mode != MODE_INVALID) {
            error_at(c, expression, "this value is not used: a statement is a call, an assignment or a declaration");
        } else if (kind == NODE_CALL && operand.mode == MODE_TYPE) {
            error_at(c, expression, "this conversion is not used");
        }
        break;
    }
    case NODE_DECLARATION: check_local_declaration(c, node); break;
    case NODE_ASSIGN: check_assign(c, node); break;
    case NODE_BLOCK: {
        u32 mark = c->local_count;
        scope_open(c);
        u32 label = s->node_b[node];
        if (label != 0) target_push(c, node, label_entity_of(c, label), false);
        check_statement_list(c, s->node_a[node]);
        if (label != 0) c->target_count--;
        scope_close(c, mark);
        break;
    }
    case NODE_IF: check_if(c, node); break;
    case NODE_FOR: check_for(c, node); break;
    case NODE_RANGE_FOR: check_range_for(c, node); break;
    case NODE_SWITCH: check_switch(c, node); break;
    case NODE_DEFER:
        c->defer_depth++;
        check_statement(c, s->node_a[node]);
        c->defer_depth--;
        break;
    case NODE_RETURN: check_return(c, node); break;
    case NODE_BRANCH: check_branch(c, node); break;
    case NODE_TAGGED: {
        // #no_bounds_check, #bounds_check, #secure, and #reduce(op) target.
        Text name = token_text(s, s->node_tokens[node]);
        if (text_equal(name, TEXT("secure"))) {
            u32 inner = s->node_a[node];
            if (s->node_kinds[inner] != NODE_ASSIGN || s->token_kinds[s->node_tokens[inner]] != TOKEN_EQUAL ||
                list_count(s, s->node_a[inner]) != 1 || list_count(s, s->node_b[inner]) != 1) {
                error_at(c, node, "#secure takes a single assignment statement such as #secure x = {}");
            } else {
                check_statement(c, inner);
                u32 target = list_items(s, s->node_a[inner])[0];
                if (s->node_kinds[target] == NODE_NAME && c->program->node_entities[target] != 0) {
                    u32 ent = c->program->node_entities[target];
                    if (c->program->entities.kinds[ent] == ENTITY_VARIABLE) {
                        c->program->entities.flags[ent] |= ENTITY_ADDRESS_TAKEN;
                    }
                }
            }
        } else if (text_equal(name, TEXT("reduce"))) {
            if (c->simd_loop_depth == 0) {
                error_at(c, node, "#reduce is only valid inside a for #simd loop");
            } else {
                Operand target = check_expression(c, s->node_a[node], TYPE_INVALID);
                if (target.mode != MODE_INVALID) {
                    if (target.mode != MODE_VARIABLE) {
                        error_at(c, s->node_a[node], "#reduce takes a mutable variable");
                    } else if (!type_is_numeric(c->types, target.type)) {
                        error_with_type(c, s->node_a[node], "#reduce takes a numeric variable, not", target.type);
                    }
                }
            }
        } else {
            bool saved = c->bounds_off;
            if (text_equal(name, TEXT("no_bounds_check"))) c->bounds_off = true;
            if (text_equal(name, TEXT("bounds_check"))) c->bounds_off = false;
            check_statement(c, s->node_a[node]);
            c->bounds_off = saved;
        }
        break;
    }
    case NODE_USING: check_using(c, node); break;
    case NODE_PUSH_CONTEXT: check_push_context(c, node); break;
    default: error_at(c, node, "this statement comes with a later layer of the compiler"); break;
    }
}

void check_procedure_body(Checker *c, u32 procedure) {
    if (c->program->procedure_imports[procedure]) {
        // An import has no body to check.
        c->procedure_done[procedure] = 1;
        c->procedure_complete[procedure] = 1;
    } else {
        check_body(c, procedure);
    }
}

static void check_body(Checker *c, u32 procedure) {
    Program *program = c->program;
    Source *s = c->source;
    Types *types = c->types;
    if (c->speculative && procedure != c->job_procedure) {
        // Another body inside this one: it waits for the check on one thread.
        speculation_fail();
        return;
    }
    c->procedure_done[procedure] = 1;
    // A body can come inside another: save the state of the outer one.
    u32 saved_procedure = c->procedure;
    u32 saved_type = c->procedure_type;
    u32 saved_first_local = c->procedure_first_local;
    u32 saved_target_count = c->target_count;
    u32 saved_target_first = c->target_first;
    u32 saved_defer_depth = c->defer_depth;
    u32 saved_push_depth = c->push_depth;
    bool saved_bounds_off = c->bounds_off;
    u32 saved_file = c->current_file;
    u32 mark = c->local_count;
    c->procedure = procedure;
    c->procedure_type = program->procedure_types[procedure];
    c->procedure_first_local = c->local_count;
    // The targets of this body go above those of the outer one, which stay.
    c->target_first = c->target_count;
    c->defer_depth = 0;
    c->push_depth = 0;
    c->bounds_off = false;
    scope_open(c);
    program->procedure_entity_firsts[procedure] = c->speculative ? c->entity_next : program->entities.count;

    u32 node = program->procedure_nodes[procedure];
    c->current_file = file_of_node(s, node);
    u32 type_node = s->node_a[node];
    u32 body = record_field(s, s->node_b[node], 0);
    u32 tags = record_field(s, s->node_b[node], 1);
    for (u32 i = 0; i < list_count(s, tags); i++) {
        if (text_equal(token_text(s, s->node_tokens[list_items(s, tags)[i]]), TEXT("no_bounds_check"))) c->bounds_off = true;
    }
    u32 type = c->procedure_type;
    u32 first = types->field_firsts[type];
    u32 count = types->field_counts[type] + types->result_counts[type];
    for (u32 i = 0; i < count; i++) {
        Text name = types->field_names[first + i];
        if (name.count > 0) {
            u32 entity = local_variable(c, name, type_node, types->field_types[first + i]);
            program->entities.flags[entity] |= i < types->field_counts[type] ? ENTITY_PARAMETER : ENTITY_RESULT;
            program->entities.value_indexes[entity] = i;
            scope_declare_local(c, entity, type_node);
            if (types->field_flags[first + i] & FIELD_USING) using_declare(c, entity, type_node);
        }
    }
    if (s->node_kinds[body] == NODE_ASM_BODY) {
        asm_check_procedure(c, procedure, body);
    } else {
        check_statement_list(c, s->node_a[body]);
        if (types->result_counts[type] > 0 && !terminates(c, body)) {
            error_at(c, body, "the procedure has a result, so its body must end with a return");
        }
    }

    program->procedure_entity_ends[procedure] = c->speculative ? c->entity_next : program->entities.count;
    if (c->instance_depth > 0) snapshot_take(c, procedure);
    c->procedure_complete[procedure] = 1;
    scope_close(c, mark);
    c->procedure = saved_procedure;
    c->procedure_type = saved_type;
    c->procedure_first_local = saved_first_local;
    c->target_count = saved_target_count;
    c->target_first = saved_target_first;
    c->defer_depth = saved_defer_depth;
    c->push_depth = saved_push_depth;
    c->bounds_off = saved_bounds_off;
    c->current_file = saved_file;
}
