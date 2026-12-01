// One source file through the front end: its tokens and its flat tree, as
// arrays. A node, a token and a type are u32 indexes, never pointers.
#ifndef FORMULA_SOURCE_H
#define FORMULA_SOURCE_H

#include "arena.h"
#include "output.h"

typedef enum Token_Kind {
    TOKEN_END = 0,
    TOKEN_NAME = 1,
    TOKEN_INTEGER = 2,
    TOKEN_MODULE = 3,
    TOKEN_PROC = 4,
    TOKEN_RETURN = 5,
    TOKEN_COLON_COLON = 6,
    TOKEN_COLON = 7,
    TOKEN_ARROW = 8,
    TOKEN_LEFT_PARENTHESIS = 9,
    TOKEN_RIGHT_PARENTHESIS = 10,
    TOKEN_LEFT_BRACE = 11,
    TOKEN_RIGHT_BRACE = 12,
    TOKEN_COMMA = 13,
    TOKEN_SEMICOLON = 14,
    TOKEN_PLUS = 15,
    TOKEN_MINUS = 16,
    TOKEN_STAR = 17,
} Token_Kind;

typedef enum Node_Kind {
    NODE_NONE = 0,
    NODE_INTEGER = 1,
    NODE_NAME = 2,
    NODE_NEGATE = 3,
    NODE_BINARY = 4,
    NODE_RETURN = 5,
    NODE_TYPE_NAME = 6,
    NODE_PARAMETER = 7,
    NODE_BLOCK = 8,
    NODE_PROCEDURE = 9,
    NODE_FILE = 10,
} Node_Kind;

// The node 0 is "no node": a return with no value has a = 0.
// A procedure: a is the first index in extra of
//   [parameter count, parameter nodes..., result type node or 0, body node].
// A block and a file: a is the first index in extra, b the count.
typedef struct Source {
    Text path;
    Text text;

    u8 *token_kinds;
    u32 *token_starts;
    u32 *token_ends;
    u32 token_count;

    u8 *node_kinds;
    u32 *node_tokens;
    u32 *node_a;
    u32 *node_b;
    u32 node_count;
    U32_Array extra;
    u32 root;

    u32 error_count;
    Output *diagnostics;
} Source;

void source_error(Source *source, u32 offset, const char *message);
Text token_text(Source *source, u32 token);

bool lex(Arena *arena, Source *source);
bool parse(Arena *arena, Source *source);

#endif
