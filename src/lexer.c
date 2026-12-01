#include "source.h"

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
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool is_digit(u8 c) {
    return c >= '0' && c <= '9';
}

static bool is_name_byte(u8 c) {
    return is_name_start(c) || is_digit(c);
}

static Token_Kind keyword_of(Text name) {
    if (text_equal(name, TEXT("module"))) return TOKEN_MODULE;
    if (text_equal(name, TEXT("proc"))) return TOKEN_PROC;
    if (text_equal(name, TEXT("return"))) return TOKEN_RETURN;
    return TOKEN_NAME;
}

// A new line ends a statement after these tokens, as in Odin.
static bool ends_statement(Token_Kind kind) {
    return kind == TOKEN_NAME || kind == TOKEN_INTEGER || kind == TOKEN_RETURN ||
           kind == TOKEN_RIGHT_PARENTHESIS || kind == TOKEN_RIGHT_BRACE;
}

static void token_add(Source *source, Token_Kind kind, u32 start, u32 end) {
    u32 index = source->token_count++;
    source->token_kinds[index] = (u8)kind;
    source->token_starts[index] = start;
    source->token_ends[index] = end;
}

bool lex(Arena *arena, Source *source) {
    // A token takes one byte at least, and an inserted semicolon takes a new
    // line: the count of bytes and two bound the count of tokens.
    u64 capacity = source->text.count + 2;
    if (capacity > 0xFFFFFFFFu) {
        source_error(source, 0, "the file is larger than 4 GiB");
        return false;
    }
    source->token_kinds = ARENA_PUSH_ARRAY(arena, u8, capacity);
    source->token_starts = ARENA_PUSH_ARRAY(arena, u32, capacity);
    source->token_ends = ARENA_PUSH_ARRAY(arena, u32, capacity);

    const u8 *text = source->text.bytes;
    u32 count = (u32)source->text.count;
    u32 i = 0;
    while (i < count) {
        u8 c = text[i];
        u32 start = i;
        Token_Kind previous = source->token_count > 0 ? (Token_Kind)source->token_kinds[source->token_count - 1] : TOKEN_END;
        if (c == '\n') {
            if (ends_statement(previous)) token_add(source, TOKEN_SEMICOLON, i, i);
            i++;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r') {
            i++;
            continue;
        }
        if (c == '/' && i + 1 < count && text[i + 1] == '/') {
            while (i < count && text[i] != '\n') i++;
            continue;
        }
        if (c == '/' && i + 1 < count && text[i + 1] == '*') {
            // Block comments nest, as in Odin.
            u32 depth = 0;
            bool ended = false;
            while (i < count) {
                if (text[i] == '/' && i + 1 < count && text[i + 1] == '*') {
                    depth++;
                    i += 2;
                } else if (text[i] == '*' && i + 1 < count && text[i + 1] == '/') {
                    depth--;
                    i += 2;
                    if (depth == 0) {
                        ended = true;
                        break;
                    }
                } else {
                    if (text[i] == '\n' && ends_statement(previous)) {
                        token_add(source, TOKEN_SEMICOLON, i, i);
                        previous = TOKEN_SEMICOLON;
                    }
                    i++;
                }
            }
            if (!ended) {
                source_error(source, start, "this comment has no end");
                return false;
            }
            continue;
        }
        if (is_name_start(c)) {
            while (i < count && is_name_byte(text[i])) i++;
            token_add(source, keyword_of((Text){text + start, i - start}), start, i);
            continue;
        }
        if (is_digit(c)) {
            while (i < count && (is_name_byte(text[i]))) i++;
            token_add(source, TOKEN_INTEGER, start, i);
            continue;
        }
        Token_Kind kind = TOKEN_END;
        u32 length = 1;
        switch (c) {
        case ':':
            if (i + 1 < count && text[i + 1] == ':') {
                kind = TOKEN_COLON_COLON;
                length = 2;
            } else {
                kind = TOKEN_COLON;
            }
            break;
        case '-':
            if (i + 1 < count && text[i + 1] == '>') {
                kind = TOKEN_ARROW;
                length = 2;
            } else {
                kind = TOKEN_MINUS;
            }
            break;
        case '(': kind = TOKEN_LEFT_PARENTHESIS; break;
        case ')': kind = TOKEN_RIGHT_PARENTHESIS; break;
        case '{': kind = TOKEN_LEFT_BRACE; break;
        case '}': kind = TOKEN_RIGHT_BRACE; break;
        case ',': kind = TOKEN_COMMA; break;
        case ';': kind = TOKEN_SEMICOLON; break;
        case '+': kind = TOKEN_PLUS; break;
        case '*': kind = TOKEN_STAR; break;
        default:
            source_error(source, i, "this byte starts no token");
            return false;
        }
        token_add(source, kind, start, start + length);
        i += length;
    }
    if (source->token_count > 0 && ends_statement((Token_Kind)source->token_kinds[source->token_count - 1])) {
        token_add(source, TOKEN_SEMICOLON, count, count);
    }
    token_add(source, TOKEN_END, count, count);
    return true;
}
