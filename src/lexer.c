#include "source.h"
#include "jobs.h"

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
    source->node_ends = ARENA_PUSH_ARRAY(arena, u32, NODE_CAPACITY);
    // extra[0] is "no list", and the node 0 is "no node".
    u32_array_push(arena, &source->extra, 0);
    source->node_count = 1;
}

void source_destroy(Source *source) {
    arena_destroy(&source->text_arena);
    for (u32 i = 0; i < source->check_arena_count; i++) arena_destroy(&source->check_arenas[i]);
    source->check_arena_count = 0;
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
    // The last range that starts at the node or before.
    u32 ranges = source->node_files.count / 2;
    u32 low = 0;
    u32 high = ranges;
    while (high - low > 1) {
        u32 middle = (low + high) / 2;
        if (source->node_files.items[2 * middle] <= node) low = middle;
        else high = middle;
    }
    u32 result = ranges > 0 ? source->node_files.items[2 * low + 1] : 0;
    return result;
}

static bool is_word_byte(u8 c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c >= 0x80;
}

void diagnostic_begin(Source *source, u32 offset, const char *message) {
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
}

static void output_byte(Output *out, u8 byte, u32 count) {
    u8 bytes[1] = {byte};
    for (u32 i = 0; i < count; i++) output_text(out, (Text){bytes, 1});
}

void diagnostic_end(Source *source, u32 offset, u32 end) {
    Output *out = source->diagnostics;
    output_c(out, "\n");
    if (source->file_count > 0 && offset < source->text.count) {
        u32 file;
        u32 line;
        u32 column;
        source_place(source, offset, &file, &line, &column);
        const u8 *bytes = source->text.bytes;
        u32 file_start = source->file_starts[file];
        u32 file_end = file + 1 < source->file_count ? source->file_starts[file + 1] : (u32)source->text.count;
        u32 start = offset;
        while (start > file_start && bytes[start - 1] != '\n') start--;
        u32 stop = offset;
        while (stop < file_end && bytes[stop] != '\n' && bytes[stop] != '\r') stop++;
        if (end > stop) end = stop;
        if (end <= offset) end = offset + 1;
        // The gutter: the number of the line, then the same width of spaces.
        u32 width = 1;
        for (u32 n = line; n >= 10; n /= 10) width++;
        output_c(out, "  ");
        output_u64(out, line);
        output_c(out, " | ");
        output_text(out, (Text){bytes + start, stop - start});
        output_c(out, "\n  ");
        output_byte(out, ' ', width);
        output_c(out, " | ");
        // A tab stays a tab so the caret stands under its byte; the bytes
        // that continue a UTF-8 character take no column.
        for (u32 i = start; i < offset; i++) {
            if ((bytes[i] & 0xC0) != 0x80) output_byte(out, bytes[i] == '\t' ? '\t' : ' ', 1);
        }
        output_c(out, "^");
        for (u32 i = offset + 1; i < end; i++) {
            if ((bytes[i] & 0xC0) != 0x80) output_c(out, "~");
        }
        output_c(out, "\n");
    }
}

u32 word_end(Source *source, u32 offset) {
    u32 result = offset;
    while (result < source->text.count && is_word_byte(source->text.bytes[result])) result++;
    if (result == offset) result = offset + 1;
    return result;
}

void source_error(Source *source, u32 offset, const char *message) {
    diagnostic_begin(source, offset, message);
    diagnostic_end(source, offset, word_end(source, offset));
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

static bool same(Text name, const char *keyword, u32 count) {
    return name.count == count && memcmp(name.bytes, keyword, count) == 0;
}

// The keyword of a name, or TOKEN_NAME: a switch on the first byte, then
// the length, then one comparison of bytes.
static Token_Kind keyword_of(Text name) {
    Token_Kind result = TOKEN_NAME;
    u32 n = (u32)name.count;
    if (n >= 2 && n <= 12) {
        switch (name.bytes[0]) {
        case 'a':
            if (same(name, "auto_cast", 9)) result = TOKEN_AUTO_CAST;
            break;
        case 'b':
            if (same(name, "break", 5)) result = TOKEN_BREAK;
            else if (same(name, "bit_set", 7)) result = TOKEN_BIT_SET;
            break;
        case 'c':
            if (same(name, "case", 4)) result = TOKEN_CASE;
            else if (same(name, "cast", 4)) result = TOKEN_CAST;
            else if (same(name, "context", 7)) result = TOKEN_CONTEXT;
            else if (same(name, "continue", 8)) result = TOKEN_CONTINUE;
            break;
        case 'd':
            if (same(name, "do", 2)) result = TOKEN_DO;
            else if (same(name, "defer", 5)) result = TOKEN_DEFER;
            else if (same(name, "distinct", 8)) result = TOKEN_DISTINCT;
            break;
        case 'e':
            if (same(name, "else", 4)) result = TOKEN_ELSE;
            else if (same(name, "enum", 4)) result = TOKEN_ENUM;
            break;
        case 'f':
            if (same(name, "for", 3)) result = TOKEN_FOR;
            else if (same(name, "fallthrough", 11)) result = TOKEN_FALLTHROUGH;
            break;
        case 'i':
            if (same(name, "if", 2)) result = TOKEN_IF;
            else if (same(name, "in", 2)) result = TOKEN_IN;
            else if (same(name, "is", 2)) result = TOKEN_IS;
            else if (same(name, "import", 6)) result = TOKEN_IMPORT;
            break;
        case 'n':
            if (same(name, "not_in", 6)) result = TOKEN_NOT_IN;
            break;
        case 'o':
            if (n >= 7 && name.bytes[1] == 'r' && name.bytes[2] == '_') {
                if (same(name, "or_else", 7)) result = TOKEN_OR_ELSE;
                else if (same(name, "or_break", 8)) result = TOKEN_OR_BREAK;
                else if (same(name, "or_return", 9)) result = TOKEN_OR_RETURN;
                else if (same(name, "or_continue", 11)) result = TOKEN_OR_CONTINUE;
            }
            break;
        case 'p':
            if (same(name, "proc", 4)) result = TOKEN_PROC;
            else if (same(name, "push_context", 12)) result = TOKEN_PUSH_CONTEXT;
            break;
        case 'r':
            if (same(name, "return", 6)) result = TOKEN_RETURN;
            break;
        case 's':
            if (same(name, "struct", 6)) result = TOKEN_STRUCT;
            else if (same(name, "switch", 6)) result = TOKEN_SWITCH;
            break;
        case 't':
            if (same(name, "typeid", 6)) result = TOKEN_TYPEID;
            else if (same(name, "transmute", 9)) result = TOKEN_TRANSMUTE;
            break;
        case 'u':
            if (same(name, "union", 5)) result = TOKEN_UNION;
            else if (same(name, "using", 5)) result = TOKEN_USING;
            break;
        case 'w':
            if (same(name, "when", 4)) result = TOKEN_WHEN;
            else if (same(name, "where", 5)) result = TOKEN_WHERE;
            break;
        default:
            break;
        }
    }
    return result;
}

// The scans of 8 bytes at a time (SWAR). A word holds 8 bytes of the text,
// the first one in its low byte. The bytes past the end of a file are zero.
#define ONES ((u64)0x0101010101010101u)
#define HIGHS ((u64)0x8080808080808080u)

static u64 word_at(const u8 *text) {
    u64 result;
    memcpy(&result, text, 8);
    return result;
}

// The high bit of each byte of the word that is zero, exactly: no borrow
// runs into the next byte.
static u64 zero_bytes(u64 word) {
    u64 low = (word & ~HIGHS) + ~HIGHS;
    return ~(low | word | ~HIGHS);
}

// The index of the lowest set bit, from a de Bruijn sequence: chibicc has no
// intrinsic for it.
static u32 lowest_bit(u64 value) {
    static const u8 positions[64] = {
        0, 1, 48, 2, 57, 49, 28, 3, 61, 58, 50, 42, 38, 29, 17, 4, 62, 55, 59, 36, 53, 51, 43, 22, 45, 39, 33, 30, 24, 18, 12, 5,
        63, 47, 56, 27, 60, 41, 37, 16, 54, 35, 52, 21, 44, 32, 23, 11, 46, 26, 40, 15, 34, 20, 31, 10, 25, 14, 19, 9, 13, 8, 7, 6,
    };
    return positions[((value & (0 - value)) * (u64)0x03F79D71B4CB0A89u) >> 58];
}

// The high bit of each byte that can be in a name: a letter, a digit, '_',
// or a byte of 0x80 or more (the bytes of UTF-8).
static u64 name_bytes(u64 word) {
    u64 high = word & HIGHS;
    u64 low = word & ~HIGHS;
    u64 folded = low | (ONES * 0x20);
    u64 at_least_a = (folded + ONES * (0x80 - 'a')) & HIGHS;
    u64 past_z = (folded + ONES * (0x80 - 'z' - 1)) & HIGHS;
    u64 at_least_0 = (low + ONES * (0x80 - '0')) & HIGHS;
    u64 past_9 = (low + ONES * (0x80 - '9' - 1)) & HIGHS;
    u64 underscore = zero_bytes(low ^ (ONES * '_'));
    return high | (at_least_a & ~past_z) | (at_least_0 & ~past_9) | underscore;
}

// The index of the first byte from i that is not in a name.
static u32 name_end(const u8 *text, u32 i) {
    u64 others = 0;
    while (others == 0) {
        others = ~name_bytes(word_at(text + i)) & HIGHS;
        if (others == 0) i += 8;
    }
    return i + lowest_bit(others) / 8;
}

// The index of the first byte from i that is the byte, or the end of the text.
static u32 byte_find(const u8 *text, u32 i, u32 end, u8 byte) {
    u64 found = 0;
    while (found == 0 && i < end) {
        found = zero_bytes(word_at(text + i) ^ (ONES * byte));
        if (found == 0) i += 8;
    }
    u32 result = found != 0 ? i + lowest_bit(found) / 8 : end;
    return result < end ? result : end;
}

// A new line ends a statement after these tokens, as in Odin.
static bool ends_statement(Token_Kind kind) {
    bool result = false;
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
        result = true;
        break;
    default:
        break;
    }
    return result;
}

// Where the lexer writes its tokens: the arrays of the source, or the buffer
// of a chunk of a large file on a thread. A chunk keeps its first error and
// writes no diagnostic: a failed chunk makes the file lex again in one piece.
typedef struct Token_Sink {
    u8 *kinds;
    u32 *starts;
    u32 *ends;
    u32 count;
    u32 capacity;
    bool chunk;
} Token_Sink;

static void token_add(Token_Sink *sink, Token_Kind kind, u32 start, u32 end) {
    if (sink->count == sink->capacity) fault_stop(__FILE__, __LINE__, "the tokens passed their bound");
    u32 index = sink->count++;
    sink->kinds[index] = (u8)kind;
    sink->starts[index] = start;
    sink->ends[index] = end;
}

// The operator that starts at the byte, and its length. The longest match wins.
static Token_Kind operator_at(const u8 *t, u32 *length) {
    u8 c = t[0];
    u8 n = t[1];
    u8 m = t[2];
    Token_Kind result = TOKEN_END;
    u32 size = 1;
    switch (c) {
    case '=':
        if (n == '=') { size = 2; result = TOKEN_EQUAL_EQUAL; }
        else result = TOKEN_EQUAL;
        break;
    case '!':
        if (n == '=') { size = 2; result = TOKEN_NOT_EQUAL; }
        else result = TOKEN_NOT;
        break;
    case '#':
        if (n == '+') {
            // #+build linux: a tag of the file, to the end of its line. The
            // text ends with zero bytes, so the scan stops.
            while (t[size] != '\n' && t[size] != 0) size++;
            result = TOKEN_FILE_TAG;
        } else {
            result = TOKEN_HASH;
        }
        break;
    case '@': result = TOKEN_AT; break;
    case '$': result = TOKEN_DOLLAR; break;
    case '?': result = TOKEN_QUESTION; break;
    case '^': result = TOKEN_CARET; break;
    case '+':
        if (n == '=') { size = 2; result = TOKEN_PLUS_EQUAL; }
        else result = TOKEN_PLUS;
        break;
    case '-':
        if (n == '>') { size = 2; result = TOKEN_ARROW; }
        else if (n == '-' && m == '-') { size = 3; result = TOKEN_UNDEFINED; }
        else if (n == '=') { size = 2; result = TOKEN_MINUS_EQUAL; }
        else result = TOKEN_MINUS;
        break;
    case '*':
        if (n == '=') { size = 2; result = TOKEN_STAR_EQUAL; }
        else result = TOKEN_STAR;
        break;
    case '/':
        if (n == '=') { size = 2; result = TOKEN_SLASH_EQUAL; }
        else result = TOKEN_SLASH;
        break;
    case '%':
        if (n == '%' && m == '=') { size = 3; result = TOKEN_PERCENT_PERCENT_EQUAL; }
        else if (n == '%') { size = 2; result = TOKEN_PERCENT_PERCENT; }
        else if (n == '=') { size = 2; result = TOKEN_PERCENT_EQUAL; }
        else result = TOKEN_PERCENT;
        break;
    case '&':
        if (n == '~' && m == '=') { size = 3; result = TOKEN_AND_NOT_EQUAL; }
        else if (n == '~') { size = 2; result = TOKEN_AND_NOT; }
        else if (n == '&' && m == '=') { size = 3; result = TOKEN_AND_AND_EQUAL; }
        else if (n == '&') { size = 2; result = TOKEN_AND_AND; }
        else if (n == '=') { size = 2; result = TOKEN_AND_EQUAL; }
        else result = TOKEN_AND;
        break;
    case '|':
        if (n == '|' && m == '=') { size = 3; result = TOKEN_OR_OR_EQUAL; }
        else if (n == '|') { size = 2; result = TOKEN_OR_OR; }
        else if (n == '=') { size = 2; result = TOKEN_OR_EQUAL; }
        else result = TOKEN_OR;
        break;
    case '~':
        if (n == '=') { size = 2; result = TOKEN_TILDE_EQUAL; }
        else result = TOKEN_TILDE;
        break;
    case '<':
        if (n == '<' && m == '=') { size = 3; result = TOKEN_SHIFT_LEFT_EQUAL; }
        else if (n == '<') { size = 2; result = TOKEN_SHIFT_LEFT; }
        else if (n == '=') { size = 2; result = TOKEN_LESS_EQUAL; }
        else result = TOKEN_LESS;
        break;
    case '>':
        if (n == '>' && m == '=') { size = 3; result = TOKEN_SHIFT_RIGHT_EQUAL; }
        else if (n == '>') { size = 2; result = TOKEN_SHIFT_RIGHT; }
        else if (n == '=') { size = 2; result = TOKEN_GREATER_EQUAL; }
        else result = TOKEN_GREATER;
        break;
    case '(': result = TOKEN_LEFT_PARENTHESIS; break;
    case ')': result = TOKEN_RIGHT_PARENTHESIS; break;
    case '[': result = TOKEN_LEFT_BRACKET; break;
    case ']': result = TOKEN_RIGHT_BRACKET; break;
    case '{': result = TOKEN_LEFT_BRACE; break;
    case '}': result = TOKEN_RIGHT_BRACE; break;
    case ':':
        if (n == ':') { size = 2; result = TOKEN_COLON_COLON; }
        else result = TOKEN_COLON;
        break;
    case ';': result = TOKEN_SEMICOLON; break;
    case ',': result = TOKEN_COMMA; break;
    case '.':
        if (n == '.' && m == '<') { size = 3; result = TOKEN_RANGE_HALF; }
        else if (n == '.' && m == '=') { size = 3; result = TOKEN_RANGE_FULL; }
        else if (n == '.') { size = 2; result = TOKEN_ELLIPSIS; }
        else result = TOKEN_PERIOD;
        break;
    default:
        // No operator: TOKEN_END and the length 0.
        size = 0;
        break;
    }
    *length = size;
    return result;
}

// Lexes the text from i to stop, with count the end of the file for the
// tokens that run on (comments, strings). The last piece adds the end. Gives
// false after an error; *ended is where the lexer stopped, which is past stop
// when a token runs over it.
static bool lex_text(Token_Sink *sink, Source *source, u32 i, u32 stop, u32 count, bool last, u32 *ended) {
    const u8 *text = source->text.bytes;
    bool result = true;
    Token_Kind previous = TOKEN_END;
    while (i < stop && result) {
        u8 c = text[i];
        u32 start = i;
        if (c == '\n') {
            if (ends_statement(previous)) {
                token_add(sink, TOKEN_SEMICOLON, i, i);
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
            i = byte_find(text, i, count, '\n');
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
                if (!sink->chunk) source_error(source, start, "this comment has no end");
                result = false;
                break;
            }
            if (new_line && ends_statement(previous)) {
                token_add(sink, TOKEN_SEMICOLON, start, start);
                previous = TOKEN_SEMICOLON;
            }
            continue;
        }
        Token_Kind kind;
        if (is_name_start(c)) {
            i = name_end(text, i);
            kind = c >= 'a' && c <= 'z' ? keyword_of((Text){text + start, i - start}) : TOKEN_NAME;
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
                if (!sink->chunk) source_error(source, start, kind == TOKEN_STRING ? "this string has no end on its line" : "this rune has no end on its line");
                result = false;
                break;
            }
            i++;
        } else if (c == '`') {
            kind = TOKEN_STRING;
            i++;
            while (i < count && text[i] != '`') i++;
            if (i >= count) {
                if (!sink->chunk) source_error(source, start, "this raw string has no end");
                result = false;
                break;
            }
            i++;
        } else {
            u32 length;
            kind = operator_at(text + i, &length);
            if (length == 0) {
                if (!sink->chunk) source_error(source, i, "this byte starts no token");
                result = false;
                break;
            }
            i += length;
        }
        token_add(sink, kind, start, i);
        previous = kind;
    }
    if (result && last) {
        if (ends_statement(previous)) token_add(sink, TOKEN_SEMICOLON, count, count);
        token_add(sink, TOKEN_END, count, count);
    }
    *ended = i;
    return result;
}

// A large file lexes in chunks on the job system. A chunk ends after a new
// line past 256 KB whose next byte starts a name: the first token of the next
// chunk then reads nothing of the tokens before it. A chunk that a token runs
// over (a block comment, a raw string), or that fails, makes the file lex
// again in one piece, so the tokens and the errors are the ones of one piece.
#define LEX_CHUNK_BYTES ((u32)1 << 18)

// The bytes of a chunk: --chunk-tokens, which sets the chunks of the parse,
// sets them at 4 bytes for a token, so the tests reach the chunks of both.
static u32 lex_chunk_bytes(Source *source) {
    const Compile_Options *options = source->options;
    return options != NULL && options->chunk_tokens != 0 ? options->chunk_tokens * 4 : LEX_CHUNK_BYTES;
}

typedef struct Lex_Chunk {
    u32 start;
    u32 stop;
    Token_Sink sink;
    bool clean;
} Lex_Chunk;

typedef struct Lex_Work {
    Source *source;
    Lex_Chunk *chunks;
    u32 count;
    u32 file_end;
} Lex_Work;

static void lex_chunk_job(void *argument, u32 worker, u32 index) {
    (void)worker;
    Lex_Work *work = (Lex_Work *)argument;
    Lex_Chunk *chunk = &work->chunks[index];
    u32 ended = 0;
    bool ok = lex_text(&chunk->sink, work->source, chunk->start, chunk->stop, work->file_end, index + 1 == work->count, &ended);
    chunk->clean = ok && ended == chunk->stop;
}

static bool lex_chunked(Arena *arena, Source *source, u32 file) {
    const u8 *text = source->text.bytes;
    u32 begin = source->file_starts[file];
    u32 end = source->file_ends[file];
    u32 chunk_bytes = lex_chunk_bytes(source);
    u32 most = (end - begin) / chunk_bytes + 2;
    Lex_Chunk *chunks = ARENA_PUSH_ARRAY(arena, Lex_Chunk, most);
    u32 count = 0;
    u32 start = begin;
    for (u32 i = begin + chunk_bytes; i < end && count + 1 < most; i++) {
        if (text[i - 1] == '\n' && is_name_start(text[i]) && i - start >= chunk_bytes) {
            chunks[count].start = start;
            chunks[count].stop = i;
            count++;
            start = i;
            i += chunk_bytes - 1;
        }
    }
    chunks[count].start = start;
    chunks[count].stop = end;
    count++;
    for (u32 c = 0; c < count; c++) {
        // A token takes a byte at least, and a new line one semicolon more.
        u32 room = chunks[c].stop - chunks[c].start + 4;
        chunks[c].sink.kinds = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u8, room);
        chunks[c].sink.starts = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, room);
        chunks[c].sink.ends = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, room);
        chunks[c].sink.capacity = room;
        chunks[c].sink.chunk = true;
    }
    Lex_Work work = {source, chunks, count, end};
    const Compile_Options *options = source->options;
    u32 threads = jobs_thread_count(options != NULL ? options->threads : 1);
    jobs_run(arena, threads, options != NULL ? options->schedule_seed : 0, count, lex_chunk_job, &work);
    bool result = true;
    for (u32 c = 0; c < count; c++) {
        if (!chunks[c].clean) result = false;
    }
    if (result) {
        for (u32 c = 0; c < count; c++) {
            Token_Sink *sink = &chunks[c].sink;
            if (source->token_count + sink->count > source->token_capacity) fault_stop(__FILE__, __LINE__, "the tokens passed their bound");
            memcpy(source->token_kinds + source->token_count, sink->kinds, sink->count);
            memcpy(source->token_starts + source->token_count, sink->starts, sizeof(u32) * sink->count);
            memcpy(source->token_ends + source->token_count, sink->ends, sizeof(u32) * sink->count);
            source->token_count += sink->count;
        }
    }
    return result;
}

bool lex(Arena *arena, Source *source, u32 file) {
    source->file_first_tokens[file] = source->token_count;
    bool result = false;
    bool done = false;
    if (source->file_ends[file] - source->file_starts[file] >= 2 * lex_chunk_bytes(source)) {
        Temp temp = temp_begin(arena);
        done = lex_chunked(arena, source, file);
        temp_end(temp);
        result = done;
    }
    if (!done) {
        // Each file has 64 bytes of zero after its end, so a look ahead of two
        // bytes needs no check of the bound.
        Token_Sink sink = {source->token_kinds, source->token_starts, source->token_ends, source->token_count, source->token_capacity, false};
        u32 ended = 0;
        result = lex_text(&sink, source, source->file_starts[file], source->file_ends[file], source->file_ends[file], true, &ended);
        source->token_count = sink.count;
    }
    return result;
}

typedef struct Lex_Files {
    Source *source;
    u32 first;
    Token_Sink *sinks;
    bool *clean;
} Lex_Files;

static void lex_file_job(void *argument, u32 worker, u32 index) {
    (void)worker;
    Lex_Files *work = (Lex_Files *)argument;
    Source *source = work->source;
    u32 file = work->first + index;
    u32 ended = 0;
    work->clean[index] = lex_text(&work->sinks[index], source, source->file_starts[file], source->file_ends[file], source->file_ends[file], true, &ended);
}

bool lex_files(Arena *arena, Source *source, u32 first, u32 count) {
    Temp temp = temp_begin(arena);
    Lex_Files work = {source, first, ARENA_PUSH_ARRAY(arena, Token_Sink, count), ARENA_PUSH_ARRAY(arena, bool, count)};
    for (u32 i = 0; i < count; i++) {
        u32 file = first + i;
        u32 room = source->file_ends[file] - source->file_starts[file] + 4;
        Token_Sink *sink = &work.sinks[i];
        sink->kinds = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u8, room);
        sink->starts = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, room);
        sink->ends = ARENA_PUSH_ARRAY_UNINITIALIZED(arena, u32, room);
        sink->capacity = room;
        sink->chunk = true;
    }
    const Compile_Options *options = source->options;
    u32 threads = jobs_thread_count(options != NULL ? options->threads : 1);
    jobs_run(arena, threads, options != NULL ? options->schedule_seed : 0, count, lex_file_job, &work);
    bool clean = true;
    for (u32 i = 0; i < count; i++) {
        if (!work.clean[i]) clean = false;
    }
    bool result = true;
    if (clean) {
        for (u32 i = 0; i < count; i++) {
            Token_Sink *sink = &work.sinks[i];
            if (source->token_count + sink->count > source->token_capacity) fault_stop(__FILE__, __LINE__, "the tokens passed their bound");
            source->file_first_tokens[first + i] = source->token_count;
            memcpy(source->token_kinds + source->token_count, sink->kinds, sink->count);
            memcpy(source->token_starts + source->token_count, sink->starts, sizeof(u32) * sink->count);
            memcpy(source->token_ends + source->token_count, sink->ends, sizeof(u32) * sink->count);
            source->token_count += sink->count;
        }
    }
    temp_end(temp);
    // An error: the files lex again one after the other, which stops at the
    // first error and writes its diagnostic.
    for (u32 i = 0; i < count && !clean && result; i++) result = lex(arena, source, first + i);
    return result;
}
