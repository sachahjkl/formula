#include "source.h"

const char *const token_texts[TOKEN_KIND_COUNT] = {
#define TOKEN_TEXT(name, text) text,
    TOKEN_LIST(TOKEN_TEXT)
#undef TOKEN_TEXT
};

#define TOKEN_CAPACITY ((u32)1 << 28)
#define NODE_CAPACITY ((u32)1 << 28)

void source_create(Arena *arena, Source *source, Output *diagnostics) {
    memset(source, 0, sizeof(*source));
    source->diagnostics = diagnostics;
    if (!arena_create(&source->text_arena, (u64)1 << 32)) fault_stop(__FILE__, __LINE__, "the system refused to reserve the text");
    source->text.bytes = source->text_arena.base;
    // Large bounds cost nothing until written: the pages come at their first write.
    source->token_capacity = TOKEN_CAPACITY;
    source->token_kinds = ARENA_PUSH_ARRAY(arena, u8, TOKEN_CAPACITY);
    source->token_starts = ARENA_PUSH_ARRAY(arena, u32, TOKEN_CAPACITY);
    source->token_ends = ARENA_PUSH_ARRAY(arena, u32, TOKEN_CAPACITY);
    source->node_capacity = NODE_CAPACITY;
    source->node_kinds = ARENA_PUSH_ARRAY(arena, u8, NODE_CAPACITY);
    source->node_tokens = ARENA_PUSH_ARRAY(arena, u32, NODE_CAPACITY);
    source->node_a = ARENA_PUSH_ARRAY(arena, u32, NODE_CAPACITY);
    source->node_b = ARENA_PUSH_ARRAY(arena, u32, NODE_CAPACITY);
    // extra[0] is "no list", and the node 0 is "no node".
    u32_array_push(arena, &source->extra, 0);
    source->node_count = 1;
}

void source_destroy(Source *source) {
    arena_destroy(&source->text_arena);
}

u32 source_add_file(Arena *arena, Source *source, Text path, Text bytes, u32 module) {
    (void)arena;
    if (source->file_count == FILE_MOST) fault_stop(__FILE__, __LINE__, "the files passed their bound");
    u32 result = source->file_count++;
    u8 *at = arena_push(&source->text_arena, bytes.count + 64, 1);
    memcpy(at, bytes.bytes, bytes.count);
    memset(at + bytes.count, 0, 64);
    source->file_starts[result] = (u32)(at - source->text_arena.base);
    source->file_ends[result] = source->file_starts[result] + (u32)bytes.count;
    source->file_paths[result] = path;
    source->file_modules[result] = module;
    source->text.count = source->text_arena.used;
    return result;
}

void source_place(Source *source, u32 offset, u32 *file, u32 *line, u32 *column) {
    // The last file that starts at the offset or before.
    u32 low = 0;
    u32 high = source->file_count;
    while (high - low > 1) {
        u32 middle = (low + high) / 2;
        if (source->file_starts[middle] <= offset) low = middle;
        else high = middle;
    }
    *file = low;
    *line = 1;
    *column = 1;
    u32 start = source->file_count > 0 ? source->file_starts[low] : 0;
    for (u32 i = start; i < offset && i < source->text.count; i++) {
        if (source->text.bytes[i] == '\n') {
            (*line)++;
            *column = 1;
        } else {
            (*column)++;
        }
    }
}

u32 file_of_node(Source *source, u32 node) {
    u32 low = 0;
    u32 high = source->file_count;
    while (high - low > 1) {
        u32 middle = (low + high) / 2;
        if (source->file_first_nodes[middle] <= node) low = middle;
        else high = middle;
    }
    return low;
}

void source_error(Source *source, u32 offset, const char *message) {
    // The line and the column are counted only for a diagnostic, which is rare.
    u32 file;
    u32 line;
    u32 column;
    source_place(source, offset, &file, &line, &column);
    Output *out = source->diagnostics;
    output_text(out, source->file_count > 0 ? source->file_paths[file] : TEXT("(no file)"));
    output_c(out, ":");
    output_u64(out, line);
    output_c(out, ":");
    output_u64(out, column);
    output_c(out, ": ");
    output_c(out, message);
    output_c(out, "\n");
    source->error_count++;
}

Text token_text(Source *source, u32 token) {
    u32 start = source->token_starts[token];
    return (Text){source->text.bytes + start, source->token_ends[token] - start};
}

static bool is_name_start(u8 c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80;
}

static bool is_digit(u8 c) {
    return c >= '0' && c <= '9';
}

static bool is_name_byte(u8 c) {
    return is_name_start(c) || is_digit(c);
}

typedef struct Keyword {
    const char *text;
    Token_Kind kind;
} Keyword;

static const Keyword keywords[] = {
    {"module", TOKEN_MODULE},       {"import", TOKEN_IMPORT},           {"proc", TOKEN_PROC},
    {"struct", TOKEN_STRUCT},       {"union", TOKEN_UNION},             {"enum", TOKEN_ENUM},
    {"bit_set", TOKEN_BIT_SET},     {"distinct", TOKEN_DISTINCT},       {"typeid", TOKEN_TYPEID},
    {"when", TOKEN_WHEN},           {"where", TOKEN_WHERE},             {"if", TOKEN_IF},
    {"else", TOKEN_ELSE},           {"for", TOKEN_FOR},                 {"in", TOKEN_IN},
    {"not_in", TOKEN_NOT_IN},       {"do", TOKEN_DO},                   {"switch", TOKEN_SWITCH},
    {"case", TOKEN_CASE},           {"break", TOKEN_BREAK},             {"continue", TOKEN_CONTINUE},
    {"fallthrough", TOKEN_FALLTHROUGH}, {"defer", TOKEN_DEFER},         {"return", TOKEN_RETURN},
    {"using", TOKEN_USING},         {"cast", TOKEN_CAST},               {"transmute", TOKEN_TRANSMUTE},
    {"auto_cast", TOKEN_AUTO_CAST}, {"context", TOKEN_CONTEXT},         {"push_context", TOKEN_PUSH_CONTEXT},
    {"or_else", TOKEN_OR_ELSE},     {"or_return", TOKEN_OR_RETURN},     {"or_break", TOKEN_OR_BREAK},
    {"or_continue", TOKEN_OR_CONTINUE},
};

static Token_Kind keyword_of(Text name) {
    // Each keyword starts with a lowercase letter and has 2 to 12 bytes.
    if (name.count < 2 || name.count > 12 || name.bytes[0] < 'a' || name.bytes[0] > 'z') return TOKEN_NAME;
    for (u32 i = 0; i < COUNT_OF(keywords); i++) {
        if (keywords[i].text[0] == (char)name.bytes[0] && text_equal(name, text_of_c(keywords[i].text))) return keywords[i].kind;
    }
    return TOKEN_NAME;
}

// A new line ends a statement after these tokens, as in Odin.
static bool ends_statement(Token_Kind kind) {
    switch (kind) {
    case TOKEN_NAME:
    case TOKEN_INTEGER:
    case TOKEN_FLOAT:
    case TOKEN_RUNE:
    case TOKEN_STRING:
    case TOKEN_CONTEXT:
    case TOKEN_TYPEID:
    case TOKEN_BREAK:
    case TOKEN_CONTINUE:
    case TOKEN_FALLTHROUGH:
    case TOKEN_RETURN:
    case TOKEN_OR_RETURN:
    case TOKEN_OR_BREAK:
    case TOKEN_OR_CONTINUE:
    case TOKEN_UNDEFINED:
    case TOKEN_QUESTION:
    case TOKEN_CARET:
    case TOKEN_RIGHT_PARENTHESIS:
    case TOKEN_RIGHT_BRACKET:
    case TOKEN_RIGHT_BRACE:
        return true;
    default:
        return false;
    }
}

static void token_add(Source *source, Token_Kind kind, u32 start, u32 end) {
    if (source->token_count == source->token_capacity) fault_stop(__FILE__, __LINE__, "the tokens passed their bound");
    u32 index = source->token_count++;
    source->token_kinds[index] = (u8)kind;
    source->token_starts[index] = start;
    source->token_ends[index] = end;
}

// The operator that starts at the byte, and its length. The longest match wins.
static Token_Kind operator_at(const u8 *t, u32 *length) {
    u8 c = t[0];
    u8 n = t[1];
    u8 m = t[2];
    *length = 1;
    switch (c) {
    case '=':
        if (n == '=') { *length = 2; return TOKEN_EQUAL_EQUAL; }
        return TOKEN_EQUAL;
    case '!':
        if (n == '=') { *length = 2; return TOKEN_NOT_EQUAL; }
        return TOKEN_NOT;
    case '#': return TOKEN_HASH;
    case '@': return TOKEN_AT;
    case '$': return TOKEN_DOLLAR;
    case '?': return TOKEN_QUESTION;
    case '^': return TOKEN_CARET;
    case '+':
        if (n == '=') { *length = 2; return TOKEN_PLUS_EQUAL; }
        return TOKEN_PLUS;
    case '-':
        if (n == '>') { *length = 2; return TOKEN_ARROW; }
        if (n == '-' && m == '-') { *length = 3; return TOKEN_UNDEFINED; }
        if (n == '=') { *length = 2; return TOKEN_MINUS_EQUAL; }
        return TOKEN_MINUS;
    case '*':
        if (n == '=') { *length = 2; return TOKEN_STAR_EQUAL; }
        return TOKEN_STAR;
    case '/':
        if (n == '=') { *length = 2; return TOKEN_SLASH_EQUAL; }
        return TOKEN_SLASH;
    case '%':
        if (n == '%' && m == '=') { *length = 3; return TOKEN_PERCENT_PERCENT_EQUAL; }
        if (n == '%') { *length = 2; return TOKEN_PERCENT_PERCENT; }
        if (n == '=') { *length = 2; return TOKEN_PERCENT_EQUAL; }
        return TOKEN_PERCENT;
    case '&':
        if (n == '~' && m == '=') { *length = 3; return TOKEN_AND_NOT_EQUAL; }
        if (n == '~') { *length = 2; return TOKEN_AND_NOT; }
        if (n == '&' && m == '=') { *length = 3; return TOKEN_AND_AND_EQUAL; }
        if (n == '&') { *length = 2; return TOKEN_AND_AND; }
        if (n == '=') { *length = 2; return TOKEN_AND_EQUAL; }
        return TOKEN_AND;
    case '|':
        if (n == '|' && m == '=') { *length = 3; return TOKEN_OR_OR_EQUAL; }
        if (n == '|') { *length = 2; return TOKEN_OR_OR; }
        if (n == '=') { *length = 2; return TOKEN_OR_EQUAL; }
        return TOKEN_OR;
    case '~':
        if (n == '=') { *length = 2; return TOKEN_TILDE_EQUAL; }
        return TOKEN_TILDE;
    case '<':
        if (n == '<' && m == '=') { *length = 3; return TOKEN_SHIFT_LEFT_EQUAL; }
        if (n == '<') { *length = 2; return TOKEN_SHIFT_LEFT; }
        if (n == '=') { *length = 2; return TOKEN_LESS_EQUAL; }
        return TOKEN_LESS;
    case '>':
        if (n == '>' && m == '=') { *length = 3; return TOKEN_SHIFT_RIGHT_EQUAL; }
        if (n == '>') { *length = 2; return TOKEN_SHIFT_RIGHT; }
        if (n == '=') { *length = 2; return TOKEN_GREATER_EQUAL; }
        return TOKEN_GREATER;
    case '(': return TOKEN_LEFT_PARENTHESIS;
    case ')': return TOKEN_RIGHT_PARENTHESIS;
    case '[': return TOKEN_LEFT_BRACKET;
    case ']': return TOKEN_RIGHT_BRACKET;
    case '{': return TOKEN_LEFT_BRACE;
    case '}': return TOKEN_RIGHT_BRACE;
    case ':':
        if (n == ':') { *length = 2; return TOKEN_COLON_COLON; }
        return TOKEN_COLON;
    case ';': return TOKEN_SEMICOLON;
    case ',': return TOKEN_COMMA;
    case '.':
        if (n == '.' && m == '<') { *length = 3; return TOKEN_RANGE_HALF; }
        if (n == '.' && m == '=') { *length = 3; return TOKEN_RANGE_FULL; }
        if (n == '.') { *length = 2; return TOKEN_ELLIPSIS; }
        return TOKEN_PERIOD;
    default:
        *length = 0;
        return TOKEN_END;
    }
}

bool lex(Arena *arena, Source *source, u32 file) {
    (void)arena;
    source->file_first_tokens[file] = source->token_count;
    // Each file has 64 bytes of zero after its end, so a look ahead of two
    // bytes needs no check of the bound.
    const u8 *text = source->text.bytes;
    u32 count = source->file_ends[file];
    u32 i = source->file_starts[file];
    Token_Kind previous = TOKEN_END;
    while (i < count) {
        u8 c = text[i];
        u32 start = i;
        if (c == '\n') {
            if (ends_statement(previous)) {
                token_add(source, TOKEN_SEMICOLON, i, i);
                previous = TOKEN_SEMICOLON;
            }
            i++;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r') {
            i++;
            continue;
        }
        if (c == '/' && text[i + 1] == '/') {
            while (i < count && text[i] != '\n') i++;
            continue;
        }
        if (c == '/' && text[i + 1] == '*') {
            // Block comments nest, as in Odin. A new line inside one ends a
            // statement as a new line outside does.
            u32 depth = 0;
            bool ended = false;
            bool new_line = false;
            while (i < count) {
                if (text[i] == '/' && text[i + 1] == '*') {
                    depth++;
                    i += 2;
                } else if (text[i] == '*' && text[i + 1] == '/') {
                    depth--;
                    i += 2;
                    if (depth == 0) {
                        ended = true;
                        break;
                    }
                } else {
                    if (text[i] == '\n') new_line = true;
                    i++;
                }
            }
            if (!ended) {
                source_error(source, start, "this comment has no end");
                return false;
            }
            if (new_line && ends_statement(previous)) {
                token_add(source, TOKEN_SEMICOLON, start, start);
                previous = TOKEN_SEMICOLON;
            }
            continue;
        }
        Token_Kind kind;
        if (is_name_start(c)) {
            while (is_name_byte(text[i])) i++;
            kind = keyword_of((Text){text + start, i - start});
        } else if (is_digit(c) || (c == '.' && is_digit(text[i + 1]) && previous != TOKEN_PERIOD)) {
            kind = TOKEN_INTEGER;
            if (c == '0' && (text[i + 1] == 'x' || text[i + 1] == 'o' || text[i + 1] == 'b')) {
                i += 2;
                while (is_name_byte(text[i])) i++;
            } else {
                while (is_digit(text[i]) || text[i] == '_') i++;
                // "1..<3" is a range, not a float.
                if (text[i] == '.' && text[i + 1] != '.') {
                    kind = TOKEN_FLOAT;
                    i++;
                    while (is_digit(text[i]) || text[i] == '_') i++;
                }
                if (text[i] == 'e' || text[i] == 'E') {
                    kind = TOKEN_FLOAT;
                    i++;
                    if (text[i] == '+' || text[i] == '-') i++;
                    while (is_digit(text[i])) i++;
                }
                // A letter after the digits is a fault that the checker names.
                while (is_name_byte(text[i])) i++;
            }
        } else if (c == '"' || c == '\'') {
            kind = c == '"' ? TOKEN_STRING : TOKEN_RUNE;
            i++;
            while (i < count && text[i] != c && text[i] != '\n') {
                if (text[i] == '\\') i++;
                i++;
            }
            if (i >= count || text[i] != c) {
                source_error(source, start, kind == TOKEN_STRING ? "this string has no end on its line" : "this rune has no end on its line");
                return false;
            }
            i++;
        } else if (c == '`') {
            kind = TOKEN_STRING;
            i++;
            while (i < count && text[i] != '`') i++;
            if (i >= count) {
                source_error(source, start, "this raw string has no end");
                return false;
            }
            i++;
        } else {
            u32 length;
            kind = operator_at(text + i, &length);
            if (length == 0) {
                source_error(source, i, "this byte starts no token");
                return false;
            }
            i += length;
        }
        token_add(source, kind, start, i);
        previous = kind;
    }
    if (ends_statement(previous)) token_add(source, TOKEN_SEMICOLON, count, count);
    token_add(source, TOKEN_END, count, count);
    return true;
}
