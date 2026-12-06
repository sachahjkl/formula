// A recursive descent with precedence climbing, for the grammar of Odin with
// the changes of formula. The nodes go in post-order into flat arrays: a
// child always has a smaller index than its parent.
#include "source.h"
#include "jobs.h"

const char *const node_kind_names[NODE_KIND_COUNT] = {
#define NODE_NAME_TEXT(name) #name,
    NODE_LIST(NODE_NAME_TEXT)
#undef NODE_NAME_TEXT
};

typedef struct Parser {
    Arena *arena;
    Source *source;
    u32 token;
    u32 end_token;   // the parse stops there: the end of a block parsed again
    bool failed;
    // In the head of an if, a for or a switch, '{' starts the body, not a
    // compound literal: as Odin, a literal there needs parentheses.
    i32 expression_level;
    // The items of the lists being built, before each is copied to extra.
    U32_Array stack;
    // A chunk of a file parsed on a thread: its nodes and its words of extra
    // go to ranges that the file gave it, and its first error waits for the
    // join, which reports the errors of the chunks in their order.
    bool ranged;
    u32 node_next;
    u32 node_limit;
    u32 extra_next;
    u32 extra_limit;
    u32 error_token;
    const char *error_message;
} Parser;

static Token_Kind peek(Parser *p) {
    return p->token >= p->end_token ? TOKEN_END : (Token_Kind)p->source->token_kinds[p->token];
}

static Token_Kind peek_at(Parser *p, u32 ahead) {
    u32 index = p->token + ahead;
    Token_Kind result = TOKEN_END;
    if (index < p->source->token_count && index < p->end_token) result = (Token_Kind)p->source->token_kinds[index];
    return result;
}

static bool peek_name(Parser *p, const char *name) {
    return peek(p) == TOKEN_NAME && text_equal(token_text(p->source, p->token), text_of_c(name));
}

static u32 node_add(Parser *p, Node_Kind kind, u32 token, u32 a, u32 b) {
    Source *s = p->source;
    u32 index;
    if (p->ranged) {
        if (p->node_next == p->node_limit) fault_stop(__FILE__, __LINE__, "the nodes of a chunk passed their bound");
        index = p->node_next++;
    } else {
        if (s->node_count == s->node_capacity) fault_stop(__FILE__, __LINE__, "the nodes passed their bound");
        index = s->node_count++;
    }
    s->node_kinds[index] = (u8)kind;
    // A node comes when its tokens are read: its last one is the one before
    // the parser, or its own token when the parser has not passed it yet.
    u32 last = p->token > 0 ? p->token - 1 : 0;
    s->node_ends[index] = last > token ? last : token;
    s->node_tokens[index] = token;
    s->node_a[index] = a;
    s->node_b[index] = b;
    return index;
}

static void fail_at(Parser *p, u32 token, const char *message) {
    if (!p->failed && p->ranged) {
        p->error_token = token;
        p->error_message = message;
    } else if (!p->failed) {
        source_error(p->source, p->source->token_starts[token], message);
    }
    p->failed = true;
}

static void fail(Parser *p, const char *message) {
    fail_at(p, p->token, message);
}

static bool accept(Parser *p, Token_Kind kind) {
    bool result = peek(p) == kind;
    if (result) p->token++;
    return result;
}

static bool expect(Parser *p, Token_Kind kind, const char *message) {
    bool result = !p->failed && peek(p) == kind;
    if (result) p->token++;
    else if (!p->failed) fail(p, message);
    return result;
}

static void skip_semicolons(Parser *p) {
    while (peek(p) == TOKEN_SEMICOLON) p->token++;
}

// Lists: the items go on the stack of the parser, then to extra at the end.
static u32 list_begin(Parser *p) {
    return p->stack.count;
}

static void list_push(Parser *p, u32 item) {
    if (p->stack.count < p->stack.capacity) {
        p->stack.items[p->stack.count++] = item;
    } else {
        u32_array_push(p->arena, &p->stack, item);
    }
}

// A word of extra: at the end of extra, or in the range of a chunk.
static void extra_add(Parser *p, u32 word) {
    if (p->ranged) {
        if (p->extra_next == p->extra_limit) fault_stop(__FILE__, __LINE__, "the extra words of a chunk passed their bound");
        p->source->extra.items[p->extra_next++] = word;
    } else {
        U32_Array *extra = &p->source->extra;
        if (extra->count < extra->capacity) {
            extra->items[extra->count++] = word;
        } else {
            u32_array_push(p->arena, extra, word);
        }
    }
}

static u32 extra_place(Parser *p) {
    return p->ranged ? p->extra_next : p->source->extra.count;
}

static u32 list_end(Parser *p, u32 mark) {
    u32 count = p->stack.count - mark;
    u32 index;
    if (p->ranged) {
        if (p->extra_next + count + 1 > p->extra_limit) fault_stop(__FILE__, __LINE__, "the extra words of a chunk passed their bound");
        index = p->extra_next;
        u32 *dst = p->source->extra.items + index;
        dst[0] = count;
        for (u32 i = 0; i < count; i++) dst[1 + i] = p->stack.items[mark + i];
        p->extra_next = index + count + 1;
    } else {
        U32_Array *extra = &p->source->extra;
        u32 needed = extra->count + count + 1;
        if (needed > extra->capacity) {
            u32 capacity = extra->capacity == 0 ? 64 : extra->capacity * 2;
            while (capacity < needed) capacity *= 2;
            u32 *items = ARENA_PUSH_ARRAY_UNINITIALIZED(p->arena, u32, capacity);
            if (extra->count > 0) memcpy(items, extra->items, sizeof(u32) * extra->count);
            extra->items = items;
            extra->capacity = capacity;
        }
        index = extra->count;
        u32 *dst = extra->items + index;
        dst[0] = count;
        for (u32 i = 0; i < count; i++) dst[1 + i] = p->stack.items[mark + i];
        extra->count = needed;
    }
    p->stack.count = mark;
    return index;
}

static u32 empty_list(Parser *p) {
    return list_end(p, list_begin(p));
}

// context = value, among the statements on the stack from the mark: the
// statements after it become the body of a push_context of the value, so
// the old context comes back at the end of the list and at each exit, as
// in Odin (src/md/features/context.md, "An assignment to the context").
// From the last one back, so that a later assignment nests in an earlier one.
static void context_assignments_nest(Parser *p, u32 mark) {
    Source *s = p->source;
    for (u32 i = p->stack.count; i > mark && !p->failed; i--) {
        u32 statement = p->stack.items[i - 1];
        bool assigns = statement != 0 && s->node_kinds[statement] == NODE_ASSIGN && s->token_kinds[s->node_tokens[statement]] == TOKEN_EQUAL &&
                       list_count(s, s->node_a[statement]) == 1 && list_count(s, s->node_b[statement]) == 1 &&
                       s->node_kinds[list_items(s, s->node_a[statement])[0]] == NODE_CONTEXT;
        if (assigns) {
            u32 target = list_items(s, s->node_a[statement])[0];
            u32 value = list_items(s, s->node_b[statement])[0];
            u32 rest = list_end(p, i);
            u32 body = node_add(p, NODE_BLOCK, s->node_tokens[statement], rest, 0);
            p->stack.items[i - 1] = node_add(p, NODE_PUSH_CONTEXT, s->node_tokens[target], value, body);
        }
    }
}

static u32 record_make(Parser *p, u32 count, const u32 *fields) {
    u32 index = extra_place(p);
    for (u32 i = 0; i < count; i++) extra_add(p, fields[i]);
    return index;
}

static u32 parse_expression(Parser *p);
static u32 parse_binary(Parser *p, int precedence);
static u32 parse_unary(Parser *p);
static u32 parse_type(Parser *p);
static u32 parse_block(Parser *p, u32 label);
static u32 parse_statement(Parser *p);
static u32 parse_field_list(Parser *p, Token_Kind close, bool allow_unnamed);
static u32 parse_procedure(Parser *p, u32 tag_list_mark, bool has_tags);
static u32 parse_import(Parser *p);
static void parse_items(Parser *p);

static u32 parse_expression_list(Parser *p) {
    u32 result = 0;
    u32 mark = list_begin(p);
    do {
        u32 e = parse_expression(p);
        if (!p->failed) list_push(p, e);
    } while (!p->failed && accept(p, TOKEN_COMMA));
    // A failed list leaves its items on the stack: the parse stops anyway.
    if (!p->failed) result = list_end(p, mark);
    return result;
}

// Arguments of a call and elements of a compound literal: name = value is a
// FIELD_VALUE. A trailing comma is allowed.
static u32 parse_element_list(Parser *p, Token_Kind close) {
    u32 mark = list_begin(p);
    p->expression_level++;
    while (peek(p) != close && !p->failed) {
        skip_semicolons(p);
        if (peek(p) == close) break;
        u32 token = p->token;
        u32 e;
        if (peek(p) == TOKEN_ELLIPSIS) {
            // A variadic spread: f(..xs).
            p->token++;
            u32 inner = parse_expression(p);
            e = node_add(p, NODE_UNARY, token, inner, 0);
        } else {
            e = parse_expression(p);
        }
        if (p->failed) break;
        if (peek(p) == TOKEN_EQUAL) {
            u32 equal = p->token++;
            u32 value = parse_expression(p);
            if (p->failed) break;
            e = node_add(p, NODE_FIELD_VALUE, equal, e, value);
        }
        list_push(p, e);
        skip_semicolons(p);
        if (!accept(p, TOKEN_COMMA)) break;
    }
    skip_semicolons(p);
    p->expression_level--;
    u32 list = list_end(p, mark);
    if (!p->failed && peek(p) != close) fail(p, close == TOKEN_RIGHT_PARENTHESIS ? "expected ',' or ')'" : "expected ',' or '}'");
    if (!p->failed) p->token++;
    return list;
}

static bool is_directive_with_expression(Text name) {
    return text_equal(name, TEXT("run")) || text_equal(name, TEXT("simd")) || text_equal(name, TEXT("soa")) ||
           text_equal(name, TEXT("sparse")) || text_equal(name, TEXT("partial")) || text_equal(name, TEXT("force_inline")) ||
           text_equal(name, TEXT("force_no_inline")) || text_equal(name, TEXT("type")) ||
           text_equal(name, TEXT("code")) || text_equal(name, TEXT("insert")) ||
           text_equal(name, TEXT("no_bounds_check")) || text_equal(name, TEXT("bounds_check"));
}

// '#' name, then arguments, an expression, or nothing.
static u32 parse_directive(Parser *p) {
    u32 result = 0;
    p->token++;
    u32 name = p->token;
    if (expect(p, TOKEN_NAME, "expected the name of a directive after '#'")) {
        Text text = token_text(p->source, name);
        if (text_equal(text, TEXT("add_context"))) {
            // #add_context name: T = default, a field of the context.
            u32 inner = parse_statement(p);
            if (!p->failed) result = node_add(p, NODE_TAGGED, name, inner, 0);
        } else if (is_directive_with_expression(text)) {
            u32 inner;
            if (text_equal(text, TEXT("code")) && peek(p) == TOKEN_LEFT_BRACE) {
                inner = parse_block(p, 0);
            } else if (text_equal(text, TEXT("simd")) || text_equal(text, TEXT("soa")) || text_equal(text, TEXT("sparse")) ||
                       text_equal(text, TEXT("partial"))) {
                // A type: #simd[4]f32, #partial [E]T, and a compound literal after it.
                inner = parse_type(p);
            } else if (text_equal(text, TEXT("force_inline")) || text_equal(text, TEXT("force_no_inline"))) {
                inner = parse_unary(p);
            } else {
                inner = parse_expression(p);
            }
            if (!p->failed) result = node_add(p, NODE_TAGGED, name, inner, 0);
        } else {
            u32 arguments = 0;
            if (peek(p) == TOKEN_LEFT_PARENTHESIS) {
                p->token++;
                arguments = parse_element_list(p, TOKEN_RIGHT_PARENTHESIS);
            }
            result = node_add(p, NODE_DIRECTIVE, name, arguments, 0);
        }
    }
    return result;
}

static u32 parse_struct_type(Parser *p) {
    u32 result = 0;
    u32 token = p->token++;
    u32 flags = 0;
    u32 polymorphic = 0;
    u32 align = 0;
    if (peek(p) == TOKEN_LEFT_PARENTHESIS) {
        p->token++;
        polymorphic = parse_field_list(p, TOKEN_RIGHT_PARENTHESIS, false);
    }
    // An error in a directive ends the record at once. An error in the
    // parameters does not: the where clause is parsed, then '{' fails.
    bool stop = false;
    while (peek(p) == TOKEN_HASH && !p->failed) {
        p->token++;
        u32 name = p->token;
        if (expect(p, TOKEN_NAME, "expected the name of a directive")) {
            Text text = token_text(p->source, name);
            if (text_equal(text, TEXT("packed"))) flags |= STRUCT_PACKED;
            else if (text_equal(text, TEXT("raw_union"))) flags |= STRUCT_RAW_UNION;
            else if (text_equal(text, TEXT("align"))) {
                if (expect(p, TOKEN_LEFT_PARENTHESIS, "expected '(' after #align")) {
                    align = parse_expression(p);
                    expect(p, TOKEN_RIGHT_PARENTHESIS, "expected ')'");
                }
            } else {
                fail_at(p, name, "a record knows #packed, #raw_union and #align");
            }
        }
        stop = p->failed;
    }
    if (!stop) {
        u32 where_mark = list_begin(p);
        if (accept(p, TOKEN_WHERE)) {
            // The '{' after the clause starts the body or the fields, never a literal.
            i32 level = p->expression_level;
            p->expression_level = -1;
            do {
                list_push(p, parse_binary(p, 1));
            } while (!p->failed && accept(p, TOKEN_COMMA));
            p->expression_level = level;
        }
        u32 where = list_end(p, where_mark);
        skip_semicolons(p);
        if (expect(p, TOKEN_LEFT_BRACE, "expected '{' to start the fields")) {
            u32 fields = parse_field_list(p, TOKEN_RIGHT_BRACE, false);
            if (!p->failed) {
                u32 fields_record[5] = {flags, polymorphic, where, fields, align};
                result = node_add(p, NODE_STRUCT_TYPE, token, record_make(p, 5, fields_record), 0);
            }
        }
    }
    return result;
}

static u32 parse_union_type(Parser *p) {
    u32 result = 0;
    u32 token = p->token++;
    u32 flags = 0;
    u32 polymorphic = 0;
    u32 align = 0;
    if (peek(p) == TOKEN_LEFT_PARENTHESIS) {
        p->token++;
        polymorphic = parse_field_list(p, TOKEN_RIGHT_PARENTHESIS, false);
    }
    // An error in a directive ends the union at once. An error in the
    // parameters does not: the where clause is parsed, then '{' fails.
    bool stop = false;
    while (peek(p) == TOKEN_HASH && !p->failed) {
        p->token++;
        u32 name = p->token;
        if (expect(p, TOKEN_NAME, "expected the name of a directive")) {
            Text text = token_text(p->source, name);
            if (text_equal(text, TEXT("no_nil"))) flags |= UNION_NO_NIL;
            else if (text_equal(text, TEXT("shared_nil"))) flags |= UNION_SHARED_NIL;
            else if (text_equal(text, TEXT("align"))) {
                if (expect(p, TOKEN_LEFT_PARENTHESIS, "expected '(' after #align")) {
                    align = parse_expression(p);
                    expect(p, TOKEN_RIGHT_PARENTHESIS, "expected ')'");
                }
            } else {
                fail_at(p, name, "a union knows #no_nil, #shared_nil and #align");
            }
        }
        stop = p->failed;
    }
    if (!stop) {
        u32 where_mark = list_begin(p);
        if (accept(p, TOKEN_WHERE)) {
            // The '{' after the clause starts the body or the fields, never a literal.
            i32 level = p->expression_level;
            p->expression_level = -1;
            do {
                list_push(p, parse_binary(p, 1));
            } while (!p->failed && accept(p, TOKEN_COMMA));
            p->expression_level = level;
        }
        u32 where = list_end(p, where_mark);
        skip_semicolons(p);
        if (expect(p, TOKEN_LEFT_BRACE, "expected '{' to start the variants")) {
            u32 mark = list_begin(p);
            for (;;) {
                skip_semicolons(p);
                if (peek(p) == TOKEN_RIGHT_BRACE || p->failed) break;
                list_push(p, parse_type(p));
                skip_semicolons(p);
                if (!accept(p, TOKEN_COMMA)) break;
            }
            u32 variants = list_end(p, mark);
            skip_semicolons(p);
            if (expect(p, TOKEN_RIGHT_BRACE, "expected ',' or '}'")) {
                u32 fields_record[5] = {flags, polymorphic, where, variants, align};
                result = node_add(p, NODE_UNION_TYPE, token, record_make(p, 5, fields_record), 0);
            }
        }
    }
    return result;
}

static u32 parse_enum_type(Parser *p) {
    u32 result = 0;
    u32 token = p->token++;
    u32 backing = 0;
    if (peek(p) != TOKEN_LEFT_BRACE) backing = parse_type(p);
    if (!p->failed) skip_semicolons(p);
    if (expect(p, TOKEN_LEFT_BRACE, "expected '{' to start the members")) {
        u32 members = parse_element_list(p, TOKEN_RIGHT_BRACE);
        result = node_add(p, NODE_ENUM_TYPE, token, backing, members);
    }
    return result;
}

static u32 parse_bit_set_type(Parser *p) {
    u32 result = 0;
    u32 token = p->token++;
    if (expect(p, TOKEN_LEFT_BRACKET, "expected '[' after bit_set")) {
        p->expression_level++;
        u32 element = parse_expression(p);
        u32 backing = 0;
        if (accept(p, TOKEN_SEMICOLON)) backing = parse_type(p);
        p->expression_level--;
        if (expect(p, TOKEN_RIGHT_BRACKET, "expected ']' to close the bit set")) result = node_add(p, NODE_BIT_SET_TYPE, token, element, backing);
    }
    return result;
}

// '[' starts an array, a slice, a multi-pointer, or an enumerated array.
static bool token_starts_type(Token_Kind kind) {
    return kind == TOKEN_NAME || kind == TOKEN_STRUCT || kind == TOKEN_DISTINCT ||
           kind == TOKEN_UNION || kind == TOKEN_ENUM || kind == TOKEN_BIT_SET ||
           kind == TOKEN_PROC || kind == TOKEN_CARET || kind == TOKEN_LEFT_BRACKET ||
           kind == TOKEN_HASH || kind == TOKEN_DOLLAR || kind == TOKEN_TYPEID;
}

static u32 parse_bracket_type(Parser *p) {
    u32 result = 0;
    u32 token = p->token++;
    if (accept(p, TOKEN_RIGHT_BRACKET)) {
        u32 element = parse_type(p);
        result = node_add(p, NODE_SLICE_TYPE, token, element, 0);
    } else if (peek(p) == TOKEN_CARET && peek_at(p, 1) == TOKEN_RIGHT_BRACKET) {
        p->token += 2;
        u32 is_volatile = 0;
        if (peek_name(p, "volatile") && token_starts_type(peek_at(p, 1))) {
            p->token++;
            is_volatile = 1;
        }
        u32 element = parse_type(p);
        result = node_add(p, NODE_MULTI_POINTER_TYPE, token, element, is_volatile);
    } else if (peek(p) == TOKEN_QUESTION && peek_at(p, 1) == TOKEN_RIGHT_BRACKET) {
        p->token += 2;
        u32 element = parse_type(p);
        result = node_add(p, NODE_ARRAY_TYPE, token, 0, element);
    } else if (peek_name(p, "dynamic")) {
        fail(p, "formula has no [dynamic]T: use Array(T) of the base library, whose procedures take an allocator");
    } else {
        p->expression_level++;
        u32 count = parse_expression(p);
        p->expression_level--;
        if (expect(p, TOKEN_RIGHT_BRACKET, "expected ']' after the count of the array")) {
            u32 element = parse_type(p);
            result = node_add(p, NODE_ARRAY_TYPE, token, count, element);
        }
    }
    return result;
}

static u32 parse_procedure_type(Parser *p) {
    u32 result = 0;
    u32 token = p->token++;
    u32 convention = 0;
    if (peek(p) == TOKEN_STRING) convention = p->token++;
    if (peek(p) == TOKEN_LEFT_BRACE) {
        // proc{a, b}: a group of procedures.
        p->token++;
        u32 list = parse_element_list(p, TOKEN_RIGHT_BRACE);
        result = node_add(p, NODE_PROCEDURE_GROUP, token, list, 0);
    } else if (expect(p, TOKEN_LEFT_PARENTHESIS, "expected '(' to start the parameters")) {
        u32 parameters = parse_field_list(p, TOKEN_RIGHT_PARENTHESIS, true);
        u32 results = 0;
        u32 flags = 0;
        if (!p->failed && accept(p, TOKEN_ARROW)) {
            if (accept(p, TOKEN_NOT)) {
                flags |= PROCEDURE_DIVERGING;
                results = empty_list(p);
            } else if (peek(p) == TOKEN_LEFT_PARENTHESIS) {
                p->token++;
                results = parse_field_list(p, TOKEN_RIGHT_PARENTHESIS, true);
            } else {
                u32 type_token = p->token;
                u32 type = parse_type(p);
                if (!p->failed) {
                    u32 mark = list_begin(p);
                    u32 names = empty_list(p);
                    u32 field_record[5] = {0, names, type, 0, 0};
                    list_push(p, node_add(p, NODE_FIELD, type_token, record_make(p, 5, field_record), 0));
                    results = list_end(p, mark);
                }
            }
        } else if (!p->failed) {
            results = empty_list(p);
        }
        if (!p->failed) {
            u32 type_record[4] = {convention, parameters, results, flags};
            result = node_add(p, NODE_PROCEDURE_TYPE, token, record_make(p, 4, type_record), 0);
        }
    }
    return result;
}

// A procedure type, then the tags, the where clauses and the body: a literal.
// With no body and no '---', it is a type.
static u32 parse_procedure(Parser *p, u32 tag_list_mark, bool has_tags) {
    u32 token = p->token;
    // The nodes of the procedure are the ones made from here to its own node.
    u32 first_node = p->ranged ? p->node_next : p->source->node_count;
    u32 type = parse_procedure_type(p);
    // A type that failed, or a group of procedures, is the result as it is.
    bool literal = !p->failed && p->source->node_kinds[type] != NODE_PROCEDURE_GROUP;
    u32 result = literal ? 0 : type;
    u32 tags = 0;
    u32 where = 0;
    if (literal) {
        u32 mark = has_tags ? tag_list_mark : list_begin(p);
        while (peek(p) == TOKEN_HASH && !p->failed) {
            p->token++;
            u32 name = p->token;
            if (expect(p, TOKEN_NAME, "expected the name of a tag")) list_push(p, node_add(p, NODE_DIRECTIVE, name, 0, 0));
        }
        if (!p->failed) tags = list_end(p, mark);
    }
    if (literal && !p->failed) {
        u32 where_mark = list_begin(p);
        if (accept(p, TOKEN_WHERE)) {
            // The '{' after the clause starts the body or the fields, never a literal.
            i32 level = p->expression_level;
            p->expression_level = -1;
            do {
                list_push(p, parse_binary(p, 1));
            } while (!p->failed && accept(p, TOKEN_COMMA));
            p->expression_level = level;
        }
        where = list_end(p, where_mark);
    }
    if (literal && !p->failed && peek(p) == TOKEN_UNDEFINED) {
        // A declaration with no body: the build binds it to an import.
        p->token++;
        u32 fields[4] = {0, tags, where, first_node};
        result = node_add(p, NODE_PROCEDURE, token, type, record_make(p, 4, fields));
    } else if (literal && !p->failed) {
        // Odin allows a new line before the body when a where clause ends the line.
        if (list_count(p->source, where) > 0) skip_semicolons(p);
        // In the place of a type, as Odin, a procedure type takes no body: in
        // [E]proc() -> bool {...}, the '{' starts the compound literal.
        bool type_place = p->expression_level < 0 && list_count(p->source, where) == 0 && list_count(p->source, tags) == 0;
        if (peek(p) != TOKEN_LEFT_BRACE || type_place) {
            if (list_count(p->source, tags) > 0 || list_count(p->source, where) > 0) fail(p, "expected the body of the procedure");
            else result = type;
        } else {
            u32 body = parse_block(p, 0);
            if (!p->failed) {
                u32 fields[4] = {body, tags, where, first_node};
                result = node_add(p, NODE_PROCEDURE, token, type, record_make(p, 4, fields));
            }
        }
    }
    return result;
}

static u32 parse_asm_procedure(Parser *p) {
    u32 result = 0;
    u32 token = p->token;
    u32 first_node = p->ranged ? p->node_next : p->source->node_count;
    p->token += 2; // '#' 'asm'
    u32 convention = 0;
    if (peek(p) == TOKEN_STRING) convention = p->token++;
    u32 type = 0;
    if (expect(p, TOKEN_LEFT_PARENTHESIS, "expected '(' to start the asm parameters")) {
        u32 parameters = parse_field_list(p, TOKEN_RIGHT_PARENTHESIS, true);
        u32 results = 0;
        u32 flags = 0;
        if (!p->failed && accept(p, TOKEN_ARROW)) {
            if (accept(p, TOKEN_NOT)) {
                flags |= PROCEDURE_DIVERGING;
                results = empty_list(p);
            } else if (peek(p) == TOKEN_LEFT_PARENTHESIS) {
                p->token++;
                results = parse_field_list(p, TOKEN_RIGHT_PARENTHESIS, true);
            } else {
                u32 type_token = p->token;
                i32 saved_level = p->expression_level;
                p->expression_level = -2;
                u32 ret_type = parse_unary(p);
                p->expression_level = saved_level;
                if (!p->failed) {
                    u32 mark = list_begin(p);
                    u32 names = empty_list(p);
                    u32 field_record[5] = {0, names, ret_type, 0, 0};
                    list_push(p, node_add(p, NODE_FIELD, type_token, record_make(p, 5, field_record), 0));
                    results = list_end(p, mark);
                }
            }
        } else if (!p->failed) {
            results = empty_list(p);
        }
        if (!p->failed) {
            u32 type_record[4] = {convention, parameters, results, flags};
            type = node_add(p, NODE_PROCEDURE_TYPE, token, record_make(p, 4, type_record), 0);
        }
    }
    u32 body_token = 0;
    u32 spec_start = 0;
    u32 spec_end = 0;
    u32 body_start = 0;
    u32 body_end = 0;
    if (!p->failed) {
        u32 look = p->token;
        while (p->source->token_kinds[look] == TOKEN_SEMICOLON) look++;
        if (p->source->token_kinds[look] == TOKEN_LEFT_BRACKET) {
            p->token = look;
            body_token = p->token++;
            spec_start = p->token;
            while (peek(p) != TOKEN_RIGHT_BRACKET && peek(p) != TOKEN_END && !p->failed) {
                skip_semicolons(p);
                if (peek(p) == TOKEN_RIGHT_BRACKET) break;
                if (accept(p, TOKEN_HASH)) {
                    u32 dir = p->token;
                    if (expect(p, TOKEN_NAME, "expected an asm directive after '#'")) {
                        Text d = token_text(p->source, dir);
                        if (text_equal(d, TEXT("volatile"))) {
                            // Valid directive.
                        } else if (text_equal(d, TEXT("clobber"))) {
                            if (accept(p, TOKEN_PERCENT)) {
                                expect(p, TOKEN_NAME, "expected a register name after '%'");
                            } else if (peek_name(p, "memory")) {
                                p->token++;
                            } else {
                                fail(p, "expected 'memory' or a register name after '#clobber'");
                            }
                        } else {
                            fail_at(p, dir, "unknown asm directive: expected '#volatile' or '#clobber'");
                        }
                    }
                } else if (peek(p) == TOKEN_NAME) {
                    p->token++;
                    bool tied = accept(p, TOKEN_ARROW);
                    if (tied) expect(p, TOKEN_NAME, "expected a result name after '->'");
                    if (!p->failed && (!tied || peek(p) == TOKEN_EQUAL)) {
                        if (expect(p, TOKEN_EQUAL, "expected '=' or '->' in asm constraint")) {
                            if (expect(p, TOKEN_PERCENT, "expected '%' before register name in asm constraint")) {
                                if (expect(p, TOKEN_NAME, "expected a register name after '%'")) {
                                    if (accept(p, TOKEN_PERIOD)) {
                                        expect(p, TOKEN_NAME, "expected a flag name after '.'");
                                    }
                                }
                            }
                        }
                    }
                } else {
                    fail(p, "expected an asm constraint or directive");
                }
                if (!p->failed) {
                    skip_semicolons(p);
                    if (peek(p) != TOKEN_RIGHT_BRACKET && !accept(p, TOKEN_COMMA)) {
                        fail(p, "expected ',' or ']' after asm constraint");
                    }
                }
            }
            spec_end = p->token;
            if (!p->failed) expect(p, TOKEN_RIGHT_BRACKET, "expected ']' to close asm constraints");
        }
    }
    if (!p->failed) {
        u32 look = p->token;
        while (p->source->token_kinds[look] == TOKEN_SEMICOLON) look++;
        if (p->source->token_kinds[look] == TOKEN_LEFT_BRACE) p->token = look;
        if (body_token == 0) body_token = p->token;
        if (expect(p, TOKEN_LEFT_BRACE, "expected '{' to start the asm body")) {
            body_start = p->token;
            while (peek(p) != TOKEN_RIGHT_BRACE && peek(p) != TOKEN_END && !p->failed) {
                if (peek(p) == TOKEN_LEFT_BRACE) {
                    fail(p, "unexpected '{' inside asm body");
                } else {
                    p->token++;
                }
            }
            body_end = p->token;
            if (!p->failed) expect(p, TOKEN_RIGHT_BRACE, "expected '}' to close the asm body");
        }
    }
    if (!p->failed) {
        u32 asm_record[4] = {spec_start, spec_end, body_start, body_end};
        u32 body = node_add(p, NODE_ASM_BODY, body_token, record_make(p, 4, asm_record), 0);
        u32 tags = empty_list(p);
        u32 where = empty_list(p);
        u32 fields[4] = {body, tags, where, first_node};
        result = node_add(p, NODE_PROCEDURE, token, type, record_make(p, 4, fields));
    }
    return result;
}

static u32 parse_operand(Parser *p) {
    u32 result = 0;
    u32 token = p->token;
    switch (peek(p)) {
    case TOKEN_NAME:
        p->token++;
        if (peek(p) == TOKEN_LEFT_BRACKET && text_equal(token_text(p->source, token), TEXT("map"))) {
            fail_at(p, token, "formula has no map type: use Map(K, V) of the base library, whose procedures take an allocator");
        } else {
            result = node_add(p, NODE_NAME, token, 0, 0);
        }
        break;
    case TOKEN_INTEGER: p->token++; result = node_add(p, NODE_INTEGER, token, 0, 0); break;
    case TOKEN_FLOAT: p->token++; result = node_add(p, NODE_FLOAT, token, 0, 0); break;
    case TOKEN_RUNE: p->token++; result = node_add(p, NODE_RUNE, token, 0, 0); break;
    case TOKEN_STRING: p->token++; result = node_add(p, NODE_STRING, token, 0, 0); break;
    case TOKEN_UNDEFINED: p->token++; result = node_add(p, NODE_UNDEFINED, token, 0, 0); break;
    case TOKEN_CONTEXT: p->token++; result = node_add(p, NODE_CONTEXT, token, 0, 0); break;
    case TOKEN_PERIOD: {
        p->token++;
        u32 name = p->token;
        if (expect(p, TOKEN_NAME, "expected a name after '.'")) result = node_add(p, NODE_IMPLICIT_SELECTOR, name, 0, 0);
        break;
    }
    case TOKEN_LEFT_PARENTHESIS: {
        p->token++;
        p->expression_level++;
        i32 saved = p->expression_level;
        if (p->expression_level < 1) p->expression_level = 1;
        u32 inner = parse_expression(p);
        p->expression_level = saved - 1;
        // A new line can come before the ')': return(\n f(x)\n).
        if (!p->failed) skip_semicolons(p);
        if (expect(p, TOKEN_RIGHT_PARENTHESIS, "expected ')' to close this expression")) result = inner;
        break;
    }
    case TOKEN_LEFT_BRACE: {
        // A compound literal whose type comes from its place.
        p->token++;
        u32 elements = parse_element_list(p, TOKEN_RIGHT_BRACE);
        result = node_add(p, NODE_COMPOUND, token, 0, elements);
        break;
    }
    case TOKEN_PROC: result = parse_procedure(p, 0, false); break;
    case TOKEN_STRUCT: result = parse_struct_type(p); break;
    case TOKEN_UNION: result = parse_union_type(p); break;
    case TOKEN_ENUM: result = parse_enum_type(p); break;
    case TOKEN_BIT_SET: result = parse_bit_set_type(p); break;
    case TOKEN_LEFT_BRACKET: result = parse_bracket_type(p); break;
    case TOKEN_CARET: {
        p->token++;
        u32 is_volatile = 0;
        if (peek_name(p, "volatile") && token_starts_type(peek_at(p, 1))) {
            p->token++;
            is_volatile = 1;
        }
        u32 element = parse_type(p);
        result = node_add(p, NODE_POINTER_TYPE, token, element, is_volatile);
        break;
    }
    case TOKEN_DISTINCT: {
        p->token++;
        u32 inner = parse_type(p);
        result = node_add(p, NODE_DISTINCT_TYPE, token, inner, 0);
        break;
    }
    case TOKEN_DOLLAR: {
        p->token++;
        u32 name = p->token;
        if (expect(p, TOKEN_NAME, "expected a name after '$'")) {
            u32 specialisation = 0;
            u32 flags = 0;
            if (accept(p, TOKEN_SLASH)) {
                if (peek_name(p, "interface")) {
                    Token_Kind after = peek_at(p, 1);
                    if (after == TOKEN_NAME || after == TOKEN_STRUCT || after == TOKEN_DISTINCT ||
                        after == TOKEN_UNION || after == TOKEN_ENUM || after == TOKEN_BIT_SET ||
                        after == TOKEN_PROC || after == TOKEN_CARET || after == TOKEN_LEFT_BRACKET ||
                        after == TOKEN_HASH || after == TOKEN_DOLLAR || after == TOKEN_TYPEID) {
                        p->token++;
                        flags = POLYMORPHIC_INTERFACE;
                    }
                }
                specialisation = parse_type(p);
            }
            result = node_add(p, NODE_POLYMORPHIC_TYPE, name, specialisation, flags);
        }
        break;
    }
    case TOKEN_TYPEID: {
        p->token++;
        u32 specialisation = 0;
        u32 flags = 0;
        if (accept(p, TOKEN_SLASH)) {
            if (peek_name(p, "interface")) {
                Token_Kind after = peek_at(p, 1);
                if (after == TOKEN_NAME || after == TOKEN_STRUCT || after == TOKEN_DISTINCT ||
                    after == TOKEN_UNION || after == TOKEN_ENUM || after == TOKEN_BIT_SET ||
                    after == TOKEN_PROC || after == TOKEN_CARET || after == TOKEN_LEFT_BRACKET ||
                    after == TOKEN_HASH || after == TOKEN_DOLLAR || after == TOKEN_TYPEID) {
                    p->token++;
                    flags = POLYMORPHIC_INTERFACE;
                }
            }
            specialisation = parse_type(p);
        }
        result = node_add(p, NODE_TYPEID_TYPE, token, specialisation, flags);
        break;
    }
    case TOKEN_HASH:
        if (peek_at(p, 1) == TOKEN_NAME && text_equal(token_text(p->source, p->token + 1), TEXT("asm"))) {
            result = parse_asm_procedure(p);
        } else {
            result = parse_directive(p);
        }
        break;
    default:
        fail(p, "expected an expression");
        break;
    }
    return result;
}

// The kinds of operand after which '{' starts a compound literal.
static bool takes_compound(Source *s, u32 node) {
    bool result = false;
    switch ((Node_Kind)s->node_kinds[node]) {
    case NODE_NAME:
    case NODE_SELECTOR:
    case NODE_ARRAY_TYPE:
    case NODE_SLICE_TYPE:
    case NODE_STRUCT_TYPE:
    case NODE_UNION_TYPE:
    case NODE_ENUM_TYPE:
    case NODE_BIT_SET_TYPE:
    case NODE_TAGGED:
    case NODE_CALL: // Pair(int){...}: a polymorphic record
        result = true;
        break;
    default:
        break;
    }
    return result;
}

static u32 parse_postfix(Parser *p, u32 operand) {
    Source *s = p->source;
    // The loop ends at the first token that does not continue the operand,
    // or at the first error, which makes the result 0.
    bool more = true;
    while (more && !p->failed) {
        u32 token = p->token;
        switch (peek(p)) {
        case TOKEN_LEFT_PARENTHESIS: {
            p->token++;
            u32 arguments = 0;
            Token_Kind first_kind = peek(p);
            bool reduce_op = s->node_kinds[operand] == NODE_NAME &&
                             text_equal(token_text(s, s->node_tokens[operand]), TEXT("reduce")) &&
                             (first_kind == TOKEN_PLUS || first_kind == TOKEN_STAR || first_kind == TOKEN_AND || first_kind == TOKEN_OR || first_kind == TOKEN_TILDE) &&
                             peek_at(p, 1) == TOKEN_COMMA;
            if (reduce_op) {
                i32 saved_level = p->expression_level;
                p->expression_level = saved_level < 0 ? 0 : saved_level + 1;
                u32 mark = list_begin(p);
                u32 op_token = p->token++;
                list_push(p, node_add(p, NODE_UNARY, op_token, 0, 0));
                p->token++; // ','
                while (peek(p) != TOKEN_RIGHT_PARENTHESIS && peek(p) != TOKEN_END && !p->failed) {
                    list_push(p, parse_expression(p));
                    if (!accept(p, TOKEN_COMMA)) break;
                }
                p->expression_level = saved_level;
                expect(p, TOKEN_RIGHT_PARENTHESIS, "expected ')' after arguments");
                arguments = list_end(p, mark);
            } else {
                arguments = parse_element_list(p, TOKEN_RIGHT_PARENTHESIS);
            }
            operand = node_add(p, NODE_CALL, token, operand, arguments);
            break;
        }
        case TOKEN_LEFT_BRACKET: {
            if (p->expression_level <= -2) {
                more = false;
                break;
            }
            p->token++;
            p->expression_level++;
            u32 low = 0;
            if (peek(p) != TOKEN_COLON) low = parse_expression(p);
            if (accept(p, TOKEN_COLON)) {
                u32 high = 0;
                if (peek(p) != TOKEN_RIGHT_BRACKET) high = parse_expression(p);
                p->expression_level--;
                if (expect(p, TOKEN_RIGHT_BRACKET, "expected ']' to close the slice")) {
                    u32 fields[3] = {operand, low, high};
                    operand = node_add(p, NODE_SLICE, token, record_make(p, 3, fields), 0);
                }
            } else {
                p->expression_level--;
                if (expect(p, TOKEN_RIGHT_BRACKET, "expected ']' to close the index")) operand = node_add(p, NODE_INDEX, token, operand, low);
            }
            break;
        }
        case TOKEN_PERIOD: {
            p->token++;
            if (accept(p, TOKEN_LEFT_PARENTHESIS)) {
                u32 type = parse_type(p);
                if (expect(p, TOKEN_RIGHT_PARENTHESIS, "expected ')' after the type of the assertion")) operand = node_add(p, NODE_TYPE_ASSERTION, token, operand, type);
            } else if (accept(p, TOKEN_QUESTION)) {
                operand = node_add(p, NODE_TYPE_ASSERTION, token, operand, 0);
            } else {
                u32 name = p->token;
                if (expect(p, TOKEN_NAME, "expected a name after '.'")) operand = node_add(p, NODE_SELECTOR, name, operand, 0);
            }
            break;
        }
        case TOKEN_CARET:
            p->token++;
            operand = node_add(p, NODE_DEREFERENCE, token, operand, 0);
            break;
        case TOKEN_OR_RETURN:
            if (s->node_kinds[operand] == NODE_CALL || s->node_kinds[operand] == NODE_TYPE_ASSERTION) {
                p->token++;
                operand = node_add(p, NODE_OR_RETURN, token, operand, 0);
            } else {
                more = false;
            }
            break;
        case TOKEN_OR_BREAK:
        case TOKEN_OR_CONTINUE: {
            if (s->node_kinds[operand] == NODE_CALL || s->node_kinds[operand] == NODE_TYPE_ASSERTION) {
                p->token++;
                u32 label = 0;
                if (peek(p) == TOKEN_NAME) label = node_add(p, NODE_NAME, p->token++, 0, 0);
                operand = node_add(p, NODE_OR_BRANCH, token, operand, label);
            } else {
                more = false;
            }
            break;
        }
        case TOKEN_LEFT_BRACE:
            if (p->expression_level >= 0 && takes_compound(s, operand)) {
                p->token++;
                u32 elements = parse_element_list(p, TOKEN_RIGHT_BRACE);
                operand = node_add(p, NODE_COMPOUND, token, operand, elements);
            } else {
                more = false;
            }
            break;
        default:
            more = false;
            break;
        }
    }
    u32 result = p->failed ? 0 : operand;
    return result;
}

static u32 parse_unary(Parser *p) {
    u32 result = 0;
    u32 token = p->token;
    switch (peek(p)) {
    case TOKEN_PLUS:
    case TOKEN_MINUS:
    case TOKEN_NOT:
    case TOKEN_TILDE: {
        p->token++;
        u32 operand = parse_unary(p);
        result = node_add(p, NODE_UNARY, token, operand, 0);
        break;
    }
    case TOKEN_AND: {
        Source *s = p->source;
        p->token++;
        u32 operand = parse_unary(p);
        if ((s->node_kinds[operand] == NODE_OR_RETURN || s->node_kinds[operand] == NODE_OR_BRANCH) &&
            s->node_kinds[s->node_a[operand]] == NODE_TYPE_ASSERTION) {
            u32 addr = node_add(p, NODE_ADDRESS, token, s->node_a[operand], 0);
            s->node_a[operand] = addr;
            result = operand;
        } else {
            result = node_add(p, NODE_ADDRESS, token, operand, 0);
        }
        break;
    }
    case TOKEN_CAST:
    case TOKEN_TRANSMUTE: {
        p->token++;
        if (expect(p, TOKEN_LEFT_PARENTHESIS, "expected '(' and a type")) {
            u32 type = parse_type(p);
            if (expect(p, TOKEN_RIGHT_PARENTHESIS, "expected ')' after the type")) {
                u32 value = parse_unary(p);
                result = node_add(p, NODE_CAST, token, type, value);
            }
        }
        break;
    }
    case TOKEN_AUTO_CAST: {
        p->token++;
        u32 value = parse_unary(p);
        result = node_add(p, NODE_AUTO_CAST, token, value, 0);
        break;
    }
    default: {
        u32 operand = parse_operand(p);
        result = parse_postfix(p, operand);
        break;
    }
    }
    return result;
}

static int binary_precedence(Token_Kind kind) {
    int result = 0;
    switch (kind) {
    case TOKEN_QUESTION:
    case TOKEN_IF:
    case TOKEN_OR_ELSE:
    case TOKEN_OR_RETURN:
    case TOKEN_OR_BREAK:
    case TOKEN_OR_CONTINUE:
        result = 1;
        break;
    case TOKEN_ELLIPSIS:
    case TOKEN_RANGE_HALF:
    case TOKEN_RANGE_FULL:
        result = 2;
        break;
    case TOKEN_OR_OR:
        result = 3;
        break;
    case TOKEN_AND_AND:
        result = 4;
        break;
    case TOKEN_EQUAL_EQUAL:
    case TOKEN_NOT_EQUAL:
    case TOKEN_IS:
    case TOKEN_LESS:
    case TOKEN_GREATER:
    case TOKEN_LESS_EQUAL:
    case TOKEN_GREATER_EQUAL:
        result = 5;
        break;
    case TOKEN_IN:
    case TOKEN_NOT_IN:
        result = 6;
        break;
    case TOKEN_PLUS:
    case TOKEN_MINUS:
    case TOKEN_PLUS_BAR:
    case TOKEN_MINUS_BAR:
    case TOKEN_PLUS_QUESTION:
    case TOKEN_MINUS_QUESTION:
    case TOKEN_OR:
    case TOKEN_TILDE:
        result = 7;
        break;
    case TOKEN_STAR:
    case TOKEN_STAR_BAR:
    case TOKEN_STAR_QUESTION:
    case TOKEN_SLASH:
    case TOKEN_PERCENT:
    case TOKEN_PERCENT_PERCENT:
    case TOKEN_AND:
    case TOKEN_AND_NOT:
    case TOKEN_SHIFT_LEFT:
    case TOKEN_SHIFT_RIGHT:
        result = 8;
        break;
    default:
        break;
    }
    return result;
}

static u32 parse_binary(Parser *p, int precedence) {
    u32 left = parse_unary(p);
    while (!p->failed) {
        Token_Kind kind = peek(p);
        bool is_hash_if = kind == TOKEN_HASH && peek_at(p, 1) == TOKEN_IF;
        int next = is_hash_if ? 1 : binary_precedence(kind);
        if (next == 0 || next <= precedence) break;
        u32 operator_token = p->token++;
        if (is_hash_if) p->token++;
        if (kind == TOKEN_QUESTION) {
            u32 then_value = parse_expression(p);
            if (expect(p, TOKEN_COLON, "expected ':' in the ternary expression")) {
                u32 else_value = parse_binary(p, 0);
                u32 fields[3] = {left, then_value, else_value};
                left = node_add(p, NODE_TERNARY, operator_token, record_make(p, 3, fields), 0);
            } else {
                left = 0;
            }
        } else if (kind == TOKEN_IF || is_hash_if) {
            u32 condition = parse_binary(p, 0);
            if (expect(p, TOKEN_ELSE, "expected 'else' in the ternary expression")) {
                u32 else_value = parse_binary(p, 0);
                u32 fields[3] = {condition, left, else_value};
                left = node_add(p, NODE_TERNARY, operator_token, record_make(p, 3, fields), 0);
            } else {
                left = 0;
            }
        } else if (kind == TOKEN_OR_ELSE) {
            u32 right = parse_binary(p, next);
            left = node_add(p, NODE_OR_ELSE, operator_token, left, right);
        } else if (kind == TOKEN_OR_RETURN) {
            left = node_add(p, NODE_OR_RETURN, operator_token, left, 0);
        } else if (kind == TOKEN_OR_BREAK || kind == TOKEN_OR_CONTINUE) {
            u32 label = 0;
            if (peek(p) == TOKEN_NAME) label = node_add(p, NODE_NAME, p->token++, 0, 0);
            left = node_add(p, NODE_OR_BRANCH, operator_token, left, label);
        } else if (kind == TOKEN_RANGE_HALF || kind == TOKEN_RANGE_FULL || kind == TOKEN_ELLIPSIS) {
            u32 right = parse_binary(p, next);
            left = node_add(p, NODE_RANGE, operator_token, left, right);
        } else if (kind == TOKEN_IS) {
            // x is P: the right side is a pattern, and a range is a pattern
            // even though '..<' binds less than 'is'.
            u32 right = parse_binary(p, next);
            Token_Kind after = peek(p);
            if (!p->failed && (after == TOKEN_RANGE_HALF || after == TOKEN_RANGE_FULL)) {
                u32 range_token = p->token++;
                u32 high = parse_binary(p, next);
                right = node_add(p, NODE_RANGE, range_token, right, high);
            }
            left = node_add(p, NODE_BINARY, operator_token, left, right);
        } else {
            u32 right = parse_binary(p, next);
            left = node_add(p, NODE_BINARY, operator_token, left, right);
        }
    }
    return left;
}

static u32 parse_expression(Parser *p) {
    return parse_binary(p, 0);
}

static u32 parse_type(Parser *p) {
    u32 result = 0;
    if (!p->failed) {
        i32 saved = p->expression_level;
        // In the place of a type, '{' starts a body, never a compound literal.
        p->expression_level = -1;
        result = parse_unary(p);
        p->expression_level = saved;
    }
    return result;
}

// A field list: parameters, results, the fields of a record. Each field is
// names and a type, or a type alone where allow_unnamed (results). Items
// before ':' are names; with no ':' at all, each item is a type.
static u32 parse_field_list(Parser *p, Token_Kind close, bool allow_unnamed) {
    Source *s = p->source;
    u32 mark = list_begin(p);
    u32 pending = list_begin(p); // items with no ':' yet, after the fields
    bool any_named = false;
    u32 pending_flags = 0;
    p->expression_level++;
    while (!p->failed) {
        skip_semicolons(p);
        if (peek(p) == close) break;
        u32 item_token = p->token;
        u32 flags = 0;
        for (;;) {
            if (accept(p, TOKEN_USING)) {
                flags |= FIELD_USING;
            } else if (peek(p) == TOKEN_HASH) {
                Text tag = token_text(s, p->token + 1);
                if (text_equal(tag, TEXT("no_alias"))) flags |= FIELD_NO_ALIAS;
                else if (text_equal(tag, TEXT("c_vararg"))) flags |= FIELD_C_VARIADIC;
                else if (text_equal(tag, TEXT("any_int"))) flags |= FIELD_ANY_INT;
                else if (text_equal(tag, TEXT("by_ptr"))) flags |= FIELD_BY_POINTER;
                else break;
                p->token += 2;
            } else {
                break;
            }
        }
        u32 item;
        if (peek(p) == TOKEN_ELLIPSIS) {
            p->token++;
            u32 inner = parse_type(p);
            item = node_add(p, NODE_UNARY, item_token, inner, 0);
            flags |= FIELD_VARIADIC;
        } else {
            item = parse_expression(p);
        }
        if (p->failed) break;
        pending_flags |= flags;
        list_push(p, item);
        if (peek(p) == TOKEN_COLON) {
            p->token++;
            any_named = true;
            // The items since the last field are its names.
            u32 names_mark = list_begin(p);
            u32 field_flags = pending_flags;
            pending_flags = 0;
            // Move the pending names to a list of their own.
            u32 count = p->stack.count - pending;
            u32 names_list;
            {
                names_list = extra_place(p);
                extra_add(p, count);
                for (u32 i = 0; i < count; i++) {
                    u32 name = p->stack.items[pending + i];
                    if (s->node_kinds[name] == NODE_POLYMORPHIC_TYPE) {
                        field_flags |= FIELD_POLYMORPHIC_NAME;
                    } else if (s->node_kinds[name] != NODE_NAME) {
                        fail_at(p, s->node_tokens[name], "expected the name of a field");
                    }
                    extra_add(p, name);
                }
                p->stack.count = pending;
            }
            (void)names_mark;
            u32 type = 0;
            u32 value = 0;
            if (peek(p) != TOKEN_EQUAL) {
                if (peek(p) == TOKEN_ELLIPSIS) {
                    u32 variadic_token = p->token++;
                    u32 inner = parse_type(p);
                    type = node_add(p, NODE_UNARY, variadic_token, inner, 0);
                    field_flags |= FIELD_VARIADIC;
                } else {
                    type = parse_type(p);
                }
            }
            if (accept(p, TOKEN_EQUAL)) value = parse_expression(p);
            u32 tag = 0;
            if (peek(p) == TOKEN_STRING) tag = p->token++ + 1;
            if (p->failed) break;
            u32 fields[5] = {field_flags, names_list, type, value, tag};
            u32 field = node_add(p, NODE_FIELD, item_token, record_make(p, 5, fields), 0);
            // The field takes the place of its names on the stack.
            list_push(p, field);
            pending = p->stack.count;
        }
        skip_semicolons(p);
        if (!accept(p, TOKEN_COMMA)) break;
    }
    skip_semicolons(p);
    p->expression_level--;
    u32 result = 0;
    if (!p->failed) {
        u32 leftover = p->stack.count - pending;
        if (leftover > 0 && (any_named || !allow_unnamed)) {
            fail(p, "expected ':' and a type after these names");
        } else {
            // Types with no names: one field for each.
            for (u32 i = pending; i < p->stack.count; i++) {
                u32 type = p->stack.items[i];
                u32 names = extra_place(p);
                extra_add(p, 0);
                u32 fields[5] = {pending_flags, names, type, 0, 0};
                p->stack.items[i] = node_add(p, NODE_FIELD, s->node_tokens[type], record_make(p, 5, fields), 0);
            }
        }
    }
    if (!p->failed) {
        u32 list = list_end(p, mark);
        if (expect(p, close, close == TOKEN_RIGHT_PARENTHESIS ? "expected ',' or ')'" : "expected ',' or '}'")) result = list;
    }
    return result;
}

static u32 parse_attribute(Parser *p) {
    u32 result = 0;
    u32 token = p->token++;
    if (accept(p, TOKEN_LEFT_PARENTHESIS)) {
        u32 elements = parse_element_list(p, TOKEN_RIGHT_PARENTHESIS);
        result = node_add(p, NODE_ATTRIBUTE, token, elements, 0);
    } else {
        u32 mark = list_begin(p);
        u32 name = p->token;
        if (expect(p, TOKEN_NAME, "expected a name or '(' after '@'")) {
            list_push(p, node_add(p, NODE_NAME, name, 0, 0));
            u32 elements = list_end(p, mark);
            result = node_add(p, NODE_ATTRIBUTE, token, elements, 0);
        }
    }
    return result;
}

// names ':' [type] ['=' values | ':' values]; the names are parsed already.
static u32 parse_declaration(Parser *p, u32 names, u32 attributes, u32 flags) {
    u32 result = 0;
    u32 token = p->token;
    u32 type = 0;
    u32 values = 0;
    if (accept(p, TOKEN_COLON_COLON)) {
        flags |= DECLARATION_CONSTANT;
        values = parse_expression_list(p);
    } else if (expect(p, TOKEN_COLON, "expected ':'")) {
        if (peek(p) != TOKEN_EQUAL && peek(p) != TOKEN_COLON) type = parse_type(p);
        if (accept(p, TOKEN_EQUAL)) {
            values = parse_expression_list(p);
        } else if (accept(p, TOKEN_COLON)) {
            flags |= DECLARATION_CONSTANT;
            values = parse_expression_list(p);
        } else {
            values = empty_list(p);
        }
    }
    if (!p->failed) {
        u32 fields[5] = {flags, names, type, values, attributes};
        result = node_add(p, NODE_DECLARATION, token, record_make(p, 5, fields), 0);
    }
    return result;
}

static bool is_assign_operator(Token_Kind kind) {
    bool result = false;
    switch (kind) {
    case TOKEN_EQUAL:
    case TOKEN_PLUS_EQUAL:
    case TOKEN_MINUS_EQUAL:
    case TOKEN_STAR_EQUAL:
    case TOKEN_SLASH_EQUAL:
    case TOKEN_PERCENT_EQUAL:
    case TOKEN_PERCENT_PERCENT_EQUAL:
    case TOKEN_AND_EQUAL:
    case TOKEN_OR_EQUAL:
    case TOKEN_TILDE_EQUAL:
    case TOKEN_AND_NOT_EQUAL:
    case TOKEN_SHIFT_LEFT_EQUAL:
    case TOKEN_SHIFT_RIGHT_EQUAL:
    case TOKEN_AND_AND_EQUAL:
    case TOKEN_OR_OR_EQUAL:
        result = true;
        break;
    default:
        break;
    }
    return result;
}

// An expression statement, an assignment or a declaration.
static u32 parse_simple_statement(Parser *p, u32 attributes, u32 flags) {
    u32 result = 0;
    u32 token = p->token;
    u32 targets = parse_expression_list(p);
    Source *s = p->source;
    Token_Kind kind = peek(p);
    if (p->failed) {
        // The error in the targets is reported: the result stays 0.
    } else if (kind == TOKEN_COLON || kind == TOKEN_COLON_COLON) {
        for (u32 i = 0; i < list_count(s, targets) && !p->failed; i++) {
            if (s->node_kinds[list_items(s, targets)[i]] != NODE_NAME) {
                fail_at(p, s->node_tokens[list_items(s, targets)[i]], "a declaration declares names");
            }
        }
        if (!p->failed) result = parse_declaration(p, targets, attributes, flags);
    } else if (attributes != 0 && list_count(s, attributes) > 0) {
        fail(p, "an attribute is followed by a declaration");
    } else if (is_assign_operator(kind)) {
        u32 operator_token = p->token++;
        u32 values = parse_expression_list(p);
        if (!p->failed) result = node_add(p, NODE_ASSIGN, operator_token, targets, values);
    } else if (list_count(s, targets) != 1) {
        fail(p, "expected '=' or ':' after the list");
    } else {
        result = node_add(p, NODE_EXPRESSION_STATEMENT, token, list_items(s, targets)[0], 0);
    }
    return result;
}

// The body of an if, a for, a when: a block, or 'do' and one statement.
static u32 parse_body(Parser *p, u32 label) {
    u32 result = 0;
    if (peek(p) == TOKEN_DO) {
        u32 token = p->token++;
        u32 mark = list_begin(p);
        list_push(p, parse_statement(p));
        u32 list = list_end(p, mark);
        result = node_add(p, NODE_BLOCK, token, list, label);
    } else {
        result = parse_block(p, label);
    }
    return result;
}

static u32 parse_block(Parser *p, u32 label) {
    u32 result = 0;
    u32 open = p->token;
    if (expect(p, TOKEN_LEFT_BRACE, "expected '{'")) {
        i32 saved = p->expression_level;
        p->expression_level = 0;
        u32 mark = list_begin(p);
        for (;;) {
            skip_semicolons(p);
            if (peek(p) == TOKEN_RIGHT_BRACE || peek(p) == TOKEN_END || p->failed) break;
            u32 before = p->stack.count;
            parse_items(p);
            if (p->failed) break;
            if (p->stack.count > before && p->source->node_kinds[p->stack.items[p->stack.count - 1]] == NODE_IMPORT) {
                fail_at(p, p->source->node_tokens[p->stack.items[p->stack.count - 1]], "an import comes at the level of the file");
                break;
            }
            if (peek(p) != TOKEN_SEMICOLON && peek(p) != TOKEN_RIGHT_BRACE) {
                fail(p, "expected the end of the statement");
                break;
            }
        }
        p->expression_level = saved;
        context_assignments_nest(p, mark);
        u32 list = list_end(p, mark);
        if (expect(p, TOKEN_RIGHT_BRACE, "expected '}' to close the block")) result = node_add(p, NODE_BLOCK, open, list, label);
    }
    return result;
}

static u32 parse_if(Parser *p, u32 label) {
    u32 result = 0;
    u32 token = p->token++;
    Source *s = p->source;
    if (s->token_kinds[token] == TOKEN_HASH) p->token++; // consume 'if' after '#'
    i32 saved = p->expression_level;
    p->expression_level = -1;
    u32 init = 0;
    u32 condition = parse_simple_statement(p, 0, 0);
    // A head that is not a condition stops the parse with the level of the
    // head, as the other errors of the head restore it.
    bool not_condition = false;
    if (accept(p, TOKEN_SEMICOLON)) {
        init = condition;
        condition = parse_expression(p);
    } else if (!p->failed && s->node_kinds[condition] != NODE_EXPRESSION_STATEMENT) {
        fail(p, "expected a condition");
        not_condition = true;
    } else if (!p->failed) {
        condition = s->node_a[condition];
    }
    if (!not_condition) p->expression_level = saved;
    if (!p->failed) {
        u32 then_body = parse_body(p, 0);
        u32 else_body = 0;
        // An else on the next line follows the closing brace of the then block.
        if (peek(p) == TOKEN_SEMICOLON && peek_at(p, 1) == TOKEN_ELSE) p->token++;
        if (accept(p, TOKEN_ELSE)) {
            if (peek(p) == TOKEN_IF || (peek(p) == TOKEN_HASH && peek_at(p, 1) == TOKEN_IF)) {
                else_body = parse_if(p, 0);
            } else {
                else_body = parse_body(p, 0);
            }
        }
        if (!p->failed) {
            u32 fields[5] = {init, condition, then_body, else_body, label};
            result = node_add(p, NODE_IF, token, record_make(p, 5, fields), 0);
        }
    }
    return result;
}

// for x, i in e; for &x in e; for in e: an 'in' before the end of the head.
static bool for_is_range(Parser *p) {
    bool result = false;
    // An 'in' between brackets is the operator of a bit set: for (.A in s) && x {.
    u32 depth = 0;
    for (u32 ahead = 0; ahead < 64; ahead++) {
        Token_Kind k = peek_at(p, ahead);
        if (k == TOKEN_LEFT_PARENTHESIS || k == TOKEN_LEFT_BRACKET) depth++;
        if ((k == TOKEN_RIGHT_PARENTHESIS || k == TOKEN_RIGHT_BRACKET) && depth > 0) depth--;
        if (k == TOKEN_IN && depth == 0) {
            result = true;
            break;
        }
        if (k == TOKEN_LEFT_BRACE || k == TOKEN_SEMICOLON || k == TOKEN_END || k == TOKEN_DO || k == TOKEN_COLON) break;
    }
    return result;
}

static u32 parse_for(Parser *p, u32 label, u32 flags) {
    u32 result = 0;
    u32 token = p->token++;
    Source *s = p->source;
    if (peek(p) == TOKEN_HASH && text_equal(token_text(s, p->token + 1), TEXT("simd"))) {
        p->token += 2;
        flags |= LOOP_SIMD;
    }
    i32 saved = p->expression_level;
    p->expression_level = -1;
    if (peek(p) == TOKEN_LEFT_BRACE || peek(p) == TOKEN_DO) {
        p->expression_level = saved;
        u32 body = parse_body(p, 0);
        u32 fields[5] = {0, 0, 0, body, label};
        result = node_add(p, NODE_FOR, token, record_make(p, 5, fields), 0);
    } else if (for_is_range(p)) {
        u32 mark = list_begin(p);
        // A value that is not a name stops the loop at once, with no 'in'.
        bool named = true;
        while (named && peek(p) != TOKEN_IN && !p->failed) {
            u32 value_token = p->token;
            if (accept(p, TOKEN_AND)) flags |= LOOP_REFERENCE;
            u32 name = p->token;
            named = expect(p, TOKEN_NAME, "expected the name of a value of the loop");
            (void)value_token;
            if (named) {
                list_push(p, node_add(p, NODE_NAME, name, 0, 0));
                if (!accept(p, TOKEN_COMMA)) break;
            }
        }
        if (named) {
            u32 values = list_end(p, mark);
            if (expect(p, TOKEN_IN, "expected 'in'")) {
                u32 expression = parse_expression(p);
                p->expression_level = saved;
                u32 body = parse_body(p, 0);
                if (!p->failed) {
                    u32 fields[5] = {values, expression, body, label, flags};
                    result = node_add(p, NODE_RANGE_FOR, token, record_make(p, 5, fields), 0);
                }
            }
        }
    } else {
        u32 init = 0;
        u32 condition = 0;
        u32 post = 0;
        // An error in a part of the head stops the loop at once, with no body.
        bool stop = false;
        if (peek(p) != TOKEN_SEMICOLON) {
            u32 first = parse_simple_statement(p, 0, 0);
            if (p->failed) {
                stop = true;
            } else if (peek(p) == TOKEN_SEMICOLON) {
                init = first;
            } else if (s->node_kinds[first] != NODE_EXPRESSION_STATEMENT) {
                fail(p, "expected a condition");
                stop = true;
            } else {
                condition = s->node_a[first];
            }
        }
        if (!stop && accept(p, TOKEN_SEMICOLON)) {
            if (peek(p) != TOKEN_SEMICOLON) condition = parse_expression(p);
            stop = !expect(p, TOKEN_SEMICOLON, "expected ';' after the condition of the loop");
            if (!stop && peek(p) != TOKEN_LEFT_BRACE && peek(p) != TOKEN_DO) post = parse_simple_statement(p, 0, 0);
        }
        if (!stop) {
            p->expression_level = saved;
            u32 body = parse_body(p, 0);
            if (!p->failed) {
                u32 fields[5] = {init, condition, post, body, label};
                result = node_add(p, NODE_FOR, token, record_make(p, 5, fields), 0);
            }
        }
    }
    return result;
}

static u32 parse_switch(Parser *p, u32 label, u32 flags) {
    u32 result = 0;
    u32 token = p->token++;
    Source *s = p->source;
    i32 saved = p->expression_level;
    p->expression_level = -1;
    u32 init = 0;
    u32 tag = 0;
    // An error in the head, at 'case' or at ':' stops the switch at once. An
    // error in a statement of a case does not: the lists of the switch close.
    bool stop = false;
    if (peek(p) != TOKEN_LEFT_BRACE) {
        // switch v in x: a switch on the type of a union; switch &v in x
        // names the variant in x itself.
        if (peek(p) == TOKEN_AND && peek_at(p, 1) == TOKEN_NAME && peek_at(p, 2) == TOKEN_IN) {
            p->token++;
            flags |= SWITCH_REFERENCE;
        }
        if (peek(p) == TOKEN_NAME && peek_at(p, 1) == TOKEN_IN) {
            u32 name = node_add(p, NODE_NAME, p->token++, 0, 0);
            p->token++;
            u32 value = parse_expression(p);
            tag = node_add(p, NODE_BINARY, token, name, value);
            flags |= SWITCH_TYPE;
        } else {
            u32 first = parse_simple_statement(p, 0, 0);
            if (p->failed) {
                stop = true;
            } else if (accept(p, TOKEN_SEMICOLON)) {
                init = first;
                if (peek(p) != TOKEN_LEFT_BRACE) tag = parse_expression(p);
            } else if (s->node_kinds[first] != NODE_EXPRESSION_STATEMENT) {
                fail(p, "expected the value of the switch");
                stop = true;
            } else {
                tag = s->node_a[first];
            }
        }
    }
    if (!stop) {
        p->expression_level = saved;
        stop = !expect(p, TOKEN_LEFT_BRACE, "expected '{' to start the cases");
    }
    u32 mark = list_begin(p);
    while (!stop) {
        skip_semicolons(p);
        if (peek(p) == TOKEN_RIGHT_BRACE || p->failed) break;
        u32 case_token = p->token;
        stop = !expect(p, TOKEN_CASE, "expected 'case'");
        u32 label_record = 0;
        if (!stop) {
            u32 expressions_mark = list_begin(p);
            u32 guard = 0;
            if (peek(p) != TOKEN_COLON) {
                p->expression_level++;
                // A pattern stops before 'if': in a case label, 'if' starts
                // the guard, never a ternary (src/md/features/match.md).
                do {
                    list_push(p, parse_binary(p, 1));
                } while (!p->failed && accept(p, TOKEN_COMMA));
                if (!p->failed && accept(p, TOKEN_IF)) guard = parse_expression(p);
                p->expression_level--;
            }
            u32 label_fields[2] = {list_end(p, expressions_mark), guard};
            label_record = record_make(p, 2, label_fields);
            stop = !expect(p, TOKEN_COLON, "expected ':' after the case");
        }
        if (!stop) {
            u32 statements_mark = list_begin(p);
            for (;;) {
                skip_semicolons(p);
                if (peek(p) == TOKEN_CASE || peek(p) == TOKEN_RIGHT_BRACE || p->failed) break;
                list_push(p, parse_statement(p));
                if (peek(p) != TOKEN_SEMICOLON && peek(p) != TOKEN_RIGHT_BRACE && !p->failed) {
                    fail(p, "expected the end of the statement");
                }
            }
            context_assignments_nest(p, statements_mark);
            u32 statements = list_end(p, statements_mark);
            list_push(p, node_add(p, NODE_CASE, case_token, label_record, statements));
        }
    }
    if (!stop) {
        u32 clauses = list_end(p, mark);
        if (expect(p, TOKEN_RIGHT_BRACE, "expected '}' to close the switch")) {
            u32 fields[5] = {init, tag, clauses, label, flags};
            result = node_add(p, NODE_SWITCH, token, record_make(p, 5, fields), 0);
        }
    }
    return result;
}

// A statement that a label or a directive can lead: for, switch, if, a block.
static u32 parse_labelled(Parser *p, u32 label, u32 flags) {
    u32 result = 0;
    switch (peek(p)) {
    case TOKEN_FOR: result = parse_for(p, label, flags); break;
    case TOKEN_SWITCH: result = parse_switch(p, label, flags); break;
    case TOKEN_IF: result = parse_if(p, label); break;
    case TOKEN_LEFT_BRACE: result = parse_block(p, label); break;
    default:
        fail(p, "expected 'for', 'switch', 'if' or a block after the label");
        break;
    }
    return result;
}

// Returns 1 for `#import`, 2 for `alias :: #import`, 0 otherwise.
static int import_at(Parser *p, u32 ahead) {
    if (peek_at(p, ahead) == TOKEN_HASH && peek_at(p, ahead + 1) == TOKEN_NAME &&
        text_equal(token_text(p->source, p->token + ahead + 1), TEXT("import"))) {
        return 1;
    }
    if (peek_at(p, ahead) == TOKEN_NAME && peek_at(p, ahead + 1) == TOKEN_COLON_COLON &&
        peek_at(p, ahead + 2) == TOKEN_HASH && peek_at(p, ahead + 3) == TOKEN_NAME &&
        text_equal(token_text(p->source, p->token + ahead + 3), TEXT("import"))) {
        return 2;
    }
    return 0;
}

static u32 parse_statement(Parser *p) {
    u32 result = 0;
    u32 token = p->token;
    switch (peek(p)) {
    case TOKEN_LEFT_BRACE: result = parse_block(p, 0); break;
    case TOKEN_IF: result = parse_if(p, 0); break;
    case TOKEN_FOR: result = parse_for(p, 0, 0); break;
    case TOKEN_SWITCH: result = parse_switch(p, 0, 0); break;
    case TOKEN_DEFER: {
        p->token++;
        u32 statement = parse_statement(p);
        result = node_add(p, NODE_DEFER, token, statement, 0);
        break;
    }
    case TOKEN_RETURN: {
        p->token++;
        u32 values = (peek(p) == TOKEN_SEMICOLON || peek(p) == TOKEN_RIGHT_BRACE) ? empty_list(p) : parse_expression_list(p);
        result = node_add(p, NODE_RETURN, token, values, 0);
        break;
    }
    case TOKEN_BREAK:
    case TOKEN_CONTINUE:
    case TOKEN_FALLTHROUGH: {
        p->token++;
        u32 label = 0;
        if (peek(p) == TOKEN_NAME) label = node_add(p, NODE_NAME, p->token++, 0, 0);
        result = node_add(p, NODE_BRANCH, token, label, 0);
        break;
    }
    case TOKEN_USING: {
        p->token++;
        if (peek(p) == TOKEN_NAME && (peek_at(p, 1) == TOKEN_COLON || peek_at(p, 1) == TOKEN_COMMA)) {
            result = parse_simple_statement(p, 0, DECLARATION_USING);
        } else {
            u32 list = parse_expression_list(p);
            result = node_add(p, NODE_USING, token, list, 0);
        }
        break;
    }
    case TOKEN_PUSH_CONTEXT: {
        p->token++;
        i32 saved = p->expression_level;
        p->expression_level = -1;
        u32 value;
        if (peek(p) == TOKEN_LEFT_PARENTHESIS) {
            // push_context(temp = &scratch): the current context with changed fields.
            p->token++;
            p->expression_level = 0;
            value = parse_element_list(p, TOKEN_RIGHT_PARENTHESIS);
            value = node_add(p, NODE_COMPOUND, token, 0, value);
        } else {
            value = parse_expression(p);
        }
        p->expression_level = saved;
        u32 body = parse_block(p, 0);
        result = node_add(p, NODE_PUSH_CONTEXT, token, value, body);
        break;
    }
    case TOKEN_AT: {
        u32 mark = list_begin(p);
        while (peek(p) == TOKEN_AT && !p->failed) {
            list_push(p, parse_attribute(p));
            skip_semicolons(p);
        }
        u32 attributes = list_end(p, mark);
        // @(require) #import: every import is a part of the build, so an
        // attribute on an import changes nothing and is dropped.
        if (import_at(p, 0) != 0) result = parse_import(p);
        else result = parse_simple_statement(p, attributes, 0);
        break;
    }
    case TOKEN_HASH: {
        if (peek_at(p, 1) == TOKEN_IF) {
            result = parse_if(p, 0);
            break;
        }
        Text name = token_text(p->source, p->token + 1);
        if (peek_at(p, 1) == TOKEN_NAME && text_equal(name, TEXT("import"))) {
            fail(p, "an import comes at the level of the file");
        } else if (text_equal(name, TEXT("partial"))) {
            p->token += 2;
            if (peek(p) != TOKEN_SWITCH) fail(p, "#partial comes before a switch");
            else result = parse_switch(p, 0, SWITCH_PARTIAL);
        } else if (text_equal(name, TEXT("reverse")) || text_equal(name, TEXT("unroll")) || text_equal(name, TEXT("no_vectorize"))) {
            p->token += 2;
            if (peek(p) != TOKEN_FOR) fail(p, "this directive comes before a for");
            else result = parse_for(p, 0, text_equal(name, TEXT("reverse")) ? LOOP_REVERSE : text_equal(name, TEXT("unroll")) ? LOOP_UNROLL : LOOP_NO_VECTORIZE);
        } else if (text_equal(name, TEXT("no_bounds_check")) || text_equal(name, TEXT("bounds_check")) || text_equal(name, TEXT("secure"))) {
            u32 name_token = p->token + 1;
            p->token += 2;
            u32 statement = parse_statement(p);
            result = node_add(p, NODE_TAGGED, name_token, statement, 0);
        } else if (text_equal(name, TEXT("reduce"))) {
            u32 name_token = p->token + 1;
            p->token += 2;
            if (expect(p, TOKEN_LEFT_PARENTHESIS, "expected '(' after #reduce")) {
                u32 op_token = p->token;
                Token_Kind op_kind = peek(p);
                if (op_kind == TOKEN_PLUS || op_kind == TOKEN_STAR || op_kind == TOKEN_AND || op_kind == TOKEN_OR || op_kind == TOKEN_TILDE) {
                    p->token++;
                    if (expect(p, TOKEN_RIGHT_PARENTHESIS, "expected ')' after the reduction operator")) {
                        u32 target = parse_expression(p);
                        result = node_add(p, NODE_TAGGED, name_token, target, op_token);
                    }
                } else {
                    fail(p, "expected a reduction operator (+, *, &, |, ~) in #reduce");
                }
            }
        } else {
            result = parse_simple_statement(p, 0, 0);
        }
        break;
    }
    case TOKEN_NAME: {
        if (import_at(p, 0) != 0) {
            fail(p, "an import comes at the level of the file");
            break;
        }
        // The token after 'name:', or the end when no ':' follows the name.
        Token_Kind after = peek_at(p, 1) == TOKEN_COLON ? peek_at(p, 2) : TOKEN_END;
        u32 flags = 0;
        if (after == TOKEN_HASH) {
            Text name = token_text(p->source, p->token + 3);
            flags = text_equal(name, TEXT("partial")) ? SWITCH_PARTIAL
                  : text_equal(name, TEXT("reverse")) ? LOOP_REVERSE
                  : text_equal(name, TEXT("unroll")) ? LOOP_UNROLL : 0;
        }
        if (after == TOKEN_FOR || after == TOKEN_SWITCH || after == TOKEN_IF || after == TOKEN_LEFT_BRACE) {
            u32 label = node_add(p, NODE_NAME, p->token, 0, 0);
            p->token += 2;
            result = parse_labelled(p, label, 0);
        } else if (flags != 0) {
            u32 label = node_add(p, NODE_NAME, p->token, 0, 0);
            p->token += 4;
            result = parse_labelled(p, label, flags);
        } else {
            result = parse_simple_statement(p, 0, 0);
        }
        break;
    }
    default:
        result = parse_simple_statement(p, 0, 0);
        break;
    }
    return result;
}

static u32 parse_import(Parser *p) {
    u32 result = 0;
    u32 name = 0;
    if (peek(p) == TOKEN_NAME) {
        name = p->token++ + 1;
        p->token++; // '::'
    }
    p->token += 2; // '#' 'import'
    u32 path = p->token;
    if (expect(p, TOKEN_STRING, "expected the path of the import as a string")) result = node_add(p, NODE_IMPORT, path, name, 0);
    return result;
}

// The count of tokens of the attributes, and of the new lines after them,
// from the parser on.
static u32 attributes_ahead(Parser *p) {
    u32 ahead = 0;
    while (peek_at(p, ahead) == TOKEN_AT) {
        ahead++;
        if (peek_at(p, ahead) == TOKEN_NAME) {
            ahead++;
        } else if (peek_at(p, ahead) == TOKEN_LEFT_PARENTHESIS) {
            u32 depth = 0;
            for (;;) {
                Token_Kind kind = peek_at(p, ahead);
                if (kind == TOKEN_END) break;
                ahead++;
                if (kind == TOKEN_LEFT_PARENTHESIS) depth++;
                if (kind == TOKEN_RIGHT_PARENTHESIS && --depth == 0) break;
            }
        }
        while (peek_at(p, ahead) == TOKEN_SEMICOLON) ahead++;
    }
    return ahead;
}

// '#foreign' library import (`alias :: #foreign "lib"` / `#foreign "lib"`)
// or foreign declaration block (`#foreign [alias | "lib"] { ... }`).
static bool foreign_at(Parser *p, u32 ahead) {
    if (peek_at(p, ahead) == TOKEN_HASH && peek_at(p, ahead + 1) == TOKEN_NAME &&
        text_equal(token_text(p->source, p->token + ahead + 1), TEXT("foreign"))) {
        return true;
    }
    if (peek_at(p, ahead) == TOKEN_NAME && peek_at(p, ahead + 1) == TOKEN_COLON_COLON &&
        peek_at(p, ahead + 2) == TOKEN_HASH && peek_at(p, ahead + 3) == TOKEN_NAME &&
        text_equal(token_text(p->source, p->token + ahead + 3), TEXT("foreign"))) {
        return true;
    }
    return false;
}

// The attribute of a list whose name is the given one, or 0.
static u32 attribute_named(Source *s, u32 *attributes, u32 count, Text name) {
    u32 result = 0;
    for (u32 i = 0; i < count && result == 0; i++) {
        u32 elements = s->node_a[attributes[i]];
        for (u32 k = 0; elements != 0 && k < list_count(s, elements) && result == 0; k++) {
            u32 element = list_items(s, elements)[k];
            u32 name_node = s->node_kinds[element] == NODE_FIELD_VALUE ? s->node_a[element] : element;
            if (s->node_kinds[name_node] == NODE_NAME && text_equal(token_text(s, s->node_tokens[name_node]), name)) result = element;
        }
    }
    return result;
}

// A foreign block of Odin: its declarations are declarations of the scope
// around it, each one an item on the stack. Each keeps the attributes of
// the block before its own, and takes the default calling convention of
// the block when it names none. The name of the library and a foreign
// import are dropped: the build binds a declaration with no body by its
// name (translator.md, "Declarations with no body").
static void parse_foreign(Parser *p) {
    Source *s = p->source;
    u32 mark = list_begin(p);
    while (peek(p) == TOKEN_AT && !p->failed) {
        u32 attribute = parse_attribute(p);
        if (!p->failed) list_push(p, attribute);
        skip_semicolons(p);
    }
    u32 attribute_count = p->stack.count - mark;
    bool is_aliased_lib = !p->failed && peek(p) == TOKEN_NAME;
    if (is_aliased_lib) {
        // alias :: #foreign "path", or alias :: #foreign { "a", "b" }.
        p->token += 4; // alias '::' '#' 'foreign'
        if (!p->failed && accept(p, TOKEN_LEFT_BRACE)) {
            for (;;) {
                skip_semicolons(p);
                if (peek(p) == TOKEN_RIGHT_BRACE || p->failed) break;
                expect(p, TOKEN_STRING, "expected the path of the foreign import as a string");
                skip_semicolons(p);
                if (!accept(p, TOKEN_COMMA)) break;
            }
            skip_semicolons(p);
            expect(p, TOKEN_RIGHT_BRACE, "expected ',' or '}'");
        } else if (!p->failed) {
            expect(p, TOKEN_STRING, "expected the path of the foreign import as a string");
        }
        p->stack.count = mark;
    } else if (!p->failed) {
        p->token += 2; // '#' 'foreign'
        if (peek(p) == TOKEN_STRING && peek_at(p, 1) != TOKEN_LEFT_BRACE) {
            // Anonymous library import: #foreign "path".
            p->token++;
            p->stack.count = mark;
        } else {
            if (peek(p) == TOKEN_NAME || peek(p) == TOKEN_STRING) p->token++;
            if (expect(p, TOKEN_LEFT_BRACE, "expected '{' to start the foreign block")) {
                u32 convention = 0;
                u32 default_convention = attribute_named(s, p->stack.items + mark, attribute_count, TEXT("default_calling_convention"));
                if (default_convention != 0 && s->node_kinds[default_convention] == NODE_FIELD_VALUE && s->node_kinds[s->node_b[default_convention]] == NODE_STRING) {
                    convention = s->node_tokens[s->node_b[default_convention]];
                }
                u32 declarations_mark = p->stack.count;
                for (;;) {
                    skip_semicolons(p);
                    if (peek(p) == TOKEN_RIGHT_BRACE || peek(p) == TOKEN_END || p->failed) break;
                    u32 item = parse_statement(p);
                    if (p->failed) break;
                    if (s->node_kinds[item] != NODE_DECLARATION) {
                        fail_at(p, s->node_tokens[item], "a foreign block holds declarations");
                        break;
                    }
                    list_push(p, item);
                    if (peek(p) != TOKEN_SEMICOLON && peek(p) != TOKEN_RIGHT_BRACE) fail(p, "expected the end of the declaration");
                }
                expect(p, TOKEN_RIGHT_BRACE, "expected '}' to close the foreign block");
                u32 count = p->stack.count - declarations_mark;
                for (u32 i = 0; i < count && !p->failed; i++) {
                    u32 declaration = p->stack.items[declarations_mark + i];
                    u32 fields = s->node_a[declaration];
                    if (attribute_count > 0) {
                        u32 own = record_field(s, fields, 4);
                        u32 own_count = own != 0 ? list_count(s, own) : 0;
                        u32 list = extra_place(p);
                        extra_add(p, attribute_count + own_count);
                        for (u32 k = 0; k < attribute_count; k++) extra_add(p, p->stack.items[mark + k]);
                        for (u32 k = 0; k < own_count; k++) extra_add(p, list_items(s, own)[k]);
                        s->extra.items[fields + 4] = list;
                    }
                    u32 values = record_field(s, fields, 3);
                    u32 value = values != 0 && list_count(s, values) == 1 ? list_items(s, values)[0] : 0;
                    u32 type = value != 0 && s->node_kinds[value] == NODE_PROCEDURE ? s->node_a[value] : value;
                    if (convention != 0 && type != 0 && s->node_kinds[type] == NODE_PROCEDURE_TYPE && record_field(s, s->node_a[type], 0) == 0) {
                        s->extra.items[s->node_a[type]] = convention;
                    }
                }
                // The declarations take the place of the attributes on the stack.
                for (u32 i = 0; i < count; i++) p->stack.items[mark + i] = p->stack.items[declarations_mark + i];
                p->stack.count = mark + count;
            }
        }
    }
    if (p->failed) p->stack.count = mark;
}

// One statement, or the declarations of a foreign block: each goes on the
// stack of the parser as an item of the list around it.
static void parse_items(Parser *p) {
    if (foreign_at(p, attributes_ahead(p))) {
        parse_foreign(p);
    } else {
        u32 statement = parse_statement(p);
        if (!p->failed) list_push(p, statement);
    }
}

bool is_caller_location(Source *s, u32 node) {
    return s->node_kinds[node] == NODE_DIRECTIVE && text_equal(token_text(s, s->node_tokens[node]), TEXT("caller_location"));
}

bool is_context_default(Source *s, u32 node) {
    if (node == 0) return false;
    if (s->node_kinds[node] == NODE_CONTEXT) return true;
    if (s->node_kinds[node] == NODE_SELECTOR) {
        return is_context_default(s, s->node_a[node]);
    }
    return false;
}

u32 declaration_attribute(Source *s, u32 declaration, Text name) {
    u32 result = 0;
    u32 attributes = record_field(s, s->node_a[declaration], 4);
    for (u32 i = 0; attributes != 0 && i < list_count(s, attributes) && result == 0; i++) {
        u32 attribute = list_items(s, attributes)[i];
        u32 elements = s->node_a[attribute];
        for (u32 k = 0; elements != 0 && k < list_count(s, elements) && result == 0; k++) {
            u32 element = list_items(s, elements)[k];
            u32 name_node = s->node_kinds[element] == NODE_FIELD_VALUE ? s->node_a[element] : element;
            if (s->node_kinds[name_node] == NODE_NAME && text_equal(token_text(s, s->node_tokens[name_node]), name)) result = element;
        }
    }
    return result;
}

bool parse_generated(Arena *arena, Source *source, u32 file, bool statements) {
    Parser p = {0};
    p.arena = arena;
    p.source = source;
    p.end_token = 0xFFFFFFFFu;
    p.token = source->file_first_tokens[file];
    source->file_first_nodes[file] = source->node_count;
    u32_array_push(arena, &source->node_files, source->node_count);
    u32_array_push(arena, &source->node_files, file);
    source->file_statements[file] = statements;
    u32 mark = list_begin(&p);
    while (!p.failed) {
        skip_semicolons(&p);
        if (peek(&p) == TOKEN_END) break;
        u32 before = p.stack.count;
        if (import_at(&p, 0) != 0 && !statements) {
            u32 import = parse_import(&p);
            if (!p.failed) list_push(&p, import);
        } else {
            parse_items(&p);
        }
        if (p.failed) break;
        for (u32 i = before; i < p.stack.count && !p.failed; i++) {
            u32 item = p.stack.items[i];
            Node_Kind kind = (Node_Kind)source->node_kinds[item];
            if (!statements && kind != NODE_DECLARATION && kind != NODE_IMPORT && kind != NODE_IF && kind != NODE_EXPRESSION_STATEMENT) {
                fail_at(&p, source->node_tokens[item], "expected a declaration: this text is inserted at the level of the file");
            }
        }
        if (!p.failed && peek(&p) != TOKEN_SEMICOLON && peek(&p) != TOKEN_END) fail(&p, "expected the end of the declaration or the statement");
    }
    if (statements) context_assignments_nest(&p, mark);
    u32 items = list_end(&p, mark);
    source->file_roots[file] = node_add(&p, statements ? NODE_BLOCK : NODE_FILE, source->file_first_tokens[file], items, statements ? 0 : file);
    bool result = !p.failed;
    return result;
}

u32 parse_block_again(Arena *arena, Source *source, u32 block, bool statements) {
    Parser p = {0};
    p.arena = arena;
    p.source = source;
    // The token after the '{' of the block, up to its matching '}'.
    u32 open = source->node_tokens[block];
    u32 depth = 0;
    u32 close = open;
    for (u32 t = open; t < source->token_count; t++) {
        Token_Kind kind = (Token_Kind)source->token_kinds[t];
        if (kind == TOKEN_LEFT_BRACE) depth++;
        if (kind == TOKEN_RIGHT_BRACE) {
            depth--;
            if (depth == 0) {
                close = t;
                break;
            }
        }
    }
    p.token = open + 1;
    p.end_token = close;
    u32 file = file_of_node(source, block);
    u32_array_push(arena, &source->node_files, source->node_count);
    u32_array_push(arena, &source->node_files, file);
    u32 mark = list_begin(&p);
    while (!p.failed) {
        skip_semicolons(&p);
        if (p.token >= close) break;
        parse_items(&p);
    }
    if (statements) context_assignments_nest(&p, mark);
    u32 items = list_end(&p, mark);
    u32 result = 0;
    if (!p.failed) result = node_add(&p, statements ? NODE_BLOCK : NODE_FILE, open, items, 0);
    return result;
}

// The declarations of a file, from the token of the parser to the end of
// the file: each goes on the stack of the parser.
static void declarations_parse(Parser *p) {
    Source *source = p->source;
    while (!p->failed) {
        skip_semicolons(p);
        if (peek(p) == TOKEN_END) break;
        u32 before = p->stack.count;
        if (import_at(p, 0) != 0) {
            u32 import = parse_import(p);
            if (!p->failed) list_push(p, import);
        } else if (peek(p) == TOKEN_HASH && peek_at(p, 1) == TOKEN_NAME && text_equal(token_text(source, p->token + 1), TEXT("collection"))) {
            // #collection name "folder": a collection of the imports of this file.
            p->token += 2;
            u32 name = p->token;
            expect(p, TOKEN_NAME, "expected the name of the collection");
            u32 folder = p->token;
            if (expect(p, TOKEN_STRING, "expected the folder of the collection as a string")) list_push(p, node_add(p, NODE_COLLECTION, folder, name, 0));
        } else {
            parse_items(p);
        }
        if (p->failed) break;
        for (u32 i = before; i < p->stack.count && !p->failed; i++) {
            u32 declaration = p->stack.items[i];
            Node_Kind kind = (Node_Kind)source->node_kinds[declaration];
            if (kind != NODE_DECLARATION && kind != NODE_IMPORT && kind != NODE_COLLECTION && kind != NODE_IF && kind != NODE_EXPRESSION_STATEMENT) {
                fail_at(p, source->node_tokens[declaration], "expected a declaration at the level of the file");
            }
        }
        if (!p->failed && peek(p) != TOKEN_SEMICOLON && peek(p) != TOKEN_END) fail(p, "expected the end of the declaration");
    }
}

// A large file parses in chunks on the job system. A chunk ends after a
// semicolon between two declarations (depth 0 of brackets) past 16,384
// tokens, so the cuts depend on the tokens only, not on the threads. Each
// chunk gets ranges of nodes and of extra from its count of tokens: a token
// makes 2 nodes at most and a node 12 words of extra at most, and the bound
// is checked. The nodes between two ranges are holes of kind NONE.
#define CHUNK_TOKENS_DEFAULT 16384
#define CHUNK_NODES_PER_TOKEN 2
#define CHUNK_EXTRA_PER_NODE 12

typedef struct Chunk {
    u32 token_start;
    u32 token_end;
    u32 node_start;
    u32 node_end;      // after the parse: the next node of its range
    u32 extra_start;
    u32 extra_end;
    u32 *items;        // the declarations, in order
    u32 item_count;
    bool failed;
    u32 error_token;
    const char *error_message;
} Chunk;

typedef struct Chunk_Parse {
    Source *source;
    Chunk *chunks;
} Chunk_Parse;

static void chunk_job(void *argument, u32 worker, u32 index) {
    (void)worker;
    Chunk_Parse *work = (Chunk_Parse *)argument;
    Chunk *chunk = &work->chunks[index];
    Temp scratch = scratch_begin(NULL, 0);
    Parser p = {0};
    p.arena = scratch.arena;
    p.source = work->source;
    p.token = chunk->token_start;
    p.end_token = chunk->token_end;
    p.ranged = true;
    p.node_next = chunk->node_start;
    p.node_limit = chunk->node_start + (chunk->token_end - chunk->token_start) * CHUNK_NODES_PER_TOKEN + 64;
    p.extra_next = chunk->extra_start;
    p.extra_limit = chunk->extra_end;
    declarations_parse(&p);
    chunk->node_end = p.node_next;
    chunk->failed = p.failed;
    chunk->error_token = p.error_token;
    chunk->error_message = p.error_message;
    chunk->item_count = p.stack.count;
    for (u32 i = 0; i < p.stack.count; i++) chunk->items[i] = p.stack.items[i];
    scratch_end(scratch);
}

static void declarations_parse_chunked(Parser *p, u32 file) {
    Source *s = p->source;
    // The tokens of the declarations: from the parser to the end token of the file.
    u32 end = p->token;
    while (s->token_kinds[end] != TOKEN_END) end++;
    u32 chunk_count = 0;
    const Compile_Options *options = s->options;
    u32 chunk_tokens = options != NULL && options->chunk_tokens != 0 ? options->chunk_tokens : CHUNK_TOKENS_DEFAULT;
    u32 threads = jobs_thread_count(options != NULL ? options->threads : 1);
    bool use_chunks = threads > 1 || (options != NULL && options->chunk_tokens != 0);
    if (use_chunks && end - p->token >= 2 * chunk_tokens) {
        u32 most = (end - p->token) / chunk_tokens + 2;
        Chunk *chunks = ARENA_PUSH_ARRAY(p->arena, Chunk, most);
        u32 depth = 0;
        u32 start = p->token;
        // The first token of the statement at depth 0: an attribute on its own
        // line ends with a semicolon and belongs to the declaration after it.
        u32 statement = p->token;
        for (u32 t = p->token; t < end; t++) {
            Token_Kind kind = (Token_Kind)s->token_kinds[t];
            if (kind == TOKEN_LEFT_PARENTHESIS || kind == TOKEN_LEFT_BRACKET || kind == TOKEN_LEFT_BRACE) depth++;
            else if ((kind == TOKEN_RIGHT_PARENTHESIS || kind == TOKEN_RIGHT_BRACKET || kind == TOKEN_RIGHT_BRACE) && depth > 0) depth--;
            bool cut = kind == TOKEN_SEMICOLON && depth == 0 && t + 1 - start >= chunk_tokens && chunk_count + 1 < most &&
                       s->token_kinds[statement] != TOKEN_AT;
            if (kind == TOKEN_SEMICOLON && depth == 0) statement = t + 1;
            if (cut) {
                chunks[chunk_count].token_start = start;
                chunks[chunk_count].token_end = t + 1;
                chunk_count++;
                start = t + 1;
            }
        }
        chunks[chunk_count].token_start = start;
        chunks[chunk_count].token_end = end;
        chunk_count++;
        // The ranges, one after the other from the end of the nodes and of extra.
        u32 node_at = s->node_count;
        u32 extra_at = s->extra.count;
        for (u32 c = 0; c < chunk_count; c++) {
            u32 tokens = chunks[c].token_end - chunks[c].token_start;
            u32 nodes = tokens * CHUNK_NODES_PER_TOKEN + 64;
            chunks[c].node_start = node_at;
            chunks[c].extra_start = extra_at;
            chunks[c].extra_end = extra_at + nodes * CHUNK_EXTRA_PER_NODE;
            chunks[c].items = ARENA_PUSH_ARRAY_UNINITIALIZED(p->arena, u32, tokens + 1);
            node_at += nodes;
            extra_at = chunks[c].extra_end;
        }
        if (node_at > s->node_capacity) fault_stop(__FILE__, __LINE__, "the nodes of the chunks pass their bound");
        // extra grows once to hold every range, with room after it for the
        // list of the file and the lists of later phases: a growth would copy
        // the holes between the ranges too.
        u32 room = extra_at + (u32)(chunk_count * 2 + (end - p->token)) + ((u32)1 << 22);
        // At least twice the room before: a module of many large files grew it
        // once for each file, a copy of all of extra each time.
        if (room > s->extra.capacity && room < s->extra.capacity * 2) room = s->extra.capacity * 2;
        if (room > s->extra.capacity) {
            u32 *items = ARENA_PUSH_ARRAY_UNINITIALIZED(p->arena, u32, room);
            memcpy(items, s->extra.items, sizeof(u32) * s->extra.count);
            s->extra.items = items;
            s->extra.capacity = room;
        }
        Chunk_Parse work = {s, chunks};
        u32 threads = jobs_thread_count(options != NULL ? options->threads : 1);
        jobs_run(p->arena, threads, options != NULL ? options->schedule_seed : 0, chunk_count, chunk_job, &work);
        // The first error of the chunks in order, as the parse of one thread.
        bool reported = false;
        for (u32 c = 0; c < chunk_count; c++) {
            if (chunks[c].failed && !reported) {
                source_error(s, s->token_starts[chunks[c].error_token], chunks[c].error_message);
                reported = true;
                p->failed = true;
            }
            if (!reported) {
                for (u32 i = 0; i < chunks[c].item_count; i++) list_push(p, chunks[c].items[i]);
            }
        }
        s->node_count = node_at;
        s->extra.count = extra_at;
        p->token = end;
        (void)file;
    } else {
        // Pre-size extra and the parser list stack once to avoid repeated
        // reallocations and copies on large single-threaded files.
        u32 tokens = end - p->token;
        if (tokens > 64) {
            u32 room = s->extra.count + tokens * 4 + 256;
            if (room > s->extra.capacity) {
                if (room < s->extra.capacity * 2) room = s->extra.capacity * 2;
                u32 *items = ARENA_PUSH_ARRAY_UNINITIALIZED(p->arena, u32, room);
                if (s->extra.count > 0) memcpy(items, s->extra.items, sizeof(u32) * s->extra.count);
                s->extra.items = items;
                s->extra.capacity = room;
            }
            u32 stack_room = p->stack.count + tokens / 16 + 256;
            if (stack_room > p->stack.capacity) {
                u32 *items = ARENA_PUSH_ARRAY_UNINITIALIZED(p->arena, u32, stack_room);
                if (p->stack.count > 0) memcpy(items, p->stack.items, sizeof(u32) * p->stack.count);
                p->stack.items = items;
                p->stack.capacity = stack_room;
            }
        }
        declarations_parse(p);
    }
}

// The words of a #+build tag that name the target: its system, in lower
// case as Odin writes them, and its processor.
static bool target_word(Source *source, Text word) {
    Text system = target_system(source);
    bool result = word.count == system.count && word.count > 0;
    for (u64 i = 0; i < word.count && result; i++) {
        u8 a = word.bytes[i];
        u8 b = system.bytes[i];
        if (b >= 'A' && b <= 'Z') b = (u8)(b + 32);
        if (a != b) result = false;
    }
    if (text_equal(word, TEXT("amd64"))) result = true;
    return result;
}

// Whether a #+build tag holds for the target, as in Odin: the alternatives
// apart by ',', the words of one all hold, '!' denies a word.
static bool build_tag_holds(Source *source, Text tag) {
    bool result = false;
    u64 at = 0;
    while (at < tag.count && !result) {
        bool all = true;
        bool any_word = false;
        while (at < tag.count && tag.bytes[at] != ',') {
            while (at < tag.count && (tag.bytes[at] == ' ' || tag.bytes[at] == '\t' || tag.bytes[at] == '\r')) at++;
            u64 start = at;
            while (at < tag.count && tag.bytes[at] != ' ' && tag.bytes[at] != '\t' && tag.bytes[at] != '\r' && tag.bytes[at] != ',') at++;
            if (at > start) {
                bool negated = tag.bytes[start] == '!';
                Text word = {tag.bytes + start + (negated ? 1 : 0), at - start - (negated ? 1 : 0)};
                bool holds = target_word(source, word);
                if (holds == negated) all = false;
                any_word = true;
            }
        }
        if (at < tag.count) at++;
        if (all && any_word) result = true;
    }
    return result;
}

// The name of a file of Odin can end with a system, a processor or both
// (foo_linux.fm, foo_wasm64p32.fm, foo_linux_amd64.fm): the file is then a
// part of the compile of that target only, as in Odin.
static bool target_name_known(Text word) {
    static const char *const names[] = {"windows", "darwin", "linux", "essence", "freebsd", "openbsd", "netbsd", "haiku", "wasi", "js", "orca", "freestanding", "modus",
                                        "amd64", "i386", "arm32", "arm64", "wasm32", "wasm64p32", "riscv64"};
    bool result = false;
    for (u32 i = 0; i < COUNT_OF(names); i++) {
        if (text_equal(word, text_of_c(names[i]))) result = true;
    }
    return result;
}

static bool file_name_holds(Source *source, u32 file) {
    // Platform-suffix filtering applies to multi-file module folder scans, not
    // when a caller explicitly names a single .fm file (build, run, test, etc.).
    Text module_path = source->module_paths[source->file_modules[file]];
    bool explicit_file = module_path.count >= 3 && memcmp(module_path.bytes + module_path.count - 3, ".fm", 3) == 0;
    bool result = true;
    if (!explicit_file) {
        Text path = source->file_paths[file];
        u64 start = path.count;
        while (start > 0 && path.bytes[start - 1] != '/' && path.bytes[start - 1] != '\\') start--;
        Text name = {path.bytes + start, path.count - start};
        if (name.count > 3 && name.bytes[name.count - 3] == '.') name.count -= 3;
        // The last part, then the part before it when the last is a processor.
        for (u32 part = 0; part < 2 && result; part++) {
            u64 cut = name.count;
            while (cut > 0 && name.bytes[cut - 1] != '_') cut--;
            if (cut == 0) break;
            Text word = {name.bytes + cut, name.count - cut};
            if (!target_name_known(word)) break;
            if (!target_word(source, word)) result = false;
            name.count = cut - 1;
        }
    }
    return result;
}

// The tags of the file before 'module': whether the file is a part of the
// compile. Another tag than #+build (#+private) changes nothing yet.
static bool file_tags_hold(Parser *p) {
    bool result = true;
    skip_semicolons(p);
    while (peek(p) == TOKEN_FILE_TAG) {
        Text text = token_text(p->source, p->token);
        Text name = TEXT("#+build");
        if (text.count >= name.count && memcmp(text.bytes, name.bytes, name.count) == 0) {
            Text tag = {text.bytes + name.count, text.count - name.count};
            if (!build_tag_holds(p->source, tag)) result = false;
        }
        p->token++;
        skip_semicolons(p);
    }
    return result;
}

bool parse(Arena *arena, Source *source, u32 file) {
    Parser p = {0};
    p.arena = arena;
    p.source = source;
    p.end_token = 0xFFFFFFFFu;
    p.token = source->file_first_tokens[file];
    source->file_first_nodes[file] = source->node_count;
    u32_array_push(arena, &source->node_files, source->node_count);
    u32_array_push(arena, &source->node_files, file);

    bool included = file_tags_hold(&p) && file_name_holds(source, file);
    // 'module' is a word of the first line only: a name elsewhere, as the
    // package 'module' of modus.
    if (!included) {
        // A file of another target: no declaration.
    } else if (peek(&p) == TOKEN_HASH && peek_at(&p, 1) == TOKEN_NAME && text_equal(token_text(source, p.token + 1), TEXT("module"))) p.token += 2;
    else fail(&p, "a file starts with '#module' and the name of its source module");
    u32 name = p.token;
    if (included) expect(&p, TOKEN_NAME, "expected the name of the source module");
    if (!p.failed && included) {
        Text *known = &source->module_names[source->file_modules[file]];
        Text declared = token_text(source, name);
        if (known->count == 0) *known = declared;
        else if (!text_equal(*known, declared)) fail_at(&p, name, "the files of a source module name one module: another file of this folder names another");
    }
    u32 mark = list_begin(&p);
    if (!p.failed && included) declarations_parse_chunked(&p, file);
    u32 declarations = list_end(&p, mark);
    source->file_roots[file] = node_add(&p, NODE_FILE, source->file_first_tokens[file], declarations, file);
    bool result = !p.failed;
    return result;
}

typedef struct File_Parse {
    u32 node_start;
    u32 node_limit;
    u32 node_end;
    u32 extra_start;
    u32 extra_limit;
    u32 name_token;      // the name after 'module', or 0 when the head failed
    bool failed;
    u32 error_token;
    const char *error_message;
} File_Parse;

typedef struct Files_Parse {
    Source *source;
    u32 first;
    File_Parse *files;
} Files_Parse;

static void parse_file_job(void *argument, u32 worker, u32 index) {
    (void)worker;
    Files_Parse *work = (Files_Parse *)argument;
    Source *source = work->source;
    File_Parse *f = &work->files[index];
    u32 file = work->first + index;
    Temp scratch = scratch_begin(NULL, 0);
    Parser p = {0};
    p.arena = scratch.arena;
    p.source = source;
    p.end_token = 0xFFFFFFFFu;
    p.token = source->file_first_tokens[file];
    p.ranged = true;
    p.node_next = f->node_start;
    p.node_limit = f->node_limit;
    p.extra_next = f->extra_start;
    p.extra_limit = f->extra_limit;
    source->file_first_nodes[file] = f->node_start;
    bool included = file_tags_hold(&p) && file_name_holds(source, file);
    // 'module' is a word of the first line only: a name elsewhere, as the
    // package 'module' of modus.
    if (!included) {
        // A file of another target: no declaration.
    } else if (peek(&p) == TOKEN_HASH && peek_at(&p, 1) == TOKEN_NAME && text_equal(token_text(source, p.token + 1), TEXT("module"))) p.token += 2;
    else fail(&p, "a file starts with '#module' and the name of its source module");
    u32 name = p.token;
    if (included) expect(&p, TOKEN_NAME, "expected the name of the source module");
    // The name of the module is shared by its files: the join checks it.
    f->name_token = p.failed || !included ? 0 : name;
    u32 mark = list_begin(&p);
    if (!p.failed && included) declarations_parse(&p);
    u32 declarations = list_end(&p, mark);
    source->file_roots[file] = node_add(&p, NODE_FILE, source->file_first_tokens[file], declarations, file);
    f->node_end = p.node_next;
    f->failed = p.failed;
    f->error_token = p.error_token;
    f->error_message = p.error_message;
    scratch_end(scratch);
}

bool parse_files(Arena *arena, Source *source, u32 first, u32 count) {
    File_Parse *files = ARENA_PUSH_ARRAY(arena, File_Parse, count);
    u32 node_at = source->node_count;
    u32 extra_at = source->extra.count;
    for (u32 i = 0; i < count; i++) {
        u32 file = first + i;
        u32 tokens = (i + 1 < count ? source->file_first_tokens[file + 1] : source->token_count) - source->file_first_tokens[file];
        u32 nodes = tokens * CHUNK_NODES_PER_TOKEN + 64;
        files[i].node_start = node_at;
        files[i].node_limit = node_at + nodes;
        files[i].extra_start = extra_at;
        files[i].extra_limit = extra_at + nodes * CHUNK_EXTRA_PER_NODE;
        node_at = files[i].node_limit;
        extra_at = files[i].extra_limit;
    }
    if (node_at > source->node_capacity) fault_stop(__FILE__, __LINE__, "the nodes of the files pass their bound");
    // extra grows once, with room after the ranges for the later phases.
    u32 room = extra_at + ((u32)1 << 22);
    if (room > source->extra.capacity && room < source->extra.capacity * 2) room = source->extra.capacity * 2;
    if (room > source->extra.capacity) {
        u32 *items = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, room);
        memcpy(items, source->extra.items, sizeof(u32) * source->extra.count);
        source->extra.items = items;
        source->extra.capacity = room;
    }
    Files_Parse work = {source, first, files};
    const Compile_Options *options = source->options;
    u32 threads = jobs_thread_count(options != NULL ? options->threads : 1);
    jobs_run(arena, threads, options != NULL ? options->schedule_seed : 0, count, parse_file_job, &work);
    // In the order of the files: the ranges of their nodes, the name of the
    // module, and the first error, as files parsed one after the other.
    bool result = true;
    for (u32 i = 0; i < count; i++) {
        u32 file = first + i;
        u32_array_push(arena, &source->node_files, files[i].node_start);
        u32_array_push(arena, &source->node_files, file);
        if (!result) continue;
        if (files[i].name_token != 0) {
            Text *known = &source->module_names[source->file_modules[file]];
            Text declared = token_text(source, files[i].name_token);
            if (known->count == 0) {
                *known = declared;
            } else if (!text_equal(*known, declared)) {
                source_error(source, source->token_starts[files[i].name_token], "the files of a source module name one module: another file of this folder names another");
                result = false;
            }
        }
        if (result && files[i].failed) {
            source_error(source, source->token_starts[files[i].error_token], files[i].error_message);
            result = false;
        }
    }
    source->node_count = node_at;
    source->extra.count = extra_at;
    return result;
}
