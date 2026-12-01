#include "source.h"

const char *const token_texts[TOKEN_KIND_COUNT] = {
#define TOKEN_TEXT(name, text) text,
    TOKEN_LIST(TOKEN_TEXT)
#undef TOKEN_TEXT
};

void source_error(Source *source, u32 offset, const char *message) {
    // The line and the column are counted only for a diagnostic, which is rare.
    u32 line = 1;
    u32 column = 1;
    for (u32 i = 0; i < offset && i < source->text.count; i++) {
        if (source->text.bytes[i] == '\n') {
            line++;
            column = 1;
        } else {
            column++;
        }
    }
    Output *out = source->diagnostics;
    output_text(out, source->path);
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

bool lex(Arena *arena, Source *source) {
    // A token takes one byte at least, and an inserted semicolon takes a new
    // line: the count of bytes and two bound the count of tokens.
    u64 capacity = source->text.count + 2;
    if (capacity > 0xFFFFFFF0u) {
        source_error(source, 0, "the file is larger than 4 GiB");
        return false;
    }
    source->token_kinds = ARENA_PUSH_ARRAY(arena, u8, capacity);
    source->token_starts = ARENA_PUSH_ARRAY(arena, u32, capacity);
    source->token_ends = ARENA_PUSH_ARRAY(arena, u32, capacity);

    // The reader of a file gives 64 bytes of zero after the end, so a look
    // ahead of two bytes needs no check of the bound.
    const u8 *text = source->text.bytes;
    u32 count = (u32)source->text.count;
    u32 i = 0;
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
