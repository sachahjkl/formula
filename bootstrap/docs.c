// Compiler-backed documentation facts (`formula docs`) and lexer token spans
// (`formula tokens`). Both emit deterministic JSON directly from the real
// lexer, parser, and typechecker (src/md/infrastructure/documentation.md).
#include "checker.h"
#include "system.h"

static void json_hex_nibble(Output *out, u8 nibble) {
    static const char hex[] = "0123456789abcdef";
    u8 ch = (u8)hex[nibble & 15];
    output_text(out, (Text){&ch, 1});
}

static void json_string(Output *out, Text text) {
    output_c(out, "\"");
    u64 run = 0;
    for (u64 i = 0; i < text.count; i++) {
        u8 c = text.bytes[i];
        bool special = c == '"' || c == '\\' || c < 0x20;
        if (special) {
            if (i > run) output_text(out, (Text){text.bytes + run, i - run});
            if (c == '"') output_c(out, "\\\"");
            else if (c == '\\') output_c(out, "\\\\");
            else if (c == '\b') output_c(out, "\\b");
            else if (c == '\f') output_c(out, "\\f");
            else if (c == '\n') output_c(out, "\\n");
            else if (c == '\r') output_c(out, "\\r");
            else if (c == '\t') output_c(out, "\\t");
            else {
                output_c(out, "\\u00");
                json_hex_nibble(out, (u8)(c >> 4));
                json_hex_nibble(out, (u8)(c & 15));
            }
            run = i + 1;
        }
    }
    if (text.count > run) output_text(out, (Text){text.bytes + run, text.count - run});
    output_c(out, "\"");
}

static void json_c_string(Output *out, const char *s) {
    json_string(out, text_of_c(s));
}

static void json_key(Output *out, const char *key, bool comma) {
    if (comma) output_c(out, ",");
    json_c_string(out, key);
    output_c(out, ":");
}

static void json_int128(Output *out, Int128 v, bool is_signed) {
    if (is_signed && int128_is_negative(v)) {
        output_c(out, "-");
        v = int128_negate(v);
    }
    if (v.high == 0) {
        output_u64(out, v.low);
    } else {
        // Decimal conversion of unsigned 128-bit integer via repeated div-by-10.
        u8 digits[40];
        u32 count = 0;
        while (v.high != 0 || v.low != 0) {
            u64 rem = 0;
            u64 hi = v.high;
            u64 lo = v.low;
            u64 q_hi = hi / 10;
            rem = hi % 10;
            // Divide (rem * 2^64 + lo) by 10 using two 32-bit halves.
            u64 top = (rem << 32) | (lo >> 32);
            u64 q_mid = top / 10;
            rem = top % 10;
            u64 bot = (rem << 32) | (lo & 0xFFFFFFFFu);
            u64 q_lo = bot / 10;
            rem = bot % 10;
            v.high = q_hi;
            v.low = (q_mid << 32) | q_lo;
            digits[count++] = (u8)('0' + rem);
        }
        while (count > 0) {
            u8 ch = digits[--count];
            output_text(out, (Text){&ch, 1});
        }
    }
}

static Text type_to_text(Arena *arena, Types *types, u32 type) {
    Output buf;
    memset(&buf, 0, sizeof(buf));
    buf.stream = -1;
    type_print(types, type, &buf);
    u8 *copy = arena_push(arena, buf.count == 0 ? 1 : buf.count, 1);
    if (buf.count > 0) memcpy(copy, buf.bytes, buf.count);
    Text result = {copy, buf.count};
    return result;
}

static bool text_is_builtin_type(Text t) {
    static const char *const names[] = {
        "bool", "b8", "b16", "b32", "b64",
        "i8", "i16", "i32", "i64", "i128",
        "u8", "u16", "u32", "u64", "u128",
        "int", "uint", "uintptr", "rune", "byte",
        "f32", "f64", "rawptr", "string", "cstring", "typeid",
        "u16le", "u32le", "u64le", "i16le", "i32le", "i64le",
        "u16be", "u32be", "u64be", "i16be", "i32be", "i64be",
        "Maybe", "Code", "Source_Place",
    };
    bool result = false;
    for (u32 i = 0; i < COUNT_OF(names) && !result; i++) {
        if (text_equal(t, text_of_c(names[i]))) result = true;
    }
    return result;
}

static bool text_is_pascal_type(Text t) {
    bool result = false;
    if (t.count >= 2 && t.bytes[0] >= 'A' && t.bytes[0] <= 'Z') {
        for (u64 i = 1; i < t.count && !result; i++) {
            if (t.bytes[i] >= 'a' && t.bytes[i] <= 'z') result = true;
        }
    }
    return result;
}

static bool token_is_keyword(Token_Kind k) {
    return k >= TOKEN_IMPORT && k <= TOKEN_OR_CONTINUE;
}

static bool token_is_type_start(Token_Kind k) {
    return k == TOKEN_NAME || k == TOKEN_STRUCT || k == TOKEN_DISTINCT || k == TOKEN_UNION ||
           k == TOKEN_ENUM || k == TOKEN_BIT_SET || k == TOKEN_PROC || k == TOKEN_CARET ||
           k == TOKEN_LEFT_BRACKET || k == TOKEN_HASH || k == TOKEN_DOLLAR || k == TOKEN_TYPEID;
}

static void emit_token_span(Output *out, bool *first, const char *kind, u32 start, u32 end) {
    if (end > start) {
        if (!*first) output_c(out, ",");
        *first = false;
        output_c(out, "{\"k\":");
        json_c_string(out, kind);
        output_c(out, ",\"s\":");
        output_u64(out, start);
        output_c(out, ",\"e\":");
        output_u64(out, end);
        output_c(out, "}");
    }
}

// Emits comment spans (`// ...` and nested `/* ... */`) within [from, to).
static void emit_gap_comments(const u8 *bytes, u32 from, u32 to, Output *out, bool *first) {
    u32 at = from;
    while (at + 1 < to) {
        if (bytes[at] == '/' && bytes[at + 1] == '/') {
            u32 start = at;
            at += 2;
            while (at < to && bytes[at] != '\n' && bytes[at] != '\r') at++;
            emit_token_span(out, first, "cm", start, at);
        } else if (bytes[at] == '/' && bytes[at + 1] == '*') {
            u32 start = at;
            at += 2;
            u32 depth = 1;
            while (at < to && depth > 0) {
                if (at + 1 < to && bytes[at] == '/' && bytes[at + 1] == '*') {
                    depth++;
                    at += 2;
                } else if (at + 1 < to && bytes[at] == '*' && bytes[at + 1] == '/') {
                    depth--;
                    at += 2;
                } else {
                    at++;
                }
            }
            emit_token_span(out, first, "cm", start, at);
        } else {
            at++;
        }
    }
}

static bool at_line_start(const u8 *bytes, u32 pos) {
    u32 i = pos;
    bool result = true;
    while (i > 0 && bytes[i - 1] != '\n' && result) {
        i--;
        if (bytes[i] != ' ' && bytes[i] != '\t' && bytes[i] != '\r') result = false;
    }
    return result;
}

// `formula tokens <file>`: runs the real lexer and emits byte-offset token spans.
int command_tokens(Arena *arena, int count, Text *arguments, Output *out, Output *err) {
    int result = 1;
    if (count == 1) {
        Text bytes;
        if (!system_file_read(arena, arguments[0], &bytes)) {
            output_c(err, "formula: cannot read the file ");
            output_text(err, arguments[0]);
            output_c(err, "\n");
        } else {
            Source source;
            source_create(arena, &source, err);
            u32 file = source_add_file(arena, &source, arguments[0], bytes, 0);
            if (lex(arena, &source, file)) {
                u32 base = source.file_starts[file];
                u32 limit = (u32)bytes.count;
                u32 tok_first = source.file_first_tokens[file];
                u32 tok_count = source.token_count;
                u32 cursor = 0;
                bool first = true;
                output_c(out, "{\"tokens\":[");
                for (u32 i = tok_first; i < tok_count; i++) {
                    Token_Kind k = (Token_Kind)source.token_kinds[i];
                    if (k == TOKEN_END) break;
                    u32 s = source.token_starts[i] - base;
                    u32 e = token_end(&source, i) - base;
                    if (s > limit) s = limit;
                    if (e > limit) e = limit;
                    if (s > cursor) emit_gap_comments(bytes.bytes, cursor, s, out, &first);
                    // Skip synthetic semicolons inserted at newlines.
                    if (k == TOKEN_SEMICOLON && (e <= s || bytes.bytes[s] != ';')) {
                        if (e > cursor) cursor = e;
                        continue;
                    }
                    // Combine `#name` into one directive token.
                    if (k == TOKEN_HASH && i + 1 < tok_count && source.token_kinds[i + 1] == TOKEN_NAME) {
                        u32 ns = source.token_starts[i + 1] - base;
                        u32 ne = token_end(&source, i + 1) - base;
                        if (ns == e) {
                            emit_token_span(out, &first, "dir", s, ne);
                            cursor = ne;
                            i++;
                            continue;
                        }
                    }
                    // Combine `$Name` into one polymorphic type parameter token.
                    if (k == TOKEN_DOLLAR && i + 1 < tok_count && source.token_kinds[i + 1] == TOKEN_NAME) {
                        u32 ns = source.token_starts[i + 1] - base;
                        u32 ne = token_end(&source, i + 1) - base;
                        if (ns == e) {
                            emit_token_span(out, &first, "ty", s, ne);
                            cursor = ne;
                            i++;
                            continue;
                        }
                    }
                    // Combine `:=` into one operator token.
                    if (k == TOKEN_COLON && i + 1 < tok_count && source.token_kinds[i + 1] == TOKEN_EQUAL) {
                        u32 ns = source.token_starts[i + 1] - base;
                        u32 ne = token_end(&source, i + 1) - base;
                        if (ns == e) {
                            emit_token_span(out, &first, "op", s, ne);
                            cursor = ne;
                            i++;
                            continue;
                        }
                    }
                    const char *cls = "punct";
                    if (token_is_keyword(k)) {
                        cls = "kw";
                    } else if (k == TOKEN_FILE_TAG || k == TOKEN_HASH) {
                        cls = "dir";
                    } else if (k == TOKEN_INTEGER || k == TOKEN_FLOAT || k == TOKEN_RUNE || k == TOKEN_STRING) {
                        cls = "lit";
                    } else if (k == TOKEN_NAME) {
                        Text t = {bytes.bytes + s, e - s};
                        Token_Kind next_k = i + 1 < tok_count ? (Token_Kind)source.token_kinds[i + 1] : TOKEN_END;
                        bool is_mod = text_equal(t, TEXT("module")) && at_line_start(bytes.bytes, s) && next_k == TOKEN_NAME;
                        bool is_iface = false;
                        if (text_equal(t, TEXT("interface")) && i >= tok_first + 2 && source.token_kinds[i - 1] == TOKEN_SLASH &&
                            token_is_type_start(next_k)) {
                            Token_Kind before_slash = (Token_Kind)source.token_kinds[i - 2];
                            bool after_dollar = i >= tok_first + 3 && before_slash == TOKEN_NAME && source.token_kinds[i - 3] == TOKEN_DOLLAR;
                            is_iface = after_dollar || before_slash == TOKEN_TYPEID;
                        }
                        bool is_proc_decl = false;
                        if (next_k == TOKEN_COLON_COLON && i + 2 < tok_count) {
                            Token_Kind after_cc = (Token_Kind)source.token_kinds[i + 2];
                            if (after_cc == TOKEN_PROC) is_proc_decl = true;
                            else if (after_cc == TOKEN_HASH && i + 4 < tok_count && source.token_kinds[i + 4] == TOKEN_PROC) is_proc_decl = true;
                        }
                        if (is_mod || is_iface) cls = "kw";
                        else if (text_equal(t, TEXT("true")) || text_equal(t, TEXT("false")) || text_equal(t, TEXT("nil"))) cls = "lit";
                        else if (text_is_builtin_type(t)) cls = "ty";
                        else if (next_k == TOKEN_LEFT_PARENTHESIS || is_proc_decl) cls = "fn";
                        else if (text_is_pascal_type(t)) cls = "ty";
                        else cls = "ident";
                    } else if (k == TOKEN_LEFT_PARENTHESIS || k == TOKEN_RIGHT_PARENTHESIS ||
                               k == TOKEN_LEFT_BRACKET || k == TOKEN_RIGHT_BRACKET ||
                               k == TOKEN_LEFT_BRACE || k == TOKEN_RIGHT_BRACE ||
                               k == TOKEN_COLON || k == TOKEN_SEMICOLON || k == TOKEN_PERIOD ||
                               k == TOKEN_COMMA || k == TOKEN_AT) {
                        cls = "punct";
                    } else {
                        cls = "op";
                    }
                    emit_token_span(out, &first, cls, s, e);
                    cursor = e;
                }
                if (cursor < limit) emit_gap_comments(bytes.bytes, cursor, limit, out, &first);
                output_c(out, "]}\n");
                result = 0;
            }
            source_destroy(&source);
        }
    }
    return result;
}

static bool offset_at_line_start(Source *s, u32 file, u32 offset) {
    u32 fstart = s->file_starts[file];
    u32 i = offset;
    bool result = true;
    while (i > fstart && s->text.bytes[i - 1] != '\n' && result) {
        i--;
        u8 c = s->text.bytes[i];
        if (c != ' ' && c != '\t' && c != '\r') result = false;
    }
    return result;
}

// Extracts the contiguous run of `//` comment lines directly above `offset`.
static Text doc_comment_above(Arena *arena, Source *s, u32 file, u32 offset) {
    u32 fstart = s->file_starts[file];
    const u8 *text = s->text.bytes;
    u32 line_start = offset;
    while (line_start > fstart && text[line_start - 1] != '\n') line_start--;

    // Walk upward over contiguous `//` lines.
    u32 lines_start[256];
    u32 lines_end[256];
    u32 line_count = 0;
    u32 cur = line_start;
    while (cur > fstart && line_count < 256) {
        u32 end = cur - 1; // the '\n'
        if (end > fstart && text[end - 1] == '\r') end--;
        u32 start = end;
        while (start > fstart && text[start - 1] != '\n') start--;
        u32 trim = start;
        while (trim < end && (text[trim] == ' ' || text[trim] == '\t')) trim++;
        if (trim + 1 < end && text[trim] == '/' && text[trim + 1] == '/') {
            u32 content = trim + 2;
            if (content < end && text[content] == ' ') content++;
            while (end > content && (text[end - 1] == ' ' || text[end - 1] == '\t')) end--;
            lines_start[line_count] = content;
            lines_end[line_count] = end;
            line_count++;
            cur = start;
        } else {
            break;
        }
    }
    Text result = {NULL, 0};
    if (line_count > 0) {
        u64 total = 0;
        for (u32 i = 0; i < line_count; i++) total += (lines_end[i] - lines_start[i]) + (i > 0 ? 1 : 0);
        u8 *buf = arena_push(arena, total == 0 ? 1 : total, 1);
        u64 at = 0;
        for (u32 i = line_count; i > 0; i--) {
            if (i < line_count) buf[at++] = '\n';
            u32 len = lines_end[i - 1] - lines_start[i - 1];
            if (len > 0) memcpy(buf + at, text + lines_start[i - 1], len);
            at += len;
        }
        result = (Text){buf, at};
    }
    return result;
}

// Extracts a trailing `//` comment on the same line as `offset`, or empty.
static Text doc_comment_trailing(Arena *arena, Source *s, u32 file, u32 offset) {
    u32 fend = s->file_ends[file];
    const u8 *text = s->text.bytes;
    u32 at = offset;
    bool in_string = false;
    bool in_rune = false;
    u32 comment = fend;
    while (at < fend && text[at] != '\n' && text[at] != '\r' && comment == fend) {
        u8 c = text[at];
        if (in_string) {
            if (c == '\\' && at + 1 < fend) at++;
            else if (c == '"') in_string = false;
        } else if (in_rune) {
            if (c == '\\' && at + 1 < fend) at++;
            else if (c == '\'') in_rune = false;
        } else if (c == '"') {
            in_string = true;
        } else if (c == '\'') {
            in_rune = true;
        } else if (c == '/' && at + 1 < fend && text[at + 1] == '/') {
            comment = at + 2;
        }
        at++;
    }
    Text result = {NULL, 0};
    if (comment < fend) {
        u32 end = comment;
        while (end < fend && text[end] != '\n' && text[end] != '\r') end++;
        if (comment < end && text[comment] == ' ') comment++;
        while (end > comment && (text[end - 1] == ' ' || text[end - 1] == '\t')) end--;
        if (end > comment) {
            u32 len = end - comment;
            u8 *buf = arena_push(arena, len, 1);
            memcpy(buf, text + comment, len);
            result = (Text){buf, len};
        }
    }
    return result;
}

// Module doc comment: either directly above `module name`, or a `//` block
// directly after `module name` separated from the first declaration by a blank line.
static Text doc_comment_module(Arena *arena, Source *s, u32 file) {
    u32 fstart = s->file_starts[file];
    u32 fend = s->file_ends[file];
    const u8 *text = s->text.bytes;
    u32 first_tok = s->file_first_tokens[file];
    u32 mod_offset = first_tok < s->token_count ? s->token_starts[first_tok] : fstart;
    Text result = doc_comment_above(arena, s, file, mod_offset);
    if (result.count == 0) {
        // Advance past the `module <name>` line.
        u32 at = mod_offset;
        while (at < fend && text[at] != '\n') at++;
        if (at < fend && text[at] == '\n') at++;
        // Allow at most one blank line after `module <name>`.
        u32 probe = at;
        while (probe < fend && (text[probe] == ' ' || text[probe] == '\t' || text[probe] == '\r')) probe++;
        if (probe < fend && text[probe] == '\n') at = probe + 1;
        // Collect contiguous `//` lines starting at `at`.
        u32 lines_start[256];
        u32 lines_end[256];
        u32 line_count = 0;
        u32 cur = at;
        while (cur < fend && line_count < 256) {
            u32 end = cur;
            while (end < fend && text[end] != '\n' && text[end] != '\r') end++;
            u32 trim = cur;
            while (trim < end && (text[trim] == ' ' || text[trim] == '\t')) trim++;
            if (trim + 1 < end && text[trim] == '/' && text[trim + 1] == '/') {
                u32 content = trim + 2;
                if (content < end && text[content] == ' ') content++;
                while (end > content && (text[end - 1] == ' ' || text[end - 1] == '\t')) end--;
                lines_start[line_count] = content;
                lines_end[line_count] = end;
                line_count++;
                cur = end;
                while (cur < fend && text[cur] != '\n') cur++;
                if (cur < fend) cur++;
            } else {
                break;
            }
        }
        // Only treat as module doc if followed by a blank line or EOF (not glued to a decl).
        bool separated = cur >= fend;
        if (!separated) {
            u32 next_nonspace = cur;
            while (next_nonspace < fend && (text[next_nonspace] == ' ' || text[next_nonspace] == '\t' || text[next_nonspace] == '\r')) next_nonspace++;
            separated = next_nonspace >= fend || text[next_nonspace] == '\n';
        }
        if (line_count > 0 && separated) {
            u64 total = 0;
            for (u32 i = 0; i < line_count; i++) total += (lines_end[i] - lines_start[i]) + (i > 0 ? 1 : 0);
            u8 *buf = arena_push(arena, total == 0 ? 1 : total, 1);
            u64 out_at = 0;
            for (u32 i = 0; i < line_count; i++) {
                if (i > 0) buf[out_at++] = '\n';
                u32 len = lines_end[i] - lines_start[i];
                if (len > 0) memcpy(buf + out_at, text + lines_start[i], len);
                out_at += len;
            }
            result = (Text){buf, out_at};
        }
    }
    return result;
}

static Text source_span_text(Source *s, u32 start_offset, u32 end_offset) {
    while (start_offset < end_offset && (s->text.bytes[start_offset] == ' ' || s->text.bytes[start_offset] == '\t' || s->text.bytes[start_offset] == '\n' || s->text.bytes[start_offset] == '\r')) start_offset++;
    while (end_offset > start_offset && (s->text.bytes[end_offset - 1] == ' ' || s->text.bytes[end_offset - 1] == '\t' || s->text.bytes[end_offset - 1] == '\n' || s->text.bytes[end_offset - 1] == '\r')) end_offset--;
    Text result = {s->text.bytes + start_offset, end_offset > start_offset ? end_offset - start_offset : 0};
    return result;
}

static Text node_source_text(Source *s, u32 node) {
    u32 start = s->token_starts[error_node_start(s, node)];
    u32 end = error_node_end(s, node);
    return source_span_text(s, start, end);
}

// Collects unique referenced symbol names (Name or mod.Name) inside a type/signature AST.
typedef struct Ref_List {
    Text items[128];
    u32 count;
} Ref_List;

static void ref_add(Ref_List *refs, Text name) {
    if (name.count > 0 && refs->count < 128) {
        bool seen = false;
        for (u32 i = 0; i < refs->count && !seen; i++) {
            if (text_equal(refs->items[i], name)) seen = true;
        }
        if (!seen) refs->items[refs->count++] = name;
    }
}

static void collect_type_refs(Arena *arena, Source *s, u32 node, Ref_List *refs) {
    if (node != 0) {
    switch ((Node_Kind)s->node_kinds[node]) {
    case NODE_NAME: {
        Text name = token_text(s, s->node_tokens[node]);
        if (!text_is_builtin_type(name)) ref_add(refs, name);
        break;
    }
    case NODE_SELECTOR:
        if (s->node_kinds[s->node_a[node]] == NODE_NAME) {
            Text mod = token_text(s, s->node_tokens[s->node_a[node]]);
            Text sym = token_text(s, s->node_tokens[node]);
            u8 *buf = arena_push(arena, mod.count + 1 + sym.count, 1);
            memcpy(buf, mod.bytes, mod.count);
            buf[mod.count] = '.';
            memcpy(buf + mod.count + 1, sym.bytes, sym.count);
            ref_add(refs, (Text){buf, mod.count + 1 + sym.count});
        }
        break;
    case NODE_POINTER_TYPE:
    case NODE_MULTI_POINTER_TYPE:
    case NODE_SLICE_TYPE:
    case NODE_DISTINCT_TYPE:
    case NODE_TAGGED:
    case NODE_POLYMORPHIC_TYPE:
    case NODE_TYPEID_TYPE:
        collect_type_refs(arena, s, s->node_a[node], refs);
        break;
    case NODE_ARRAY_TYPE:
    case NODE_BIT_SET_TYPE:
        collect_type_refs(arena, s, s->node_a[node], refs);
        collect_type_refs(arena, s, s->node_b[node], refs);
        break;
    case NODE_CALL: {
        collect_type_refs(arena, s, s->node_a[node], refs);
        u32 args = s->node_b[node];
        for (u32 i = 0; i < list_count(s, args); i++) collect_type_refs(arena, s, list_items(s, args)[i], refs);
        break;
    }
    case NODE_PROCEDURE_TYPE: {
        u32 rec = s->node_a[node];
        u32 lists[2] = {record_field(s, rec, 1), record_field(s, rec, 2)};
        for (u32 l = 0; l < 2; l++) {
            for (u32 i = 0; i < list_count(s, lists[l]); i++) {
                u32 field = list_items(s, lists[l])[i];
                collect_type_refs(arena, s, record_field(s, s->node_a[field], 2), refs);
            }
        }
        break;
    }
    case NODE_STRUCT_TYPE: {
        u32 rec = s->node_a[node];
        u32 fields = record_field(s, rec, 3);
        for (u32 i = 0; i < list_count(s, fields); i++) {
            u32 field = list_items(s, fields)[i];
            collect_type_refs(arena, s, record_field(s, s->node_a[field], 2), refs);
        }
        break;
    }
    case NODE_UNION_TYPE: {
        u32 rec = s->node_a[node];
        u32 variants = record_field(s, rec, 3);
        for (u32 i = 0; i < list_count(s, variants); i++) collect_type_refs(arena, s, list_items(s, variants)[i], refs);
        break;
    }
    case NODE_ENUM_TYPE:
        collect_type_refs(arena, s, s->node_a[node], refs);
        break;
    case NODE_PROCEDURE_GROUP: {
        u32 members = s->node_a[node];
        for (u32 i = 0; i < list_count(s, members); i++) collect_type_refs(arena, s, list_items(s, members)[i], refs);
        break;
    }
    default:
        break;
    }
    }
}

typedef struct Iface_List {
    Text params[32];
    Text ifaces[32];
    u32 count;
} Iface_List;

static void collect_interfaces(Source *s, u32 node, Iface_List *list) {
    if (node != 0 && list->count < 32) {
    Node_Kind k = (Node_Kind)s->node_kinds[node];
    if ((k == NODE_POLYMORPHIC_TYPE || k == NODE_TYPEID_TYPE) && (s->node_b[node] & POLYMORPHIC_INTERFACE) && s->node_a[node] != 0) {
        list->params[list->count] = k == NODE_POLYMORPHIC_TYPE ? token_text(s, s->node_tokens[node]) : TEXT("typeid");
        list->ifaces[list->count] = node_source_text(s, s->node_a[node]);
        list->count++;
    } else if (k == NODE_POINTER_TYPE || k == NODE_MULTI_POINTER_TYPE || k == NODE_SLICE_TYPE || k == NODE_TAGGED) {
        collect_interfaces(s, s->node_a[node], list);
    } else if (k == NODE_ARRAY_TYPE) {
        collect_interfaces(s, s->node_a[node], list);
        collect_interfaces(s, s->node_b[node], list);
    } else if (k == NODE_PROCEDURE_TYPE) {
        u32 params = record_field(s, s->node_a[node], 1);
        for (u32 i = 0; i < list_count(s, params); i++) {
            u32 field = list_items(s, params)[i];
            u32 type_node = record_field(s, s->node_a[field], 2);
            if (type_node != 0 && s->node_kinds[type_node] == NODE_TYPEID_TYPE && (s->node_b[type_node] & POLYMORPHIC_INTERFACE)) {
                u32 names = record_field(s, s->node_a[field], 1);
                if (list_count(s, names) > 0 && list->count < 32) {
                    list->params[list->count] = token_text(s, s->node_tokens[list_items(s, names)[0]]);
                    list->ifaces[list->count] = node_source_text(s, s->node_a[type_node]);
                    list->count++;
                }
            } else {
                collect_interfaces(s, type_node, list);
            }
        }
    }
    }
}

static const char *call_form_name(Call_Form form) {
    const char *result = "odin";
    if (form == CALL_FORM_CONTEXTLESS) result = "contextless";
    else if (form == CALL_FORM_C) result = "c";
    else if (form == CALL_FORM_WIN64) result = "win64";
    return result;
}

static void emit_ast_fields_list(Arena *arena, Source *s, u32 field_list, Output *out) {
    output_c(out, "[");
    bool first = true;
    for (u32 i = 0; i < list_count(s, field_list); i++) {
        u32 field = list_items(s, field_list)[i];
        u32 rec = s->node_a[field];
        u32 flags = record_field(s, rec, 0);
        u32 names = record_field(s, rec, 1);
        u32 type_node = record_field(s, rec, 2);
        u32 def_node = record_field(s, rec, 3);
        Text type_text = type_node != 0 ? node_source_text(s, type_node) : (Text){NULL, 0};
        if ((flags & FIELD_VARIADIC) && type_node != 0) {
            Text inner = node_source_text(s, s->node_a[type_node]);
            u8 *buf = arena_push(arena, 2 + inner.count, 1);
            buf[0] = '.';
            buf[1] = '.';
            memcpy(buf + 2, inner.bytes, inner.count);
            type_text = (Text){buf, 2 + inner.count};
        }
        Text def_text = def_node != 0 ? node_source_text(s, def_node) : (Text){NULL, 0};
        u32 name_count = list_count(s, names);
        u32 emit_count = name_count == 0 ? 1 : name_count;
        for (u32 n = 0; n < emit_count; n++) {
            if (!first) output_c(out, ",");
            first = false;
            Text name = name_count == 0 ? (Text){NULL, 0} : token_text(s, s->node_tokens[list_items(s, names)[n]]);
            output_c(out, "{");
            json_key(out, "name", false);
            json_string(out, name);
            json_key(out, "type", true);
            json_string(out, type_text);
            if (def_text.count > 0) {
                json_key(out, "default", true);
                json_string(out, def_text);
            }
            output_c(out, "}");
        }
    }
    output_c(out, "]");
}

static Text decl_signature_text(Arena *arena, Source *s, u32 decl_node, u32 name_node, u32 value_node, u32 type_node, bool is_const) {
    u32 name_start = s->token_starts[s->node_tokens[name_node]];
    Text name = token_text(s, s->node_tokens[name_node]);
    Text result = {NULL, 0};
    if (value_node != 0) {
        u32 inner = value_node;
        while (s->node_kinds[inner] == NODE_TAGGED) inner = s->node_a[inner];
        Node_Kind k = (Node_Kind)s->node_kinds[inner];
        if (k == NODE_PROCEDURE) {
            u32 body = record_field(s, s->node_b[inner], 0);
            u32 end = body != 0 ? s->token_starts[s->node_tokens[body]] : error_node_end(s, inner);
            if (list_count(s, record_field(s, s->node_a[decl_node], 1)) == 1) {
                result = source_span_text(s, name_start, end);
            } else {
                Text rhs = source_span_text(s, s->token_starts[error_node_start(s, value_node)], end);
                u8 *buf = arena_push(arena, name.count + 4 + rhs.count, 1);
                memcpy(buf, name.bytes, name.count);
                memcpy(buf + name.count, " :: ", 4);
                memcpy(buf + name.count + 4, rhs.bytes, rhs.count);
                result = (Text){buf, name.count + 4 + rhs.count};
            }
        } else if (k == NODE_STRUCT_TYPE || k == NODE_UNION_TYPE || k == NODE_ENUM_TYPE) {
            // Header up to '{'.
            u32 start = s->token_starts[s->node_tokens[inner]];
            u32 end = error_node_end(s, inner);
            u32 brace = start;
            while (brace < end && s->text.bytes[brace] != '{') brace++;
            Text header = source_span_text(s, start, brace);
            u8 *buf = arena_push(arena, name.count + 4 + header.count, 1);
            memcpy(buf, name.bytes, name.count);
            memcpy(buf + name.count, " :: ", 4);
            memcpy(buf + name.count + 4, header.bytes, header.count);
            result = (Text){buf, name.count + 4 + header.count};
        } else {
            Text rhs = node_source_text(s, value_node);
            // Collapse multi-line literal values (like STUB_CODE byte tables) to keep signatures concise.
            bool multiline = false;
            for (u64 i = 0; i < rhs.count && !multiline; i++) multiline = rhs.bytes[i] == '\n';
            if (multiline) {
                u64 brace = 0;
                while (brace < rhs.count && rhs.bytes[brace] != '{') brace++;
                if (brace < rhs.count) {
                    u8 *buf = arena_push(arena, name.count + 4 + brace + 7, 1);
                    memcpy(buf, name.bytes, name.count);
                    memcpy(buf + name.count, is_const ? " :: " : " := ", 4);
                    memcpy(buf + name.count + 4, rhs.bytes, brace);
                    memcpy(buf + name.count + 4 + brace, "{ ... }", 7);
                    result = (Text){buf, name.count + 4 + brace + 7};
                }
            }
            if (result.count == 0) {
                const char *sep = is_const ? " :: " : " := ";
                Text type_txt = type_node != 0 ? node_source_text(s, type_node) : (Text){NULL, 0};
                if (type_txt.count > 0) {
                    u64 len = name.count + 2 + type_txt.count + 3 + rhs.count;
                    u8 *buf = arena_push(arena, len, 1);
                    u64 at = 0;
                    memcpy(buf + at, name.bytes, name.count); at += name.count;
                    memcpy(buf + at, ": ", 2); at += 2;
                    memcpy(buf + at, type_txt.bytes, type_txt.count); at += type_txt.count;
                    memcpy(buf + at, is_const ? " : " : " = ", 3); at += 3;
                    memcpy(buf + at, rhs.bytes, rhs.count); at += rhs.count;
                    result = (Text){buf, at};
                } else {
                    u64 len = name.count + 4 + rhs.count;
                    u8 *buf = arena_push(arena, len, 1);
                    memcpy(buf, name.bytes, name.count);
                    memcpy(buf + name.count, sep, 4);
                    memcpy(buf + name.count + 4, rhs.bytes, rhs.count);
                    result = (Text){buf, len};
                }
            }
        }
    } else if (type_node != 0) {
        Text type_txt = node_source_text(s, type_node);
        u8 *buf = arena_push(arena, name.count + 2 + type_txt.count, 1);
        memcpy(buf, name.bytes, name.count);
        memcpy(buf + name.count, ": ", 2);
        memcpy(buf + name.count + 2, type_txt.bytes, type_txt.count);
        result = (Text){buf, name.count + 2 + type_txt.count};
    } else {
        result = name;
    }
    return result;
}

static void emit_declaration_json(Arena *arena, Program *program, u32 file, u32 decl_node, u32 name_index, bool include_private, Output *out, bool *first_decl) {
    Source *s = &program->source;
    Types *types = &program->types;
    Entities *e = &program->entities;
    u32 rec = s->node_a[decl_node];
    u32 flags = record_field(s, rec, 0);
    u32 names = record_field(s, rec, 1);
    u32 type_node = record_field(s, rec, 2);
    u32 values = record_field(s, rec, 3);
    u32 attrs = record_field(s, rec, 4);
    u32 name_node = list_items(s, names)[name_index];
    Text name = token_text(s, s->node_tokens[name_node]);
    u32 entity = program->node_entities[name_node];
    bool is_private = (e->flags[entity] & (ENTITY_PRIVATE | ENTITY_FILE_PRIVATE)) != 0;
    if (!text_equal(name, TEXT("_")) && (!is_private || include_private)) {

    u32 value_node = name_index < list_count(s, values) ? list_items(s, values)[name_index] : 0;
    u32 inner = value_node;
    while (inner != 0 && s->node_kinds[inner] == NODE_TAGGED) inner = s->node_a[inner];

    // Determine declaration kind.
    const char *kind = "var";
    Entity_Kind ek = (Entity_Kind)e->kinds[entity];
    u32 etype = e->types[entity];
    bool is_poly = (e->flags[entity] & ENTITY_POLYMORPHIC) != 0;
    if (e->flags[entity] & ENTITY_GROUP) {
        kind = "proc_group";
    } else if (ek == ENTITY_PROCEDURE) {
        kind = "proc";
    } else if (ek == ENTITY_TYPE) {
        if (inner != 0 && s->node_kinds[inner] == NODE_STRUCT_TYPE) kind = "struct";
        else if (inner != 0 && s->node_kinds[inner] == NODE_ENUM_TYPE) kind = "enum";
        else if (inner != 0 && s->node_kinds[inner] == NODE_UNION_TYPE) kind = "union";
        else if (inner != 0 && s->node_kinds[inner] == NODE_BIT_SET_TYPE) kind = "bit_set";
        else if (inner != 0 && s->node_kinds[inner] == NODE_DISTINCT_TYPE) kind = "distinct";
        else if (!is_poly && types->kinds[etype] == KIND_STRUCT) kind = "struct";
        else if (!is_poly && types->kinds[etype] == KIND_ENUM) kind = "enum";
        else if (!is_poly && types->kinds[etype] == KIND_UNION) kind = "union";
        else if (!is_poly && types->kinds[etype] == KIND_BIT_SET) kind = "bit_set";
        else kind = "type";
    } else if (ek == ENTITY_CONSTANT) {
        kind = "const";
    } else if (ek == ENTITY_BUILTIN) {
        kind = "builtin";
    }

    // Source place & doc comment (look above attributes if any).
    u32 doc_anchor = s->token_starts[s->node_tokens[name_node]];
    if (list_count(s, attrs) > 0) {
        u32 attr0 = list_items(s, attrs)[0];
        u32 attr_start = s->token_starts[s->node_tokens[attr0]];
        if (attr_start < doc_anchor) doc_anchor = attr_start;
    }
    u32 place_file = file;
    u32 line = 1;
    u32 col = 1;
    source_place(s, s->token_starts[s->node_tokens[name_node]], &place_file, &line, &col);
    Text doc = doc_comment_above(arena, s, file, doc_anchor);
    if (doc.count == 0 && (ek == ENTITY_CONSTANT || ek == ENTITY_VARIABLE || ek == ENTITY_TYPE)) {
        doc = doc_comment_trailing(arena, s, file, s->token_starts[s->node_tokens[name_node]]);
    }

    bool is_const = (flags & DECLARATION_CONSTANT) != 0;
    Text sig = decl_signature_text(arena, s, decl_node, name_node, value_node, type_node, is_const);

    // Collect referenced symbols and $T/interface constraints.
    Ref_List refs = {0};
    if (type_node != 0) collect_type_refs(arena, s, type_node, &refs);
    if (inner != 0) {
        if (s->node_kinds[inner] == NODE_PROCEDURE) collect_type_refs(arena, s, s->node_a[inner], &refs);
        else collect_type_refs(arena, s, inner, &refs);
    }
    Iface_List ifaces = {0};
    if (inner != 0 && s->node_kinds[inner] == NODE_PROCEDURE) collect_interfaces(s, s->node_a[inner], &ifaces);

    if (!*first_decl) output_c(out, ",");
    *first_decl = false;
    output_c(out, "{");
    json_key(out, "name", false); json_string(out, name);
    json_key(out, "kind", true); json_c_string(out, kind);
    json_key(out, "file", true); json_string(out, s->file_paths[file]);
    json_key(out, "line", true); output_u64(out, line);
    json_key(out, "private", true); output_c(out, is_private ? "true" : "false");
    json_key(out, "signature", true); json_string(out, sig);
    json_key(out, "doc", true); json_string(out, doc);

    // Attributes.
    json_key(out, "attributes", true);
    output_c(out, "[");
    for (u32 a = 0; a < list_count(s, attrs); a++) {
        if (a > 0) output_c(out, ",");
        json_string(out, node_source_text(s, list_items(s, attrs)[a]));
    }
    output_c(out, "]");

    // $T/interface constraints.
    json_key(out, "interfaces", true);
    output_c(out, "[");
    for (u32 i = 0; i < ifaces.count; i++) {
        if (i > 0) output_c(out, ",");
        output_c(out, "{\"param\":");
        json_string(out, ifaces.params[i]);
        output_c(out, ",\"interface\":");
        json_string(out, ifaces.ifaces[i]);
        output_c(out, "}");
    }
    output_c(out, "]");

    // where clauses.
    json_key(out, "where", true);
    output_c(out, "[");
    u32 where_list = 0;
    if (inner != 0 && s->node_kinds[inner] == NODE_PROCEDURE) where_list = record_field(s, s->node_b[inner], 2);
    else if (inner != 0 && (s->node_kinds[inner] == NODE_STRUCT_TYPE || s->node_kinds[inner] == NODE_UNION_TYPE)) where_list = record_field(s, s->node_a[inner], 2);
    for (u32 w = 0; w < list_count(s, where_list); w++) {
        if (w > 0) output_c(out, ",");
        json_string(out, node_source_text(s, list_items(s, where_list)[w]));
    }
    output_c(out, "]");

    // Referenced symbols inside the signature.
    json_key(out, "refs", true);
    output_c(out, "[");
    for (u32 r = 0; r < refs.count; r++) {
        if (r > 0) output_c(out, ",");
        json_string(out, refs.items[r]);
    }
    output_c(out, "]");

    // Kind-specific compiler facts.
    if (text_equal(text_of_c(kind), TEXT("struct"))) {
        json_key(out, "polymorphic", true);
        output_c(out, is_poly ? "true" : "false");
        if (!is_poly && etype != TYPE_INVALID) {
            json_key(out, "size", true); output_u64(out, types->sizes[etype]);
            json_key(out, "align", true); output_u64(out, types->aligns[etype]);
            json_key(out, "packed", true); output_c(out, (types->flags[etype] & TYPE_FLAG_PACKED) ? "true" : "false");
            json_key(out, "raw_union", true); output_c(out, (types->flags[etype] & TYPE_FLAG_RAW_UNION) ? "true" : "false");
            json_key(out, "fields", true);
            output_c(out, "[");
            u32 first = types->field_firsts[etype];
            u32 fcount = types->field_counts[etype];
            for (u32 i = 0; i < fcount; i++) {
                if (i > 0) output_c(out, ",");
                u32 f = first + i;
                u32 ftype = types->field_types[f];
                u32 fnode = types->field_nodes[f];
                Text fdoc = {NULL, 0};
                if (fnode != 0) {
                    u32 ffile = file_of_node(s, fnode);
                    u32 foff = s->token_starts[s->node_tokens[fnode]];
                    if (offset_at_line_start(s, ffile, foff)) {
                        fdoc = doc_comment_above(arena, s, ffile, foff);
                        if (fdoc.count == 0) fdoc = doc_comment_trailing(arena, s, ffile, foff);
                    }
                }
                output_c(out, "{");
                json_key(out, "name", false); json_string(out, types->field_names[f]);
                json_key(out, "type", true); json_string(out, type_to_text(arena, types, ftype));
                json_key(out, "offset", true); output_u64(out, types->field_offsets[f]);
                json_key(out, "size", true); output_u64(out, types->sizes[ftype]);
                json_key(out, "using", true); output_c(out, (types->field_flags[f] & FIELD_USING) ? "true" : "false");
                json_key(out, "doc", true); json_string(out, fdoc);
                output_c(out, "}");
            }
            output_c(out, "]");
        } else if (is_poly && inner != 0) {
            u32 pfields = record_field(s, s->node_a[inner], 3);
            json_key(out, "fields", true);
            output_c(out, "[");
            bool first = true;
            for (u32 i = 0; i < list_count(s, pfields); i++) {
                u32 fnode = list_items(s, pfields)[i];
                u32 frec = s->node_a[fnode];
                u32 fflags = record_field(s, frec, 0);
                u32 fnames = record_field(s, frec, 1);
                u32 ftype_node = record_field(s, frec, 2);
                Text ftype_txt = ftype_node != 0 ? node_source_text(s, ftype_node) : (Text){NULL, 0};
                u32 foff = s->token_starts[s->node_tokens[fnode]];
                Text fdoc = {NULL, 0};
                if (offset_at_line_start(s, file, foff)) {
                    fdoc = doc_comment_above(arena, s, file, foff);
                    if (fdoc.count == 0) fdoc = doc_comment_trailing(arena, s, file, foff);
                }
                for (u32 n = 0; n < list_count(s, fnames); n++) {
                    if (!first) output_c(out, ",");
                    first = false;
                    output_c(out, "{");
                    json_key(out, "name", false); json_string(out, token_text(s, s->node_tokens[list_items(s, fnames)[n]]));
                    json_key(out, "type", true); json_string(out, ftype_txt);
                    json_key(out, "using", true); output_c(out, (fflags & FIELD_USING) ? "true" : "false");
                    json_key(out, "doc", true); json_string(out, fdoc);
                    output_c(out, "}");
                }
            }
            output_c(out, "]");
        }
    } else if (text_equal(text_of_c(kind), TEXT("enum")) && etype != TYPE_INVALID) {
        json_key(out, "backing", true); json_string(out, type_to_text(arena, types, types->bases[etype]));
        json_key(out, "size", true); output_u64(out, types->sizes[etype]);
        json_key(out, "members", true);
        output_c(out, "[");
        u32 first = types->field_firsts[etype];
        u32 mcount = types->field_counts[etype];
        bool is_signed = type_is_signed(types, etype);
        for (u32 i = 0; i < mcount; i++) {
            if (i > 0) output_c(out, ",");
            u32 m = first + i;
            u32 mnode = types->field_nodes[m];
            Text mdoc = {NULL, 0};
            if (mnode != 0) {
                u32 mfile = file_of_node(s, mnode);
                u32 moff = s->token_starts[s->node_tokens[mnode]];
                if (offset_at_line_start(s, mfile, moff)) {
                    mdoc = doc_comment_above(arena, s, mfile, moff);
                    if (mdoc.count == 0) mdoc = doc_comment_trailing(arena, s, mfile, moff);
                }
            }
            output_c(out, "{");
            json_key(out, "name", false); json_string(out, types->field_names[m]);
            json_key(out, "value", true); json_int128(out, types->field_values[m], is_signed);
            json_key(out, "doc", true); json_string(out, mdoc);
            output_c(out, "}");
        }
        output_c(out, "]");
    } else if (text_equal(text_of_c(kind), TEXT("union"))) {
        json_key(out, "polymorphic", true); output_c(out, is_poly ? "true" : "false");
        if (!is_poly && etype != TYPE_INVALID) {
            json_key(out, "size", true); output_u64(out, types->sizes[etype]);
            json_key(out, "align", true); output_u64(out, types->aligns[etype]);
            json_key(out, "variants", true);
            output_c(out, "[");
            u32 vlist = inner != 0 && s->node_kinds[inner] == NODE_UNION_TYPE ? record_field(s, s->node_a[inner], 3) : 0;
            u32 first = types->field_firsts[etype];
            u32 vcount = types->field_counts[etype];
            for (u32 i = 0; i < vcount; i++) {
                if (i > 0) output_c(out, ",");
                Text vdoc = {NULL, 0};
                if (vlist != 0 && i < list_count(s, vlist)) {
                    u32 vnode = list_items(s, vlist)[i];
                    u32 voff = s->token_starts[error_node_start(s, vnode)];
                    if (offset_at_line_start(s, file, voff)) {
                        vdoc = doc_comment_above(arena, s, file, voff);
                        if (vdoc.count == 0) vdoc = doc_comment_trailing(arena, s, file, voff);
                    }
                }
                output_c(out, "{");
                json_key(out, "type", false); json_string(out, type_to_text(arena, types, types->field_types[first + i]));
                json_key(out, "doc", true); json_string(out, vdoc);
                output_c(out, "}");
            }
            output_c(out, "]");
        } else if (is_poly && inner != 0) {
            u32 vlist = record_field(s, s->node_a[inner], 3);
            json_key(out, "variants", true);
            output_c(out, "[");
            for (u32 i = 0; i < list_count(s, vlist); i++) {
                if (i > 0) output_c(out, ",");
                u32 vnode = list_items(s, vlist)[i];
                u32 voff = s->token_starts[error_node_start(s, vnode)];
                Text vdoc = {NULL, 0};
                if (offset_at_line_start(s, file, voff)) {
                    vdoc = doc_comment_above(arena, s, file, voff);
                    if (vdoc.count == 0) vdoc = doc_comment_trailing(arena, s, file, voff);
                }
                output_c(out, "{");
                json_key(out, "type", false); json_string(out, node_source_text(s, vnode));
                json_key(out, "doc", true); json_string(out, vdoc);
                output_c(out, "}");
            }
            output_c(out, "]");
        }
    } else if (text_equal(text_of_c(kind), TEXT("proc"))) {
        json_key(out, "polymorphic", true); output_c(out, is_poly ? "true" : "false");
        if (!is_poly && etype != TYPE_INVALID && types->kinds[etype] == KIND_PROCEDURE) {
            json_key(out, "call_form", true); json_c_string(out, call_form_name((Call_Form)types->call_forms[etype]));
            u32 first = types->field_firsts[etype];
            u32 pcount = types->field_counts[etype];
            u32 rcount = types->result_counts[etype];
            json_key(out, "params", true);
            output_c(out, "[");
            for (u32 i = 0; i < pcount; i++) {
                if (i > 0) output_c(out, ",");
                u32 f = first + i;
                output_c(out, "{");
                json_key(out, "name", false); json_string(out, types->field_names[f]);
                json_key(out, "type", true); json_string(out, type_to_text(arena, types, types->field_types[f]));
                if (types->field_nodes[f] != 0) {
                    json_key(out, "default", true); json_string(out, node_source_text(s, types->field_nodes[f]));
                }
                output_c(out, "}");
            }
            output_c(out, "]");
            json_key(out, "results", true);
            output_c(out, "[");
            for (u32 i = 0; i < rcount; i++) {
                if (i > 0) output_c(out, ",");
                u32 f = first + pcount + i;
                output_c(out, "{");
                json_key(out, "name", false); json_string(out, types->field_names[f]);
                json_key(out, "type", true); json_string(out, type_to_text(arena, types, types->field_types[f]));
                output_c(out, "}");
            }
            output_c(out, "]");
        } else if (inner != 0 && s->node_kinds[inner] == NODE_PROCEDURE) {
            u32 ptype = s->node_a[inner];
            u32 prec = s->node_a[ptype];
            u32 conv = record_field(s, prec, 0);
            Text cf = conv != 0 ? token_text(s, conv) : TEXT("\"odin\"");
            if (cf.count >= 2 && cf.bytes[0] == '"') cf = (Text){cf.bytes + 1, cf.count - 2};
            json_key(out, "call_form", true); json_string(out, cf);
            json_key(out, "params", true); emit_ast_fields_list(arena, s, record_field(s, prec, 1), out);
            json_key(out, "results", true); emit_ast_fields_list(arena, s, record_field(s, prec, 2), out);
        }
    } else if (text_equal(text_of_c(kind), TEXT("proc_group")) && inner != 0) {
        u32 members = s->node_a[inner];
        json_key(out, "members", true);
        output_c(out, "[");
        for (u32 i = 0; i < list_count(s, members); i++) {
            if (i > 0) output_c(out, ",");
            json_string(out, node_source_text(s, list_items(s, members)[i]));
        }
        output_c(out, "]");
    } else if (etype != TYPE_INVALID) {
        json_key(out, "type", true); json_string(out, type_to_text(arena, types, etype));
        if (ek == ENTITY_CONSTANT && e->constants[entity] != 0) {
            Constants *k = &program->constants;
            u32 c = e->constants[entity];
            if (k->kinds[c] == CONSTANT_INTEGER) {
                json_key(out, "value", true); json_int128(out, k->integers[c], type_is_signed(types, etype));
            } else if (k->kinds[c] == CONSTANT_BOOLEAN) {
                json_key(out, "value", true); output_c(out, k->integers[c].low != 0 ? "true" : "false");
            } else if (k->kinds[c] == CONSTANT_STRING) {
                json_key(out, "value", true); json_string(out, k->strings[c]);
            }
        }
    }
    output_c(out, "}");
    }
}

typedef struct Builtin_Doc {
    Builtin id;
    const char *signature;
    const char *doc;
    const char *ref1;
    const char *ref2;
} Builtin_Doc;

static bool builtin_doc_find(Builtin id, const char **sig, const char **doc, const char **ref1, const char **ref2) {
    static const Builtin_Doc table[] = {
        {BUILTIN_LEN, "len :: builtin(x) -> int", "Returns the length of an array, slice, string, or enum.", NULL, NULL},
        {BUILTIN_CAP, "cap :: builtin(x) -> int", "Returns the capacity of an array or slice.", NULL, NULL},
        {BUILTIN_SIZE_OF, "size_of :: builtin(T) -> int", "Returns the size in bytes of a type or expression type.", NULL, NULL},
        {BUILTIN_ALIGN_OF, "align_of :: builtin(T) -> int", "Returns the alignment in bytes of a type or expression type.", NULL, NULL},
        {BUILTIN_OFFSET_OF, "offset_of :: builtin(T, field) -> uintptr", "Returns the byte offset of a field inside a struct.", NULL, NULL},
        {BUILTIN_TYPE_OF, "type_of :: builtin(x) -> typeid", "Returns the static type of an expression without evaluating it.", NULL, NULL},
        {BUILTIN_TYPEID_OF, "typeid_of :: builtin(T) -> typeid", "Returns the runtime type identifier for a type.", NULL, NULL},
        {BUILTIN_MIN, "min :: builtin(a, b, ...) -> T", "Returns the smallest value among its arguments.", NULL, NULL},
        {BUILTIN_MAX, "max :: builtin(a, b, ...) -> T", "Returns the largest value among its arguments.", NULL, NULL},
        {BUILTIN_ABS, "abs :: builtin(x) -> T", "Returns the absolute value of a numeric expression.", NULL, NULL},
        {BUILTIN_CLAMP, "clamp :: builtin(x, lo, hi) -> T", "Clamps a value to the closed range lo..=hi.", NULL, NULL},
        {BUILTIN_RAW_DATA, "raw_data :: builtin(x) -> [^]T", "Returns the underlying multi-pointer of a slice, array, or string.", NULL, NULL},
        {BUILTIN_CARD, "card :: builtin(s) -> int", "Returns the population count of a bit_set.", NULL, NULL},
        {BUILTIN_ASSERT, "assert :: builtin(cond: bool, message := \"\", loc := #caller_location)", "Checks a condition at runtime and invokes context.assertion_failed on failure.", "Source_Place", NULL},
        {BUILTIN_PANIC, "panic :: builtin(message: string, loc := #caller_location)", "Aborts execution through context.assertion_failed or traps in contextless code.", "Source_Place", NULL},
        {BUILTIN_UNREACHABLE, "unreachable :: builtin()", "Marks a control-flow path as unreachable and traps if reached.", NULL, NULL},
        {BUILTIN_CONTEXT_DEFAULT, "context_default :: builtin() -> Context", "Returns a zero-initialized default Context value.", NULL, NULL},
        {BUILTIN_ENUM_VALID, "enum_valid :: builtin(x) -> bool", "Reports whether an enum value matches one of its declared members.", NULL, NULL},
        {BUILTIN_COPY, "copy :: builtin(dst, src) -> int", "Copies elements between slices or from a string into a byte slice and returns the count copied.", NULL, NULL},
        // base:compiler
        {BUILTIN_HOST_WORKSPACE_CREATE, "workspace_create :: proc(path: string) -> Workspace", "Creates a compile workspace for a root source file or folder.", "Workspace", NULL},
        {BUILTIN_HOST_WORKSPACE_COMPILE, "workspace_compile :: proc(w: Workspace) -> bool", "Runs the full compilation pipeline on a workspace and returns true on success.", "Workspace", NULL},
        {BUILTIN_HOST_WORKSPACE_CHECK, "workspace_check :: proc(w: Workspace) -> bool", "Typechecks a workspace without generating machine code.", "Workspace", NULL},
        {BUILTIN_HOST_WORKSPACE_BEGIN, "workspace_begin :: proc(path: string) -> Workspace", "Starts an incremental workspace driven by message_next.", "Workspace", NULL},
        {BUILTIN_HOST_WORKSPACE_FAILED, "workspace_failed :: proc(w: Workspace) -> bool", "Reports whether the workspace encountered any compile errors.", "Workspace", NULL},
        {BUILTIN_HOST_MESSAGE_NEXT, "message_next :: proc(w: Workspace) -> Message", "Advances an incremental workspace and returns the next Message.", "Workspace", "Message"},
        {BUILTIN_HOST_MESSAGE_DECLARATION, "message_declaration :: proc(w: Workspace) -> int", "Returns the declaration index for a Typechecked message.", "Workspace", NULL},
        {BUILTIN_HOST_MESSAGE_PHASE, "message_phase :: proc(w: Workspace) -> Phase", "Returns the Phase for a Phase message.", "Workspace", "Phase"},
        {BUILTIN_HOST_MESSAGE_CHECKED, "message_checked :: proc(w: Workspace) -> int", "Returns the number of units checked in the completed round.", "Workspace", NULL},
        {BUILTIN_HOST_DECLARATION_COUNT, "declaration_count :: proc(w: Workspace) -> int", "Returns the number of file-level declarations in the workspace.", "Workspace", NULL},
        {BUILTIN_HOST_DECLARATION_NAME, "declaration_name :: proc(w: Workspace, index: int) -> string", "Returns the source name of a declaration.", "Workspace", NULL},
        {BUILTIN_HOST_DECLARATION_MODULE, "declaration_module :: proc(w: Workspace, index: int) -> string", "Returns the source module name of a declaration.", "Workspace", NULL},
        {BUILTIN_HOST_DECLARATION_KIND, "declaration_kind :: proc(w: Workspace, index: int) -> Declaration_Kind", "Returns the Declaration_Kind of a declaration.", "Workspace", "Declaration_Kind"},
        {BUILTIN_HOST_DECLARATION_TYPE, "declaration_type :: proc(w: Workspace, index: int) -> string", "Returns the printed type of a declaration.", "Workspace", NULL},
        {BUILTIN_HOST_DECLARATION_ATTRIBUTE, "declaration_attribute :: proc(w: Workspace, index: int, name: string) -> (string, bool)", "Queries an attribute value on a declaration.", "Workspace", NULL},
        {BUILTIN_HOST_CODE_ADD, "code_add :: proc(w: Workspace, source: string)", "Injects generated Formula source text into the root module of the workspace.", "Workspace", NULL},
        {BUILTIN_HOST_OUTPUT_IMAGE, "output_image :: proc(w: Workspace) -> []u8", "Returns the compiled flat machine-code and data image.", "Workspace", NULL},
        {BUILTIN_HOST_OUTPUT_REBASES, "output_rebases :: proc(w: Workspace) -> []u32", "Returns byte offsets inside the image that require base relocation.", "Workspace", NULL},
        {BUILTIN_HOST_OUTPUT_CODE_REFERENCES, "output_code_references :: proc(w: Workspace) -> []u32", "Returns triples (code_offset, section, target_offset) of RIP-relative code references to .rodata (1) or .data (2).", "Workspace", NULL},
        {BUILTIN_HOST_PROCEDURE_PLACE, "procedure_place :: proc(w: Workspace, name: string) -> int", "Returns the byte offset of a procedure entry point in the image, or -1 if absent.", "Workspace", NULL},
        {BUILTIN_HOST_PROCEDURE_COUNT, "procedure_count :: proc(w: Workspace) -> int", "Returns the number of compiled procedures in the workspace image.", "Workspace", NULL},
        {BUILTIN_HOST_PROCEDURE_NAME, "procedure_name :: proc(w: Workspace, index: int) -> string", "Returns the source name of a compiled procedure by index.", "Workspace", NULL},
        {BUILTIN_HOST_PROCEDURE_START, "procedure_start :: proc(w: Workspace, index: int) -> int", "Returns the code byte offset of a compiled procedure by index.", "Workspace", NULL},
        {BUILTIN_HOST_PROCEDURE_SIZE, "procedure_size :: proc(w: Workspace, index: int) -> int", "Returns the machine-code byte size of a compiled procedure by index.", "Workspace", NULL},
        {BUILTIN_HOST_PROCEDURE_IS_FOREIGN, "procedure_is_foreign :: proc(w: Workspace, index: int) -> bool", "Reports whether a compiled procedure is a foreign declaration with no body.", "Workspace", NULL},
        {BUILTIN_HOST_FOREIGN_COUNT, "foreign_count :: proc(w: Workspace) -> int", "Returns the number of referenced foreign procedures emitted in the workspace image.", "Workspace", NULL},
        {BUILTIN_HOST_FOREIGN_NAME, "foreign_name :: proc(w: Workspace, index: int) -> string", "Returns the symbol name of a referenced foreign procedure by index.", "Workspace", NULL},
        {BUILTIN_HOST_FOREIGN_PLACE, "foreign_place :: proc(w: Workspace, index: int) -> int", "Returns the code byte offset of a referenced foreign procedure stub by index.", "Workspace", NULL},
        {BUILTIN_HOST_GLOBAL_PLACE, "global_place :: proc(w: Workspace, name: string) -> int", "Returns the byte offset of a global variable in the workspace image, or -1 if absent.", "Workspace", NULL},
        {BUILTIN_HOST_RODATA_START, "output_rodata_start :: proc(w: Workspace) -> int", "Returns the start offset of the read-only data section in the image.", "Workspace", NULL},
        {BUILTIN_HOST_DATA_START, "output_data_start :: proc(w: Workspace) -> int", "Returns the start offset of the writable data section in the image.", "Workspace", NULL},
        {BUILTIN_HOST_CONTEXT_PLACE, "output_context_place :: proc(w: Workspace) -> int", "Returns the byte offset of the global Context slot in the image.", "Workspace", NULL},
        {BUILTIN_HOST_BYTES_NEW, "bytes_new :: proc(count: int) -> []u8", "Allocates a zero-initialized byte slice inside the compile-time interpreter.", NULL, NULL},
        {BUILTIN_HOST_OUTPUT_WRITE, "output_write :: proc(name: string, data: []u8)", "Writes an artifact file into the build output folder (--out).", NULL, NULL},
        // base:intrinsics highlights
        {BUILTIN_TYPE_IS_INTEGER, "type_is_integer :: intrinsic($T: typeid) -> bool", "Compile-time predicate: true when T is a signed or unsigned integer type.", NULL, NULL},
        {BUILTIN_TYPE_IS_NUMERIC, "type_is_numeric :: intrinsic($T: typeid) -> bool", "Compile-time predicate: true when T is an integer or floating-point type.", NULL, NULL},
        {BUILTIN_TYPE_IS_FLOAT, "type_is_float :: intrinsic($T: typeid) -> bool", "Compile-time predicate: true when T is f32 or f64.", NULL, NULL},
        {BUILTIN_TYPE_IS_UNSIGNED, "type_is_unsigned :: intrinsic($T: typeid) -> bool", "Compile-time predicate: true when T is an unsigned integer type.", NULL, NULL},
        {BUILTIN_TYPE_IS_ENUM, "type_is_enum :: intrinsic($T: typeid) -> bool", "Compile-time predicate: true when T is an enum type.", NULL, NULL},
        {BUILTIN_TYPE_IS_STRUCT, "type_is_struct :: intrinsic($T: typeid) -> bool", "Compile-time predicate: true when T is a struct type.", NULL, NULL},
        {BUILTIN_TYPE_IS_SIMD_VECTOR, "type_is_simd_vector :: intrinsic($T: typeid) -> bool", "Compile-time predicate: true when T is a #simd vector type.", NULL, NULL},
        {BUILTIN_TYPE_IS_SIMPLE_COMPARE, "type_is_simple_compare :: intrinsic($T: typeid) -> bool", "Compile-time predicate: true when T supports direct byte equality.", NULL, NULL},
        {BUILTIN_TYPE_STRUCT_HAS_IMPLICIT_PADDING, "type_struct_has_implicit_padding :: intrinsic($T: typeid) -> bool", "Compile-time predicate: true when struct T contains padding bytes.", NULL, NULL},
        {BUILTIN_TYPE_IS_PROC, "type_is_proc :: intrinsic($T: typeid) -> bool", "Compile-time predicate: true when T is a procedure type.", NULL, NULL},
        {BUILTIN_TYPE_IS_POINTER, "type_is_pointer :: intrinsic($T: typeid) -> bool", "Compile-time predicate: true when T is a pointer, multi-pointer, or rawptr type.", NULL, NULL},
        {BUILTIN_TYPE_PROC_PARAM_COUNT, "type_proc_parameter_count :: intrinsic($T: typeid) -> int", "Compile-time parameter count of procedure type T, or 0 if T is not a procedure type.", NULL, NULL},
        {BUILTIN_TYPE_PROC_RETURN_COUNT, "type_proc_return_count :: intrinsic($T: typeid) -> int", "Compile-time return value count of procedure type T, or 0 if T is void or not a procedure type.", NULL, NULL},
        {BUILTIN_TYPE_PROC_PARAM_TYPE, "type_proc_parameter_type :: intrinsic($T: typeid, $index: int) -> typeid", "Compile-time type of parameter index of procedure type T.", NULL, NULL},
        {BUILTIN_TYPE_ELEM_TYPE, "type_elem_type :: intrinsic($T: typeid) -> typeid", "Compile-time element type of pointer, multi-pointer, slice, array, or #simd type T.", NULL, NULL},
        {BUILTIN_ATOMIC_LOAD, "atomic_load :: intrinsic(dst: ^$T) -> T", "Performs an atomic load from dst.", "Atomic_Memory_Order", NULL},
        {BUILTIN_ATOMIC_STORE, "atomic_store :: intrinsic(dst: ^$T, val: T)", "Performs an atomic store to dst.", "Atomic_Memory_Order", NULL},
        {BUILTIN_ATOMIC_CAS, "atomic_compare_exchange_strong :: intrinsic(dst: ^$T, old, new: T) -> (T, bool)", "Atomically compares *dst with old and replaces it with new on match.", "Atomic_Memory_Order", NULL},
        {BUILTIN_VOLATILE_LOAD, "volatile_load :: intrinsic(dst: ^$T) -> T", "Performs a non-eliminated volatile memory load (MMIO/hardware registers).", NULL, NULL},
        {BUILTIN_VOLATILE_STORE, "volatile_store :: intrinsic(dst: ^$T, val: T)", "Performs a non-eliminated volatile memory store (MMIO/hardware registers).", NULL, NULL},
        {BUILTIN_SYSCALL, "syscall :: intrinsic(nr: uintptr, ...) -> uintptr", "Invokes a Linux x86-64 system call directly via the syscall instruction.", NULL, NULL},
        {BUILTIN_TRAP, "trap :: intrinsic()", "Emits an unconditional hardware trap (ud2).", NULL, NULL},
        {BUILTIN_DEBUG_TRAP, "debug_trap :: intrinsic()", "Emits a debugger breakpoint instruction (int3).", NULL, NULL},
        {BUILTIN_PTR_OFFSET, "ptr_offset :: intrinsic(ptr: [^]$T, offset: int) -> [^]T", "Advances a multi-pointer by offset elements.", NULL, NULL},
        {BUILTIN_PTR_SUB, "ptr_sub :: intrinsic(a, b: [^]$T) -> int", "Computes the element distance between two multi-pointers.", NULL, NULL},
    };
    bool found = false;
    for (u32 i = 0; i < COUNT_OF(table) && !found; i++) {
        if (table[i].id == id) {
            *sig = table[i].signature;
            *doc = table[i].doc;
            *ref1 = table[i].ref1;
            *ref2 = table[i].ref2;
            found = true;
        }
    }
    return found;
}

static void emit_builtin_entity_json(Arena *arena, Program *program, u32 ent, Text path, bool is_compiler_proc, Output *out, bool *first) {
    Types *types = &program->types;
    Entities *e = &program->entities;
    if (!*first) output_c(out, ",");
    *first = false;
    output_c(out, "{");
    json_key(out, "name", false); json_string(out, e->names[ent]);
    if (e->kinds[ent] == ENTITY_TYPE && types->kinds[e->types[ent]] == KIND_ENUM) {
        u32 et = e->types[ent];
        json_key(out, "kind", true); json_c_string(out, "enum");
        json_key(out, "file", true); json_string(out, path);
        json_key(out, "line", true); output_u64(out, 1);
        json_key(out, "private", true); output_c(out, "false");
        json_key(out, "signature", true);
        u8 *sigbuf = arena_push(arena, e->names[ent].count + 16, 1);
        memcpy(sigbuf, e->names[ent].bytes, e->names[ent].count);
        memcpy(sigbuf + e->names[ent].count, " :: enum int", 12);
        json_string(out, (Text){sigbuf, e->names[ent].count + 12});
        json_key(out, "doc", true); json_c_string(out, "Memory ordering for atomic intrinsic operations.");
        json_key(out, "attributes", true); output_c(out, "[]");
        json_key(out, "interfaces", true); output_c(out, "[]");
        json_key(out, "where", true); output_c(out, "[]");
        json_key(out, "refs", true); output_c(out, "[]");
        json_key(out, "backing", true); json_c_string(out, "int");
        json_key(out, "size", true); output_u64(out, types->sizes[et]);
        json_key(out, "members", true);
        output_c(out, "[");
        u32 mfirst = types->field_firsts[et];
        for (u32 i = 0; i < types->field_counts[et]; i++) {
            if (i > 0) output_c(out, ",");
            output_c(out, "{");
            json_key(out, "name", false); json_string(out, types->field_names[mfirst + i]);
            json_key(out, "value", true); json_int128(out, types->field_values[mfirst + i], true);
            json_key(out, "doc", true); json_c_string(out, "");
            output_c(out, "}");
        }
        output_c(out, "]");
    } else {
        const char *sig_c = NULL;
        const char *doc_c = "";
        const char *ref1_c = NULL;
        const char *ref2_c = NULL;
        bool has_info = builtin_doc_find((Builtin)e->procedures[ent], &sig_c, &doc_c, &ref1_c, &ref2_c);
        json_key(out, "kind", true); json_c_string(out, is_compiler_proc ? "proc" : "builtin");
        json_key(out, "file", true); json_string(out, path);
        json_key(out, "line", true); output_u64(out, 1);
        json_key(out, "private", true); output_c(out, "false");
        json_key(out, "signature", true);
        if (has_info && sig_c != NULL) {
            // If an alias shares a Builtin ID (e.g. copy_slice -> BUILTIN_COPY), keep the entity's own name.
            Text s_txt = text_of_c(sig_c);
            u64 sep = 0;
            while (sep < s_txt.count && s_txt.bytes[sep] != ' ') sep++;
            if (sep == e->names[ent].count && memcmp(s_txt.bytes, e->names[ent].bytes, sep) == 0) {
                json_string(out, s_txt);
            } else {
                Text tail = {s_txt.bytes + sep, s_txt.count - sep};
                u8 *sigbuf = arena_push(arena, e->names[ent].count + tail.count, 1);
                memcpy(sigbuf, e->names[ent].bytes, e->names[ent].count);
                memcpy(sigbuf + e->names[ent].count, tail.bytes, tail.count);
                json_string(out, (Text){sigbuf, e->names[ent].count + tail.count});
            }
        } else {
            u8 *sigbuf = arena_push(arena, e->names[ent].count + 16, 1);
            memcpy(sigbuf, e->names[ent].bytes, e->names[ent].count);
            memcpy(sigbuf + e->names[ent].count, " :: intrinsic", 13);
            json_string(out, (Text){sigbuf, e->names[ent].count + 13});
        }
        json_key(out, "doc", true); json_c_string(out, doc_c);
        json_key(out, "attributes", true); output_c(out, "[]");
        json_key(out, "interfaces", true); output_c(out, "[]");
        json_key(out, "where", true); output_c(out, "[]");
        json_key(out, "refs", true);
        output_c(out, "[");
        if (ref1_c != NULL) {
            json_c_string(out, ref1_c);
            if (ref2_c != NULL) {
                output_c(out, ",");
                json_c_string(out, ref2_c);
            }
        }
        output_c(out, "]");
    }
    output_c(out, "}");
}

// `formula docs [--private] <folder_or_file|base:builtin|base:intrinsics|base:compiler|base:target|base:runtime>`:
// runs the compiler front end and writes deterministic JSON documentation facts.
int command_docs(Arena *arena, const Compile_Options *base_options, int count, Text *arguments, Output *out, Output *err) {
    int result = 1;
    bool include_private = false;
    Text target = {NULL, 0};
    bool ok_args = true;
    for (int i = 0; i < count; i++) {
        if (text_equal(arguments[i], TEXT("--private"))) include_private = true;
        else if (target.count == 0) target = arguments[i];
        else ok_args = false;
    }
    if (ok_args && target.count > 0) {
        Compile_Options opts = *base_options;
        opts.check_only = true;
        Program program;
        memset(&program, 0, sizeof(program));
        bool is_builtin = text_equal(target, TEXT("base:builtin"));
        bool is_intrinsics = text_equal(target, TEXT("base:intrinsics"));
        bool is_compiler = text_equal(target, TEXT("base:compiler"));
        bool is_target = text_equal(target, TEXT("base:target"));
        bool is_runtime = text_equal(target, TEXT("base:runtime"));
        bool is_virtual = is_builtin || is_intrinsics || is_compiler || is_target || is_runtime;
        bool loaded = false;
        if (is_virtual) {
            source_create(arena, &program.source, err);
            program.source.collections = opts.collections;
            program.source.options = &opts;
            Text root_src = is_intrinsics ? TEXT("module _docs\nimport \"base:intrinsics\"\n") :
                            is_compiler   ? TEXT("module _docs\nimport \"base:compiler\"\n") :
                            is_target     ? TEXT("module _docs\nimport \"base:target\"\n") :
                            is_runtime    ? TEXT("module _docs\nimport \"base:runtime\"\n") :
                                            TEXT("module _docs\n");
            loaded = source_load_virtual(arena, &program.source, root_src);
        } else {
            loaded = compile_load(arena, target, &opts, err, &program);
        }
        if (loaded) {
            Checker *checker = check_begin(arena, &program, false);
            bool checked = check_end(checker);
            if (checked) {
                Source *s = &program.source;
                Entities *e = &program.entities;
                u32 mod = 0;
                if (is_builtin) {
                    mod = s->prelude_module;
                } else if (is_virtual) {
                    for (u32 m = 0; m < s->module_count; m++) {
                        if (text_equal(s->module_paths[m], target)) mod = m;
                    }
                }
                Text mod_doc = {NULL, 0};
                for (u32 f = 0; f < s->file_count && mod_doc.count == 0; f++) {
                    if (s->file_modules[f] == mod) mod_doc = doc_comment_module(arena, s, f);
                }
                if (mod_doc.count == 0) {
                    if (is_builtin) mod_doc = TEXT("Prelude types, language builtins, and runtime bounds helpers loaded automatically into every Formula compile.");
                    else if (is_compiler) mod_doc = TEXT("Compile-time build program API: workspaces, incremental messages, declarations, and artifact emission.");
                    else if (is_intrinsics) mod_doc = TEXT("Low-level compiler intrinsics: type predicates, atomics, volatile access, SIMD, bit operations, and x86-64 instructions.");
                    else if (is_target) mod_doc = TEXT("Compile target architecture, operating system, and byte order constants.");
                    else if (is_runtime) mod_doc = TEXT("Minimal host memory primitives used by translated modus tests.");
                }
                Text mod_name = s->module_names[mod];
                if (mod_name.count == 0) {
                    if (is_intrinsics) mod_name = TEXT("intrinsics");
                    else if (is_compiler) mod_name = TEXT("compiler");
                }
                output_c(out, "{");
                json_key(out, "module", false); json_string(out, mod_name);
                json_key(out, "path", true); json_string(out, target);
                json_key(out, "doc", true); json_string(out, mod_doc);
                json_key(out, "files", true);
                output_c(out, "[");
                bool first_file = true;
                for (u32 f = 0; f < s->file_count; f++) {
                    if (s->file_modules[f] != mod) continue;
                    if (!first_file) output_c(out, ",");
                    first_file = false;
                    json_string(out, s->file_paths[f]);
                }
                output_c(out, "]");
                json_key(out, "declarations", true);
                output_c(out, "[");
                bool first_decl = true;
                // 1. AST declarations from all files of the module.
                for (u32 f = 0; f < s->file_count; f++) {
                    if (s->file_modules[f] != mod || s->file_roots[f] == 0) continue;
                    u32 decls = s->node_a[s->file_roots[f]];
                    for (u32 i = 0; i < list_count(s, decls); i++) {
                        u32 node = list_items(s, decls)[i];
                        if (s->node_kinds[node] != NODE_DECLARATION) continue;
                        u32 names = record_field(s, s->node_a[node], 1);
                        for (u32 n = 0; n < list_count(s, names); n++) {
                            emit_declaration_json(arena, &program, f, node, n, include_private, out, &first_decl);
                        }
                    }
                }
                // 2. Compiler-registered builtins/intrinsics in deterministic entity creation order.
                if (is_builtin) {
                    for (u32 ent = 0; ent < e->count; ent++) {
                        if (e->nodes[ent] != 0 || e->kinds[ent] != ENTITY_BUILTIN) continue;
                        if (table_find(checker, checker->universe_slots, checker->universe_capacity, e->names[ent]) != ent + 1) continue;
                        emit_builtin_entity_json(arena, &program, ent, target, false, out, &first_decl);
                    }
                } else if (s->module_intrinsic[mod]) {
                    for (u32 ent = 0; ent < e->count; ent++) {
                        if (e->nodes[ent] != 0) continue;
                        if (module_lookup(checker, mod, e->names[ent]) != ent + 1) continue;
                        emit_builtin_entity_json(arena, &program, ent, target, is_compiler, out, &first_decl);
                    }
                }
                output_c(out, "]}\n");
                result = 0;
            }
            source_destroy(&program.source);
        }
    }
    return result;
}
