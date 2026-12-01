// A recursive descent with precedence climbing. The nodes go in post-order
// into flat arrays: a child always has a smaller index than its parent.
#include "source.h"

typedef struct Parser {
    Arena *arena;
    Source *source;
    u32 token;
    u32 node_capacity;
    bool failed;
} Parser;

static Token_Kind peek(Parser *p) {
    return (Token_Kind)p->source->token_kinds[p->token];
}

static u32 node_add(Parser *p, Node_Kind kind, u32 token, u32 a, u32 b) {
    Source *s = p->source;
    ASSERT(s->node_count < p->node_capacity);
    u32 index = s->node_count++;
    s->node_kinds[index] = (u8)kind;
    s->node_tokens[index] = token;
    s->node_a[index] = a;
    s->node_b[index] = b;
    return index;
}

static void fail(Parser *p, const char *message) {
    if (!p->failed) source_error(p->source, p->source->token_starts[p->token], message);
    p->failed = true;
}

static bool expect(Parser *p, Token_Kind kind, const char *message) {
    if (peek(p) != kind) {
        fail(p, message);
        return false;
    }
    p->token++;
    return true;
}

static void skip_semicolons(Parser *p) {
    while (peek(p) == TOKEN_SEMICOLON) p->token++;
}

static u32 parse_expression(Parser *p, int precedence);

static u32 parse_primary(Parser *p) {
    u32 token = p->token;
    switch (peek(p)) {
    case TOKEN_INTEGER:
        p->token++;
        return node_add(p, NODE_INTEGER, token, 0, 0);
    case TOKEN_NAME:
        p->token++;
        return node_add(p, NODE_NAME, token, 0, 0);
    case TOKEN_MINUS: {
        p->token++;
        u32 operand = parse_primary(p);
        if (p->failed) return 0;
        return node_add(p, NODE_NEGATE, token, operand, 0);
    }
    case TOKEN_LEFT_PARENTHESIS: {
        p->token++;
        u32 inner = parse_expression(p, 0);
        if (p->failed) return 0;
        if (!expect(p, TOKEN_RIGHT_PARENTHESIS, "expected ')' to close this expression")) return 0;
        return inner;
    }
    default:
        fail(p, "expected an expression");
        return 0;
    }
}

static int binary_precedence(Token_Kind kind) {
    switch (kind) {
    case TOKEN_PLUS:
    case TOKEN_MINUS:
        return 1;
    case TOKEN_STAR:
        return 2;
    default:
        return 0;
    }
}

static u32 parse_expression(Parser *p, int precedence) {
    u32 left = parse_primary(p);
    while (!p->failed) {
        int next = binary_precedence(peek(p));
        if (next == 0 || next <= precedence) break;
        u32 operator_token = p->token++;
        u32 right = parse_expression(p, next);
        if (p->failed) return 0;
        left = node_add(p, NODE_BINARY, operator_token, left, right);
    }
    return left;
}

static u32 parse_type(Parser *p) {
    u32 token = p->token;
    if (!expect(p, TOKEN_NAME, "expected a type")) return 0;
    return node_add(p, NODE_TYPE_NAME, token, 0, 0);
}

static u32 parse_block(Parser *p) {
    u32 open = p->token;
    if (!expect(p, TOKEN_LEFT_BRACE, "expected '{' to start the body")) return 0;
    U32_Array statements = {0};
    for (;;) {
        skip_semicolons(p);
        if (peek(p) == TOKEN_RIGHT_BRACE) break;
        u32 token = p->token;
        if (peek(p) == TOKEN_RETURN) {
            p->token++;
            u32 value = 0;
            if (peek(p) != TOKEN_SEMICOLON && peek(p) != TOKEN_RIGHT_BRACE) {
                value = parse_expression(p, 0);
                if (p->failed) return 0;
            }
            u32_array_push(p->arena, &statements, node_add(p, NODE_RETURN, token, value, 0));
        } else {
            fail(p, "expected a statement");
            return 0;
        }
        if (peek(p) != TOKEN_SEMICOLON && peek(p) != TOKEN_RIGHT_BRACE) {
            fail(p, "expected the end of the statement");
            return 0;
        }
    }
    p->token++;
    u32 first = p->source->extra.count;
    for (u32 i = 0; i < statements.count; i++) u32_array_push(p->arena, &p->source->extra, statements.items[i]);
    return node_add(p, NODE_BLOCK, open, first, statements.count);
}

static u32 parse_procedure(Parser *p) {
    u32 name = p->token;
    p->token++;
    if (!expect(p, TOKEN_COLON_COLON, "expected '::' after the name of a declaration")) return 0;
    if (!expect(p, TOKEN_PROC, "expected 'proc': this layer of the compiler knows procedures only")) return 0;
    if (!expect(p, TOKEN_LEFT_PARENTHESIS, "expected '(' to start the parameters")) return 0;

    U32_Array parameters = {0};
    while (peek(p) != TOKEN_RIGHT_PARENTHESIS) {
        // A group of names shares one type: a, b: i64.
        U32_Array names = {0};
        for (;;) {
            if (peek(p) != TOKEN_NAME) {
                fail(p, "expected the name of a parameter");
                return 0;
            }
            u32_array_push(p->arena, &names, p->token++);
            if (peek(p) != TOKEN_COMMA) break;
            p->token++;
        }
        if (!expect(p, TOKEN_COLON, "expected ':' and the type of the parameter")) return 0;
        u32 type = parse_type(p);
        if (p->failed) return 0;
        for (u32 i = 0; i < names.count; i++) {
            u32_array_push(p->arena, &parameters, node_add(p, NODE_PARAMETER, names.items[i], type, 0));
        }
        if (peek(p) == TOKEN_COMMA) {
            p->token++;
        } else if (peek(p) != TOKEN_RIGHT_PARENTHESIS) {
            fail(p, "expected ',' or ')' after a parameter");
            return 0;
        }
    }
    p->token++;
    u32 result = 0;
    if (peek(p) == TOKEN_ARROW) {
        p->token++;
        result = parse_type(p);
        if (p->failed) return 0;
    }
    u32 body = parse_block(p);
    if (p->failed) return 0;

    U32_Array *extra = &p->source->extra;
    u32 first = extra->count;
    u32_array_push(p->arena, extra, parameters.count);
    for (u32 i = 0; i < parameters.count; i++) u32_array_push(p->arena, extra, parameters.items[i]);
    u32_array_push(p->arena, extra, result);
    u32_array_push(p->arena, extra, body);
    return node_add(p, NODE_PROCEDURE, name, first, 0);
}

bool parse(Arena *arena, Source *source) {
    Parser p = {arena, source, 0, source->token_count + 2, false};
    source->node_kinds = ARENA_PUSH_ARRAY(arena, u8, p.node_capacity);
    source->node_tokens = ARENA_PUSH_ARRAY(arena, u32, p.node_capacity);
    source->node_a = ARENA_PUSH_ARRAY(arena, u32, p.node_capacity);
    source->node_b = ARENA_PUSH_ARRAY(arena, u32, p.node_capacity);
    node_add(&p, NODE_NONE, 0, 0, 0);

    skip_semicolons(&p);
    if (!expect(&p, TOKEN_MODULE, "a file starts with 'module' and the name of its source module")) return false;
    if (!expect(&p, TOKEN_NAME, "expected the name of the source module")) return false;
    U32_Array procedures = {0};
    for (;;) {
        skip_semicolons(&p);
        if (peek(&p) == TOKEN_END) break;
        if (peek(&p) != TOKEN_NAME) {
            fail(&p, "expected a declaration");
            return false;
        }
        u32 procedure = parse_procedure(&p);
        if (p.failed) return false;
        u32_array_push(arena, &procedures, procedure);
    }
    u32 first = source->extra.count;
    for (u32 i = 0; i < procedures.count; i++) u32_array_push(arena, &source->extra, procedures.items[i]);
    source->root = node_add(&p, NODE_FILE, 0, first, procedures.count);
    return true;
}
