#include "source.h"
#include "jobs.h"

const char *const token_texts[TOKEN_KIND_COUNT] = {
#define TOKEN_TEXT(name, text) text,
    TOKEN_LIST(TOKEN_TEXT)
#undef TOKEN_TEXT
};

// Fixed byte length for operators and keywords, derived directly from TOKEN_LIST.
// Variable-length tokens (NAME, INTEGER, FLOAT, RUNE, STRING, FILE_TAG, SEMICOLON, END)
// are handled explicitly in token_end.
static const u8 token_fixed_lengths[TOKEN_KIND_COUNT] = {
#define TOKEN_LEN(name, text) (u8)(sizeof(text) > 3 ? sizeof(text) - 3 : 0),
    TOKEN_LIST(TOKEN_LEN)
#undef TOKEN_LEN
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
    output_style_begin(out, OUTPUT_LOCATION);
    output_text(out, source->file_count > 0 ? source->file_paths[file] : TEXT("(no file)"));
    output_c(out, ":");
    output_u64(out, line);
    output_c(out, ":");
    output_u64(out, column);
    output_c(out, ":");
    output_style_end(out);
    output_c(out, " ");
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
        output_style_begin(out, OUTPUT_MUTED);
        output_c(out, "  ");
        output_u64(out, line);
        output_c(out, " | ");
        output_style_end(out);
        output_text(out, (Text){bytes + start, stop - start});
        output_c(out, "\n");
        output_style_begin(out, OUTPUT_MUTED);
        output_c(out, "  ");
        output_byte(out, ' ', width);
        output_c(out, " | ");
        output_style_end(out);
        // A tab stays a tab so the caret stands under its byte; the bytes
        // that continue a UTF-8 character take no column.
        for (u32 i = start; i < offset; i++) {
            if ((bytes[i] & 0xC0) != 0x80) output_byte(out, bytes[i] == '\t' ? '\t' : ' ', 1);
        }
        output_style_begin(out, OUTPUT_ERROR);
        output_c(out, "^");
        for (u32 i = offset + 1; i < end; i++) {
            if ((bytes[i] & 0xC0) != 0x80) output_c(out, "~");
        }
        output_style_end(out);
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

static inline bool is_name_start(u8 c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80;
}

static inline bool is_digit(u8 c) {
    return c >= '0' && c <= '9';
}

static inline bool is_name_byte(u8 c) {
    return is_name_start(c) || is_digit(c);
}

// Inline comparison of keyword bytes after the first byte (already dispatched).
// Avoids a call to memory.c's memcmp under -fno-builtin.
static inline bool kw_eq(const u8 *bytes, u32 n, const char *keyword, u32 count) {
    bool match = n == count;
    for (u32 k = 1; match && k < count; k++) {
        if (bytes[k] != (u8)keyword[k]) match = false;
    }
    return match;
}

// The keyword of a name, or TOKEN_NAME: a switch on the first byte, then
// the length, then inline byte comparison.
static inline Token_Kind keyword_of(const u8 *bytes, u32 n) {
    Token_Kind result = TOKEN_NAME;
    if (n >= 2 && n <= 12) {
        switch (bytes[0]) {
        case 'a':
            if (kw_eq(bytes, n, "auto_cast", 9)) result = TOKEN_AUTO_CAST;
            break;
        case 'b':
            if (kw_eq(bytes, n, "break", 5)) result = TOKEN_BREAK;
            else if (kw_eq(bytes, n, "bit_set", 7)) result = TOKEN_BIT_SET;
            break;
        case 'c':
            if (kw_eq(bytes, n, "case", 4)) result = TOKEN_CASE;
            else if (kw_eq(bytes, n, "cast", 4)) result = TOKEN_CAST;
            else if (kw_eq(bytes, n, "context", 7)) result = TOKEN_CONTEXT;
            else if (kw_eq(bytes, n, "continue", 8)) result = TOKEN_CONTINUE;
            break;
        case 'd':
            if (kw_eq(bytes, n, "do", 2)) result = TOKEN_DO;
            else if (kw_eq(bytes, n, "defer", 5)) result = TOKEN_DEFER;
            else if (kw_eq(bytes, n, "distinct", 8)) result = TOKEN_DISTINCT;
            break;
        case 'e':
            if (kw_eq(bytes, n, "else", 4)) result = TOKEN_ELSE;
            else if (kw_eq(bytes, n, "enum", 4)) result = TOKEN_ENUM;
            break;
        case 'f':
            if (kw_eq(bytes, n, "for", 3)) result = TOKEN_FOR;
            else if (kw_eq(bytes, n, "fallthrough", 11)) result = TOKEN_FALLTHROUGH;
            break;
        case 'i':
            if (kw_eq(bytes, n, "if", 2)) result = TOKEN_IF;
            else if (kw_eq(bytes, n, "in", 2)) result = TOKEN_IN;
            else if (kw_eq(bytes, n, "is", 2)) result = TOKEN_IS;
            else if (kw_eq(bytes, n, "import", 6)) result = TOKEN_IMPORT;
            break;
        case 'n':
            if (kw_eq(bytes, n, "not_in", 6)) result = TOKEN_NOT_IN;
            break;
        case 'o':
            if (n >= 7 && bytes[1] == 'r' && bytes[2] == '_') {
                if (kw_eq(bytes, n, "or_else", 7)) result = TOKEN_OR_ELSE;
                else if (kw_eq(bytes, n, "or_break", 8)) result = TOKEN_OR_BREAK;
                else if (kw_eq(bytes, n, "or_return", 9)) result = TOKEN_OR_RETURN;
                else if (kw_eq(bytes, n, "or_continue", 11)) result = TOKEN_OR_CONTINUE;
            }
            break;
        case 'p':
            if (kw_eq(bytes, n, "proc", 4)) result = TOKEN_PROC;
            else if (kw_eq(bytes, n, "push_context", 12)) result = TOKEN_PUSH_CONTEXT;
            break;
        case 'r':
            if (kw_eq(bytes, n, "return", 6)) result = TOKEN_RETURN;
            break;
        case 's':
            if (kw_eq(bytes, n, "struct", 6)) result = TOKEN_STRUCT;
            else if (kw_eq(bytes, n, "switch", 6)) result = TOKEN_SWITCH;
            break;
        case 't':
            if (kw_eq(bytes, n, "typeid", 6)) result = TOKEN_TYPEID;
            else if (kw_eq(bytes, n, "transmute", 9)) result = TOKEN_TRANSMUTE;
            break;
        case 'u':
            if (kw_eq(bytes, n, "union", 5)) result = TOKEN_UNION;
            else if (kw_eq(bytes, n, "using", 5)) result = TOKEN_USING;
            break;
        case 'w':
            if (kw_eq(bytes, n, "when", 4)) result = TOKEN_WHEN;
            else if (kw_eq(bytes, n, "where", 5)) result = TOKEN_WHERE;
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

static inline u64 word_at(const u8 *text) {
    u64 result;
#if defined(__clang__)
    __builtin_memcpy(&result, text, 8);
#else
    memcpy(&result, text, 8);
#endif
    return result;
}

// The high bit of each byte of the word that is zero, exactly: no borrow
// runs into the next byte.
static inline u64 zero_bytes(u64 word) {
    u64 low = (word & ~HIGHS) + ~HIGHS;
    return ~(low | word | ~HIGHS);
}

// The index of the lowest set bit. Clang lowers __builtin_ctzll to tzcnt/bsf;
// chibicc uses the de Bruijn table. Both return the exact same value.
static inline u32 lowest_bit(u64 value) {
    u32 result;
#if defined(__clang__)
    result = (u32)__builtin_ctzll(value);
#else
    static const u8 positions[64] = {
        0, 1, 48, 2, 57, 49, 28, 3, 61, 58, 50, 42, 38, 29, 17, 4, 62, 55, 59, 36, 53, 51, 43, 22, 45, 39, 33, 30, 24, 18, 12, 5,
        63, 47, 56, 27, 60, 41, 37, 16, 54, 35, 52, 21, 44, 32, 23, 11, 46, 26, 40, 15, 34, 20, 31, 10, 25, 14, 19, 9, 13, 8, 7, 6,
    };
    result = positions[((value & (0 - value)) * (u64)0x03F79D71B4CB0A89u) >> 58];
#endif
    return result;
}

// The high bit of each byte that can be in a name: a letter, a digit, '_',
// or a byte of 0x80 or more (the bytes of UTF-8).
static inline u64 name_bytes(u64 word) {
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
static inline u32 name_end(const u8 *text, u32 i) {
    u64 others = 0;
    while (others == 0) {
        others = ~name_bytes(word_at(text + i)) & HIGHS;
        if (others == 0) i += 8;
    }
    return i + (lowest_bit(others) >> 3);
}

// Skips runs of horizontal whitespace (' ', '\t', '\r') 8 bytes at a time.
// Trailing zero padding at EOF is not whitespace, so the scan always stops.
static inline u32 skip_spaces(const u8 *text, u32 i) {
    u64 non_space = 0;
    while (non_space == 0) {
        u64 w = word_at(text + i);
        u64 sp = zero_bytes(w ^ (ONES * ' ')) | zero_bytes(w ^ (ONES * '\t')) | zero_bytes(w ^ (ONES * '\r'));
        non_space = ~sp & HIGHS;
        if (non_space == 0) i += 8;
    }
    return i + (lowest_bit(non_space) >> 3);
}

// The index of the first byte from i that is the byte, or the end of the text.
static inline u32 byte_find(const u8 *text, u32 i, u32 end, u8 byte) {
    u64 mask = ONES * byte;
    u64 found = 0;
    while (found == 0 && i < end) {
        found = zero_bytes(word_at(text + i) ^ mask);
        if (found == 0) i += 8;
    }
    u32 result = found != 0 ? i + (lowest_bit(found) >> 3) : end;
    return result < end ? result : end;
}

// Scans a quoted string or rune body 8 bytes at a time, stopping at the closing
// quote, a newline, or end. Escaped pairs `\.` advance by 2 bytes.
static inline u32 scan_quoted(const u8 *text, u32 i, u32 end, u8 quote) {
    u64 qmask = ONES * quote;
    while (i < end) {
        u64 w = word_at(text + i);
        u64 hit = zero_bytes(w ^ qmask) | zero_bytes(w ^ (ONES * '\\')) | zero_bytes(w ^ (ONES * '\n'));
        if (hit == 0) {
            i += 8;
        } else {
            i += lowest_bit(hit) >> 3;
            if (i >= end || text[i] == quote || text[i] == '\n') break;
            i += 2;
        }
    }
    return i;
}

// Scans an integer or floating-point literal starting at `start`.
static inline u32 number_end(const u8 *text, u32 start, bool *is_float) {
    u32 i = start;
    if (text[i] == '0' && (text[i + 1] == 'x' || text[i + 1] == 'o' || text[i + 1] == 'b')) {
        i += 2;
        while (is_name_byte(text[i])) i++;
    } else {
        while (is_digit(text[i]) || text[i] == '_') i++;
        // "1..<3" is a range, not a float.
        if (text[i] == '.' && text[i + 1] != '.') {
            *is_float = true;
            i++;
            while (is_digit(text[i]) || text[i] == '_') i++;
        }
        if (text[i] == 'e' || text[i] == 'E') {
            *is_float = true;
            i++;
            if (text[i] == '+' || text[i] == '-') i++;
            while (is_digit(text[i])) i++;
        }
        // A letter after the digits is a fault that the checker names.
        while (is_name_byte(text[i])) i++;
    }
    return i;
}

// End byte offset of a token, rescanned on demand so the lexer stores no
// token_ends array.
u32 token_end(Source *source, u32 token) {
    const u8 *text = source->text.bytes;
    u32 start = source->token_starts[token];
    Token_Kind kind = (Token_Kind)source->token_kinds[token];
    u32 result = start;
    if (kind == TOKEN_NAME) {
        result = name_end(text, start);
    } else {
        switch (kind) {
        case TOKEN_END:
            result = start;
            break;
        case TOKEN_INTEGER:
        case TOKEN_FLOAT: {
            bool is_float = false;
            result = number_end(text, start, &is_float);
            break;
        }
        case TOKEN_STRING: {
            u32 limit = (u32)source->text.count;
            if (text[start] == '`') {
                u32 close = byte_find(text, start + 1, limit, '`');
                result = close < limit ? close + 1 : limit;
            } else {
                u32 close = scan_quoted(text, start + 1, limit, '"');
                result = close < limit ? close + 1 : limit;
            }
            break;
        }
        case TOKEN_RUNE: {
            u32 limit = (u32)source->text.count;
            u32 close = scan_quoted(text, start + 1, limit, '\'');
            result = close < limit ? close + 1 : limit;
            break;
        }
        case TOKEN_FILE_TAG: {
            u32 i = start + 2;
            while (text[i] != '\n' && text[i] != 0) i++;
            result = i;
            break;
        }
        case TOKEN_SEMICOLON:
            result = text[start] == ';' ? start + 1 : start;
            break;
        default:
            result = start + token_fixed_lengths[kind];
            break;
        }
    }
    return result;
}

Text token_text(Source *source, u32 token) {
    u32 start = source->token_starts[token];
    return (Text){source->text.bytes + start, token_end(source, token) - start};
}

// A new line ends a statement after these tokens, as in Odin.
static const u8 ends_stmt_table[TOKEN_KIND_COUNT] = {
    [TOKEN_NAME] = 1,
    [TOKEN_INTEGER] = 1,
    [TOKEN_FLOAT] = 1,
    [TOKEN_RUNE] = 1,
    [TOKEN_STRING] = 1,
    [TOKEN_CONTEXT] = 1,
    [TOKEN_TYPEID] = 1,
    [TOKEN_BREAK] = 1,
    [TOKEN_CONTINUE] = 1,
    [TOKEN_FALLTHROUGH] = 1,
    [TOKEN_RETURN] = 1,
    [TOKEN_OR_RETURN] = 1,
    [TOKEN_OR_BREAK] = 1,
    [TOKEN_OR_CONTINUE] = 1,
    [TOKEN_UNDEFINED] = 1,
    [TOKEN_QUESTION] = 1,
    [TOKEN_CARET] = 1,
    [TOKEN_RIGHT_PARENTHESIS] = 1,
    [TOKEN_RIGHT_BRACKET] = 1,
    [TOKEN_RIGHT_BRACE] = 1,
};

// Where the lexer writes its tokens: the arrays of the source, or the buffer
// of a chunk of a large file on a thread. A chunk keeps its first error and
// writes no diagnostic: a failed chunk makes the file lex again in one piece.
typedef struct Token_Sink {
    u8 *kinds;
    u32 *starts;
    u32 count;
    u32 capacity;
    bool chunk;
} Token_Sink;

// Lexes the text from i to stop, with count the end of the file for the
// tokens that run on (comments, strings). The last piece adds the end. Gives
// false after an error; *ended is where the lexer stopped, which is past stop
// when a token runs over it.
static bool lex_text(Token_Sink *sink, Source *source, u32 i, u32 stop, u32 count, bool last, u32 *ended) {
    const u8 *text = source->text.bytes;
    u8 *kinds = sink->kinds;
    u32 *starts = sink->starts;
    u32 out = sink->count;
    u32 cap = sink->capacity;
    bool result = true;
    Token_Kind previous = TOKEN_END;
    while (i < stop && result) {
        u8 c = text[i];
        u32 start = i;
        Token_Kind kind = TOKEN_END;
        switch (c) {
        case ' ':
        case '\t':
        case '\r':
            i++;
            if (text[i] <= ' ') i = skip_spaces(text, i);
            continue;
        case '\n':
            if (ends_stmt_table[previous]) {
                if (out == cap) fault_stop(__FILE__, __LINE__, "the tokens passed their bound");
                kinds[out] = (u8)TOKEN_SEMICOLON;
                starts[out] = i;
                out++;
                previous = TOKEN_SEMICOLON;
            }
            i++;
            if (text[i] == ' ' || text[i] == '\t' || text[i] == '\r') i = skip_spaces(text, i);
            continue;
        case 'a': case 'b': case 'c': case 'd': case 'e': case 'f': case 'g':
        case 'h': case 'i': case 'j': case 'k': case 'l': case 'm': case 'n':
        case 'o': case 'p': case 'q': case 'r': case 's': case 't': case 'u':
        case 'v': case 'w': case 'x': case 'y': case 'z':
            i = name_end(text, i);
            kind = keyword_of(text + start, i - start);
            break;
        case 'A': case 'B': case 'C': case 'D': case 'E': case 'F': case 'G':
        case 'H': case 'I': case 'J': case 'K': case 'L': case 'M': case 'N':
        case 'O': case 'P': case 'Q': case 'R': case 'S': case 'T': case 'U':
        case 'V': case 'W': case 'X': case 'Y': case 'Z': case '_':
            i = name_end(text, i);
            kind = TOKEN_NAME;
            break;
        case '0': case '1': case '2': case '3': case '4':
        case '5': case '6': case '7': case '8': case '9': {
            bool is_float = false;
            i = number_end(text, i, &is_float);
            kind = is_float ? TOKEN_FLOAT : TOKEN_INTEGER;
            break;
        }
        case '(': kind = TOKEN_LEFT_PARENTHESIS; i++; break;
        case ')': kind = TOKEN_RIGHT_PARENTHESIS; i++; break;
        case '[': kind = TOKEN_LEFT_BRACKET; i++; break;
        case ']': kind = TOKEN_RIGHT_BRACKET; i++; break;
        case '{': kind = TOKEN_LEFT_BRACE; i++; break;
        case '}': kind = TOKEN_RIGHT_BRACE; i++; break;
        case ',': kind = TOKEN_COMMA; i++; break;
        case ';': kind = TOKEN_SEMICOLON; i++; break;
        case '@': kind = TOKEN_AT; i++; break;
        case '$': kind = TOKEN_DOLLAR; i++; break;
        case '?': kind = TOKEN_QUESTION; i++; break;
        case '^': kind = TOKEN_CARET; i++; break;
        case ':':
            if (text[i + 1] == ':') { kind = TOKEN_COLON_COLON; i += 2; }
            else { kind = TOKEN_COLON; i++; }
            break;
        case '=':
            if (text[i + 1] == '=') { kind = TOKEN_EQUAL_EQUAL; i += 2; }
            else { kind = TOKEN_EQUAL; i++; }
            break;
        case '+':
            if (text[i + 1] == '=') { kind = TOKEN_PLUS_EQUAL; i += 2; }
            else if (text[i + 1] == '|') { kind = TOKEN_PLUS_BAR; i += 2; }
            else if (text[i + 1] == '?') { kind = TOKEN_PLUS_QUESTION; i += 2; }
            else { kind = TOKEN_PLUS; i++; }
            break;
        case '-':
            if (text[i + 1] == '>') { kind = TOKEN_ARROW; i += 2; }
            else if (text[i + 1] == '-' && text[i + 2] == '-') { kind = TOKEN_UNDEFINED; i += 3; }
            else if (text[i + 1] == '=') { kind = TOKEN_MINUS_EQUAL; i += 2; }
            else if (text[i + 1] == '|') { kind = TOKEN_MINUS_BAR; i += 2; }
            else if (text[i + 1] == '?') { kind = TOKEN_MINUS_QUESTION; i += 2; }
            else { kind = TOKEN_MINUS; i++; }
            break;
        case '*':
            if (text[i + 1] == '=') { kind = TOKEN_STAR_EQUAL; i += 2; }
            else if (text[i + 1] == '|') { kind = TOKEN_STAR_BAR; i += 2; }
            else if (text[i + 1] == '?') { kind = TOKEN_STAR_QUESTION; i += 2; }
            else { kind = TOKEN_STAR; i++; }
            break;
        case '/':
            if (text[i + 1] == '/') {
                i = byte_find(text, i + 2, count, '\n');
                continue;
            }
            if (text[i + 1] == '*') {
                // Block comments nest, as in Odin. A new line inside one ends a
                // statement as a new line outside does.
                u32 depth = 1;
                bool closed = false;
                bool new_line = false;
                i += 2;
                while (i < count) {
                    if (text[i] == '/' && text[i + 1] == '*') {
                        depth++;
                        i += 2;
                    } else if (text[i] == '*' && text[i + 1] == '/') {
                        depth--;
                        i += 2;
                        if (depth == 0) {
                            closed = true;
                            break;
                        }
                    } else {
                        if (text[i] == '\n') new_line = true;
                        i++;
                    }
                }
                if (!closed) {
                    if (!sink->chunk) source_error(source, start, "this comment has no end");
                    result = false;
                    break;
                }
                if (new_line && ends_stmt_table[previous]) {
                    if (out == cap) fault_stop(__FILE__, __LINE__, "the tokens passed their bound");
                    kinds[out] = (u8)TOKEN_SEMICOLON;
                    starts[out] = start;
                    out++;
                    previous = TOKEN_SEMICOLON;
                }
                continue;
            }
            if (text[i + 1] == '=') { kind = TOKEN_SLASH_EQUAL; i += 2; }
            else { kind = TOKEN_SLASH; i++; }
            break;
        case '!':
            if (text[i + 1] == '=') { kind = TOKEN_NOT_EQUAL; i += 2; }
            else { kind = TOKEN_NOT; i++; }
            break;
        case '<':
            if (text[i + 1] == '<' && text[i + 2] == '=') { kind = TOKEN_SHIFT_LEFT_EQUAL; i += 3; }
            else if (text[i + 1] == '<') { kind = TOKEN_SHIFT_LEFT; i += 2; }
            else if (text[i + 1] == '=') { kind = TOKEN_LESS_EQUAL; i += 2; }
            else { kind = TOKEN_LESS; i++; }
            break;
        case '>':
            if (text[i + 1] == '>' && text[i + 2] == '=') { kind = TOKEN_SHIFT_RIGHT_EQUAL; i += 3; }
            else if (text[i + 1] == '>') { kind = TOKEN_SHIFT_RIGHT; i += 2; }
            else if (text[i + 1] == '=') { kind = TOKEN_GREATER_EQUAL; i += 2; }
            else { kind = TOKEN_GREATER; i++; }
            break;
        case '.':
            if (is_digit(text[i + 1]) && previous != TOKEN_PERIOD) {
                bool is_float = true;
                i = number_end(text, i, &is_float);
                kind = TOKEN_FLOAT;
            } else if (text[i + 1] == '.' && text[i + 2] == '<') {
                kind = TOKEN_RANGE_HALF;
                i += 3;
            } else if (text[i + 1] == '.' && text[i + 2] == '=') {
                kind = TOKEN_RANGE_FULL;
                i += 3;
            } else if (text[i + 1] == '.') {
                kind = TOKEN_ELLIPSIS;
                i += 2;
            } else {
                kind = TOKEN_PERIOD;
                i++;
            }
            break;
        case '%':
            if (text[i + 1] == '%' && text[i + 2] == '=') { kind = TOKEN_PERCENT_PERCENT_EQUAL; i += 3; }
            else if (text[i + 1] == '%') { kind = TOKEN_PERCENT_PERCENT; i += 2; }
            else if (text[i + 1] == '=') { kind = TOKEN_PERCENT_EQUAL; i += 2; }
            else { kind = TOKEN_PERCENT; i++; }
            break;
        case '&':
            if (text[i + 1] == '~' && text[i + 2] == '=') { kind = TOKEN_AND_NOT_EQUAL; i += 3; }
            else if (text[i + 1] == '~') { kind = TOKEN_AND_NOT; i += 2; }
            else if (text[i + 1] == '&' && text[i + 2] == '=') { kind = TOKEN_AND_AND_EQUAL; i += 3; }
            else if (text[i + 1] == '&') { kind = TOKEN_AND_AND; i += 2; }
            else if (text[i + 1] == '=') { kind = TOKEN_AND_EQUAL; i += 2; }
            else { kind = TOKEN_AND; i++; }
            break;
        case '|':
            if (text[i + 1] == '|' && text[i + 2] == '=') { kind = TOKEN_OR_OR_EQUAL; i += 3; }
            else if (text[i + 1] == '|') { kind = TOKEN_OR_OR; i += 2; }
            else if (text[i + 1] == '=') { kind = TOKEN_OR_EQUAL; i += 2; }
            else { kind = TOKEN_OR; i++; }
            break;
        case '~':
            if (text[i + 1] == '=') { kind = TOKEN_TILDE_EQUAL; i += 2; }
            else { kind = TOKEN_TILDE; i++; }
            break;
        case '#':
            if (text[i + 1] == '+') {
                // #+build linux: a tag of the file, to the end of its line. The
                // text ends with zero bytes, so the scan stops.
                i += 2;
                while (text[i] != '\n' && text[i] != 0) i++;
                kind = TOKEN_FILE_TAG;
            } else {
                kind = TOKEN_HASH;
                i++;
            }
            break;
        case '"':
        case '\'':
            kind = c == '"' ? TOKEN_STRING : TOKEN_RUNE;
            i = scan_quoted(text, i + 1, count, c);
            if (i >= count || text[i] != c) {
                if (!sink->chunk) source_error(source, start, kind == TOKEN_STRING ? "this string has no end on its line" : "this rune has no end on its line");
                result = false;
                break;
            }
            i++;
            break;
        case '`':
            kind = TOKEN_STRING;
            i = byte_find(text, i + 1, count, '`');
            if (i >= count) {
                if (!sink->chunk) source_error(source, start, "this raw string has no end");
                result = false;
                break;
            }
            i++;
            break;
        default:
            if (c >= 0x80) {
                i = name_end(text, i);
                kind = TOKEN_NAME;
            } else {
                if (!sink->chunk) source_error(source, i, "this byte starts no token");
                result = false;
            }
            break;
        }
        if (result) {
            if (out == cap) fault_stop(__FILE__, __LINE__, "the tokens passed their bound");
            kinds[out] = (u8)kind;
            starts[out] = start;
            out++;
            previous = kind;
        }
    }
    if (result && last) {
        if (ends_stmt_table[previous]) {
            if (out == cap) fault_stop(__FILE__, __LINE__, "the tokens passed their bound");
            kinds[out] = (u8)TOKEN_SEMICOLON;
            starts[out] = count;
            out++;
        }
        if (out == cap) fault_stop(__FILE__, __LINE__, "the tokens passed their bound");
        kinds[out] = (u8)TOKEN_END;
        starts[out] = count;
        out++;
    }
    sink->count = out;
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
            source->token_count += sink->count;
        }
    }
    return result;
}

bool lex(Arena *arena, Source *source, u32 file) {
    source->file_first_tokens[file] = source->token_count;
    bool result = false;
    bool done = false;
    const Compile_Options *options = source->options;
    u32 threads = jobs_thread_count(options != NULL ? options->threads : 1);
    bool want_chunks = (threads > 1 || (options != NULL && options->chunk_tokens != 0)) &&
                       source->file_ends[file] - source->file_starts[file] >= 2 * lex_chunk_bytes(source);
    if (want_chunks) {
        Temp temp = temp_begin(arena);
        done = lex_chunked(arena, source, file);
        temp_end(temp);
        result = done;
    }
    if (!done) {
        // Each file has 64 bytes of zero after its end, so a look ahead of two
        // bytes needs no check of the bound.
        Token_Sink sink = {source->token_kinds, source->token_starts, source->token_count, source->token_capacity, false};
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
            source->token_count += sink->count;
        }
    }
    temp_end(temp);
    // An error: the files lex again one after the other, which stops at the
    // first error and writes its diagnostic.
    for (u32 i = 0; i < count && !clean && result; i++) result = lex(arena, source, first + i);
    return result;
}
