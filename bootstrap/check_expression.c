// The typecheck of expressions: names, literals, operators with the folding
// of constants, conversions, calls and the built-in procedures.
#include "checker.h"

// A type of the prelude, by its name.
u32 prelude_type(Checker *c, Text name) {
    u32 result = TYPE_INVALID;
    u32 found = c->source->prelude_module != 0 ? module_lookup(c, c->source->prelude_module, name) : 0;
    if (found != 0) {
        Entities *e = &c->program->entities;
        if (e->states[found - 1] != ENTITY_RESOLVED) resolve_entity(c, found - 1);
        result = e->types[found - 1];
    }
    return result;
}

u32 place_type(Checker *c) {
    return prelude_type(c, TEXT("Source_Place"));
}

void record(Checker *c, u32 node, Operand operand) {
    Program *program = c->program;
    program->node_modes[node] = (u8)operand.mode;
    program->node_types[node] = operand.type;
    program->node_constants[node] = operand.constant;
}

bool types_identical(Checker *c, u32 a, u32 b) {
    (void)c;
    return a == b;
}

static Operand invalid(void) {
    Operand result = {MODE_INVALID, TYPE_INVALID, 0};
    return result;
}

static Operand constant_operand(u32 type, u32 constant) {
    Operand result = {MODE_CONSTANT, type, constant};
    return result;
}

static Operand value_operand(u32 type) {
    Operand result = {MODE_VALUE, type, 0};
    return result;
}

static bool digit_value(u8 byte, u32 base, u32 *value) {
    u32 v = 99;
    if (byte >= '0' && byte <= '9') v = byte - '0';
    else if (byte >= 'a' && byte <= 'f') v = byte - 'a' + 10;
    else if (byte >= 'A' && byte <= 'F') v = byte - 'A' + 10;
    *value = v;
    return v < base;
}

// An integer literal: decimal, 0x, 0o, 0b, with '_' between digits, up to 128 bits.
static bool integer_literal(Text text, Int128 *value) {
    u32 base = 10;
    u64 i = 0;
    if (text.count > 2 && text.bytes[0] == '0') {
        u8 prefix = text.bytes[1];
        if (prefix == 'x') base = 16;
        if (prefix == 'o') base = 8;
        if (prefix == 'b') base = 2;
        if (base != 10) i = 2;
    }
    Int128 result = int128_from_u64(0);
    Int128 limit = int128_from_u64(0);
    limit.high = ~(u64)0;
    limit.low = ~(u64)0;
    bool ok = true;
    bool any = false;
    for (; i < text.count && ok; i++) {
        if (text.bytes[i] == '_') continue;
        u32 digit;
        if (!digit_value(text.bytes[i], base, &digit)) {
            ok = false;
        } else {
            if (result.high == 0 && result.low <= (u64)0x0FFFFFFFFFFFFFFEu) {
                // The common case: the value times a base up to 16 stays in 64 bits.
                result.low = result.low * base + digit;
            } else {
                Int128 rest;
                Int128 most = int128_divide(int128_subtract(limit, int128_from_u64(digit)), int128_from_u64(base), false, &rest);
                if (int128_compare(result, most, false) > 0) ok = false;
                else result = int128_add(int128_multiply(result, int128_from_u64(base)), int128_from_u64(digit));
            }
            any = true;
        }
    }
    *value = result;
    return ok && any;
}

// A big natural number for the exact reading of a float literal: limbs of
// 32 bits, the least first. 4,224 bits hold 769 digits divided by 10^1124.
#define BIG_LIMBS 132
typedef struct Big {
    u32 limbs[BIG_LIMBS];
    u32 count;
} Big;

static void big_multiply_add(Big *big, u32 factor, u32 addend) {
    u64 carry = addend;
    for (u32 i = 0; i < big->count; i++) {
        u64 product = (u64)big->limbs[i] * factor + carry;
        big->limbs[i] = (u32)product;
        carry = product >> 32;
    }
    if (carry != 0 && big->count < BIG_LIMBS) big->limbs[big->count++] = (u32)carry;
}

static u32 big_bit_length(Big *big) {
    u32 result = 0;
    if (big->count > 0) {
        u32 top = big->limbs[big->count - 1];
        u32 bits = 0;
        while (top != 0) {
            bits++;
            top >>= 1;
        }
        result = (big->count - 1) * 32 + bits;
    }
    return result;
}

static void big_shift_left(Big *big, u32 bits) {
    u32 words = bits / 32;
    u32 rest = bits % 32;
    if (big->count > 0) {
        u32 count = big->count + words + 1;
        if (count > BIG_LIMBS) count = BIG_LIMBS;
        for (u32 i = count; i-- > 0;) {
            u64 high = i >= words && i - words < big->count ? big->limbs[i - words] : 0;
            u64 low = i >= words + 1 && i - words - 1 < big->count ? big->limbs[i - words - 1] : 0;
            big->limbs[i] = rest == 0 ? (u32)high : (u32)((high << rest) | (low >> (32 - rest)));
        }
        big->count = count;
        while (big->count > 0 && big->limbs[big->count - 1] == 0) big->count--;
    }
}

static void big_shift_right_one(Big *big) {
    for (u32 i = 0; i < big->count; i++) {
        u32 next = i + 1 < big->count ? big->limbs[i + 1] : 0;
        big->limbs[i] = (big->limbs[i] >> 1) | (next << 31);
    }
    while (big->count > 0 && big->limbs[big->count - 1] == 0) big->count--;
}

static i32 big_compare(Big *a, Big *b) {
    i32 result = a->count > b->count ? 1 : a->count < b->count ? -1 : 0;
    for (u32 i = a->count; i-- > 0 && result == 0;) {
        if (a->limbs[i] != b->limbs[i]) result = a->limbs[i] > b->limbs[i] ? 1 : -1;
    }
    return result;
}

// a -= b, with a >= b.
static void big_subtract(Big *a, Big *b) {
    u64 borrow = 0;
    for (u32 i = 0; i < a->count; i++) {
        u64 take = (u64)(i < b->count ? b->limbs[i] : 0) + borrow;
        borrow = (u64)a->limbs[i] < take ? 1 : 0;
        a->limbs[i] = (u32)((u64)a->limbs[i] + (borrow << 32) - take);
    }
    while (a->count > 0 && a->limbs[a->count - 1] == 0) a->count--;
}

static void big_power_of_ten(Big *big, u32 power) {
    for (u32 i = 0; i < power; i++) big_multiply_add(big, 10, 0);
}

// A float literal, rounded to the nearest double, ties to even, with
// integers only: the digits D and the exponent E give D * 10^E = A / B, and a
// long division gives 54 to 55 bits of the quotient and a sticky remainder.
// The bits do not depend on the floats of the host, so clang and chibicc agree.
// Digits past 768 change no rounding beyond a nonzero sticky digit.
static bool float_literal(Text text, double *value) {
    u8 digits[770];
    u32 count = 0;
    i64 exponent = 0;
    bool ok = true;
    bool point = false;
    bool any = false;
    bool dropped = false;
    u64 i = 0;
    for (; i < text.count && ok; i++) {
        u8 b = text.bytes[i];
        if (b == 'e' || b == 'E') break;
        if (b == '_') {
            // A separator between digits.
        } else if (b == '.') {
            if (point) ok = false;
            point = true;
        } else if (b < '0' || b > '9') {
            ok = false;
        } else {
            any = true;
            if (count == 0 && b == '0') {
                if (point) exponent--;
            } else if (count < 768) {
                digits[count++] = (u8)(b - '0');
                if (point) exponent--;
            } else {
                if (b != '0') dropped = true;
                if (!point) exponent++;
            }
        }
    }
    if (ok && i < text.count) {
        i++;
        bool negative = false;
        if (i < text.count && (text.bytes[i] == '+' || text.bytes[i] == '-')) {
            negative = text.bytes[i] == '-';
            i++;
        }
        i64 e = 0;
        bool exponent_digits = false;
        for (; i < text.count && ok; i++) {
            u8 b = text.bytes[i];
            if (b < '0' || b > '9') ok = false;
            else if (e < 100000) e = e * 10 + (b - '0');
            exponent_digits = true;
        }
        if (!exponent_digits) ok = false;
        exponent += negative ? -e : e;
    }
    if (dropped) {
        digits[count++] = 1;
        exponent--;
    }
    u64 bits = 0;
    if (!ok || !any) {
        ok = false;
    } else if (count == 0 || (i64)count + exponent < -324) {
        // Zero, or below half of the least subnormal.
        bits = 0;
    } else if ((i64)count - 1 + exponent > 308) {
        // Past the greatest double.
        ok = false;
    } else {
        Big a = {{0}, 0};
        Big b = {{0}, 0};
        b.limbs[0] = 1;
        b.count = 1;
        for (u32 d = 0; d < count; d++) big_multiply_add(&a, 10, digits[d]);
        if (exponent >= 0) big_power_of_ten(&a, (u32)exponent);
        else big_power_of_ten(&b, (u32)-exponent);
        // A / B * 2^k has 54 or 55 bits before the point.
        i64 k = 54 + (i64)big_bit_length(&b) - (i64)big_bit_length(&a);
        if (k > 0) big_shift_left(&a, (u32)k);
        else big_shift_left(&b, (u32)-k);
        big_shift_left(&b, 55);
        u64 quotient = 0;
        for (i32 bit = 55; bit >= 0; bit--) {
            if (big_compare(&a, &b) >= 0) {
                big_subtract(&a, &b);
                quotient |= (u64)1 << bit;
            }
            big_shift_right_one(&b);
        }
        bool sticky = a.count != 0;
        u32 length = 0;
        for (u64 q = quotient; q != 0; q >>= 1) length++;
        // The value is quotient * 2^-k; keep 53 bits, or fewer below the normal range.
        i64 shift = (i64)length - 53;
        if (k - 1074 > shift) shift = k - 1074;
        u64 mantissa = 0;
        if (shift <= 56) {
            u64 rest = quotient & (((u64)1 << shift) - 1);
            u64 half = (u64)1 << (shift - 1);
            mantissa = quotient >> shift;
            if (rest > half || (rest == half && (sticky || (mantissa & 1) != 0))) mantissa++;
            if (mantissa == (u64)1 << 53) {
                mantissa >>= 1;
                shift++;
            }
        }
        if (mantissa >= (u64)1 << 52) {
            i64 biased = shift - k + 52 + 1023;
            if (biased >= 2047) ok = false;
            else bits = ((u64)biased << 52) | (mantissa - ((u64)1 << 52));
        } else {
            bits = mantissa;
        }
    }
    union {
        u64 bits;
        double value;
    } pun;
    pun.bits = bits;
    *value = pun.value;
    return ok;
}

// Writes the UTF-8 bytes of a code point.
static u32 utf8_encode(u32 code_point, u8 *out) {
    u32 result = 0;
    if (code_point < 0x80) {
        out[0] = (u8)code_point;
        result = 1;
    } else if (code_point < 0x800) {
        out[0] = (u8)(0xC0 | (code_point >> 6));
        out[1] = (u8)(0x80 | (code_point & 0x3F));
        result = 2;
    } else if (code_point < 0x10000) {
        out[0] = (u8)(0xE0 | (code_point >> 12));
        out[1] = (u8)(0x80 | ((code_point >> 6) & 0x3F));
        out[2] = (u8)(0x80 | (code_point & 0x3F));
        result = 3;
    } else {
        out[0] = (u8)(0xF0 | (code_point >> 18));
        out[1] = (u8)(0x80 | ((code_point >> 12) & 0x3F));
        out[2] = (u8)(0x80 | ((code_point >> 6) & 0x3F));
        out[3] = (u8)(0x80 | (code_point & 0x3F));
        result = 4;
    }
    return result;
}

// The bytes of a quoted string or rune, with its escapes. The output has room
// for the count of bytes of the text.
static bool unescape(Text text, u8 *out, u64 *count) {
    bool ok = true;
    u64 n = 0;
    bool raw = text.bytes[0] == '`';
    for (u64 i = 1; i + 1 < text.count && ok; i++) {
        u8 b = text.bytes[i];
        if (b != '\\' || raw) {
            out[n++] = b;
        } else {
            i++;
            u8 e = text.bytes[i];
            switch (e) {
            case 'n': out[n++] = '\n'; break;
            case 't': out[n++] = '\t'; break;
            case 'r': out[n++] = '\r'; break;
            case '0': out[n++] = 0; break;
            case 'a': out[n++] = 7; break;
            case 'b': out[n++] = 8; break;
            case 'f': out[n++] = 12; break;
            case 'v': out[n++] = 11; break;
            case 'e': out[n++] = 27; break;
            case '\\': out[n++] = '\\'; break;
            case '\'': out[n++] = '\''; break;
            case '"': out[n++] = '"'; break;
            case 'x':
            case 'u':
            case 'U': {
                u32 digits = e == 'x' ? 2 : e == 'u' ? 4 : 8;
                u32 value = 0;
                for (u32 k = 0; k < digits && ok; k++) {
                    u32 d;
                    if (i + 1 + k + 1 >= text.count || !digit_value(text.bytes[i + 1 + k], 16, &d)) ok = false;
                    else value = value * 16 + d;
                }
                i += digits;
                if (e == 'x') out[n++] = (u8)value;
                else if (value > 0x10FFFF) ok = false;
                else n += utf8_encode(value, out + n);
                break;
            }
            default: ok = false; break;
            }
        }
    }
    *count = n;
    return ok;
}

// The code point of the first UTF-8 sequence, and its length.
static u32 utf8_decode(const u8 *bytes, u64 count, u32 *length) {
    u32 result = 0xFFFD;
    *length = 1;
    if (count > 0) {
        u8 b = bytes[0];
        if (b < 0x80) result = b;
        else if ((b & 0xE0) == 0xC0 && count >= 2) { result = ((u32)(b & 0x1F) << 6) | (bytes[1] & 0x3F); *length = 2; }
        else if ((b & 0xF0) == 0xE0 && count >= 3) { result = ((u32)(b & 0x0F) << 12) | ((u32)(bytes[1] & 0x3F) << 6) | (bytes[2] & 0x3F); *length = 3; }
        else if ((b & 0xF8) == 0xF0 && count >= 4) { result = ((u32)(b & 0x07) << 18) | ((u32)(bytes[1] & 0x3F) << 12) | ((u32)(bytes[2] & 0x3F) << 6) | (bytes[3] & 0x3F); *length = 4; }
    }
    return result;
}

static Operand check_literal(Checker *c, u32 node) {
    Source *s = c->source;
    Text text = token_text(s, s->node_tokens[node]);
    Operand result = invalid();
    switch ((Node_Kind)s->node_kinds[node]) {
    case NODE_INTEGER: {
        Int128 value;
        if (integer_literal(text, &value)) result = constant_operand(TYPE_UNTYPED_INTEGER, constant_integer(c, value));
        else error_at(c, node, "this integer literal is not valid, or it does not fit in 128 bits");
        break;
    }
    case NODE_FLOAT: {
        double value;
        if (float_literal(text, &value)) result = constant_operand(TYPE_UNTYPED_FLOAT, constant_float(c, value));
        else error_at(c, node, "this float literal is not valid, or it is past the greatest f64");
        break;
    }
    case NODE_STRING: {
        u8 *bytes = arena_push(c->arena, text.count, 1);
        u64 count;
        if (unescape(text, bytes, &count)) result = constant_operand(TYPE_UNTYPED_STRING, constant_string(c, (Text){bytes, count}));
        else error_at(c, node, "this string has an escape that is not valid");
        break;
    }
    case NODE_RUNE: {
        u8 bytes[16];
        u64 count = 0;
        u32 length = 0;
        if (text.count > 16 || !unescape(text, bytes, &count)) {
            error_at(c, node, "this rune is not valid");
        } else {
            u32 code_point = utf8_decode(bytes, count, &length);
            if (count == 0 || length != count) error_at(c, node, "a rune holds one code point");
            else result = constant_operand(TYPE_UNTYPED_RUNE, constant_integer(c, int128_from_u64(code_point)));
        }
        break;
    }
    default:
        break;
    }
    return result;
}

// The constant fits in the type: a range of integers, a float, a boolean.
static bool representable(Checker *c, u32 constant, u32 type, u32 *converted) {
    Types *types = c->types;
    Constants *k = &c->program->constants;
    Type_Kind kind = (Type_Kind)types->kinds[type];
    Constant_Kind constant_kind = (Constant_Kind)k->kinds[constant];
    bool result = false;
    *converted = constant;
    if (kind == KIND_INTEGER || kind == KIND_ENUM || kind == KIND_UNTYPED_INTEGER || kind == KIND_UNTYPED_RUNE) {
        Int128 value = int128_from_u64(0);
        bool integral = false;
        if (constant_kind == CONSTANT_INTEGER) {
            value = k->integers[constant];
            integral = true;
        } else if (constant_kind == CONSTANT_FLOAT) {
            double f = k->floats[constant];
            if (f == (double)(i64)f && f > -9.2e18 && f < 9.2e18) {
                value = int128_from_i64((i64)f);
                integral = true;
                *converted = constant_integer(c, value);
            }
        }
        if (integral) {
            if (kind == KIND_UNTYPED_INTEGER || kind == KIND_UNTYPED_RUNE) {
                result = true;
            } else {
                u32 bits = (u32)types->sizes[type] * 8;
                bool is_signed = (types->flags[type] & TYPE_FLAG_SIGNED) != 0;
                result = int128_equal(int128_truncate(value, bits, is_signed), value);
                // An unsigned type of 128 bits holds the values that a signed
                // Int128 reads as negative only when the literal was not negative.
                if (!is_signed && bits == 128) result = true;
            }
        }
    } else if (kind == KIND_FLOAT || kind == KIND_UNTYPED_FLOAT) {
        if (constant_kind == CONSTANT_FLOAT) {
            result = true;
            if (types->sizes[type] == 4) *converted = constant_float(c, (double)(float)k->floats[constant]);
        } else if (constant_kind == CONSTANT_INTEGER) {
            Int128 v = k->integers[constant];
            double f = int128_is_negative(v) ? -(double)int128_negate(v).low : (double)v.low;
            if (v.high == 0 || v.high == ~(u64)0) {
                *converted = constant_float(c, types->sizes[type] == 4 ? (double)(float)f : f);
                result = true;
            }
        }
    } else if (kind == KIND_BOOLEAN || kind == KIND_UNTYPED_BOOLEAN) {
        result = constant_kind == CONSTANT_BOOLEAN;
    } else if (kind == KIND_STRING || kind == KIND_CSTRING || kind == KIND_UNTYPED_STRING) {
        result = constant_kind == CONSTANT_STRING;
    }
    return result;
}

// A type as a value of typeid: a constant, the index of the type + 1, which
// the order of the check fixes, so it is the same at each compile.
static Operand typeid_operand(Checker *c, u32 type) {
    Operand result = {MODE_CONSTANT, TYPE_TYPEID, constant_integer(c, int128_from_u64((u64)type + 1))};
    return result;
}

// The values that an integer type holds, after a constant that does not fit.
static void integer_range_note(Checker *c, u32 type) {
    Types *types = c->types;
    u32 bits = (u32)types->sizes[type] * 8;
    Output *out = c->diagnostics;
    if (bits <= 64) {
        output_c(out, "    note: ");
        type_print(types, type, out);
        output_c(out, " holds ");
        if (type_is_signed(types, type)) {
            output_i64(out, (i64)((u64)-1 << (bits - 1)));
            output_c(out, " to ");
            output_u64(out, ((u64)1 << (bits - 1)) - 1);
        } else {
            output_c(out, "0 to ");
            output_u64(out, bits == 64 ? ~(u64)0 : ((u64)1 << bits) - 1);
        }
        output_c(out, "\n");
    }
}

static bool assignable(Checker *c, Operand operand, u32 type);
static u32 results_type(Checker *c, const u32 *results, u32 count);

u32 variable_type_default(Checker *c, u32 node, u32 type) {
    Source *s = c->source;
    bool load = type == TYPE_UNTYPED_STRING && s->node_kinds[node] == NODE_DIRECTIVE && text_equal(token_text(s, s->node_tokens[node]), TEXT("load"));
    u32 result = load ? type_slice(c->types, TYPE_U8) : type_default(c->types, type);
    return result;
}

bool convert_to(Checker *c, u32 node, Operand *operand, u32 type, const char *place) {
    Types *types = c->types;
    Program *program = c->program;
    bool result = true;
    bool polymorphic = operand->mode == MODE_PROCEDURE_GROUP && types->kinds[type] == KIND_PROCEDURE && node_names_entity(program, node) &&
                       program->entities.kinds[program->node_entities[node]] == ENTITY_PROCEDURE &&
                       (program->entities.flags[program->node_entities[node]] & (ENTITY_POLYMORPHIC | ENTITY_GROUP)) == ENTITY_POLYMORPHIC;
    if (polymorphic && c->speculative) {
        // The instance enters the shared table: on one thread.
        speculation_fail();
    } else if (polymorphic) {
        instantiate_procedure_value(c, node, program->node_entities[node], type, operand);
    }
    if (operand->mode == MODE_TYPE && type == TYPE_TYPEID) {
        *operand = typeid_operand(c, operand->type);
        record(c, node, *operand);
    }
    if (operand->mode == MODE_INVALID || type == TYPE_INVALID) {
        result = false;
    } else if (operand->mode == MODE_TYPE) {
        error_at(c, node, "expected a value, and this is a type");
        result = false;
    } else if (operand->mode == MODE_NO_VALUE) {
        error_at(c, node, "this call gives no value");
        result = false;
    } else if (operand->mode == MODE_BUILTIN) {
        error_at(c, node, "a built-in procedure is called, it is not a value");
        result = false;
    } else if (operand->type == type) {
        // Nothing to convert.
    } else if (type_is_untyped(types, operand->type)) {
        Type_Kind from = (Type_Kind)types->kinds[operand->type];
        Type_Kind to = (Type_Kind)types->kinds[type];
        if (from == KIND_UNTYPED_NIL) {
            result = to == KIND_POINTER || to == KIND_MULTI_POINTER || to == KIND_RAWPTR || to == KIND_PROCEDURE ||
                     to == KIND_CSTRING || to == KIND_SLICE || to == KIND_UNION || to == KIND_TYPEID ||
                     to == KIND_ANY || to == KIND_ENUM || to == KIND_BIT_SET;
            if (!result) error_with_type(c, node, "nil is not a value of the type", type);
        } else if (to == KIND_ANY) {
            u32 concrete = type_default(types, operand->type);
            if (operand->mode == MODE_CONSTANT) {
                u32 converted;
                if (representable(c, operand->constant, concrete, &converted)) {
                    operand->constant = converted;
                    operand->type = concrete;
                    record(c, node, *operand);
                    c->program->node_conversions[node] = type;
                    operand->type = type;
                    operand->mode = MODE_VALUE;
                } else {
                    error_with_type(c, node, "this constant is not a value of the type", concrete);
                    result = false;
                }
            } else {
                operand->type = concrete;
                record(c, node, *operand);
                c->program->node_conversions[node] = type;
                operand->type = type;
                operand->mode = MODE_VALUE;
            }
        } else if (operand->mode == MODE_CONSTANT && to == KIND_UNION) {
            // An untyped constant to a union: through the variant of its default type.
            u32 variant = type_default(types, operand->type);
            bool found = false;
            for (u32 i = 0; i < types->field_counts[type]; i++) {
                if (types->field_types[types->field_firsts[type] + i] == variant) found = true;
            }
            u32 converted;
            if (found && representable(c, operand->constant, variant, &converted)) {
                operand->constant = converted;
                operand->type = variant;
                record(c, node, *operand);
                c->program->node_conversions[node] = type;
                operand->type = type;
                operand->mode = MODE_VALUE;
            } else {
                error_with_type(c, node, "this constant is not a value of a variant of the union", type);
                result = false;
            }
        } else if (operand->mode == MODE_CONSTANT && (to == KIND_SIMD || to == KIND_ARRAY) && from != KIND_UNTYPED_STRING &&
                   (type_is_numeric(types, types->elements[type]) || type_is_boolean(types, types->elements[type])) &&
                   types->sizes[types->elements[type]] <= 8 && assignable(c, *operand, types->elements[type])) {
            // A constant to an array or a vector: each element takes it, as Odin.
            // The node keeps the constant of the element; the lowering fills the elements.
            u32 element = types->elements[type];
            Operand single = *operand;
            convert_to(c, node, &single, element, place);
            c->program->node_conversions[node] = type;
            operand->type = type;
            operand->mode = MODE_VALUE;
        } else if (operand->mode == MODE_CONSTANT && from == KIND_UNTYPED_STRING && to == KIND_SLICE && types->elements[type] == TYPE_U8 &&
                   c->source->node_kinds[node] == NODE_DIRECTIVE && text_equal(token_text(c->source, c->source->node_tokens[node]), TEXT("load"))) {
            // #load(name) in the place of a []u8: its bytes, as in Odin.
            operand->type = type;
        } else if (operand->mode == MODE_CONSTANT) {
            u32 converted;
            result = (from != KIND_UNTYPED_BOOLEAN || to == KIND_BOOLEAN || to == KIND_UNTYPED_BOOLEAN) &&
                     (from != KIND_UNTYPED_STRING || to == KIND_STRING || to == KIND_CSTRING) &&
                     (to != KIND_STRING || from == KIND_UNTYPED_STRING) &&
                     representable(c, operand->constant, type, &converted);
            if (result) {
                operand->constant = converted;
            } else {
                if (to == KIND_INTEGER && (from == KIND_UNTYPED_INTEGER || from == KIND_UNTYPED_RUNE)) {
                    error_with_type(c, node, "this constant does not fit in the type", type);
                    integer_range_note(c, type);
                }
                else error_with_type(c, node, "this constant is not a value of the type", type);
            }
        } else {
            // An untyped value that is not a constant: a comparison gives an untyped boolean.
            result = from == KIND_UNTYPED_BOOLEAN && to == KIND_BOOLEAN;
            if (!result) error_with_type(c, node, "this value is not of the type", type);
        }
    } else {
        Type_Kind from = (Type_Kind)types->kinds[operand->type];
        Type_Kind to = (Type_Kind)types->kinds[type];
        // The implicit conversions of Odin: a pointer to rawptr, a pointer and a
        // multi-pointer of one element to each other. Adding volatile is implicit;
        // stripping volatile requires an explicit cast or transmute.
        bool drops_volatile = ((types->flags[operand->type] & TYPE_FLAG_VOLATILE) != 0) &&
                              ((types->flags[type] & TYPE_FLAG_VOLATILE) == 0);
        bool same_element = types->elements[operand->type] == types->elements[type];
        bool using_subptr = from == KIND_POINTER && to == KIND_POINTER &&
                            type_struct_has_using_base(types, types->elements[operand->type], types->elements[type]);
        bool implicit = !drops_volatile && (
                        (from == KIND_POINTER && to == KIND_RAWPTR) ||
                        (from == KIND_POINTER && to == KIND_POINTER && (same_element || using_subptr)) ||
                        (from == KIND_MULTI_POINTER && to == KIND_MULTI_POINTER && same_element) ||
                        (from == KIND_POINTER && to == KIND_MULTI_POINTER && same_element) ||
                        (from == KIND_MULTI_POINTER && to == KIND_POINTER && same_element) ||
                        (from == KIND_MULTI_POINTER && to == KIND_RAWPTR));
        // Two procedure types that differ only in names and default values.
        if (from == KIND_PROCEDURE && to == KIND_PROCEDURE && types->field_counts[operand->type] == types->field_counts[type] &&
            types->result_counts[operand->type] == types->result_counts[type] && types->call_forms[operand->type] == types->call_forms[type] &&
            (types->flags[operand->type] & (TYPE_FLAG_VARIADIC | TYPE_FLAG_DIVERGING)) == (types->flags[type] & (TYPE_FLAG_VARIADIC | TYPE_FLAG_DIVERGING))) {
            bool same = true;
            u32 count = types->field_counts[type] + types->result_counts[type];
            for (u32 i = 0; i < count; i++) {
                if (types->field_types[types->field_firsts[operand->type] + i] != types->field_types[types->field_firsts[type] + i]) same = false;
            }
            implicit = same;
        }
        if (to == KIND_ANY && !drops_volatile) {
            implicit = true;
        }
        if (to == KIND_UNION) {
            u32 first = types->field_firsts[type];
            for (u32 i = 0; i < types->field_counts[type]; i++) {
                if (types->field_types[first + i] == operand->type) implicit = true;
            }
        }
        // A constant of the type of the elements fills an array or a vector, as in Odin.
        bool fills = operand->mode == MODE_CONSTANT && (to == KIND_ARRAY || to == KIND_SIMD) && types->elements[type] == operand->type &&
                     types->sizes[operand->type] <= 8;
        if (fills) {
            c->program->node_conversions[node] = type;
            operand->type = type;
            operand->mode = MODE_VALUE;
        } else if (!implicit) {
            Output *out = c->diagnostics;
            error_with_type(c, node, place, operand->type);
            output_c(out, "    expected: ");
            type_print(types, type, out);
            output_c(out, "\n");
            result = false;
        } else {
            // The node keeps its own type; the lowering converts after it.
            if (to == KIND_ANY && operand->mode == MODE_VARIABLE) mark_address_taken(c, node);
            c->program->node_conversions[node] = type;
            operand->type = type;
            if (operand->mode == MODE_VARIABLE) operand->mode = MODE_VALUE;
        }
    }
    if (result && c->program->node_conversions[node] != type) {
        operand->type = type;
        record(c, node, *operand);
    }
    return result;
}

Operand check_value_of_type(Checker *c, u32 node, u32 type, const char *place) {
    Operand result = check_expression(c, node, type);
    if (!convert_to(c, node, &result, type, place)) result = invalid();
    return result;
}

// The type that two operands of a binary operator share, after the
// conversion of an untyped one to the type of the other.
static bool unify(Checker *c, u32 left_node, Operand *left, u32 right_node, Operand *right) {
    Types *types = c->types;
    bool result = true;
    bool left_untyped = type_is_untyped(types, left->type);
    bool right_untyped = type_is_untyped(types, right->type);
    if (left->type == right->type) {
        // Nothing to do.
    } else if (left_untyped && !right_untyped) {
        result = convert_to(c, left_node, left, right->type, "the left operand has another type than the right one");
    } else if (right_untyped && !left_untyped) {
        result = convert_to(c, right_node, right, left->type, "the right operand has another type than the left one");
    } else if (left_untyped && right_untyped) {
        // Two untyped constants: the larger kind wins (integer < rune < float).
        Type_Kind a = (Type_Kind)types->kinds[left->type];
        Type_Kind b = (Type_Kind)types->kinds[right->type];
        u32 to = a == KIND_UNTYPED_FLOAT || b == KIND_UNTYPED_FLOAT ? TYPE_UNTYPED_FLOAT
               : a == KIND_UNTYPED_RUNE || b == KIND_UNTYPED_RUNE ? TYPE_UNTYPED_RUNE : left->type;
        if (left->type != to) result = convert_to(c, left_node, left, to, "the operands have two types");
        if (result && right->type != to) result = convert_to(c, right_node, right, to, "the operands have two types");
    } else {
        Output *out = c->diagnostics;
        error_with_type(c, right_node, "the operands have two types; the right one is", right->type);
        output_c(out, "    left: ");
        type_print(types, left->type, out);
        output_c(out, "\n");
        result = false;
    }
    return result;
}

static bool is_nil_node(Checker *c, u32 node) {
    bool result = node_names_entity(c->program, node) && c->program->entities.kinds[c->program->node_entities[node]] == ENTITY_NIL;
    return result;
}

// Marks the root variable entity whose own storage holds node as address-taken
// (stripping field selectors, fixed-array/vector indexes, non-pointer union
// assertions and parentheses).
void mark_address_taken(Checker *c, u32 node) {
    Source *s = c->source;
    Types *types = c->types;
    Program *program = c->program;
    u32 place = node;
    bool more = true;
    while (more) {
        Node_Kind kind = (Node_Kind)s->node_kinds[place];
        if (kind == NODE_TYPE_ASSERTION || kind == NODE_SELECTOR) {
            u32 inner = s->node_a[place];
            u32 inner_type = program->node_types[inner];
            if (inner_type != TYPE_INVALID && types->kinds[inner_type] == KIND_POINTER) {
                place = 0;
                more = false;
            } else {
                place = inner;
            }
        } else if (kind == NODE_INDEX) {
            u32 inner = s->node_a[place];
            u32 inner_type = program->node_types[inner];
            Type_Kind inner_kind = inner_type != TYPE_INVALID ? (Type_Kind)types->kinds[inner_type] : KIND_INVALID;
            bool in_place = inner_kind == KIND_ARRAY || inner_kind == KIND_SIMD || (inner_kind == KIND_SOA && types->counts[inner_type] != 0);
            if (!in_place) {
                place = 0;
                more = false;
            } else {
                place = inner;
            }
        } else {
            more = false;
        }
    }
    if (place != 0 && node_names_entity(program, place)) {
        u32 entity = program->node_entities[place];
        Entities *taken = &program->entities;
        if (entity != 0 && c->speculative && !entity_owned(c, entity) && !(taken->flags[entity] & ENTITY_ADDRESS_TAKEN)) speculation_fail();
        else if (entity != 0 && !(taken->flags[entity] & ENTITY_ADDRESS_TAKEN)) taken->flags[entity] |= ENTITY_ADDRESS_TAKEN;
    }
}

static bool is_comparison(Token_Kind kind) {
    return kind == TOKEN_EQUAL_EQUAL || kind == TOKEN_NOT_EQUAL || kind == TOKEN_LESS || kind == TOKEN_GREATER ||
           kind == TOKEN_LESS_EQUAL || kind == TOKEN_GREATER_EQUAL;
}

// The fold of an integer operator on two constants of the type.
static bool fold_integer(Checker *c, u32 node, Token_Kind op, Int128 x, Int128 y, u32 type, Int128 *value) {
    Types *types = c->types;
    bool is_signed = type_is_signed(types, type);
    bool untyped = type_is_untyped(types, type);
    bool ok = true;
    Int128 r = int128_from_u64(0);
    switch (op) {
    case TOKEN_PLUS: r = int128_add(x, y); break;
    case TOKEN_MINUS: r = int128_subtract(x, y); break;
    case TOKEN_STAR:
        if (untyped && int128_multiply_overflows(x, y)) {
            error_at(c, node, "this product of constants does not fit in 128 bits");
            ok = false;
        }
        r = int128_multiply(x, y);
        break;
    case TOKEN_SLASH:
    case TOKEN_PERCENT:
    case TOKEN_PERCENT_PERCENT:
        if (int128_equal(y, int128_from_u64(0))) {
            error_at(c, node, "a division of constants by zero");
            ok = false;
        } else {
            Int128 rest;
            Int128 quotient = int128_divide(x, y, is_signed, &rest);
            r = op == TOKEN_SLASH ? quotient : rest;
            // %% takes the sign of the divisor.
            if (op == TOKEN_PERCENT_PERCENT && !int128_equal(rest, int128_from_u64(0)) && is_signed &&
                int128_is_negative(rest) != int128_is_negative(y)) {
                r = int128_add(rest, y);
            }
        }
        break;
    case TOKEN_AND: r = int128_and(x, y); break;
    case TOKEN_OR: r = int128_or(x, y); break;
    case TOKEN_TILDE: r = int128_xor(x, y); break;
    case TOKEN_AND_NOT: r = int128_and(x, int128_not(y)); break;
    default: ok = false; break;
    }
    if (ok && !untyped) r = int128_truncate(r, (u32)types->sizes[type] * 8, is_signed);
    *value = r;
    return ok;
}

// A type whose values compare with ==: the scalars, strings, records,
// arrays, and tagged unions whose variants are comparable.
static bool equality_type(Types *types, u32 type) {
    Type_Kind kind = (Type_Kind)types->kinds[type];
    bool result = false;
    switch (kind) {
    case KIND_INTEGER: case KIND_FLOAT: case KIND_BOOLEAN: case KIND_ENUM: case KIND_POINTER: case KIND_MULTI_POINTER:
    case KIND_RAWPTR: case KIND_STRING: case KIND_CSTRING: case KIND_TYPEID: case KIND_PROCEDURE: case KIND_BIT_SET:
        result = true;
        break;
    case KIND_ARRAY:
        result = equality_type(types, types->elements[type]);
        break;
    case KIND_STRUCT:
        result = !(types->flags[type] & TYPE_FLAG_RAW_UNION);
        for (u32 i = 0; i < types->field_counts[type] && result; i++) result = equality_type(types, types->field_types[types->field_firsts[type] + i]);
        break;
    case KIND_UNION:
        result = true;
        for (u32 i = 0; i < types->field_counts[type] && result; i++) result = equality_type(types, types->field_types[types->field_firsts[type] + i]);
        break;
    default:
        break;
    }
    return result;
}

// An operand whose type comes only from its place: .Name, and a compound
// literal with no type.
static bool needs_place_type(Source *s, u32 node) {
    Node_Kind kind = (Node_Kind)s->node_kinds[node];
    return kind == NODE_IMPLICIT_SELECTOR || (kind == NODE_COMPOUND && s->node_a[node] == 0);
}

static Operand check_binary(Checker *c, u32 node, u32 expected) {
    Source *s = c->source;
    Types *types = c->types;
    Constants *k = &c->program->constants;
    Token_Kind op = (Token_Kind)s->token_kinds[s->node_tokens[node]];
    u32 left_node = s->node_a[node];
    u32 right_node = s->node_b[node];
    Operand result = invalid();
    bool comparison = is_comparison(op);
    bool shift = op == TOKEN_SHIFT_LEFT || op == TOKEN_SHIFT_RIGHT;
    bool logical = op == TOKEN_AND_AND || op == TOKEN_OR_OR;
    bool checked_op = op == TOKEN_PLUS_QUESTION || op == TOKEN_MINUS_QUESTION || op == TOKEN_STAR_QUESTION;
    // An untyped operand takes the expected type through an arithmetic operator.
    u32 hint = comparison || logical || checked_op ? TYPE_INVALID : expected;
    bool membership = op == TOKEN_IN || op == TOKEN_NOT_IN;
    Operand left;
    Operand right;
    if (membership) {
        // The set first: .Name on the left takes its type from it.
        right = check_expression(c, right_node, TYPE_INVALID);
        u32 element = right.mode != MODE_INVALID && types->kinds[right.type] == KIND_BIT_SET ? types->elements[right.type] : TYPE_INVALID;
        left = check_expression(c, left_node, element);
    } else if (!shift && needs_place_type(s, left_node) && !needs_place_type(s, right_node)) {
        // .Name or {...} on the left takes its type from the right: x == {} and {} == x.
        right = check_expression(c, right_node, hint);
        left = check_expression(c, left_node, right.mode != MODE_INVALID && !type_is_untyped(types, right.type) ? right.type : hint);
    } else {
        left = check_expression(c, left_node, hint);
        right = check_expression(c, right_node, shift ? TYPE_INVALID : (left.mode != MODE_INVALID && !type_is_untyped(types, left.type) ? left.type : hint));
    }
    if (left.mode == MODE_INVALID || right.mode == MODE_INVALID) {
        // A diagnostic exists.
    } else if (comparison && (left.mode == MODE_TYPE || right.mode == MODE_TYPE) &&
               (left.mode == MODE_TYPE || left.type == TYPE_TYPEID) && (right.mode == MODE_TYPE || right.type == TYPE_TYPEID)) {
        // t == int: a type compares as its typeid.
        if (left.mode == MODE_TYPE) left = typeid_operand(c, left.type);
        if (right.mode == MODE_TYPE) right = typeid_operand(c, right.type);
        record(c, left_node, left);
        record(c, right_node, right);
        if (left.mode == MODE_CONSTANT && right.mode == MODE_CONSTANT) {
            bool same = int128_equal(k->integers[left.constant], k->integers[right.constant]);
            if (op == TOKEN_EQUAL_EQUAL || op == TOKEN_NOT_EQUAL) result = constant_operand(TYPE_UNTYPED_BOOLEAN, constant_boolean(c, (op == TOKEN_EQUAL_EQUAL) == same));
            else error_at(c, node, "typeids compare with == and != only");
        } else if (op == TOKEN_EQUAL_EQUAL || op == TOKEN_NOT_EQUAL) {
            result = value_operand(TYPE_UNTYPED_BOOLEAN);
        } else {
            error_at(c, node, "typeids compare with == and != only");
        }
    } else if (left.mode == MODE_TYPE || right.mode == MODE_TYPE) {
        error_at(c, node, "an operator takes values, not types");
    } else if (types->kinds[left.type] == KIND_SIMD || types->kinds[right.type] == KIND_SIMD) {
        // Vectors: the operator works on each lane, on two vectors of one type.
        // An untyped constant on one side goes to each lane, as in Odin.
        if (types->kinds[left.type] != KIND_SIMD && type_is_untyped(types, left.type)) convert_to(c, left_node, &left, right.type, "the value has the type");
        if (types->kinds[right.type] != KIND_SIMD && type_is_untyped(types, right.type) && !shift) convert_to(c, right_node, &right, left.type, "the value has the type");
        u32 type = left.type;
        u32 element = types->elements[type];
        bool is_integer = type_is_integer(types, element);
        bool numeric = op == TOKEN_PLUS || op == TOKEN_MINUS || op == TOKEN_STAR || op == TOKEN_SLASH;
        bool saturating = op == TOKEN_PLUS_BAR || op == TOKEN_MINUS_BAR || op == TOKEN_STAR_BAR;
        bool integer_only = op == TOKEN_PERCENT || op == TOKEN_PERCENT_PERCENT || op == TOKEN_AND || op == TOKEN_OR || op == TOKEN_TILDE ||
                            op == TOKEN_AND_NOT || shift || saturating;
        if (left.type != right.type) {
            error_with_type(c, node, "an operator on vectors takes two vectors of one type, and the left one is", left.type);
        } else if (comparison) {
            if (!is_integer && !type_is_float(types, element) && !type_is_boolean(types, element)) {
                error_with_type(c, node, "this comparison does not take vectors of the type", type);
            } else if (type_is_boolean(types, element) && op != TOKEN_EQUAL_EQUAL && op != TOKEN_NOT_EQUAL) {
                error_with_type(c, node, "this comparison does not take boolean vectors", type);
            } else {
                result = value_operand(type_simd(types, TYPE_BOOL, types->counts[type]));
            }
        } else if (!(numeric && (is_integer || type_is_float(types, element))) && !(integer_only && is_integer)) {
            error_with_type(c, node, "this operator does not take vectors of the type", type);
        } else {
            result = value_operand(type);
        }
    } else if (shift) {
        if (!type_is_integer(types, left.type)) {
            error_with_type(c, left_node, "a shift takes an integer, not", left.type);
        } else if (!type_is_integer(types, right.type) || (type_is_signed(types, right.type) && !type_is_untyped(types, right.type))) {
            error_with_type(c, right_node, "the count of a shift is an unsigned integer, not", right.type);
        } else if (right.mode == MODE_CONSTANT && int128_is_negative(k->integers[right.constant])) {
            error_at(c, right_node, "the count of a shift is 0 or more");
        } else {
            if (type_is_untyped(types, right.type)) convert_to(c, right_node, &right, TYPE_UINT, "the count of a shift");
            if (type_is_untyped(types, left.type) && right.mode != MODE_CONSTANT) {
                u32 to = expected != TYPE_INVALID && type_is_integer(types, expected) ? expected : TYPE_INT;
                convert_to(c, left_node, &left, to, "the value of the shift");
            }
            if (left.mode == MODE_CONSTANT && right.mode == MODE_CONSTANT) {
                Int128 count = k->integers[right.constant];
                Int128 x = k->integers[left.constant];
                u32 bits = type_is_untyped(types, left.type) ? 128 : (u32)types->sizes[left.type] * 8;
                bool is_signed = type_is_signed(types, left.type);
                Int128 r = int128_from_u64(0);
                if (count.high == 0 && count.low < bits) {
                    r = op == TOKEN_SHIFT_LEFT ? int128_shift_left(x, (u32)count.low) : int128_shift_right(x, (u32)count.low, is_signed);
                } else if (op == TOKEN_SHIFT_RIGHT && is_signed && int128_is_negative(x)) {
                    r = int128_from_i64(-1);
                }
                if (bits < 128) r = int128_truncate(r, bits, is_signed);
                result = constant_operand(left.type, constant_integer(c, r));
            } else {
                result = value_operand(left.type);
            }
        }
    } else if (op == TOKEN_IN || op == TOKEN_NOT_IN) {
        // e in set: the right is a bit set, the left one of its values.
        u32 set = right.type;
        if (types->kinds[set] != KIND_BIT_SET) {
            error_with_type(c, right_node, "in takes a bit set on its right, not", set);
        } else if (convert_to(c, left_node, &left, types->elements[set], "the value has the type")) {
            if (left.mode == MODE_CONSTANT && right.mode == MODE_CONSTANT) {
                u64 bit = k->integers[left.constant].low - types->counts[set];
                Int128 shifted = int128_shift_right(k->integers[right.constant], (u32)bit, false);
                bool held = (shifted.low & 1) != 0;
                result = constant_operand(TYPE_UNTYPED_BOOLEAN, constant_boolean(c, op == TOKEN_IN ? held : !held));
            } else {
                result = value_operand(TYPE_UNTYPED_BOOLEAN);
            }
        }
    } else if (logical) {
        if (!type_is_boolean(types, left.type) || !type_is_boolean(types, right.type)) {
            error_at(c, node, "&& and || take booleans");
        } else if (unify(c, left_node, &left, right_node, &right)) {
            if (left.mode == MODE_CONSTANT && right.mode == MODE_CONSTANT) {
                bool x = k->integers[left.constant].low != 0;
                bool y = k->integers[right.constant].low != 0;
                result = constant_operand(left.type, constant_boolean(c, op == TOKEN_AND_AND ? (x && y) : (x || y)));
            } else {
                result = value_operand(left.type);
            }
        }
    } else if (!comparison && !logical && (types->kinds[left.type] == KIND_ARRAY || types->kinds[right.type] == KIND_ARRAY)) {
        // Arrays: the operator on each element; a number on one side goes to each.
        bool left_array = types->kinds[left.type] == KIND_ARRAY;
        u32 type = left_array ? left.type : right.type;
        u32 element = types->elements[type];
        bool is_integer = type_is_integer(types, element);
        bool numeric = op == TOKEN_PLUS || op == TOKEN_MINUS || op == TOKEN_STAR || op == TOKEN_SLASH;
        bool integer_only = op == TOKEN_PERCENT || op == TOKEN_PERCENT_PERCENT || op == TOKEN_AND || op == TOKEN_OR || op == TOKEN_TILDE || op == TOKEN_AND_NOT;
        bool ok = true;
        if (types->kinds[left.type] == KIND_ARRAY && types->kinds[right.type] == KIND_ARRAY) {
            if (left.type != right.type) {
                error_with_type(c, node, "an operator on arrays takes two arrays of one type, and the left one is", left.type);
                ok = false;
            }
        } else if (left_array) {
            ok = convert_to(c, right_node, &right, element, "the number has the type");
        } else {
            ok = convert_to(c, left_node, &left, element, "the number has the type");
        }
        if (!ok) {
            // A diagnostic exists.
        } else if (types->bases[type] != 0 || !((numeric && (is_integer || type_is_float(types, element))) || (integer_only && is_integer))) {
            error_with_type(c, node, "this operator does not take arrays of the type", type);
        } else {
            result = value_operand(type);
        }
    } else if (unify(c, left_node, &left, right_node, &right)) {
        u32 type = left.type;
        Type_Kind kind = (Type_Kind)types->kinds[type];
        bool both_constant = left.mode == MODE_CONSTANT && right.mode == MODE_CONSTANT;
        if (comparison) {
            bool ordered = op != TOKEN_EQUAL_EQUAL && op != TOKEN_NOT_EQUAL;
            bool union_nil = kind == KIND_UNION && !ordered && (is_nil_node(c, left_node) || is_nil_node(c, right_node));
            // A slice or any against nil, as Odin.
            bool slice_nil = (kind == KIND_SLICE || kind == KIND_ANY) && !ordered && (is_nil_node(c, left_node) || is_nil_node(c, right_node));
            bool comparable = union_nil || slice_nil || kind == KIND_INTEGER || kind == KIND_FLOAT || kind == KIND_BOOLEAN || kind == KIND_ENUM ||
                              kind == KIND_POINTER || kind == KIND_MULTI_POINTER || kind == KIND_RAWPTR || kind == KIND_STRING ||
                              kind == KIND_CSTRING || kind == KIND_TYPEID || kind == KIND_PROCEDURE || kind == KIND_BIT_SET ||
                              type_is_untyped(types, type);
            if (ordered && (kind == KIND_BOOLEAN || kind == KIND_UNTYPED_BOOLEAN || kind == KIND_PROCEDURE || kind == KIND_TYPEID || kind == KIND_UNTYPED_NIL)) {
                comparable = false;
            }
            // a <= b of bit sets: a is a subset of b, as in Odin; < is a strict subset.
            bool subset = ordered && kind == KIND_BIT_SET;
            // Records, arrays, and tagged unions compare with == and != value by value.
            bool aggregate = (kind == KIND_ARRAY || kind == KIND_STRUCT || (kind == KIND_UNION && !union_nil)) && !ordered && equality_type(types, type);
            if (aggregate) comparable = true;
            if (!comparable) {
                error_with_type(c, node, "this operator does not compare values of the type", type);
            } else if (aggregate) {
                result = value_operand(TYPE_UNTYPED_BOOLEAN);
            } else if (subset && both_constant) {
                Int128 x = k->integers[left.constant];
                Int128 y = k->integers[right.constant];
                bool equal = x.low == y.low && x.high == y.high;
                bool x_in_y = (x.low & ~y.low) == 0 && (x.high & ~y.high) == 0;
                bool y_in_x = (y.low & ~x.low) == 0 && (y.high & ~x.high) == 0;
                bool v = op == TOKEN_LESS_EQUAL ? x_in_y : op == TOKEN_GREATER_EQUAL ? y_in_x : op == TOKEN_LESS ? x_in_y && !equal : y_in_x && !equal;
                result = constant_operand(TYPE_UNTYPED_BOOLEAN, constant_boolean(c, v));
            } else if (both_constant && k->kinds[left.constant] != CONSTANT_STRING) {
                int order;
                if (k->kinds[left.constant] == CONSTANT_FLOAT) {
                    double x = k->floats[left.constant];
                    double y = k->floats[right.constant];
                    order = x < y ? -1 : x > y ? 1 : 0;
                } else {
                    order = int128_compare(k->integers[left.constant], k->integers[right.constant], type_is_signed(types, type));
                }
                bool v = op == TOKEN_EQUAL_EQUAL ? order == 0 : op == TOKEN_NOT_EQUAL ? order != 0 : op == TOKEN_LESS ? order < 0
                       : op == TOKEN_GREATER ? order > 0 : op == TOKEN_LESS_EQUAL ? order <= 0 : order >= 0;
                result = constant_operand(TYPE_UNTYPED_BOOLEAN, constant_boolean(c, v));
            } else if (both_constant) {
                Text x = k->strings[left.constant];
                Text y = k->strings[right.constant];
                u64 shorter = x.count < y.count ? x.count : y.count;
                int order = memcmp(x.bytes, y.bytes, shorter);
                if (order == 0) order = x.count < y.count ? -1 : x.count > y.count ? 1 : 0;
                bool v = op == TOKEN_EQUAL_EQUAL ? order == 0 : op == TOKEN_NOT_EQUAL ? order != 0 : op == TOKEN_LESS ? order < 0
                       : op == TOKEN_GREATER ? order > 0 : op == TOKEN_LESS_EQUAL ? order <= 0 : order >= 0;
                result = constant_operand(TYPE_UNTYPED_BOOLEAN, constant_boolean(c, v));
            } else {
                // A comparison of untyped constants with a value takes the default type.
                if (type_is_untyped(types, type)) {
                    u32 to = type_default(types, type);
                    convert_to(c, left_node, &left, to, "the operand");
                    convert_to(c, right_node, &right, to, "the operand");
                }
                result = value_operand(TYPE_UNTYPED_BOOLEAN);
            }
        } else if (op == TOKEN_PLUS && (kind == KIND_STRING || kind == KIND_UNTYPED_STRING)) {
            if (!both_constant) {
                error_at(c, node, "+ joins strings that are constants only: no construct of the language allocates");
            } else {
                Text x = k->strings[left.constant];
                Text y = k->strings[right.constant];
                u8 *bytes = arena_push(c->arena, x.count + y.count, 1);
                memcpy(bytes, x.bytes, x.count);
                memcpy(bytes + x.count, y.bytes, y.count);
                result = constant_operand(type, constant_string(c, (Text){bytes, x.count + y.count}));
            }
        } else if (op == TOKEN_PLUS_BAR || op == TOKEN_MINUS_BAR || op == TOKEN_STAR_BAR ||
                   op == TOKEN_PLUS_QUESTION || op == TOKEN_MINUS_QUESTION || op == TOKEN_STAR_QUESTION) {
            bool is_checked = op == TOKEN_PLUS_QUESTION || op == TOKEN_MINUS_QUESTION || op == TOKEN_STAR_QUESTION;
            if (!type_is_integer(types, type)) {
                error_with_type(c, node, "saturating and checked operators take integers, not", type);
            } else {
                if (type_is_untyped(types, type)) {
                    u32 to = type_default(types, type);
                    convert_to(c, left_node, &left, to, "the operand");
                    convert_to(c, right_node, &right, to, "the operand");
                    type = to;
                }
                if (types->sizes[type] > 8) {
                    error_with_type(c, node, "saturating and checked operators take integers up to 64 bits, not", type);
                } else if (is_checked) {
                    u32 pair_fields[2] = {type, TYPE_BOOL};
                    u32 proc_t = results_type(c, pair_fields, 2);
                    result = value_operand(type_tuple(types, types->field_firsts[proc_t], 2));
                } else if (both_constant && k->kinds[left.constant] == CONSTANT_INTEGER) {
                    u32 bits = (u32)types->sizes[type] * 8;
                    bool is_signed = type_is_signed(types, type);
                    Int128 a = k->integers[left.constant];
                    Int128 b = k->integers[right.constant];
                    Int128 lo = is_signed ? int128_negate(int128_shift_left(int128_from_u64(1), bits - 1)) : int128_from_u64(0);
                    Int128 hi = is_signed ? int128_subtract(int128_shift_left(int128_from_u64(1), bits - 1), int128_from_u64(1))
                                          : int128_truncate(int128_from_i64(-1), bits, false);
                    Int128 exact = op == TOKEN_PLUS_BAR ? int128_add(a, b) : op == TOKEN_MINUS_BAR ? int128_subtract(a, b) : int128_multiply(a, b);
                    Int128 clamped = exact;
                    if (!is_signed) {
                        if (op == TOKEN_MINUS_BAR && int128_compare(a, b, false) < 0) clamped = lo;
                        else if (int128_compare(exact, hi, false) > 0) clamped = hi;
                        else if (bits == 64 && exact.high != 0) clamped = hi;
                    } else {
                        if (int128_compare(exact, lo, true) < 0) clamped = lo;
                        else if (int128_compare(exact, hi, true) > 0) clamped = hi;
                    }
                    result = constant_operand(type, constant_integer(c, clamped));
                } else {
                    result = value_operand(type);
                }
            }
        } else {
            bool set_arithmetic = kind == KIND_BIT_SET && (op == TOKEN_PLUS || op == TOKEN_MINUS);
            if (set_arithmetic) op = op == TOKEN_PLUS ? TOKEN_OR : TOKEN_AND_NOT;
            bool arithmetic = op == TOKEN_PLUS || op == TOKEN_MINUS || op == TOKEN_STAR || op == TOKEN_SLASH;
            bool integer_only = op == TOKEN_PERCENT || op == TOKEN_PERCENT_PERCENT || op == TOKEN_AND || op == TOKEN_OR ||
                                op == TOKEN_TILDE || op == TOKEN_AND_NOT;
            bool is_integer = type_is_integer(types, type) || kind == KIND_ENUM;
            bool bitwise = op == TOKEN_AND || op == TOKEN_OR || op == TOKEN_TILDE || op == TOKEN_AND_NOT;
            bool allowed = (arithmetic && (is_integer || type_is_float(types, type))) || (integer_only && is_integer) ||
                           (bitwise && (kind == KIND_BIT_SET || kind == KIND_BOOLEAN));
            if (kind == KIND_ENUM && !bitwise) allowed = false;
            if (!allowed) {
                error_with_type(c, node, "this operator does not take values of the type", type);
            } else if (both_constant && k->kinds[left.constant] == CONSTANT_FLOAT) {
                double x = k->floats[left.constant];
                double y = k->floats[right.constant];
                double r = op == TOKEN_PLUS ? x + y : op == TOKEN_MINUS ? x - y : op == TOKEN_STAR ? x * y : x / y;
                if (types->sizes[type] == 4) r = (double)(float)r;
                result = constant_operand(type, constant_float(c, r));
            } else if (both_constant && k->kinds[left.constant] == CONSTANT_INTEGER) {
                Int128 r;
                if (fold_integer(c, node, op, k->integers[left.constant], k->integers[right.constant], type, &r)) {
                    result = constant_operand(type, constant_integer(c, r));
                }
            } else if (both_constant && k->kinds[left.constant] == CONSTANT_BOOLEAN) {
                bool x = k->integers[left.constant].low != 0;
                bool y = k->integers[right.constant].low != 0;
                bool r = op == TOKEN_AND ? (x && y) : op == TOKEN_OR ? (x || y) : op == TOKEN_TILDE ? x != y : (x && !y);
                result = constant_operand(type, constant_boolean(c, r));
            } else {
                if (type_is_untyped(types, type)) {
                    u32 to = type_default(types, type);
                    convert_to(c, left_node, &left, to, "the operand");
                    convert_to(c, right_node, &right, to, "the operand");
                    type = to;
                }
                if (right.mode == MODE_CONSTANT && (op == TOKEN_SLASH || op == TOKEN_PERCENT || op == TOKEN_PERCENT_PERCENT) &&
                    k->kinds[right.constant] == CONSTANT_INTEGER && int128_equal(k->integers[right.constant], int128_from_u64(0))) {
                    error_at(c, right_node, "a division by the constant zero");
                }
                result = value_operand(type);
            }
        }
    }
    record(c, node, result);
    return result;
}

static Operand check_unary(Checker *c, u32 node, u32 expected) {
    Source *s = c->source;
    Types *types = c->types;
    Constants *k = &c->program->constants;
    Token_Kind op = (Token_Kind)s->token_kinds[s->node_tokens[node]];
    u32 operand_node = s->node_a[node];
    Operand operand = check_expression(c, operand_node, expected);
    Operand result = invalid();
    if (operand.mode == MODE_INVALID) {
        // A diagnostic exists.
    } else if (operand.mode == MODE_TYPE) {
        error_at(c, node, "an operator takes a value, not a type");
    } else if ((types->kinds[operand.type] == KIND_SIMD || types->kinds[operand.type] == KIND_ARRAY) && (op == TOKEN_MINUS || op == TOKEN_TILDE || op == TOKEN_PLUS)) {
        u32 element = types->elements[operand.type];
        if (op == TOKEN_TILDE ? !type_is_integer(types, element) : !type_is_numeric(types, element)) error_with_type(c, node, "this operator does not take vectors of the type", operand.type);
        else result = value_operand(operand.type);
    } else if (op == TOKEN_NOT) {
        if (!type_is_boolean(types, operand.type)) {
            error_with_type(c, node, "! takes a boolean, not", operand.type);
        } else if (operand.mode == MODE_CONSTANT) {
            result = constant_operand(operand.type, constant_boolean(c, k->integers[operand.constant].low == 0));
        } else {
            result = value_operand(operand.type);
        }
    } else if (op == TOKEN_TILDE) {
        Type_Kind kind = (Type_Kind)types->kinds[operand.type];
        if (!type_is_integer(types, operand.type) && kind != KIND_BIT_SET) {
            error_with_type(c, node, "~ takes an integer or a bit set, not", operand.type);
        } else if (operand.mode == MODE_CONSTANT && type_is_untyped(types, operand.type)) {
            error_at(c, node, "~ of an untyped constant has no width: give the constant a type");
        } else if (operand.mode == MODE_CONSTANT) {
            Int128 r = int128_truncate(int128_not(k->integers[operand.constant]), (u32)types->sizes[operand.type] * 8, type_is_signed(types, operand.type));
            result = constant_operand(operand.type, constant_integer(c, r));
        } else {
            result = value_operand(operand.type);
        }
    } else {
        if (!type_is_numeric(types, operand.type)) {
            error_with_type(c, node, "this operator takes a number, not", operand.type);
        } else if (op == TOKEN_PLUS) {
            result = operand;
            if (result.mode == MODE_VARIABLE) result.mode = MODE_VALUE;
        } else if (operand.mode == MODE_CONSTANT && k->kinds[operand.constant] == CONSTANT_FLOAT) {
            result = constant_operand(operand.type, constant_float(c, -k->floats[operand.constant]));
        } else if (operand.mode == MODE_CONSTANT) {
            Int128 r = int128_negate(k->integers[operand.constant]);
            if (!type_is_untyped(types, operand.type)) r = int128_truncate(r, (u32)types->sizes[operand.type] * 8, type_is_signed(types, operand.type));
            result = constant_operand(operand.type, constant_integer(c, r));
        } else {
            result = value_operand(operand.type);
        }
    }
    record(c, node, result);
    return result;
}

static Operand check_name(Checker *c, u32 node) {
    Source *s = c->source;
    Text name = token_text(s, s->node_tokens[node]);
    Operand result = invalid();
    u32 enum_field = c->current_enum_type != TYPE_INVALID ? field_find(c->types, c->current_enum_type, name) : 0;
    u32 found = enum_field == 0 ? scope_lookup(c, name) : 0;
    if (enum_field != 0) {
        u32 constant = constant_integer(c, c->types->field_values[enum_field]);
        result = constant_operand(c->types->bases[c->current_enum_type], constant);
        record(c, node, result);
    } else if (c->current_enum_type != TYPE_INVALID && found != 0 && found == c->current_enum_entity) {
        result.mode = MODE_TYPE;
        result.type = c->current_enum_type;
        record(c, node, result);
    } else if (text_equal(name, TEXT("_"))) {
        error_at(c, node, "_ is no value: it only takes values in an assignment");
        record(c, node, result);
    } else if (found == 0 && c->waits_enabled && !c->speculative && c->unit_kind != UNIT_NONE) {
        // A later round of the build program may declare it.
        unit_wait(c, WAIT_NAME, c->current_file, name, node);
        record(c, node, result);
    } else if (found == 0) {
        error_at(c, node, "this name is not declared");
        suggest_name(c, name);
        record(c, node, result);
    } else {
        result = operand_of_entity(c, node, found - 1);
    }
    return result;
}

// What a name that names the entity is: its mode and type. The entity is
// resolved first when it is a declaration of a file.
Operand operand_of_entity(Checker *c, u32 node, u32 entity) {
    Entities *e = &c->program->entities;
    Operand result = invalid();
    {
        if (e->states[entity] != ENTITY_RESOLVED) resolve_entity(c, entity);
        c->program->node_entities[node] = entity;
        switch ((Entity_Kind)e->kinds[entity]) {
        case ENTITY_CONSTANT:
            // A constant aggregate reads as a value in the constant data.
            if (e->constants[entity] == 0) result = value_operand(e->types[entity]);
            else result = constant_operand(e->types[entity], e->constants[entity]);
            break;
        case ENTITY_TYPE:
            if (e->flags[entity] & ENTITY_POLYMORPHIC) result.mode = MODE_PROCEDURE_GROUP;
            else {
                result.mode = MODE_TYPE;
                result.type = e->types[entity];
            }
            break;
        case ENTITY_VARIABLE:
            if (!(e->flags[entity] & ENTITY_GLOBAL) && e->procedures[entity] != c->procedure) {
                error_at(c, node, "a procedure reads no variable of the procedure around it: formula has no closures");
            } else {
                result.mode = MODE_VARIABLE;
                result.type = e->types[entity];
            }
            break;
        case ENTITY_PROCEDURE:
            if (e->flags[entity] & (ENTITY_POLYMORPHIC | ENTITY_GROUP)) {
                // A polymorphic procedure is called, and the call makes its instance.
                result.mode = MODE_PROCEDURE_GROUP;
            } else {
                result = value_operand(e->types[entity]);
            }
            break;
        case ENTITY_BUILTIN: result.mode = MODE_BUILTIN; break;
        case ENTITY_NIL: result = value_operand(TYPE_UNTYPED_NIL); break;
        case ENTITY_LABEL: error_at(c, node, "a label is not a value"); break;
        case ENTITY_MODULE: error_at(c, node, "an import is no value: name a declaration of it, as module.name"); break;
        case ENTITY_NONE: break;
        }
        if (result.type == TYPE_INVALID && result.mode != MODE_BUILTIN && result.mode != MODE_INVALID && result.mode != MODE_PROCEDURE_GROUP && e->kinds[entity] != ENTITY_NIL) {
            result = invalid();
        }
    }
    record(c, node, result);
    return result;
}

// T(x) and cast(T)x: the explicit conversions of Odin.
static bool convertible(Checker *c, u32 from, u32 to) {
    Types *types = c->types;
    Type_Kind a = (Type_Kind)types->kinds[from];
    Type_Kind b = (Type_Kind)types->kinds[to];
    bool numeric_a = a == KIND_INTEGER || a == KIND_FLOAT || a == KIND_ENUM || a == KIND_UNTYPED_INTEGER || a == KIND_UNTYPED_FLOAT || a == KIND_UNTYPED_RUNE;
    bool numeric_b = b == KIND_INTEGER || b == KIND_FLOAT || b == KIND_ENUM;
    bool pointer_a = a == KIND_POINTER || a == KIND_MULTI_POINTER || a == KIND_RAWPTR || a == KIND_CSTRING || a == KIND_PROCEDURE;
    bool pointer_b = b == KIND_POINTER || b == KIND_MULTI_POINTER || b == KIND_RAWPTR || b == KIND_CSTRING || b == KIND_PROCEDURE;
    bool result = from == to || (numeric_a && numeric_b) || (pointer_a && pointer_b) ||
                  (pointer_a && (to == TYPE_UINTPTR)) || ((from == TYPE_UINTPTR) && pointer_b) ||
                  ((a == KIND_BOOLEAN || a == KIND_UNTYPED_BOOLEAN) && b == KIND_BOOLEAN) ||
                  // A boolean to an integer is 0 or 1, as Odin.
                  ((a == KIND_BOOLEAN || a == KIND_UNTYPED_BOOLEAN) && b == KIND_INTEGER) ||
                  (a == KIND_CSTRING && b == KIND_STRING) || (a == KIND_UNTYPED_STRING && (b == KIND_STRING || b == KIND_CSTRING)) ||
                  // A slice of bytes is a string: the same pointer and count.
                  (a == KIND_SLICE && types->elements[from] == TYPE_U8 && b == KIND_STRING);
    // A distinct type and the type it copies have one layout: a conversion keeps the bits.
    if (!result && a == b && types->sizes[from] == types->sizes[to] && types->elements[from] == types->elements[to] &&
        types->field_firsts[from] == types->field_firsts[to]) {
        result = true;
    }
    // Vectors of one count of lanes: each lane converts, as in Odin.
    if (!result && a == KIND_SIMD && b == KIND_SIMD && types->counts[from] == types->counts[to]) result = convertible(c, types->elements[from], types->elements[to]);
    return result;
}

static Operand check_conversion(Checker *c, u32 node, u32 type, u32 value_node, bool is_transmute) {
    Types *types = c->types;
    Constants *k = &c->program->constants;
    Operand value = check_expression(c, value_node, type);
    Operand result = invalid();
    if (value.mode == MODE_INVALID || type == TYPE_INVALID) {
        // A diagnostic exists.
    } else if (value.mode == MODE_TYPE) {
        error_at(c, value_node, "a conversion takes a value, not a type");
    } else if (is_transmute) {
        u64 from_size = type_is_untyped(types, value.type) ? types->sizes[type_default(types, value.type)] : types->sizes[value.type];
        if (type_is_untyped(types, value.type)) convert_to(c, value_node, &value, type_default(types, value.type), "the value");
        if (from_size != types->sizes[type]) error_with_type(c, node, "transmute keeps the size: the sizes differ, to", type);
        else result = value_operand(type);
    } else if (types->kinds[type] == KIND_ANY) {
        if (convert_to(c, value_node, &value, type, "the value of the conversion")) result = value_operand(type);
    } else if (types->kinds[type] == KIND_SIMD && types->kinds[value.type] != KIND_SIMD) {
        // A number to a vector: each lane takes it, as Odin.
        if (convert_to(c, value_node, &value, types->elements[type], "the lane has the type")) result = value_operand(type);
    } else if (value.mode == MODE_CONSTANT && types->kinds[value.type] == KIND_UNTYPED_BOOLEAN && types->kinds[type] == KIND_INTEGER) {
        // The constant of the boolean, 0 or 1, of the integer type.
        Int128 bit = k->integers[value.constant];
        convert_to(c, value_node, &value, TYPE_BOOL, "the value of the conversion");
        result = constant_operand(type, constant_integer(c, bit));
    } else if (types->kinds[value.type] == KIND_UNTYPED_BOOLEAN && types->kinds[type] == KIND_INTEGER) {
        // A comparison: a bool first, which the lowering extends.
        if (convert_to(c, value_node, &value, TYPE_BOOL, "the value of the conversion")) result = value_operand(type);
    } else if (value.mode == MODE_CONSTANT && type_is_untyped(types, value.type)) {
        if (convert_to(c, value_node, &value, type, "the value of the conversion")) result = constant_operand(type, value.constant);
    } else if (types->kinds[value.type] == KIND_UNTYPED_NIL) {
        // (^T)(nil): nil of each type that has it, as in Odin.
        if (convert_to(c, value_node, &value, type, "the value of the conversion")) result = value_operand(type);
    } else if (!convertible(c, value.type, type)) {
        error_with_type(c, node, "this value does not convert to the type", type);
    } else if (value.mode == MODE_CONSTANT && (k->kinds[value.constant] == CONSTANT_INTEGER || k->kinds[value.constant] == CONSTANT_BOOLEAN) &&
               ((type_is_numeric(types, type) && type_is_integer(types, type)) ||
                types->kinds[type] == KIND_POINTER || types->kinds[type] == KIND_MULTI_POINTER || types->kinds[type] == KIND_RAWPTR)) {
        Int128 r = int128_truncate(k->integers[value.constant], (u32)types->sizes[type] * 8, type_is_signed(types, type));
        result = constant_operand(type, constant_integer(c, r));
    } else {
        result = value_operand(type);
    }
    record(c, node, result);
    return result;
}

// The type that an atomic reaches through its pointer: an integer, a
// boolean, an enumeration or a pointer, of 1, 2, 4 or 8 bytes. A volatile
// access reaches a value of any type, as in Odin: a float, an array, a record.
static u32 atomic_target(Checker *c, u32 node, u32 pointer_node, bool any_type) {
    Types *types = c->types;
    Operand pointer = check_expression(c, pointer_node, TYPE_INVALID);
    u32 result = TYPE_INVALID;
    if (pointer.mode != MODE_INVALID) {
        u32 type = pointer.type;
        Type_Kind kind = (Type_Kind)types->kinds[type];
        if (kind != KIND_POINTER && kind != KIND_MULTI_POINTER) {
            error_with_type(c, pointer_node, "an atomic takes a pointer, not", type);
        } else {
            u32 element = types->elements[type];
            Type_Kind element_kind = (Type_Kind)types->kinds[element];
            u64 size = types->sizes[element];
            bool scalar = element_kind == KIND_INTEGER || element_kind == KIND_BOOLEAN || element_kind == KIND_ENUM || element_kind == KIND_POINTER ||
                          element_kind == KIND_MULTI_POINTER || element_kind == KIND_RAWPTR;
            if (any_type && element_kind != KIND_VOID && element_kind != KIND_INVALID) result = element;
            else if (!scalar || (size != 1 && size != 2 && size != 4 && size != 8)) error_with_type(c, node, "an atomic reaches an integer, a boolean, an enumeration or a pointer, not", element);
            else result = element;
        }
    }
    return result;
}

// The orders of an _explicit form: constants of Atomic_Memory_Order.
static void atomic_orders(Checker *c, u32 *items, u32 from, u32 count) {
    for (u32 i = from; i < count; i++) {
        Operand order = check_value_of_type(c, items[i], c->program->order_type, "the order has the type");
        if (order.mode != MODE_CONSTANT && order.mode != MODE_INVALID) error_at(c, items[i], "the order of an atomic is a constant");
    }
}

// A procedure type for a built-in with several results, so the lowering of
// a, b := built_in(...) finds them as for a call.
static u32 results_type(Checker *c, const u32 *results, u32 count) {
    Types *types = c->types;
    u32 first = type_fields_next(types);
    for (u32 i = 0; i < count; i++) type_field_add(types, (Text){NULL, 0}, results[i]);
    u32 result = type_procedure(types, first, 0, count, 0, CALL_FORM_DEFAULT);
    return result;
}

// The instructions of a kernel: the types of the arguments and of the
// results, in the registers of the instruction. A register is the first
// argument of x86_read_cr and its neighbours, a constant that the table
// leaves out of the count.
typedef struct X86_Intrinsic {
    Builtin builtin;
    const char *usage;
    u32 argument_count;
    u32 arguments[3];
    u32 result_count;
    u32 results[3];
} X86_Intrinsic;

// In the order of Builtin from BUILTIN_X86_FIRST.
static const X86_Intrinsic x86_intrinsics[] = {
    {BUILTIN_X86_IN_8, "x86_in_8 takes the port", 1, {TYPE_U16}, 1, {TYPE_U8}},
    {BUILTIN_X86_IN_16, "x86_in_16 takes the port", 1, {TYPE_U16}, 1, {TYPE_U16}},
    {BUILTIN_X86_IN_32, "x86_in_32 takes the port", 1, {TYPE_U16}, 1, {TYPE_U32}},
    {BUILTIN_X86_OUT_8, "x86_out_8 takes the port and the value", 2, {TYPE_U16, TYPE_U8}, 0, {0}},
    {BUILTIN_X86_OUT_16, "x86_out_16 takes the port and the value", 2, {TYPE_U16, TYPE_U16}, 0, {0}},
    {BUILTIN_X86_OUT_32, "x86_out_32 takes the port and the value", 2, {TYPE_U16, TYPE_U32}, 0, {0}},
    {BUILTIN_X86_RDMSR, "x86_rdmsr takes the number of the register", 1, {TYPE_U32}, 2, {TYPE_U32, TYPE_U32}},
    {BUILTIN_X86_WRMSR, "x86_wrmsr takes the number of the register, the low half and the high half", 3, {TYPE_U32, TYPE_U32, TYPE_U32}, 0, {0}},
    {BUILTIN_X86_XSETBV, "x86_xsetbv takes the number of the register, the low half and the high half", 3, {TYPE_U32, TYPE_U32, TYPE_U32}, 0, {0}},
    {BUILTIN_X86_READ_CR, "x86_read_cr takes the number of the control register", 0, {0}, 1, {TYPE_U64}},
    {BUILTIN_X86_WRITE_CR, "x86_write_cr takes the number of the control register and the value", 1, {TYPE_U64}, 0, {0}},
    {BUILTIN_X86_READ_DR, "x86_read_dr takes the number of the debug register", 0, {0}, 1, {TYPE_U64}},
    {BUILTIN_X86_WRITE_DR, "x86_write_dr takes the number of the debug register and the value", 1, {TYPE_U64}, 0, {0}},
    {BUILTIN_X86_CLI, "x86_cli takes no argument", 0, {0}, 0, {0}},
    {BUILTIN_X86_STI, "x86_sti takes no argument", 0, {0}, 0, {0}},
    {BUILTIN_X86_STAC, "x86_stac takes no argument", 0, {0}, 0, {0}},
    {BUILTIN_X86_CLAC, "x86_clac takes no argument", 0, {0}, 0, {0}},
    {BUILTIN_X86_INVLPG, "x86_invlpg takes the address", 1, {TYPE_RAWPTR}, 0, {0}},
    {BUILTIN_X86_CLFLUSH, "x86_clflush takes the address", 1, {TYPE_RAWPTR}, 0, {0}},
    {BUILTIN_X86_LIDT, "x86_lidt takes the address of the descriptor", 1, {TYPE_RAWPTR}, 0, {0}},
    {BUILTIN_X86_LTR, "x86_ltr takes the selector", 1, {TYPE_U16}, 0, {0}},
    {BUILTIN_X86_GS_LOAD, "x86_gs_load takes the offset", 1, {TYPE_UINTPTR}, 1, {TYPE_UINTPTR}},
    {BUILTIN_X86_DIV, "x86_div takes the low half, the high half and the divisor", 3, {TYPE_U64, TYPE_U64, TYPE_U64}, 2, {TYPE_U64, TYPE_U64}},
    {BUILTIN_X86_REP_MOVSB, "x86_rep_movsb takes the destination, the source and the count", 3, {TYPE_U64, TYPE_U64, TYPE_U64}, 3, {TYPE_U64, TYPE_U64, TYPE_U64}},
};

// The control registers that mov reaches in 64-bit mode, and the debug registers.
static bool x86_register_valid(Builtin builtin, u64 number) {
    bool control = builtin == BUILTIN_X86_READ_CR || builtin == BUILTIN_X86_WRITE_CR;
    bool result = control ? (number == 0 || number == 2 || number == 3 || number == 4 || number == 8)
                          : (number <= 3 || number == 6 || number == 7);
    return result;
}

static Operand check_x86(Checker *c, u32 node, Builtin builtin) {
    Source *s = c->source;
    u32 arguments = s->node_b[node];
    u32 count = list_count(s, arguments);
    u32 *items = list_items(s, arguments);
    Operand result = invalid();
    const X86_Intrinsic *intrinsic = &x86_intrinsics[builtin - BUILTIN_X86_FIRST];
    bool numbered = builtin == BUILTIN_X86_READ_CR || builtin == BUILTIN_X86_WRITE_CR || builtin == BUILTIN_X86_READ_DR || builtin == BUILTIN_X86_WRITE_DR;
    u32 first = numbered ? 1 : 0;
    if (count != first + intrinsic->argument_count) {
        error_at(c, node, intrinsic->usage);
    } else {
        bool valid = true;
        if (numbered) {
            Operand number = check_value_of_type(c, items[0], TYPE_U32, "the number of the register has the type");
            if (number.mode == MODE_INVALID) {
                valid = false;
            } else if (number.mode != MODE_CONSTANT) {
                error_at(c, items[0], "the number of the register is a constant");
                valid = false;
            } else if (!x86_register_valid(builtin, c->program->constants.integers[number.constant].low)) {
                bool control = builtin == BUILTIN_X86_READ_CR || builtin == BUILTIN_X86_WRITE_CR;
                error_at(c, items[0], control ? "a control register is 0, 2, 3, 4 or 8" : "a debug register is 0, 1, 2, 3, 6 or 7");
                valid = false;
            }
        }
        for (u32 i = 0; i < intrinsic->argument_count; i++) {
            if (check_value_of_type(c, items[first + i], intrinsic->arguments[i], "this argument has the type").mode == MODE_INVALID) valid = false;
        }
        if (!valid) {
            // The diagnostic is out.
        } else if (intrinsic->result_count == 0) {
            result = (Operand){MODE_NO_VALUE, TYPE_VOID, 0};
        } else if (intrinsic->result_count == 1) {
            result = value_operand(intrinsic->results[0]);
        } else {
            c->program->node_types[s->node_a[node]] = results_type(c, intrinsic->results, intrinsic->result_count);
            result = value_operand(type_tuple(c->types, c->types->field_firsts[c->program->node_types[s->node_a[node]]], intrinsic->result_count));
        }
    }
    return result;
}

static Operand check_intrinsic(Checker *c, u32 node, Builtin builtin) {
    Source *s = c->source;
    u32 arguments = s->node_b[node];
    u32 count = list_count(s, arguments);
    u32 *items = list_items(s, arguments);
    Operand result = invalid();
    switch (builtin) {
    case BUILTIN_ATOMIC_LOAD:
    case BUILTIN_VOLATILE_LOAD: {
        if (count < 1 || count > (builtin == BUILTIN_ATOMIC_LOAD ? 2u : 1u)) {
            error_at(c, node, "this load takes a pointer, and an order for the explicit form");
        } else {
            u32 type = atomic_target(c, node, items[0], builtin == BUILTIN_VOLATILE_LOAD);
            atomic_orders(c, items, 1, count);
            if (type != TYPE_INVALID) result = value_operand(type);
        }
        break;
    }
    case BUILTIN_ATOMIC_STORE:
    case BUILTIN_VOLATILE_STORE:
    case BUILTIN_ATOMIC_ADD:
    case BUILTIN_ATOMIC_SUBTRACT:
    case BUILTIN_ATOMIC_AND:
    case BUILTIN_ATOMIC_OR:
    case BUILTIN_ATOMIC_XOR:
    case BUILTIN_ATOMIC_NAND:
    case BUILTIN_ATOMIC_EXCHANGE: {
        u32 most = builtin == BUILTIN_VOLATILE_STORE ? 2 : 3;
        if (count < 2 || count > most) {
            error_at(c, node, "this atomic takes a pointer and a value, and an order for the explicit form");
        } else {
            u32 type = atomic_target(c, node, items[0], builtin == BUILTIN_VOLATILE_STORE);
            if (type != TYPE_INVALID) check_value_of_type(c, items[1], type, "the value has the type");
            atomic_orders(c, items, 2, count);
            bool stores = builtin == BUILTIN_ATOMIC_STORE || builtin == BUILTIN_VOLATILE_STORE;
            bool arithmetic = builtin != BUILTIN_ATOMIC_EXCHANGE && !stores;
            if (type != TYPE_INVALID && arithmetic && c->types->kinds[type] != KIND_INTEGER) {
                error_with_type(c, node, "this atomic changes an integer, not", type);
            } else if (type != TYPE_INVALID) {
                result = stores ? (Operand){MODE_NO_VALUE, TYPE_VOID, 0} : value_operand(type);
            }
        }
        break;
    }
    case BUILTIN_ATOMIC_CAS: {
        if (count < 3 || count > 5) {
            error_at(c, node, "a compare and exchange takes a pointer, the expected value and the new value, and two orders for the explicit form");
        } else {
            u32 type = atomic_target(c, node, items[0], false);
            if (type != TYPE_INVALID) {
                check_value_of_type(c, items[1], type, "the expected value has the type");
                check_value_of_type(c, items[2], type, "the new value has the type");
                u32 results[2] = {type, TYPE_BOOL};
                c->program->node_types[s->node_a[node]] = results_type(c, results, 2);
                result = value_operand(type_tuple(c->types, c->types->field_firsts[c->program->node_types[s->node_a[node]]], 2));
            }
            atomic_orders(c, items, 3, count);
        }
        break;
    }
    case BUILTIN_ATOMIC_THREAD_FENCE:
    case BUILTIN_ATOMIC_SIGNAL_FENCE:
        if (count != 1) error_at(c, node, "a fence takes an order");
        else atomic_orders(c, items, 0, 1);
        result = (Operand){MODE_NO_VALUE, TYPE_VOID, 0};
        break;
    case BUILTIN_READ_CYCLE_COUNTER:
        if (count != 0) error_at(c, node, "read_cycle_counter takes no argument");
        result = value_operand(TYPE_I64);
        break;
    case BUILTIN_CPUID: {
        if (count != 2) {
            error_at(c, node, "x86_cpuid takes the leaf and the subleaf");
        } else {
            check_value_of_type(c, items[0], TYPE_U32, "the leaf has the type");
            check_value_of_type(c, items[1], TYPE_U32, "the subleaf has the type");
            u32 results[4] = {TYPE_U32, TYPE_U32, TYPE_U32, TYPE_U32};
            c->program->node_types[s->node_a[node]] = results_type(c, results, 4);
            result = value_operand(type_tuple(c->types, c->types->field_firsts[c->program->node_types[s->node_a[node]]], 4));
        }
        break;
    }
    case BUILTIN_XGETBV: {
        // x86_xgetbv(register) -> (low, high): the extended control register.
        if (count != 1) {
            error_at(c, node, "x86_xgetbv takes the number of the register");
        } else {
            check_value_of_type(c, items[0], TYPE_U32, "the register has the type");
            u32 results[2] = {TYPE_U32, TYPE_U32};
            c->program->node_types[s->node_a[node]] = results_type(c, results, 2);
            result = value_operand(type_tuple(c->types, c->types->field_firsts[c->program->node_types[s->node_a[node]]], 2));
        }
        break;
    }
    case BUILTIN_RDRAND:
    case BUILTIN_RDSEED: {
        // x86_rdrand() and x86_rdseed() -> (value, ok): ok is the carry.
        if (count != 0) {
            error_at(c, node, builtin == BUILTIN_RDRAND ? "x86_rdrand takes no argument" : "x86_rdseed takes no argument");
        } else {
            u32 results[2] = {TYPE_U64, TYPE_BOOL};
            c->program->node_types[s->node_a[node]] = results_type(c, results, 2);
            result = value_operand(type_tuple(c->types, c->types->field_firsts[c->program->node_types[s->node_a[node]]], 2));
        }
        break;
    }
    case BUILTIN_PTR_OFFSET:
    case BUILTIN_PTR_SUB: {
        // ptr_offset(p, n): p moved by n elements; ptr_sub(a, b): the elements between them.
        Operand pointer = count == 2 ? check_expression(c, items[0], TYPE_INVALID) : invalid();
        Type_Kind kind = pointer.mode != MODE_INVALID ? (Type_Kind)c->types->kinds[pointer.type] : KIND_INVALID;
        if (count != 2) {
            error_at(c, node, builtin == BUILTIN_PTR_OFFSET ? "ptr_offset takes a pointer and a count" : "ptr_sub takes two pointers");
        } else if (kind != KIND_POINTER && kind != KIND_MULTI_POINTER && pointer.mode != MODE_INVALID) {
            error_with_type(c, items[0], "this intrinsic takes a pointer, not", pointer.type);
        } else if (pointer.mode != MODE_INVALID) {
            if (builtin == BUILTIN_PTR_OFFSET) {
                check_value_of_type(c, items[1], TYPE_INT, "the count has the type");
                result = value_operand(pointer.type);
            } else {
                check_value_of_type(c, items[1], pointer.type, "the second pointer has the type");
                result = value_operand(TYPE_INT);
            }
        }
        break;
    }
    case BUILTIN_SYSCALL:
        // syscall(number, arguments...): the system call of Linux, up to 6 arguments.
        if (count < 1 || count > 7) {
            error_at(c, node, "syscall takes a number and up to 6 arguments");
        } else {
            for (u32 i = 0; i < count; i++) check_value_of_type(c, items[i], TYPE_UINTPTR, "an argument of a system call has the type");
            result = value_operand(TYPE_UINTPTR);
        }
        break;
    case BUILTIN_TRAP:
    case BUILTIN_DEBUG_TRAP:
        if (count != 0) error_at(c, node, "a trap takes no argument");
        result = (Operand){MODE_NO_VALUE, TYPE_VOID, 0};
        break;
    default:
        break;
    }
    return result;
}

// A vector argument: its type, or TYPE_INVALID after a diagnostic.
static u32 vector_argument(Checker *c, u32 item, u32 expected) {
    Types *types = c->types;
    Operand operand = check_expression(c, item, expected);
    u32 result = TYPE_INVALID;
    if (operand.mode != MODE_INVALID && types->kinds[operand.type] != KIND_SIMD) error_with_type(c, item, "this intrinsic takes a vector, not", operand.type);
    else if (operand.mode != MODE_INVALID) result = operand.type;
    return result;
}

// The vector of unsigned lanes of the width of the element: the masks of the comparisons.
static u32 mask_vector(Types *types, u32 vector) {
    u64 size = types->sizes[types->elements[vector]];
    u32 lane = size == 1 ? TYPE_U8 : size == 2 ? TYPE_U16 : size == 4 ? TYPE_U32 : TYPE_U64;
    return type_simd(types, lane, types->counts[vector]);
}

static Operand check_vector_intrinsic(Checker *c, u32 node, Builtin builtin) {
    Source *s = c->source;
    Types *types = c->types;
    Constants *k = &c->program->constants;
    u32 arguments = s->node_b[node];
    u32 count = list_count(s, arguments);
    u32 *items = list_items(s, arguments);
    Operand result = invalid();
    u32 first = count > 0 ? vector_argument(c, items[0], TYPE_INVALID) : TYPE_INVALID;
    u32 element = first != TYPE_INVALID ? types->elements[first] : TYPE_INVALID;
    bool is_integer = element != TYPE_INVALID && type_is_integer(types, element);
    switch (builtin) {
    case BUILTIN_SIMD_ADD: case BUILTIN_SIMD_SUB: case BUILTIN_SIMD_MUL: case BUILTIN_SIMD_DIV: case BUILTIN_SIMD_REM:
    case BUILTIN_SIMD_AND: case BUILTIN_SIMD_OR: case BUILTIN_SIMD_XOR: case BUILTIN_SIMD_AND_NOT: case BUILTIN_SIMD_SHL: case BUILTIN_SIMD_SHR:
    case BUILTIN_SIMD_MIN: case BUILTIN_SIMD_MAX: case BUILTIN_SIMD_SATURATING_ADD: case BUILTIN_SIMD_SATURATING_SUB:
    case BUILTIN_SIMD_LANES_EQ: case BUILTIN_SIMD_LANES_NE: case BUILTIN_SIMD_LANES_LT: case BUILTIN_SIMD_LANES_LE:
    case BUILTIN_SIMD_LANES_GT: case BUILTIN_SIMD_LANES_GE: {
        bool shifts = builtin == BUILTIN_SIMD_SHL || builtin == BUILTIN_SIMD_SHR;
        if (count != 2) {
            error_at(c, node, "this intrinsic takes two vectors");
        } else if (first != TYPE_INVALID && shifts) {
            // The counts of a shift: a vector of unsigned integers with the lanes of the first, as in Odin.
            Operand counts = check_expression(c, items[1], first);
            u32 counts_type = counts.type;
            bool lanes_fit = counts.mode != MODE_INVALID && types->kinds[counts_type] == KIND_SIMD && types->counts[counts_type] == types->counts[first] &&
                             type_is_integer(types, types->elements[counts_type]) && !type_is_signed(types, types->elements[counts_type]);
            if (counts.mode != MODE_INVALID && !lanes_fit) convert_to(c, items[1], &counts, first, "the counts of the shift have the type");
            if (!is_integer) error_with_type(c, node, "this intrinsic takes vectors of integers, not", first);
            else result = value_operand(first);
        } else if (first != TYPE_INVALID) {
            check_value_of_type(c, items[1], first, "the second vector has the type");
            bool integer_only = builtin == BUILTIN_SIMD_REM || builtin == BUILTIN_SIMD_AND || builtin == BUILTIN_SIMD_OR || builtin == BUILTIN_SIMD_XOR ||
                                builtin == BUILTIN_SIMD_AND_NOT || builtin == BUILTIN_SIMD_SHL || builtin == BUILTIN_SIMD_SHR ||
                                builtin == BUILTIN_SIMD_SATURATING_ADD || builtin == BUILTIN_SIMD_SATURATING_SUB;
            bool lanes = builtin >= BUILTIN_SIMD_LANES_EQ && builtin <= BUILTIN_SIMD_LANES_GE;
            if (integer_only && !is_integer) error_with_type(c, node, "this intrinsic takes vectors of integers, not", first);
            else result = value_operand(lanes ? mask_vector(types, first) : first);
        }
        break;
    }
    case BUILTIN_SIMD_NEG:
    case BUILTIN_SIMD_ABS:
        if (count != 1) error_at(c, node, "this intrinsic takes one vector");
        else if (first != TYPE_INVALID) result = value_operand(first);
        break;
    case BUILTIN_SIMD_CLAMP:
        if (count != 3) {
            error_at(c, node, "simd_clamp takes a vector, its least and its greatest");
        } else if (first != TYPE_INVALID) {
            check_value_of_type(c, items[1], first, "the least has the type");
            check_value_of_type(c, items[2], first, "the greatest has the type");
            result = value_operand(first);
        }
        break;
    case BUILTIN_SIMD_EXTRACT:
    case BUILTIN_SIMD_REPLACE: {
        u32 wanted = builtin == BUILTIN_SIMD_EXTRACT ? 2 : 3;
        if (count != wanted) {
            error_at(c, node, builtin == BUILTIN_SIMD_EXTRACT ? "simd_extract takes a vector and a lane" : "simd_replace takes a vector, a lane and a value");
        } else if (first != TYPE_INVALID) {
            Operand lane = check_value_of_type(c, items[1], TYPE_INT, "the lane has the type");
            if (lane.mode != MODE_CONSTANT && lane.mode != MODE_INVALID) error_at(c, items[1], "the lane is a constant");
            else if (lane.mode == MODE_CONSTANT && k->integers[lane.constant].low >= types->counts[first]) error_at(c, items[1], "the vector has no lane of this index");
            if (builtin == BUILTIN_SIMD_REPLACE) check_value_of_type(c, items[2], element, "the value has the type");
            result = value_operand(builtin == BUILTIN_SIMD_EXTRACT ? element : first);
        }
        break;
    }
    case BUILTIN_SIMD_REDUCE_ADD: case BUILTIN_SIMD_REDUCE_MUL: case BUILTIN_SIMD_REDUCE_MIN: case BUILTIN_SIMD_REDUCE_MAX:
    case BUILTIN_SIMD_REDUCE_AND: case BUILTIN_SIMD_REDUCE_OR: case BUILTIN_SIMD_REDUCE_XOR: {
        bool bitwise = builtin == BUILTIN_SIMD_REDUCE_AND || builtin == BUILTIN_SIMD_REDUCE_OR || builtin == BUILTIN_SIMD_REDUCE_XOR;
        if (count != 1) error_at(c, node, "a reduction takes one vector");
        else if (first != TYPE_INVALID && bitwise && !is_integer) error_with_type(c, node, "this reduction takes a vector of integers, not", first);
        else if (first != TYPE_INVALID) result = value_operand(element);
        break;
    }
    case BUILTIN_SIMD_SHUFFLE: {
        // simd_shuffle(a, b, indices...): each index is a constant lane of a, then of b.
        u32 lanes = count >= 2 ? count - 2 : 0;
        if (count < 3 || (lanes & (lanes - 1)) != 0) {
            error_at(c, node, "simd_shuffle takes two vectors and a power of two of lanes");
        } else if (first != TYPE_INVALID) {
            check_value_of_type(c, items[1], first, "the second vector has the type");
            for (u32 i = 2; i < count; i++) {
                Operand lane = check_value_of_type(c, items[i], TYPE_INT, "the lane has the type");
                if (lane.mode != MODE_CONSTANT && lane.mode != MODE_INVALID) error_at(c, items[i], "a lane of a shuffle is a constant");
                else if (lane.mode == MODE_CONSTANT && k->integers[lane.constant].low >= 2 * types->counts[first]) error_at(c, items[i], "the two vectors have no lane of this index");
            }
            result = value_operand(type_simd(types, element, lanes));
        }
        break;
    }
    case BUILTIN_SIMD_SELECT:
        // simd_select(condition, a, b): the lane of a where the condition lane is not 0.
        if (count != 3) {
            error_at(c, node, "simd_select takes a vector of conditions and two vectors");
        } else {
            u32 values = vector_argument(c, items[1], TYPE_INVALID);
            if (values != TYPE_INVALID) check_value_of_type(c, items[2], values, "the second vector has the type");
            if (values != TYPE_INVALID && first != TYPE_INVALID && types->counts[first] != types->counts[values]) error_at(c, node, "the conditions and the vectors have different counts of lanes");
            else if (values != TYPE_INVALID && first != TYPE_INVALID) result = value_operand(values);
        }
        break;
    default:
        break;
    }
    return result;
}

// A type of the text of base:compiler, by its name.
static u32 compiler_type(Checker *c, const char *name) {
    Source *s = c->source;
    u32 result = TYPE_INVALID;
    for (u32 module = 0; module < s->module_count; module++) {
        if (!s->module_intrinsic[module] || !text_equal(s->module_paths[module], TEXT("base:compiler"))) continue;
        u32 found = module_lookup(c, module, text_of_c(name));
        if (found != 0) {
            resolve_entity(c, found - 1);
            result = c->program->entities.types[found - 1];
        }
    }
    return result;
}

// The procedures of base:compiler: their parameters and their result, by
// a small code of types: i int, s string, b bool, u []u8, w []u32; and the
// types of base:compiler: W Workspace, M Message, P Phase, K Declaration_Kind.
static Operand check_host(Checker *c, u32 node, Builtin builtin) {
    Source *s = c->source;
    Types *types = c->types;
    static const char *const signatures[] = {
        "W",     // workspace_create() -> Workspace
        "Wsb",   // workspace_compile(w, root) -> bool
        "Wu",    // output_image(w) -> []u8
        "Ww",    // output_rebases(w) -> []u32
        "Wsi",   // procedure_place(w, name) -> int
        "Wi",    // output_rodata_start(w) -> int
        "Wi",    // output_data_start(w) -> int
        "Wi",    // output_context_place(w) -> int
        "iu",    // bytes_new(count) -> []u8
        "subb",  // output_write(name, bytes, executable) -> bool
        "Wsb",   // workspace_check(w, root) -> bool
        "Wi",    // declaration_count(w) -> int
        "Wis",   // declaration_name(w, i) -> string
        "WiK",   // declaration_kind(w, i) -> Declaration_Kind
        "Wis",   // declaration_type(w, i) -> string
        "Wisb",  // declaration_attribute(w, i, name) -> bool
        "Wsb",   // code_add(w, text) -> bool
        "Wsb",   // workspace_begin(w, root) -> bool
        "WM",    // message_next(w) -> Message
        "Wi",    // message_declaration(w) -> int
        "WP",    // message_phase(w) -> Phase
        "Wb",    // workspace_failed(w) -> bool
        "Wi",    // message_checked(w) -> int: the units that the last round checked
        "Wi",    // procedure_count(w) -> int
        "Wis",   // procedure_name(w, i) -> string
        "Wii",   // procedure_start(w, i) -> int
        "Wii",   // procedure_size(w, i) -> int
        "Wsi",   // global_place(w, name) -> int
        "Wis",   // declaration_module(w, i) -> string
        "Wi",    // foreign_count(w) -> int
        "Wis",   // foreign_name(w, i) -> string
        "Wii",   // foreign_place(w, i) -> int
        "Wib",   // procedure_is_foreign(w, i) -> bool
        "Ww",    // output_code_references(w) -> []u32
    };
    const char *signature = signatures[builtin - BUILTIN_HOST_WORKSPACE_CREATE];
    u32 length = 0;
    while (signature[length] != 0) length++;
    u32 arguments = s->node_b[node];
    u32 count = list_count(s, arguments);
    Operand result = invalid();
    u32 kinds[8];
    for (u32 i = 0; i < length; i++) {
        char code = signature[i];
        if (code == 'W') kinds[i] = compiler_type(c, "Workspace");
        else if (code == 'M') kinds[i] = compiler_type(c, "Message");
        else if (code == 'P') kinds[i] = compiler_type(c, "Phase");
        else if (code == 'K') kinds[i] = compiler_type(c, "Declaration_Kind");
        else kinds[i] = code == 'i' ? TYPE_INT : code == 's' ? TYPE_STRING : code == 'b' ? TYPE_BOOL : code == 'u' ? type_slice(types, TYPE_U8) : type_slice(types, TYPE_U32);
    }
    if (count != length - 1) {
        error_at(c, node, "this procedure of base:compiler takes another count of arguments");
    } else {
        bool ok = true;
        for (u32 i = 0; i < count; i++) {
            if (check_value_of_type(c, list_items(s, arguments)[i], kinds[i], "the argument has the type").mode == MODE_INVALID) ok = false;
        }
        if (ok) result = value_operand(kinds[length - 1]);
    }
    return result;
}

// The features of the x86-64 baseline, which each target has: an
// @(enable_target_feature) or an option of the build adds none yet.
static bool target_feature_held(Text name) {
    static const char *const baseline[] = {"sse", "sse2", "cmov", "cx8", "fxsr", "mmx"};
    bool result = false;
    for (u32 i = 0; i < COUNT_OF(baseline); i++) {
        if (text_equal(name, text_of_c(baseline[i]))) result = true;
    }
    return result;
}

// An integer argument of 64 bits at most, or 128 with wide: an untyped constant takes the
// expected integer type, or int. Gives the type, or TYPE_INVALID after a diagnostic.
static u32 integer_argument(Checker *c, u32 item, u32 expected, bool wide) {
    Types *types = c->types;
    Operand operand = check_expression(c, item, expected);
    u32 result = TYPE_INVALID;
    if (operand.mode != MODE_INVALID && type_is_untyped(types, operand.type) && type_is_integer(types, operand.type)) {
        u32 to = expected != TYPE_INVALID && type_is_integer(types, expected) && !type_is_untyped(types, expected) ? expected : TYPE_INT;
        if (convert_to(c, item, &operand, to, "the argument")) result = to;
    } else if (operand.mode != MODE_INVALID && (!type_is_integer(types, operand.type) || operand.mode == MODE_TYPE)) {
        error_with_type(c, item, "this intrinsic takes an integer, not", operand.type);
    } else if (operand.mode != MODE_INVALID && types->sizes[operand.type] > 8 && !wide) {
        error_with_type(c, item, "this intrinsic takes an integer of 64 bits at most, not", operand.type);
    } else if (operand.mode != MODE_INVALID) {
        result = operand.type;
    }
    return result;
}

// copy, and the intrinsics of Odin on memory, bits and overflow.
static Operand check_odin_intrinsic(Checker *c, u32 node, Builtin builtin, u32 expected) {
    Source *s = c->source;
    Types *types = c->types;
    Constants *k = &c->program->constants;
    u32 arguments = s->node_b[node];
    u32 count = list_count(s, arguments);
    u32 *items = list_items(s, arguments);
    Operand result = invalid();
    Operand none = {MODE_NO_VALUE, TYPE_VOID, 0};
    switch (builtin) {
    case BUILTIN_COPY: {
        // copy(dst, src): a slice and a slice of its element type, or a slice
        // of bytes and a string. It gives the count of the elements copied.
        Operand destination = count == 2 ? check_expression(c, items[0], TYPE_INVALID) : invalid();
        if (count != 2) {
            error_at(c, node, "copy takes a destination slice and a source");
        } else if (destination.mode != MODE_INVALID && types->kinds[destination.type] != KIND_SLICE) {
            error_with_type(c, items[0], "copy takes a slice, not", destination.type);
        } else if (destination.mode != MODE_INVALID) {
            u32 element = types->elements[destination.type];
            Operand source = check_expression(c, items[1], destination.type);
            Type_Kind kind = (Type_Kind)types->kinds[source.type];
            if (source.mode == MODE_INVALID) {
                // A diagnostic exists.
            } else if (element == TYPE_U8 && (kind == KIND_STRING || kind == KIND_UNTYPED_STRING)) {
                if (convert_to(c, items[1], &source, TYPE_STRING, "the source has the type")) result = value_operand(TYPE_INT);
            } else if (kind == KIND_SLICE && types->elements[source.type] == element && source.mode != MODE_TYPE) {
                result = value_operand(TYPE_INT);
            } else {
                error_with_type(c, items[1], "copy takes a source slice of the elements of the destination, not", source.type);
            }
        }
        break;
    }
    case BUILTIN_MEM_COPY:
    case BUILTIN_MEM_COPY_NON_OVERLAPPING:
        if (count != 3) {
            error_at(c, node, "this intrinsic takes a destination, a source and a count of bytes");
        } else {
            Operand destination = check_value_of_type(c, items[0], TYPE_RAWPTR, "the destination has the type");
            Operand source = check_value_of_type(c, items[1], TYPE_RAWPTR, "the source has the type");
            Operand length = check_value_of_type(c, items[2], TYPE_INT, "the count of bytes has the type");
            if (destination.mode != MODE_INVALID && source.mode != MODE_INVALID && length.mode != MODE_INVALID) result = none;
        }
        break;
    case BUILTIN_MEM_ZERO:
    case BUILTIN_MEM_ZERO_VOLATILE:
        if (count != 2) {
            error_at(c, node, "this intrinsic takes a destination and a count of bytes");
        } else {
            Operand destination = check_value_of_type(c, items[0], TYPE_RAWPTR, "the destination has the type");
            Operand length = check_value_of_type(c, items[1], TYPE_INT, "the count of bytes has the type");
            if (destination.mode != MODE_INVALID && length.mode != MODE_INVALID) result = none;
        }
        break;
    case BUILTIN_UNALIGNED_LOAD:
    case BUILTIN_UNALIGNED_STORE: {
        u32 wanted = builtin == BUILTIN_UNALIGNED_LOAD ? 1 : 2;
        Operand pointer = count == wanted ? check_expression(c, items[0], TYPE_INVALID) : invalid();
        if (count != wanted) {
            error_at(c, node, builtin == BUILTIN_UNALIGNED_LOAD ? "unaligned_load takes a pointer" : "unaligned_store takes a pointer and a value");
        } else if (pointer.mode != MODE_INVALID && (pointer.mode == MODE_TYPE || types->kinds[pointer.type] != KIND_POINTER)) {
            error_with_type(c, items[0], "this intrinsic takes a pointer, not", pointer.type);
        } else if (pointer.mode != MODE_INVALID && builtin == BUILTIN_UNALIGNED_LOAD) {
            result = value_operand(types->elements[pointer.type]);
        } else if (pointer.mode != MODE_INVALID) {
            Operand value = check_value_of_type(c, items[1], types->elements[pointer.type], "the value has the type");
            if (value.mode != MODE_INVALID) result = none;
        }
        break;
    }
    case BUILTIN_CPU_RELAX:
        if (count != 0) error_at(c, node, "cpu_relax takes no argument");
        result = none;
        break;
    case BUILTIN_HAS_TARGET_FEATURE: {
        // A constant: each feature of the list, split at commas, is in the target.
        Operand names = count == 1 ? check_value_of_type(c, items[0], TYPE_STRING, "the features have the type") : invalid();
        if (count != 1) {
            error_at(c, node, "has_target_feature takes a string of features");
        } else if (names.mode != MODE_CONSTANT && names.mode != MODE_INVALID) {
            error_at(c, items[0], "the features are a constant string");
        } else if (names.mode == MODE_CONSTANT) {
            Text text = k->strings[names.constant];
            bool held = true;
            u64 start = 0;
            for (u64 i = 0; i <= text.count; i++) {
                if (i == text.count || text.bytes[i] == ',') {
                    Text name = {text.bytes + start, i - start};
                    if (!target_feature_held(name)) held = false;
                    start = i + 1;
                }
            }
            result = constant_operand(TYPE_UNTYPED_BOOLEAN, constant_boolean(c, held));
        }
        break;
    }
    case BUILTIN_COUNT_ONES:
    case BUILTIN_COUNT_TRAILING_ZEROS:
    case BUILTIN_COUNT_LEADING_ZEROS:
    case BUILTIN_BYTE_SWAP: {
        u32 type = count == 1 ? integer_argument(c, items[0], expected, true) : TYPE_INVALID;
        if (count != 1) error_at(c, node, "this intrinsic takes one integer");
        else if (type != TYPE_INVALID) result = value_operand(type);
        break;
    }
    case BUILTIN_SQRT: {
        Operand operand = count == 1 ? check_expression(c, items[0], expected) : invalid();
        if (count != 1) {
            error_at(c, node, "sqrt takes one float");
        } else if (operand.mode != MODE_INVALID && type_is_untyped(types, operand.type) && type_is_numeric(types, operand.type)) {
            u32 to = expected != TYPE_INVALID && type_is_float(types, expected) && !type_is_untyped(types, expected) ? expected : TYPE_F64;
            if (convert_to(c, items[0], &operand, to, "the argument")) result = value_operand(to);
        } else if (operand.mode != MODE_INVALID && (operand.mode == MODE_TYPE || !type_is_float(types, operand.type))) {
            error_with_type(c, items[0], "sqrt takes a float, not", operand.type);
        } else if (operand.mode != MODE_INVALID) {
            result = value_operand(operand.type);
        }
        break;
    }
    case BUILTIN_OVERFLOW_ADD:
    case BUILTIN_OVERFLOW_SUB:
    case BUILTIN_OVERFLOW_MUL: {
        // The wrapped result and whether it overflowed, as Odin: two results.
        u32 type = TYPE_INVALID;
        if (count != 2) {
            error_at(c, node, "this intrinsic takes two integers");
        } else {
            Operand left = check_expression(c, items[0], TYPE_INVALID);
            u32 hint = left.mode != MODE_INVALID && !type_is_untyped(types, left.type) ? left.type : TYPE_INVALID;
            Operand right = check_expression(c, items[1], hint);
            if (left.mode != MODE_INVALID && right.mode != MODE_INVALID && unify(c, items[0], &left, items[1], &right)) {
                u32 to = left.type;
                if (type_is_untyped(types, to) && type_is_integer(types, to)) {
                    to = TYPE_INT;
                    convert_to(c, items[0], &left, to, "the argument");
                    convert_to(c, items[1], &right, to, "the argument");
                }
                if (left.mode == MODE_TYPE || !type_is_integer(types, to) || type_is_untyped(types, to)) error_with_type(c, items[0], "this intrinsic takes integers, not", to);
                else if (types->sizes[to] > 8) error_with_type(c, items[0], "this intrinsic takes integers of 64 bits at most, not", to);
                else type = to;
            }
        }
        if (type != TYPE_INVALID) {
            u32 results[2] = {type, TYPE_BOOL};
            c->program->node_types[s->node_a[node]] = results_type(c, results, 2);
            result = value_operand(type_tuple(types, types->field_firsts[c->program->node_types[s->node_a[node]]], 2));
        }
        break;
    }
    case BUILTIN_SIMD_EXTRACT_MSBS: {
        // The top bit of each lane: bit i of a bit_set[0..<N].
        u32 vector = count == 1 ? vector_argument(c, items[0], TYPE_INVALID) : TYPE_INVALID;
        if (count != 1) error_at(c, node, "simd_extract_msbs takes one vector");
        else if (vector != TYPE_INVALID && !type_is_integer(types, types->elements[vector])) error_with_type(c, items[0], "simd_extract_msbs takes a vector of integers, not", vector);
        else if (vector != TYPE_INVALID && types->counts[vector] > 64) error_with_type(c, items[0], "simd_extract_msbs takes 64 lanes at most, not", vector);
        else if (vector != TYPE_INVALID) result = value_operand(type_bit_set(types, TYPE_INT, 0, 0, types->counts[vector]));
        break;
    }
    default:
        break;
    }
    return result;
}

// assert and panic call the handler of the context in a procedure of the
// default call form; a "c" or "contextless" procedure has no context, and traps.
void assertion_context(Checker *c, u32 node) {
    if (c->procedure != NO_PROCEDURE && c->types->call_forms[c->procedure_type] == CALL_FORM_DEFAULT) context_read(c, node);
}

static Operand check_builtin(Checker *c, u32 node, Builtin builtin, u32 expected) {
    Source *s = c->source;
    Types *types = c->types;
    Constants *k = &c->program->constants;
    u32 arguments = s->node_b[node];
    u32 count = list_count(s, arguments);
    u32 *items = list_items(s, arguments);
    Operand result = invalid();
    switch (builtin) {
    case BUILTIN_ATOMIC_LOAD: case BUILTIN_ATOMIC_STORE: case BUILTIN_ATOMIC_ADD: case BUILTIN_ATOMIC_SUBTRACT:
    case BUILTIN_ATOMIC_AND: case BUILTIN_ATOMIC_OR: case BUILTIN_ATOMIC_XOR: case BUILTIN_ATOMIC_NAND:
    case BUILTIN_ATOMIC_EXCHANGE: case BUILTIN_ATOMIC_CAS: case BUILTIN_ATOMIC_THREAD_FENCE: case BUILTIN_ATOMIC_SIGNAL_FENCE:
    case BUILTIN_VOLATILE_LOAD: case BUILTIN_VOLATILE_STORE: case BUILTIN_READ_CYCLE_COUNTER: case BUILTIN_CPUID:
    case BUILTIN_XGETBV: case BUILTIN_RDRAND: case BUILTIN_RDSEED:
    case BUILTIN_TRAP: case BUILTIN_DEBUG_TRAP: case BUILTIN_SYSCALL: case BUILTIN_PTR_OFFSET: case BUILTIN_PTR_SUB:
        result = check_intrinsic(c, node, builtin);
        break;
    case BUILTIN_X86_IN_8: case BUILTIN_X86_IN_16: case BUILTIN_X86_IN_32: case BUILTIN_X86_OUT_8: case BUILTIN_X86_OUT_16:
    case BUILTIN_X86_OUT_32: case BUILTIN_X86_RDMSR: case BUILTIN_X86_WRMSR: case BUILTIN_X86_XSETBV: case BUILTIN_X86_READ_CR:
    case BUILTIN_X86_WRITE_CR: case BUILTIN_X86_READ_DR: case BUILTIN_X86_WRITE_DR: case BUILTIN_X86_CLI: case BUILTIN_X86_STI:
    case BUILTIN_X86_STAC: case BUILTIN_X86_CLAC: case BUILTIN_X86_INVLPG: case BUILTIN_X86_CLFLUSH: case BUILTIN_X86_LIDT:
    case BUILTIN_X86_LTR: case BUILTIN_X86_GS_LOAD: case BUILTIN_X86_DIV: case BUILTIN_X86_REP_MOVSB:
        result = check_x86(c, node, builtin);
        break;
    case BUILTIN_HOST_WORKSPACE_CREATE:
    case BUILTIN_HOST_WORKSPACE_COMPILE:
    case BUILTIN_HOST_OUTPUT_IMAGE:
    case BUILTIN_HOST_OUTPUT_REBASES:
    case BUILTIN_HOST_PROCEDURE_PLACE:
    case BUILTIN_HOST_RODATA_START:
    case BUILTIN_HOST_DATA_START:
    case BUILTIN_HOST_CONTEXT_PLACE:
    case BUILTIN_HOST_BYTES_NEW:
    case BUILTIN_HOST_OUTPUT_WRITE:
    case BUILTIN_HOST_WORKSPACE_CHECK:
    case BUILTIN_HOST_DECLARATION_COUNT:
    case BUILTIN_HOST_DECLARATION_NAME:
    case BUILTIN_HOST_DECLARATION_KIND:
    case BUILTIN_HOST_DECLARATION_TYPE:
    case BUILTIN_HOST_DECLARATION_ATTRIBUTE:
    case BUILTIN_HOST_CODE_ADD:
    case BUILTIN_HOST_WORKSPACE_BEGIN:
    case BUILTIN_HOST_MESSAGE_NEXT:
    case BUILTIN_HOST_MESSAGE_DECLARATION:
    case BUILTIN_HOST_MESSAGE_PHASE:
    case BUILTIN_HOST_WORKSPACE_FAILED:
    case BUILTIN_HOST_MESSAGE_CHECKED:
    case BUILTIN_HOST_PROCEDURE_COUNT:
    case BUILTIN_HOST_PROCEDURE_NAME:
    case BUILTIN_HOST_PROCEDURE_START:
    case BUILTIN_HOST_PROCEDURE_SIZE:
    case BUILTIN_HOST_GLOBAL_PLACE:
    case BUILTIN_HOST_DECLARATION_MODULE:
    case BUILTIN_HOST_FOREIGN_COUNT:
    case BUILTIN_HOST_FOREIGN_NAME:
    case BUILTIN_HOST_FOREIGN_PLACE:
    case BUILTIN_HOST_PROCEDURE_IS_FOREIGN:
    case BUILTIN_HOST_OUTPUT_CODE_REFERENCES:
        result = check_host(c, node, builtin);
        break;
    case BUILTIN_SIMD_ADD: case BUILTIN_SIMD_SUB: case BUILTIN_SIMD_MUL: case BUILTIN_SIMD_DIV: case BUILTIN_SIMD_REM:
    case BUILTIN_SIMD_AND: case BUILTIN_SIMD_OR: case BUILTIN_SIMD_XOR: case BUILTIN_SIMD_AND_NOT: case BUILTIN_SIMD_SHL:
    case BUILTIN_SIMD_SHR: case BUILTIN_SIMD_NEG: case BUILTIN_SIMD_ABS: case BUILTIN_SIMD_MIN: case BUILTIN_SIMD_MAX:
    case BUILTIN_SIMD_CLAMP: case BUILTIN_SIMD_LANES_EQ: case BUILTIN_SIMD_LANES_NE: case BUILTIN_SIMD_LANES_LT:
    case BUILTIN_SIMD_LANES_LE: case BUILTIN_SIMD_LANES_GT: case BUILTIN_SIMD_LANES_GE: case BUILTIN_SIMD_EXTRACT:
    case BUILTIN_SIMD_REPLACE: case BUILTIN_SIMD_REDUCE_ADD: case BUILTIN_SIMD_REDUCE_MUL: case BUILTIN_SIMD_REDUCE_MIN:
    case BUILTIN_SIMD_REDUCE_MAX: case BUILTIN_SIMD_REDUCE_AND: case BUILTIN_SIMD_REDUCE_OR: case BUILTIN_SIMD_REDUCE_XOR:
    case BUILTIN_SIMD_SHUFFLE: case BUILTIN_SIMD_SELECT: case BUILTIN_SIMD_SATURATING_ADD: case BUILTIN_SIMD_SATURATING_SUB:
        result = check_vector_intrinsic(c, node, builtin);
        break;
    case BUILTIN_COPY: case BUILTIN_MEM_COPY: case BUILTIN_MEM_COPY_NON_OVERLAPPING: case BUILTIN_MEM_ZERO:
    case BUILTIN_MEM_ZERO_VOLATILE: case BUILTIN_UNALIGNED_LOAD: case BUILTIN_UNALIGNED_STORE: case BUILTIN_CPU_RELAX:
    case BUILTIN_HAS_TARGET_FEATURE: case BUILTIN_COUNT_ONES: case BUILTIN_COUNT_TRAILING_ZEROS: case BUILTIN_COUNT_LEADING_ZEROS:
    case BUILTIN_BYTE_SWAP: case BUILTIN_SQRT: case BUILTIN_OVERFLOW_ADD: case BUILTIN_OVERFLOW_SUB: case BUILTIN_OVERFLOW_MUL:
    case BUILTIN_SIMD_EXTRACT_MSBS:
        result = check_odin_intrinsic(c, node, builtin, expected);
        break;
    case BUILTIN_TYPE_OF: {
        // type_of(x): the type of x, as a type; x is not run.
        if (count != 1) {
            error_at(c, node, "type_of takes one value");
        } else {
            Operand operand = check_expression(c, items[0], TYPE_INVALID);
            if (operand.mode == MODE_TYPE) {
                error_at(c, items[0], "type_of takes a value, not a type");
            } else if (operand.mode != MODE_INVALID) {
                result.mode = MODE_TYPE;
                result.type = type_default(types, operand.type);
            }
        }
        break;
    }
    case BUILTIN_SIZE_OF:
    case BUILTIN_ALIGN_OF: {
        if (count != 1) {
            error_at(c, node, "this built-in takes one type or value");
        } else {
            Operand operand = check_expression(c, items[0], TYPE_INVALID);
            u32 type = operand.mode == MODE_TYPE ? operand.type : type_default(types, operand.type);
            if (operand.mode != MODE_INVALID) {
                ensure_type_resolved(c, type);
                u64 v = builtin == BUILTIN_SIZE_OF ? types->sizes[type] : types->aligns[type];
                result = constant_operand(TYPE_UNTYPED_INTEGER, constant_integer(c, int128_from_u64(v)));
            }
        }
        break;
    }
    case BUILTIN_LEN: {
        if (count != 1) {
            error_at(c, node, "len takes one value");
        } else {
            Operand operand = check_expression(c, items[0], TYPE_INVALID);
            u32 type = operand.type;
            // Through a pointer to an array, a slice or a string, as in Odin.
            if (operand.mode != MODE_INVALID && types->kinds[type] == KIND_POINTER && pointer_reaches_sequence(types, type)) type = types->elements[type];
            Type_Kind kind = (Type_Kind)types->kinds[type];
            if (operand.mode == MODE_INVALID) {
                // A diagnostic exists.
            } else if (kind == KIND_SOA && (types->counts[type] == 0) && operand.mode != MODE_TYPE) {
                result = value_operand(TYPE_INT);
            } else if (kind == KIND_ARRAY || kind == KIND_SIMD || kind == KIND_SOA || (operand.mode == MODE_TYPE && kind == KIND_ENUM)) {
                u64 length = kind == KIND_ENUM ? types->field_counts[type] : types->counts[type];
                result = constant_operand(TYPE_UNTYPED_INTEGER, constant_integer(c, int128_from_u64(length)));
            } else if (operand.mode == MODE_CONSTANT && k->kinds[operand.constant] == CONSTANT_STRING) {
                result = constant_operand(TYPE_UNTYPED_INTEGER, constant_integer(c, int128_from_u64(k->strings[operand.constant].count)));
            } else if (operand.mode != MODE_TYPE && (kind == KIND_SLICE || kind == KIND_STRING || kind == KIND_CSTRING)) {
                result = value_operand(TYPE_INT);
            } else {
                error_with_type(c, items[0], "len takes an array, a slice or a string, not", type);
            }
        }
        break;
    }
    case BUILTIN_CARD: {
        if (count != 1) {
            error_at(c, node, "card takes a bit set");
        } else {
            Operand operand = check_expression(c, items[0], TYPE_INVALID);
            if (operand.mode != MODE_INVALID && types->kinds[operand.type] != KIND_BIT_SET) {
                error_with_type(c, items[0], "card takes a bit set, not", operand.type);
            } else if (operand.mode == MODE_CONSTANT) {
                // Both words: a bit set may hold 128 bits.
                u64 words[2] = {k->integers[operand.constant].low, k->integers[operand.constant].high};
                u64 n = 0;
                for (u32 w = 0; w < 2; w++) {
                    u64 bits = words[w];
                    while (bits != 0) {
                        n += bits & 1;
                        bits >>= 1;
                    }
                }
                result = constant_operand(TYPE_UNTYPED_INTEGER, constant_integer(c, int128_from_u64(n)));
            } else if (operand.mode != MODE_INVALID) {
                result = value_operand(TYPE_INT);
            }
        }
        break;
    }
    case BUILTIN_OFFSET_OF: {
        if (count != 2) {
            error_at(c, node, "offset_of takes a record type and the name of a field");
        } else {
            Operand operand = check_expression(c, items[0], TYPE_INVALID);
            if (operand.mode != MODE_TYPE || types->kinds[operand.type] != KIND_STRUCT) {
                error_at(c, items[0], "offset_of takes a record type");
            } else if (s->node_kinds[items[1]] != NODE_NAME) {
                error_at(c, items[1], "offset_of takes the name of a field");
            } else {
                u32 field = field_find(types, operand.type, token_text(s, s->node_tokens[items[1]]));
                Text field_name = token_text(s, s->node_tokens[items[1]]);
                if (field == 0) {
                    error_with_type(c, items[1], "the record has no field of this name", operand.type);
                    suggest_field(c, operand.type, field_name);
                } else result = constant_operand(TYPE_UNTYPED_INTEGER, constant_integer(c, int128_from_u64(types->field_offsets[field])));
            }
        }
        break;
    }
    case BUILTIN_RAW_DATA: {
        if (count != 1) {
            error_at(c, node, "raw_data takes one value");
        } else {
            Operand operand = check_expression(c, items[0], TYPE_INVALID);
            u32 type = operand.type;
            Type_Kind kind = (Type_Kind)types->kinds[type];
            if (operand.mode == MODE_INVALID) {
                // A diagnostic exists.
            } else if (kind == KIND_SLICE) {
                result = value_operand(type_multi_pointer(types, types->elements[type]));
            } else if (kind == KIND_STRING) {
                result = value_operand(type_multi_pointer(types, TYPE_U8));
            } else if (kind == KIND_ARRAY && operand.mode == MODE_VARIABLE) {
                result = value_operand(type_multi_pointer(types, types->elements[type]));
            } else if (kind == KIND_POINTER && types->kinds[types->elements[type]] == KIND_ARRAY) {
                result = value_operand(type_multi_pointer(types, types->elements[types->elements[type]]));
            } else {
                error_with_type(c, items[0], "raw_data takes a slice, a string or an array variable, not", type);
            }
        }
        break;
    }
    case BUILTIN_MIN:
    case BUILTIN_MAX: {
        if (count < 1) {
            error_at(c, node, "min and max take values, or one type");
        } else if (count == 1) {
            Operand operand = check_expression(c, items[0], TYPE_INVALID);
            if (operand.mode == MODE_TYPE && types->kinds[operand.type] == KIND_ENUM && types->field_counts[operand.type] > 0) {
                // The least or the greatest member of an enumeration.
                u32 first = types->field_firsts[operand.type];
                bool is_signed = type_is_signed(types, types->bases[operand.type]);
                Int128 v = types->field_values[first];
                for (u32 m = 1; m < types->field_counts[operand.type]; m++) {
                    i32 order = int128_compare(types->field_values[first + m], v, is_signed);
                    if (builtin == BUILTIN_MAX ? order > 0 : order < 0) v = types->field_values[first + m];
                }
                result = constant_operand(operand.type, constant_integer(c, v));
            } else if (operand.mode != MODE_TYPE && types->kinds[operand.type] == KIND_SIMD) {
                // min(v) / max(v) on a vector: horizontal minimum or maximum lane.
                u32 element = types->elements[operand.type];
                if (!type_is_numeric(types, element)) {
                    error_with_type(c, items[0], "min and max on a vector take numeric lanes, not", operand.type);
                } else {
                    result = value_operand(element);
                }
            } else if (operand.mode != MODE_TYPE || !type_is_integer(types, operand.type)) {
                error_at(c, items[0], "min and max of one argument take an integer type or an enumeration");
            } else {
                u32 bits = (u32)types->sizes[operand.type] * 8;
                bool is_signed = type_is_signed(types, operand.type);
                Int128 v;
                if (builtin == BUILTIN_MAX) v = int128_truncate(int128_from_i64(-1), bits, false);
                else v = int128_from_u64(0);
                if (is_signed) {
                    v = int128_shift_left(int128_from_u64(1), bits - 1);
                    if (builtin == BUILTIN_MAX) v = int128_subtract(v, int128_from_u64(1));
                    else v = int128_negate(v);
                }
                if (bits == 128 && !is_signed && builtin == BUILTIN_MAX) v = int128_from_i64(-1);
                result = constant_operand(operand.type, constant_integer(c, v));
            }
        } else {
            Operand best = check_expression(c, items[0], expected);
            u32 best_node = items[0];
            bool ok = best.mode != MODE_INVALID;
            bool all_constant = best.mode == MODE_CONSTANT;
            for (u32 i = 1; i < count && ok; i++) {
                Operand next = check_expression(c, items[i], best.mode != MODE_INVALID && !type_is_untyped(types, best.type) ? best.type : expected);
                if (!unify(c, best_node, &best, items[i], &next)) {
                    ok = false;
                } else if (!type_is_numeric(types, best.type) && types->kinds[best.type] != KIND_ENUM) {
                    // Odin orders the members of an enumeration by their values.
                    error_with_type(c, items[i], "min and max take numbers or enumerations, not", best.type);
                    ok = false;
                } else if (all_constant && next.mode == MODE_CONSTANT) {
                    int order = k->kinds[best.constant] == CONSTANT_FLOAT
                                    ? (k->floats[next.constant] < k->floats[best.constant] ? -1 : k->floats[next.constant] > k->floats[best.constant] ? 1 : 0)
                                    : int128_compare(k->integers[next.constant], k->integers[best.constant], type_is_signed(types, best.type));
                    if ((builtin == BUILTIN_MIN && order < 0) || (builtin == BUILTIN_MAX && order > 0)) best = next;
                } else {
                    all_constant = false;
                }
                best_node = items[i];
            }
            if (ok) {
                if (all_constant) {
                    result = best;
                } else {
                    u32 type = type_default(types, best.type);
                    for (u32 i = 0; i < count; i++) {
                        Operand item = check_expression(c, items[i], type);
                        convert_to(c, items[i], &item, type, "the argument");
                    }
                    result = value_operand(type);
                }
            }
        }
        break;
    }
    case BUILTIN_CLAMP: {
        if (count != 3) {
            error_at(c, node, "clamp takes a value, its least and its greatest");
        } else {
            Operand value = check_expression(c, items[0], expected);
            u32 type = value.mode != MODE_INVALID ? (type_is_untyped(types, value.type) && expected != TYPE_INVALID ? expected : value.type) : TYPE_INVALID;
            if (type != TYPE_INVALID && type_is_untyped(types, type)) type = type_default(types, type);
            if (type != TYPE_INVALID && !type_is_numeric(types, type)) {
                error_with_type(c, items[0], "clamp takes a number, not", type);
            } else if (type != TYPE_INVALID) {
                convert_to(c, items[0], &value, type, "the value");
                Operand least = check_value_of_type(c, items[1], type, "the least has the type");
                Operand greatest = check_value_of_type(c, items[2], type, "the greatest has the type");
                bool constants = value.mode == MODE_CONSTANT && least.mode == MODE_CONSTANT && greatest.mode == MODE_CONSTANT;
                if (constants && k->kinds[value.constant] == CONSTANT_INTEGER) {
                    bool is_signed = type_is_signed(types, type);
                    Int128 v = k->integers[value.constant];
                    if (int128_compare(v, k->integers[least.constant], is_signed) < 0) v = k->integers[least.constant];
                    if (int128_compare(v, k->integers[greatest.constant], is_signed) > 0) v = k->integers[greatest.constant];
                    result = constant_operand(type, constant_integer(c, v));
                } else if (constants) {
                    double v = k->floats[value.constant];
                    if (v < k->floats[least.constant]) v = k->floats[least.constant];
                    if (v > k->floats[greatest.constant]) v = k->floats[greatest.constant];
                    result = constant_operand(type, constant_float(c, v));
                } else if (least.mode != MODE_INVALID && greatest.mode != MODE_INVALID) {
                    result = value_operand(type);
                }
            }
        }
        break;
    }
    case BUILTIN_ABS: {
        if (count != 1) {
            error_at(c, node, "abs takes one value");
        } else {
            Operand operand = check_expression(c, items[0], expected);
            if (operand.mode != MODE_INVALID && !type_is_numeric(types, operand.type)) {
                error_with_type(c, items[0], "abs takes a number, not", operand.type);
            } else if (operand.mode == MODE_CONSTANT && k->kinds[operand.constant] == CONSTANT_INTEGER) {
                Int128 v = k->integers[operand.constant];
                if (type_is_signed(types, operand.type) && int128_is_negative(v)) v = int128_negate(v);
                result = constant_operand(operand.type, constant_integer(c, v));
            } else if (operand.mode == MODE_CONSTANT) {
                double f = k->floats[operand.constant];
                result = constant_operand(operand.type, constant_float(c, f < 0 ? -f : f));
            } else if (operand.mode != MODE_INVALID) {
                result = value_operand(operand.type);
            }
        }
        break;
    }
    case BUILTIN_ASSERT: {
        if (count < 1 || count > 2) {
            error_at(c, node, "assert takes a condition and an optional message");
        } else {
            check_value_of_type(c, items[0], TYPE_BOOL, "the condition of the assert");
            if (count == 2) check_value_of_type(c, items[1], TYPE_STRING, "the message of the assert");
            assertion_context(c, node);
            result.mode = MODE_NO_VALUE;
            result.type = TYPE_VOID;
        }
        break;
    }
    case BUILTIN_TYPEID_OF: {
        Operand operand = count == 1 ? check_expression(c, items[0], TYPE_INVALID) : invalid();
        if (count != 1 || (operand.mode != MODE_TYPE && operand.mode != MODE_INVALID)) error_at(c, node, "typeid_of takes one type");
        else if (operand.mode == MODE_TYPE) result = typeid_operand(c, operand.type);
        break;
    }
    case BUILTIN_ENUM_VALID: {
        Operand operand = count == 1 ? check_expression(c, items[0], TYPE_INVALID) : invalid();
        if (count != 1) {
            error_at(c, node, "enum_valid takes one value");
        } else if (operand.mode != MODE_INVALID && types->kinds[operand.type] != KIND_ENUM) {
            error_with_type(c, items[0], "enum_valid takes a value of an enumeration, not", operand.type);
        } else if (operand.mode == MODE_CONSTANT) {
            bool valid = false;
            u32 first = types->field_firsts[operand.type];
            for (u32 i = 0; i < types->field_counts[operand.type]; i++) {
                if (int128_equal(types->field_values[first + i], k->integers[operand.constant])) valid = true;
            }
            result = constant_operand(TYPE_UNTYPED_BOOLEAN, constant_boolean(c, valid));
        } else if (operand.mode != MODE_INVALID) {
            result = value_operand(TYPE_BOOL);
        }
        break;
    }
    case BUILTIN_CONTEXT_DEFAULT:
        if (count != 0) error_at(c, node, "context_default takes no argument");
        result = value_operand(c->program->context_type);
        break;
    case BUILTIN_PANIC:
    case BUILTIN_UNREACHABLE: {
        if (builtin == BUILTIN_PANIC && count != 1) error_at(c, node, "panic takes a message");
        if (builtin == BUILTIN_UNREACHABLE && count != 0) error_at(c, node, "unreachable takes no argument");
        if (builtin == BUILTIN_PANIC && count == 1) check_value_of_type(c, items[0], TYPE_STRING, "the message of the panic");
        if (builtin == BUILTIN_PANIC) assertion_context(c, node);
        result.mode = MODE_NO_VALUE;
        result.type = TYPE_VOID;
        break;
    }
    case BUILTIN_TYPE_IS_INTEGER:
    case BUILTIN_TYPE_IS_NUMERIC:
    case BUILTIN_TYPE_IS_FLOAT:
    case BUILTIN_TYPE_IS_UNSIGNED:
    case BUILTIN_TYPE_IS_SIGNED:
    case BUILTIN_TYPE_IS_BOOLEAN:
    case BUILTIN_TYPE_IS_ENUM:
    case BUILTIN_TYPE_IS_STRUCT:
    case BUILTIN_TYPE_IS_UNION:
    case BUILTIN_TYPE_IS_BIT_SET:
    case BUILTIN_TYPE_IS_POINTER:
    case BUILTIN_TYPE_IS_MULTI_POINTER:
    case BUILTIN_TYPE_IS_SLICE:
    case BUILTIN_TYPE_IS_ARRAY:
    case BUILTIN_TYPE_IS_STRING:
    case BUILTIN_TYPE_IS_PROC:
    case BUILTIN_TYPE_IS_ORDERED:
    case BUILTIN_TYPE_IS_SIMD_VECTOR:
    case BUILTIN_TYPE_IS_SIMPLE_COMPARE:
    case BUILTIN_TYPE_STRUCT_HAS_IMPLICIT_PADDING: {
        Operand operand = count == 1 ? check_expression(c, items[0], TYPE_INVALID) : invalid();
        if (operand.mode != MODE_TYPE) {
            error_at(c, node, "this intrinsic takes one type");
        } else {
            u32 type = operand.type;
            Type_Kind kind = (Type_Kind)types->kinds[type];
            bool value = false;
            switch (builtin) {
            case BUILTIN_TYPE_IS_INTEGER: value = kind == KIND_INTEGER || kind == KIND_UNTYPED_INTEGER; break;
            case BUILTIN_TYPE_IS_NUMERIC: value = kind == KIND_INTEGER || kind == KIND_FLOAT || kind == KIND_UNTYPED_INTEGER || kind == KIND_UNTYPED_FLOAT; break;
            case BUILTIN_TYPE_IS_FLOAT: value = kind == KIND_FLOAT || kind == KIND_UNTYPED_FLOAT; break;
            case BUILTIN_TYPE_IS_UNSIGNED: value = kind == KIND_INTEGER && !(types->flags[type] & TYPE_FLAG_SIGNED); break;
            case BUILTIN_TYPE_IS_SIGNED: value = (types->flags[type] & TYPE_FLAG_SIGNED) != 0; break;
            case BUILTIN_TYPE_IS_BOOLEAN: value = kind == KIND_BOOLEAN || kind == KIND_UNTYPED_BOOLEAN; break;
            case BUILTIN_TYPE_IS_ENUM: value = kind == KIND_ENUM; break;
            case BUILTIN_TYPE_IS_STRUCT: value = kind == KIND_STRUCT; break;
            case BUILTIN_TYPE_IS_UNION: value = kind == KIND_UNION; break;
            case BUILTIN_TYPE_IS_BIT_SET: value = kind == KIND_BIT_SET; break;
            case BUILTIN_TYPE_IS_POINTER: value = kind == KIND_POINTER || kind == KIND_MULTI_POINTER || kind == KIND_RAWPTR; break;
            case BUILTIN_TYPE_IS_MULTI_POINTER: value = kind == KIND_MULTI_POINTER; break;
            case BUILTIN_TYPE_IS_SLICE: value = kind == KIND_SLICE; break;
            case BUILTIN_TYPE_IS_ARRAY: value = kind == KIND_ARRAY; break;
            case BUILTIN_TYPE_IS_STRING: value = kind == KIND_STRING || kind == KIND_UNTYPED_STRING || kind == KIND_CSTRING; break;
            case BUILTIN_TYPE_IS_PROC: value = kind == KIND_PROCEDURE; break;
            case BUILTIN_TYPE_IS_ORDERED: value = kind == KIND_INTEGER || kind == KIND_FLOAT || kind == KIND_ENUM || kind == KIND_STRING; break;
            case BUILTIN_TYPE_IS_SIMD_VECTOR: value = kind == KIND_SIMD; break;
            case BUILTIN_TYPE_IS_SIMPLE_COMPARE:
                value = kind == KIND_INTEGER || kind == KIND_BOOLEAN || kind == KIND_ENUM || kind == KIND_POINTER || kind == KIND_RAWPTR || kind == KIND_BIT_SET;
                break;
            case BUILTIN_TYPE_STRUCT_HAS_IMPLICIT_PADDING: {
                // The sum of the sizes of the fields is less than the size.
                u64 sum = 0;
                for (u32 i = 0; i < types->field_counts[type]; i++) sum += types->sizes[types->field_types[types->field_firsts[type] + i]];
                value = kind == KIND_STRUCT && sum < types->sizes[type];
                break;
            }
            default: break;
            }
            result = constant_operand(TYPE_UNTYPED_BOOLEAN, constant_boolean(c, value));
        }
        break;
    }
    case BUILTIN_TYPE_PROC_PARAM_COUNT:
    case BUILTIN_TYPE_PROC_RETURN_COUNT: {
        Operand operand = count == 1 ? check_expression(c, items[0], TYPE_INVALID) : invalid();
        if (operand.mode != MODE_TYPE) {
            error_at(c, node, "this intrinsic takes one type");
        } else {
            u32 type = operand.type;
            u64 v = 0;
            if ((Type_Kind)types->kinds[type] == KIND_PROCEDURE) {
                v = builtin == BUILTIN_TYPE_PROC_PARAM_COUNT ? types->field_counts[type] : types->result_counts[type];
            }
            result = constant_operand(TYPE_UNTYPED_INTEGER, constant_integer(c, int128_from_u64(v)));
        }
        break;
    }
    case BUILTIN_TYPE_PROC_PARAM_TYPE: {
        if (count != 2) {
            error_at(c, node, "type_proc_parameter_type takes a procedure type and a constant index");
        } else {
            Operand op_type = check_expression(c, items[0], TYPE_INVALID);
            Operand op_index = check_expression(c, items[1], TYPE_INT);
            if (op_type.mode != MODE_TYPE) {
                error_at(c, items[0], "type_proc_parameter_type takes a procedure type");
            } else if ((Type_Kind)types->kinds[op_type.type] != KIND_PROCEDURE) {
                error_with_type(c, items[0], "type_proc_parameter_type requires a procedure type, not", op_type.type);
            } else if (op_index.mode != MODE_CONSTANT || !type_is_integer(types, op_index.type)) {
                error_at(c, items[1], "type_proc_parameter_type requires a constant integer index");
            } else {
                Int128 idx_val = c->program->constants.integers[op_index.constant];
                if (int128_is_negative(idx_val) || idx_val.low >= types->field_counts[op_type.type]) {
                    error_at(c, items[1], "type_proc_parameter_type index is out of range");
                } else {
                    u32 param_type = types->field_types[types->field_firsts[op_type.type] + (u32)idx_val.low];
                    result.mode = MODE_TYPE;
                    result.type = param_type;
                }
            }
        }
        break;
    }
    case BUILTIN_TYPE_ELEM_TYPE: {
        Operand operand = count == 1 ? check_expression(c, items[0], TYPE_INVALID) : invalid();
        if (operand.mode != MODE_TYPE) {
            error_at(c, node, "type_elem_type takes one type");
        } else {
            u32 type = operand.type;
            Type_Kind kind = (Type_Kind)types->kinds[type];
            if (kind == KIND_POINTER || kind == KIND_MULTI_POINTER || kind == KIND_SLICE || kind == KIND_ARRAY || kind == KIND_SIMD || kind == KIND_SOA) {
                result.mode = MODE_TYPE;
                result.type = types->elements[type];
            } else {
                error_with_type(c, items[0], "type_elem_type requires a pointer, slice, array, or #simd type, not", type);
            }
        }
        break;
    }
    case BUILTIN_READ: {
        // read(bytes, T) -> T: bounds-checked unaligned read honoring endianness of T.
        if (count != 2) {
            error_at(c, node, "read takes a byte slice or array and a type");
        } else {
            Operand bytes = check_expression(c, items[0], TYPE_INVALID);
            u32 target = check_type(c, items[1]);
            if (bytes.mode != MODE_INVALID && target != TYPE_INVALID) {
                u32 bt = bytes.type;
                if (types->kinds[bt] == KIND_POINTER && types->kinds[types->elements[bt]] == KIND_ARRAY) bt = types->elements[bt];
                Type_Kind bk = (Type_Kind)types->kinds[bt];
                bool valid_bytes = bk == KIND_STRING || ((bk == KIND_SLICE || bk == KIND_ARRAY) && types->elements[bt] == TYPE_U8);
                Type_Kind tk = (Type_Kind)types->kinds[target];
                bool valid_target = (tk == KIND_INTEGER || tk == KIND_FLOAT || tk == KIND_BOOLEAN) &&
                                    (types->sizes[target] == 1 || types->sizes[target] == 2 || types->sizes[target] == 4 || types->sizes[target] == 8);
                if (!valid_bytes) error_with_type(c, items[0], "read takes []u8, string or [N]u8, not", bytes.type);
                else if (!valid_target) error_with_type(c, items[1], "read takes a 1, 2, 4 or 8 byte integer, float or bool type, not", target);
                else result = value_operand(target);
            }
        }
        break;
    }
    case BUILTIN_WRITE: {
        // write(bytes, value): bounds-checked unaligned write honoring endianness of value.
        if (count != 2) {
            error_at(c, node, "write takes a byte slice or array and a value");
        } else {
            Operand bytes = check_expression(c, items[0], TYPE_INVALID);
            Operand val = check_expression(c, items[1], TYPE_INVALID);
            if (bytes.mode != MODE_INVALID && val.mode != MODE_INVALID) {
                if (type_is_untyped(types, val.type)) convert_to(c, items[1], &val, type_default(types, val.type), "the value");
                u32 bt = bytes.type;
                if (types->kinds[bt] == KIND_POINTER && types->kinds[types->elements[bt]] == KIND_ARRAY) bt = types->elements[bt];
                Type_Kind bk = (Type_Kind)types->kinds[bt];
                bool valid_bytes = (bk == KIND_SLICE && types->elements[bt] == TYPE_U8) ||
                                   (bk == KIND_ARRAY && types->elements[bt] == TYPE_U8 && (bytes.mode == MODE_VARIABLE || types->kinds[bytes.type] == KIND_POINTER));
                Type_Kind vk = (Type_Kind)types->kinds[val.type];
                bool valid_val = (vk == KIND_INTEGER || vk == KIND_FLOAT || vk == KIND_BOOLEAN) &&
                                 (types->sizes[val.type] == 1 || types->sizes[val.type] == 2 || types->sizes[val.type] == 4 || types->sizes[val.type] == 8);
                if (!valid_bytes) error_with_type(c, items[0], "write takes []u8 or a mutable [N]u8, not", bytes.type);
                else if (!valid_val) error_with_type(c, items[1], "write takes a 1, 2, 4 or 8 byte integer, float or bool value, not", val.type);
                else result = (Operand){MODE_NO_VALUE, TYPE_VOID, 0};
            }
        }
        break;
    }
    case BUILTIN_SELECT: {
        // select(mask, a, b) -> #simd[N]T
        if (count != 3) {
            error_at(c, node, "select takes a mask vector and two vectors");
        } else {
            Operand mask = check_expression(c, items[0], TYPE_INVALID);
            Operand a = check_expression(c, items[1], expected);
            Operand b = check_expression(c, items[2], a.mode != MODE_INVALID ? a.type : expected);
            if (a.mode != MODE_INVALID && b.mode != MODE_INVALID && types->kinds[a.type] == KIND_SIMD && types->kinds[b.type] != KIND_SIMD && type_is_untyped(types, b.type)) {
                convert_to(c, items[2], &b, a.type, "the vector has the type");
            }
            if (a.mode != MODE_INVALID && b.mode != MODE_INVALID && types->kinds[b.type] == KIND_SIMD && types->kinds[a.type] != KIND_SIMD && type_is_untyped(types, a.type)) {
                convert_to(c, items[1], &a, b.type, "the vector has the type");
            }
            if (mask.mode != MODE_INVALID && a.mode != MODE_INVALID && b.mode != MODE_INVALID) {
                u32 mt = mask.type;
                u32 at = a.type;
                if (types->kinds[at] != KIND_SIMD || a.type != b.type) {
                    error_at(c, node, "select takes two vectors of the same type");
                } else if (types->kinds[mt] != KIND_SIMD || types->counts[mt] != types->counts[at] ||
                           (!type_is_boolean(types, types->elements[mt]) && !type_is_integer(types, types->elements[mt]))) {
                    error_with_type(c, items[0], "select mask must be a boolean or integer vector with the same lane count, not", mt);
                } else {
                    result = value_operand(at);
                }
            }
        }
        break;
    }
    case BUILTIN_REDUCE: {
        // reduce(op, v) -> T
        if (count != 2 || s->node_kinds[items[0]] != NODE_UNARY || s->node_a[items[0]] != 0) {
            error_at(c, node, "reduce takes an operator (+, *, &, |, ~) and a vector");
        } else {
            Token_Kind rop = (Token_Kind)s->token_kinds[s->node_tokens[items[0]]];
            Operand v = check_expression(c, items[1], TYPE_INVALID);
            if (v.mode != MODE_INVALID) {
                if (types->kinds[v.type] != KIND_SIMD) {
                    error_with_type(c, items[1], "reduce takes a vector, not", v.type);
                } else {
                    u32 element = types->elements[v.type];
                    bool bitwise = rop == TOKEN_AND || rop == TOKEN_OR || rop == TOKEN_TILDE;
                    if (bitwise && !type_is_integer(types, element) && !type_is_boolean(types, element)) {
                        error_with_type(c, items[1], "bitwise reduce takes an integer or boolean vector, not", v.type);
                    } else if (!bitwise && !type_is_numeric(types, element)) {
                        error_with_type(c, items[1], "arithmetic reduce takes a numeric vector, not", v.type);
                    } else {
                        result = value_operand(element);
                    }
                }
            }
        }
        break;
    }
    case BUILTIN_BITS: {
        // bits(mask) -> bit_set[0..<N]
        if (count != 1) {
            error_at(c, node, "bits takes one mask vector");
        } else {
            Operand mask = check_expression(c, items[0], TYPE_INVALID);
            if (mask.mode != MODE_INVALID) {
                u32 mt = mask.type;
                if (types->kinds[mt] != KIND_SIMD || types->counts[mt] == 0 || types->counts[mt] > 64 ||
                    (!type_is_boolean(types, types->elements[mt]) && !type_is_integer(types, types->elements[mt]))) {
                    error_with_type(c, items[0], "bits takes a boolean or integer vector of 1 to 64 lanes, not", mt);
                } else {
                    u64 lanes = types->counts[mt];
                    u32 backing = lanes <= 8 ? TYPE_U8 : lanes <= 16 ? TYPE_U16 : lanes <= 32 ? TYPE_U32 : TYPE_U64;
                    result = value_operand(type_bit_set(types, TYPE_INT, backing, 0, lanes));
                }
            }
        }
        break;
    }
    default:
        error_at(c, node, "this built-in procedure comes with a later layer of the compiler");
        break;
    }
    record(c, node, result);
    return result;
}

// Whether the operand converts to the type with no explicit conversion: the
// rules of convert_to, with no diagnostic and no record.
static bool assignable(Checker *c, Operand operand, u32 type) {
    Types *types = c->types;
    bool result = false;
    Type_Kind to = (Type_Kind)types->kinds[type];
    if (operand.mode == MODE_INVALID || operand.mode == MODE_TYPE || operand.mode == MODE_NO_VALUE || operand.mode == MODE_BUILTIN) {
        result = false;
    } else if (operand.type == type) {
        result = true;
    } else if (type_is_untyped(types, operand.type)) {
        Type_Kind from = (Type_Kind)types->kinds[operand.type];
        u32 converted;
        if (from == KIND_UNTYPED_NIL) {
            result = to == KIND_POINTER || to == KIND_MULTI_POINTER || to == KIND_RAWPTR || to == KIND_PROCEDURE ||
                     to == KIND_CSTRING || to == KIND_SLICE || to == KIND_UNION || to == KIND_TYPEID ||
                     to == KIND_ANY || to == KIND_ENUM || to == KIND_BIT_SET;
        } else if (to == KIND_ANY) {
            result = true;
        } else if (operand.mode == MODE_CONSTANT && to != KIND_UNION) {
            result = (from != KIND_UNTYPED_BOOLEAN || to == KIND_BOOLEAN) && (from != KIND_UNTYPED_STRING || to == KIND_STRING || to == KIND_CSTRING) &&
                     (to != KIND_STRING || from == KIND_UNTYPED_STRING) && representable(c, operand.constant, type, &converted);
        } else {
            result = from == KIND_UNTYPED_BOOLEAN && to == KIND_BOOLEAN;
        }
    } else {
        Type_Kind from = (Type_Kind)types->kinds[operand.type];
        bool drops_volatile = ((types->flags[operand.type] & TYPE_FLAG_VOLATILE) != 0) &&
                              ((types->flags[type] & TYPE_FLAG_VOLATILE) == 0);
        bool same_element = types->elements[operand.type] == types->elements[type];
        bool using_subptr = from == KIND_POINTER && to == KIND_POINTER &&
                            type_struct_has_using_base(types, types->elements[operand.type], types->elements[type]);
        result = !drops_volatile && (
                 (from == KIND_POINTER && to == KIND_RAWPTR) ||
                 (from == KIND_POINTER && to == KIND_POINTER && (same_element || using_subptr)) ||
                 (from == KIND_MULTI_POINTER && to == KIND_MULTI_POINTER && same_element) ||
                 (from == KIND_POINTER && to == KIND_MULTI_POINTER && same_element) ||
                 (from == KIND_MULTI_POINTER && to == KIND_POINTER && same_element) ||
                 (from == KIND_MULTI_POINTER && to == KIND_RAWPTR));
        if (to == KIND_ANY && !drops_volatile) result = true;
        for (u32 i = 0; to == KIND_UNION && i < types->field_counts[type]; i++) {
            if (types->field_types[types->field_firsts[type] + i] == operand.type) result = true;
        }
    }
    return result;
}

// The member of a group that the arguments fit: the first one in the order
// of the group, as Odin. A polymorphic member fits by its count of parameters,
// and comes after the members that fit by their types.
static u32 group_choose(Checker *c, u32 call, u32 group) {
    Source *s = c->source;
    Types *types = c->types;
    if (c->speculative) {
        // Checking group members records facts on nodes outside this body.
        speculation_fail();
        return 0;
    }
    u32 arguments = s->node_b[call];
    u32 count = list_count(s, arguments);
    u32 members = s->node_a[group];
    Operand operands[64];
    u32 result = 0;
    u32 polymorphic = 0;
    if (count > 64) error_at(c, call, "a call of a group takes 64 arguments at most");
    bool implicit_sel[64] = {false};
    for (u32 i = 0; i < count && i < 64; i++) {
        u32 argument = list_items(s, arguments)[i];
        u32 value = s->node_kinds[argument] == NODE_FIELD_VALUE ? s->node_b[argument] : argument;
        if (s->node_kinds[value] == NODE_IMPLICIT_SELECTOR) {
            implicit_sel[i] = true;
            operands[i] = (Operand){.mode = MODE_INVALID};
        } else {
            operands[i] = check_expression(c, value, TYPE_INVALID);
        }
    }
    for (u32 m = 0; m < list_count(s, members) && result == 0 && count <= 64; m++) {
        u32 member = list_items(s, members)[m];
        // The members name the declarations of the file of the group, not
        // those of the call, and no local of the call.
        u32 call_file = c->current_file;
        u32 saved_first = c->local_first;
        c->current_file = file_of_node(s, group);
        c->local_first = c->local_count;
        Operand operand = check_expression(c, member, TYPE_INVALID);
        c->current_file = call_file;
        c->local_first = saved_first;
        if (operand.mode == MODE_PROCEDURE_GROUP) {
            // The first polymorphic member whose parameter shapes the arguments fit.
            u32 entity = node_names_entity(c->program, member) ? c->program->node_entities[member] : 0;
            bool plain = entity != 0 && c->program->entities.kinds[entity] == ENTITY_PROCEDURE && !(c->program->entities.flags[entity] & ENTITY_GROUP);
            if (polymorphic == 0 && (!plain || polymorphic_fits(c, entity, arguments, operands, count))) polymorphic = member;
            continue;
        }
        if (operand.mode != MODE_VALUE || types->kinds[operand.type] != KIND_PROCEDURE) {
            error_at(c, member, "a member of a group is a procedure");
            continue;
        }
        u32 type = operand.type;
        u32 first = types->field_firsts[type];
        u32 parameter_count = types->field_counts[type];
        bool variadic = (types->flags[type] & TYPE_FLAG_VARIADIC) != 0;
        u32 variadic_index = parameter_count;
        u32 variadic_element = TYPE_INVALID;
        if (variadic) {
            for (u32 p = 0; p < parameter_count; p++) {
                u32 pt = types->field_types[first + p];
                if (types->kinds[pt] == KIND_SLICE) {
                    variadic_index = p;
                    variadic_element = types->elements[pt];
                }
            }
            if (variadic_index == parameter_count && parameter_count > 0) {
                variadic_index = parameter_count - 1;
                variadic_element = types->elements[types->field_types[first + variadic_index]];
            }
        }
        bool fits = variadic ? true : (count <= parameter_count);
        bool given[256] = {false};
        for (u32 i = 0; i < count && fits; i++) {
            u32 argument = list_items(s, arguments)[i];
            u32 value = s->node_kinds[argument] == NODE_FIELD_VALUE ? s->node_b[argument] : argument;
            u32 index = i;
            if (s->node_kinds[argument] == NODE_FIELD_VALUE) {
                index = parameter_count;
                Text name = token_text(s, s->node_tokens[s->node_a[argument]]);
                for (u32 p = 0; p < parameter_count; p++) {
                    if (text_equal(types->field_names[first + p], name)) index = p;
                }
            } else if (variadic && i >= variadic_index) {
                if (implicit_sel[i]) {
                    u32 pt = variadic_element;
                    fits = types->kinds[pt] == KIND_ENUM;
                    if (fits) {
                        Text ename = token_text(s, s->node_tokens[value]);
                        bool found = false;
                        for (u32 ef = 0; ef < types->field_counts[pt]; ef++) {
                            if (text_equal(types->field_names[types->field_firsts[pt] + ef], ename)) { found = true; break; }
                        }
                        fits = found;
                    }
                } else if (i == variadic_index && s->node_kinds[argument] == NODE_UNARY &&
                    s->token_kinds[s->node_tokens[argument]] == TOKEN_ELLIPSIS) {
                    fits = assignable(c, operands[i], types->field_types[first + variadic_index]);
                } else {
                    fits = assignable(c, operands[i], variadic_element);
                }
                if (fits && variadic_index < 256) given[variadic_index] = true;
                continue;
            }
            if (index >= parameter_count || index >= 256 || given[index]) {
                fits = false;
            } else if (implicit_sel[i]) {
                u32 pt = types->field_types[first + index];
                fits = types->kinds[pt] == KIND_ENUM;
                if (fits) {
                    Text ename = token_text(s, s->node_tokens[value]);
                    bool found = false;
                    for (u32 ef = 0; ef < types->field_counts[pt]; ef++) {
                        if (text_equal(types->field_names[types->field_firsts[pt] + ef], ename)) { found = true; break; }
                    }
                    fits = found;
                }
            } else {
                fits = assignable(c, operands[i], types->field_types[first + index]);
            }
            if (fits) given[index] = true;
        }
        for (u32 p = 0; p < parameter_count && p < 256 && fits; p++) {
            if (!given[p] && types->field_nodes[first + p] == 0 && p != variadic_index) fits = false;
        }
        if (fits) result = member;
    }
    if (result == 0) result = polymorphic;
    return result;
}

static Operand check_atomic_method(Checker *c, u32 node, u32 callee_node, Builtin builtin, u32 inner) {
    Source *s = c->source;
    u32 arguments = s->node_b[node];
    u32 count = list_count(s, arguments);
    u32 *items = list_items(s, arguments);
    Operand result = invalid();
    switch (builtin) {
    case BUILTIN_ATOMIC_LOAD:
        if (count > 1) {
            error_at(c, node, "Atomic.load takes at most one argument: an optional memory order");
        } else {
            atomic_orders(c, items, 0, count);
            result = value_operand(inner);
        }
        break;
    case BUILTIN_ATOMIC_STORE:
    case BUILTIN_ATOMIC_ADD:
    case BUILTIN_ATOMIC_SUBTRACT:
    case BUILTIN_ATOMIC_AND:
    case BUILTIN_ATOMIC_OR:
    case BUILTIN_ATOMIC_XOR:
    case BUILTIN_ATOMIC_NAND:
    case BUILTIN_ATOMIC_EXCHANGE: {
        if (count < 1 || count > 2) {
            error_at(c, node, "this Atomic operation takes a value and an optional memory order");
        } else {
            check_value_of_type(c, items[0], inner, "the value has the type");
            atomic_orders(c, items, 1, count);
            bool stores = builtin == BUILTIN_ATOMIC_STORE;
            bool arithmetic = builtin != BUILTIN_ATOMIC_EXCHANGE && !stores;
            if (arithmetic && c->types->kinds[inner] != KIND_INTEGER) {
                error_with_type(c, node, "this Atomic operation takes an integer Atomic(T), not", inner);
            } else {
                result = stores ? (Operand){MODE_NO_VALUE, TYPE_VOID, 0} : value_operand(inner);
            }
        }
        break;
    }
    case BUILTIN_ATOMIC_CAS: {
        if (count < 2 || count > 4) {
            error_at(c, node, "Atomic.compare_exchange takes expected, desired and up to two optional memory orders");
        } else {
            check_value_of_type(c, items[0], inner, "the expected value has the type");
            check_value_of_type(c, items[1], inner, "the new value has the type");
            atomic_orders(c, items, 2, count);
            u32 results[2] = {inner, TYPE_BOOL};
            c->program->node_types[callee_node] = results_type(c, results, 2);
            result = value_operand(type_tuple(c->types, c->types->field_firsts[c->program->node_types[callee_node]], 2));
        }
        break;
    }
    default: break;
    }
    return result;
}

static Operand check_call(Checker *c, u32 node, u32 expected) {
    Source *s = c->source;
    Types *types = c->types;
    Entities *e = &c->program->entities;
    u32 callee_node = s->node_a[node];
    u32 arguments = s->node_b[node];
    u32 count = list_count(s, arguments);
    u32 *items = list_items(s, arguments);
    Operand callee = check_expression(c, callee_node, TYPE_INVALID);
    Operand result = invalid();
    if (callee.mode == MODE_PROCEDURE_GROUP && (e->flags[c->program->node_entities[callee_node]] & ENTITY_GROUP)) {
        // The callee is the member that the arguments fit.
        u32 member = group_choose(c, node, e->constants[c->program->node_entities[callee_node]]);
        if (member == 0) {
            error_at(c, node, "no procedure of the group takes these arguments");
            callee = invalid();
        } else {
            callee = operand_of_entity(c, callee_node, c->program->node_entities[member]);
        }
    }
    if (callee.mode == MODE_INVALID) {
        // A diagnostic exists; check the arguments for their own faults.
        for (u32 i = 0; i < count; i++) check_expression(c, items[i], TYPE_INVALID);
    } else if (callee.mode == MODE_PROCEDURE_GROUP && c->speculative) {
        // An instance is registered and checked on one thread.
        speculation_fail();
    } else if (callee.mode == MODE_PROCEDURE_GROUP) {
        u32 entity = c->program->node_entities[callee_node];
        if (e->kinds[entity] == ENTITY_TYPE) {
            u32 type = instantiate_record(c, node, entity);
            if (type != TYPE_INVALID) {
                result.mode = MODE_TYPE;
                result.type = type;
            }
        } else {
            u32 instance = instantiate_procedure(c, node, callee_node, entity, &result);
            context_call(c, instance, node);
        }
    } else if (callee.mode == MODE_BUILTIN) {
        if (s->node_kinds[callee_node] == NODE_SELECTOR && c->program->node_entities[callee_node] == 0) {
            result = check_atomic_method(c, node, callee_node, (Builtin)callee.constant, callee.type);
        } else {
            u32 entity = c->program->node_entities[callee_node];
            result = check_builtin(c, node, (Builtin)e->procedures[entity], expected);
        }
    } else if (callee.mode == MODE_TYPE) {
        if (count != 1 || s->node_kinds[items[0]] == NODE_FIELD_VALUE) error_at(c, node, "a conversion takes one value");
        else result = check_conversion(c, node, callee.type, items[0], false);
    } else if (types->kinds[callee.type] != KIND_PROCEDURE) {
        error_with_type(c, callee_node, "this value is not a procedure: it is of the type", callee.type);
    } else {
        u32 type = callee.type;
        u32 first = types->field_firsts[type];
        u32 parameter_count = types->field_counts[type];
        u32 result_count = types->result_counts[type];
        bool ok = true;
        bool named = false;
        // A variadic procedure: positional arguments from its variadic
        // parameter on are its elements, or one spread ..xs is its slice.
        u32 variadic_index = 0xFFFFFFFFu;
        if ((types->flags[type] & TYPE_FLAG_VARIADIC) != 0) {
            for (u32 p = 0; p < parameter_count; p++) {
                if ((types->field_flags[first + p] & FIELD_VARIADIC) != 0) {
                    variadic_index = p;
                    break;
                }
            }
        }
        bool variadic = variadic_index != 0xFFFFFFFFu;
        // The argument for each parameter: positional first, then by name.
        u32 given[256];
        for (u32 i = 0; i < parameter_count && i < 256; i++) given[i] = 0;
        if (parameter_count > 256) {
            error_at(c, node, "a procedure takes 256 parameters at most");
            ok = false;
        }
        for (u32 i = 0; i < count && ok; i++) {
            u32 argument = items[i];
            u32 index = i;
            u32 value_node = argument;
            if (variadic && i >= variadic_index && s->node_kinds[argument] != NODE_FIELD_VALUE) {
                u32 slice = types->field_types[first + variadic_index];
                bool spread = s->node_kinds[argument] == NODE_UNARY && s->token_kinds[s->node_tokens[argument]] == TOKEN_ELLIPSIS;
                if (named) {
                    error_at(c, argument, "an argument by position comes before the arguments by name");
                    ok = false;
                } else if (spread && (i != variadic_index || (i + 1 < count && s->node_kinds[items[i + 1]] != NODE_FIELD_VALUE))) {
                    error_at(c, argument, "..xs is the one argument of the variadic parameter");
                    ok = false;
                } else if (spread) {
                    check_value_of_type(c, s->node_a[argument], slice, "the spread has the type");
                } else {
                    check_value_of_type(c, argument, types->elements[slice], "the argument has the type");
                }
                given[variadic_index] = argument;
                continue;
            }
            if (s->node_kinds[argument] == NODE_FIELD_VALUE) {
                named = true;
                u32 name_node = s->node_a[argument];
                value_node = s->node_b[argument];
                index = parameter_count;
                if (s->node_kinds[name_node] == NODE_NAME) {
                    Text name = token_text(s, s->node_tokens[name_node]);
                    for (u32 p = 0; p < parameter_count; p++) {
                        if (text_equal(types->field_names[first + p], name)) index = p;
                    }
                }
                if (index == parameter_count) {
                    error_at(c, name_node, "the procedure has no parameter of this name");
                    ok = false;
                }
            } else if (named) {
                error_at(c, argument, "an argument by position comes before the arguments by name");
                ok = false;
            } else if (index >= parameter_count) {
                error_at(c, argument, "the procedure takes fewer arguments");
                ok = false;
            }
            if (ok && given[index] != 0) {
                error_at(c, argument, "this parameter has a value already");
                ok = false;
            }
            bool alone = count == 1 && value_node == argument && s->node_kinds[argument] == NODE_CALL && !variadic;
            if (ok && alone) {
                // A call with several results as the one argument: its results
                // are the first arguments, as in Odin.
                Operand operand = check_expression(c, value_node, types->field_types[first + index]);
                if (operand.mode == MODE_VALUE && types->kinds[operand.type] == KIND_TUPLE) {
                    u32 result_first = types->field_firsts[operand.type];
                    u32 result_count = types->field_counts[operand.type];
                    if (result_count > parameter_count) {
                        error_at(c, argument, "the call gives more results than the procedure takes arguments");
                        ok = false;
                    }
                    for (u32 r = 0; r < result_count && ok; r++) {
                        given[r] = value_node;
                        if (types->field_types[result_first + r] != types->field_types[first + r]) {
                            error_with_type(c, argument, "a result of the call has another type than its parameter:", types->field_types[result_first + r]);
                            ok = false;
                        }
                    }
                } else {
                    given[index] = value_node;
                    convert_to(c, value_node, &operand, types->field_types[first + index], "the argument has the type");
                }
            } else if (ok) {
                given[index] = value_node;
                check_value_of_type(c, value_node, types->field_types[first + index], "the argument has the type");
            }
        }
        for (u32 p = 0; p < parameter_count && ok; p++) {
            if (given[p] == 0 && types->field_nodes[first + p] == 0 && p != variadic_index) {
                error_at(c, node, "an argument is missing: this parameter has no default value");
                ok = false;
            } else if (given[p] == 0 && types->field_nodes[first + p] != 0 && is_context_default(s, types->field_nodes[first + p])) {
                context_read(c, node);
            }
        }
        if (ok) {
            // A direct call may read the context through its callee; an
            // indirect call of the default form may, always.
            u32 callee_entity = node_names_entity(c->program, callee_node) ? c->program->node_entities[callee_node] : 0;
            if (callee_entity != 0 && e->kinds[callee_entity] == ENTITY_PROCEDURE) context_call(c, e->procedures[callee_entity], node);
            else if (types->call_forms[type] == CALL_FORM_DEFAULT) context_read(c, node);
            if (result_count == 0) {
                result.mode = MODE_NO_VALUE;
                result.type = TYPE_VOID;
            } else if (result_count == 1) {
                result = value_operand(types->field_types[first + parameter_count]);
            } else {
                result = value_operand(type_tuple(types, first + parameter_count, result_count));
            }
        }
    }
    record(c, node, result);
    return result;
}

static Operand check_ternary(Checker *c, u32 node, u32 expected) {
    Source *s = c->source;
    Constants *k = &c->program->constants;
    u32 fields = s->node_a[node];
    u32 condition_node = record_field(s, fields, 0);
    u32 then_node = record_field(s, fields, 1);
    u32 else_node = record_field(s, fields, 2);
    Operand result = invalid();
    Operand condition = check_value_of_type(c, condition_node, TYPE_BOOL, "the condition has the type");
    Operand then_value = check_expression(c, then_node, expected);
    Operand else_value = check_expression(c, else_node, expected != TYPE_INVALID ? expected : then_value.type);
    bool is_when = s->token_kinds[s->node_tokens[node]] == TOKEN_HASH;
    if (condition.mode != MODE_INVALID && then_value.mode != MODE_INVALID && else_value.mode != MODE_INVALID &&
        unify(c, then_node, &then_value, else_node, &else_value)) {
        if (condition.mode == MODE_CONSTANT && then_value.mode == MODE_CONSTANT && else_value.mode == MODE_CONSTANT) {
            result = k->integers[condition.constant].low != 0 ? then_value : else_value;
        } else if (is_when && condition.mode != MODE_CONSTANT) {
            error_at(c, condition_node, "the condition of #if is a constant");
        } else {
            // Untyped constants take the type of the place when both fit it.
            u32 type = type_default(c->types, then_value.type);
            bool to_expected = expected != TYPE_INVALID && type_is_untyped(c->types, then_value.type) && !type_is_untyped(c->types, expected) &&
                               assignable(c, then_value, expected) && assignable(c, else_value, expected);
            if (to_expected) type = expected;
            convert_to(c, then_node, &then_value, type, "the value");
            convert_to(c, else_node, &else_value, type, "the value");
            result = value_operand(type);
        }
    }
    record(c, node, result);
    return result;
}

Operand check_expression(Checker *c, u32 node, u32 expected) {
    Source *s = c->source;
    Operand result = invalid();
    switch ((Node_Kind)s->node_kinds[node]) {
    case NODE_NAME: result = check_name(c, node); break;
    case NODE_CONTEXT:
        // A value, not a variable: a change of the context is a push_context.
        context_read(c, node);
        result = value_operand(c->program->context_type);
        record(c, node, result);
        break;
    case NODE_INTEGER:
    case NODE_FLOAT:
    case NODE_STRING:
    case NODE_RUNE:
        result = check_literal(c, node);
        record(c, node, result);
        break;
    case NODE_UNARY: result = check_unary(c, node, expected); break;
    case NODE_BINARY:
        if (s->token_kinds[s->node_tokens[node]] == TOKEN_IS) result = check_is(c, node);
        else result = check_binary(c, node, expected);
        break;
    case NODE_TERNARY: result = check_ternary(c, node, expected); break;
    case NODE_CALL: result = check_call(c, node, expected); break;
    case NODE_CAST: {
        bool is_transmute = s->token_kinds[s->node_tokens[node]] == TOKEN_TRANSMUTE;
        u32 type = check_type(c, s->node_a[node]);
        result = check_conversion(c, node, type, s->node_b[node], is_transmute);
        break;
    }
    case NODE_AUTO_CAST: {
        if (expected == TYPE_INVALID) error_at(c, node, "auto_cast needs a type from its place");
        else result = check_conversion(c, node, expected, s->node_a[node], false);
        break;
    }
    case NODE_ADDRESS: {
        Operand operand = check_expression(c, s->node_a[node], expected != TYPE_INVALID && c->types->kinds[expected] == KIND_POINTER ? c->types->elements[expected] : TYPE_INVALID);
        bool literal = s->node_kinds[s->node_a[node]] == NODE_COMPOUND && operand.mode == MODE_VALUE;
        // &u.(T) of a union variable, or &p.(T) of a pointer to a union: the
        // variant in place, as in Odin.
        u32 place = s->node_a[node];
        bool through_pointer = s->node_kinds[place] == NODE_TYPE_ASSERTION && c->types->kinds[c->program->node_types[s->node_a[place]]] == KIND_POINTER;
        bool variant = s->node_kinds[place] == NODE_TYPE_ASSERTION && operand.mode == MODE_VALUE &&
                       (c->program->node_modes[s->node_a[place]] == MODE_VARIABLE || through_pointer);
        if (variant) place = s->node_a[place];
        if (operand.mode == MODE_VARIABLE || literal || variant) {
            mark_address_taken(c, place);
            result = value_operand(type_pointer(c->types, operand.type));
        } else if (operand.mode != MODE_INVALID) {
            error_at(c, node, "& takes a variable: this value has no address");
        }
        record(c, node, result);
        break;
    }
    case NODE_DEREFERENCE: {
        Operand operand = check_expression(c, s->node_a[node], TYPE_INVALID);
        if (operand.mode != MODE_INVALID && c->types->kinds[operand.type] != KIND_POINTER) {
            error_with_type(c, node, "^ takes a pointer, not", operand.type);
        } else if (operand.mode != MODE_INVALID) {
            result.mode = MODE_VARIABLE;
            result.type = c->types->elements[operand.type];
        }
        record(c, node, result);
        break;
    }
    case NODE_PROCEDURE: {
        u32 type = check_procedure_type(c, s->node_a[node]);
        u32 proc_id = NO_PROCEDURE;
        if (record_field(s, s->node_b[node], 0) == 0) {
            error_at(c, node, "a procedure with no body is a declaration at the level of the file");
        } else if (!c->speculative && !c->rechecking && c->instance_depth == 0 && c->program->node_entities[node] > 0 &&
                   c->procedure_complete[c->program->node_entities[node] - 1]) {
            proc_id = c->program->node_entities[node] - 1;
            result = value_operand(c->program->procedure_types[proc_id]);
        } else {
            u32 procedure = procedure_register(c, node, 0, type);
            // A literal inside a body is checked where it stands, so it sees
            // the constants and types of the scopes around it. Snapshot it so
            // multiple polymorphic instantiations keep distinct typed bodies.
            if (c->procedure != NO_PROCEDURE) check_procedure_body(c, procedure);
            proc_id = procedure;
            result = value_operand(type);
        }
        record(c, node, result);
        if (proc_id != NO_PROCEDURE && !c->speculative) c->program->node_entities[node] = proc_id + 1;
        break;
    }
    case NODE_POINTER_TYPE:
    case NODE_MULTI_POINTER_TYPE:
    case NODE_SLICE_TYPE:
    case NODE_ARRAY_TYPE:
    case NODE_DISTINCT_TYPE:
    case NODE_STRUCT_TYPE:
    case NODE_UNION_TYPE:
    case NODE_ENUM_TYPE:
    case NODE_PROCEDURE_TYPE:
    case NODE_TYPEID_TYPE:
    case NODE_BIT_SET_TYPE:
        result.mode = MODE_TYPE;
        result.type = check_type(c, node);
        if (result.type == TYPE_INVALID) result.mode = MODE_INVALID;
        record(c, node, result);
        break;
    case NODE_TAGGED: {
        Text name = token_text(s, s->node_tokens[node]);
        if (text_equal(name, TEXT("simd")) || text_equal(name, TEXT("type")) || text_equal(name, TEXT("soa")) ||
            text_equal(name, TEXT("sparse")) || text_equal(name, TEXT("partial"))) {
            result.mode = MODE_TYPE;
            result.type = check_type(c, node);
            if (result.type == TYPE_INVALID) result.mode = MODE_INVALID;
        } else if (text_equal(name, TEXT("force_inline")) || text_equal(name, TEXT("force_no_inline"))) {
            result = check_expression(c, s->node_a[node], expected);
        } else if (text_equal(name, TEXT("code"))) {
            // #code { ... }: a constant Code, the block node; #insert parses it again.
            u32 code = prelude_type(c, TEXT("Code"));
            if (code != TYPE_INVALID) result = constant_operand(code, constant_integer(c, int128_from_u64(s->node_a[node])));
        } else if (text_equal(name, TEXT("run"))) {
            // The value of the expression, computed now: a constant.
            u32 inner = s->node_a[node];
            Operand value = check_expression(c, inner, expected);
            if (value.mode == MODE_CONSTANT || value.mode == MODE_INVALID) {
                result = value;
            } else if (value.mode == MODE_NO_VALUE) {
                result = run_expression(c, node, inner, TYPE_VOID);
            } else if (value.mode == MODE_VALUE || value.mode == MODE_VARIABLE) {
                u32 type = type_default(c->types, value.type);
                convert_to(c, inner, &value, type, "the value of the #run");
                result = run_expression(c, node, inner, type);
            } else {
                error_at(c, node, "#run takes an expression with a value, or a call");
            }
        } else {
            error_at(c, node, "this directive comes with the compile-time code of this compiler");
        }
        record(c, node, result);
        break;
    }
    case NODE_DIRECTIVE: {
        Text name = token_text(s, s->node_tokens[node]);
        if (text_equal(name, TEXT("config"))) {
            // #config(NAME, default): the value of --define NAME=value, else the default.
            u32 arguments = s->node_a[node];
            if (arguments == 0 || list_count(s, arguments) != 2 || s->node_kinds[list_items(s, arguments)[0]] != NODE_NAME) {
                error_at(c, node, "#config takes a name and a default constant");
            } else {
                Types *types = c->types;
                Operand fallback = check_expression(c, list_items(s, arguments)[1], expected);
                Text key = token_text(s, s->node_tokens[list_items(s, arguments)[0]]);
                const Compile_Options *options = s->options;
                Text given = {NULL, 0};
                bool defined = false;
                for (u32 i = 0; options != NULL && i < options->define_count; i++) {
                    if (text_equal(options->define_names[i], key)) {
                        given = options->define_values[i];
                        defined = true;
                    }
                }
                if (fallback.mode != MODE_CONSTANT) {
                    error_at(c, node, "the default of #config is a constant");
                } else if (!defined) {
                    result = fallback;
                } else if (type_is_boolean(types, fallback.type)) {
                    bool truth = text_equal(given, TEXT("true"));
                    if (!truth && !text_equal(given, TEXT("false"))) error_at(c, node, "--define gives this name true or false");
                    result = constant_operand(fallback.type, constant_boolean(c, truth));
                } else if (type_is_integer(types, fallback.type)) {
                    Int128 value;
                    bool negative = given.count > 0 && given.bytes[0] == '-';
                    Text digits = negative ? (Text){given.bytes + 1, given.count - 1} : given;
                    if (!integer_literal(digits, &value)) error_at(c, node, "--define gives this name an integer");
                    if (negative) value = int128_negate(value);
                    result = constant_operand(fallback.type, constant_integer(c, value));
                } else if (types->kinds[fallback.type] == KIND_STRING || types->kinds[fallback.type] == KIND_UNTYPED_STRING) {
                    result = constant_operand(fallback.type, constant_string(c, given));
                } else {
                    error_with_type(c, node, "#config takes a boolean, an integer or a string, not", fallback.type);
                }
            }
        } else if (text_equal(name, TEXT("defined"))) {
            // #defined(name): whether the name is declared where the directive stands.
            u32 arguments = s->node_a[node];
            if (arguments == 0 || list_count(s, arguments) != 1 || s->node_kinds[list_items(s, arguments)[0]] != NODE_NAME) {
                error_at(c, node, "#defined takes a name");
            } else {
                bool found = scope_lookup(c, token_text(s, s->node_tokens[list_items(s, arguments)[0]])) != 0;
                result = constant_operand(TYPE_UNTYPED_BOOLEAN, constant_boolean(c, found));
            }
        } else if (text_equal(name, TEXT("location")) || text_equal(name, TEXT("caller_location"))) {
            // A Source_Place: the lowering builds it at the place of the
            // directive, or for #caller_location at the place of the call.
            u32 place = place_type(c);
            if (place != TYPE_INVALID) result = value_operand(place);
        } else if (text_equal(name, TEXT("load"))) {
            // #load("name"): the bytes of a file, from the folder of the
            // file, as a constant string; #load("name", []T): the same
            // bytes as a slice of T, as in Odin.
            u32 arguments = s->node_a[node];
            u32 count = arguments != 0 ? list_count(s, arguments) : 0;
            Operand path = count == 1 || count == 2 ? check_expression(c, list_items(s, arguments)[0], TYPE_STRING) : invalid();
            u32 slice = count == 2 ? check_type(c, list_items(s, arguments)[1]) : TYPE_INVALID;
            if (path.mode != MODE_CONSTANT || c->program->constants.kinds[path.constant] != CONSTANT_STRING) {
                error_at(c, node, "#load takes the name of a file as a constant string, and a slice type");
            } else if (count == 2 && (slice == TYPE_INVALID || c->types->kinds[slice] != KIND_SLICE || c->types->sizes[c->types->elements[slice]] == 0)) {
                error_at(c, list_items(s, arguments)[1], "the second argument of #load is a slice type, as []u32");
            } else {
                Text bytes;
                if (source_read_input(c->arena, s, c->current_file, c->program->constants.strings[path.constant], &bytes)) {
                    u64 size = count == 2 ? c->types->sizes[c->types->elements[slice]] : 1;
                    if (bytes.count % size != 0) error_with_type(c, node, "the file is not a whole count of elements of", c->types->elements[slice]);
                    else result = constant_operand(count == 2 ? slice : TYPE_UNTYPED_STRING, constant_string(c, bytes));
                } else {
                    error_at(c, node, "#load cannot read this file: its path is from the folder of the file");
                }
            }
        } else if (text_equal(name, TEXT("line")) || text_equal(name, TEXT("file")) || text_equal(name, TEXT("procedure"))) {
            // The place of the directive, as a constant.
            u32 file;
            u32 line;
            u32 column;
            source_place(s, s->token_starts[s->node_tokens[node]], &file, &line, &column);
            if (text_equal(name, TEXT("line"))) {
                result = constant_operand(TYPE_UNTYPED_INTEGER, constant_integer(c, int128_from_u64(line)));
            } else if (text_equal(name, TEXT("file"))) {
                result = constant_operand(TYPE_UNTYPED_STRING, constant_string(c, s->file_paths[file]));
            } else if (c->procedure == NO_PROCEDURE) {
                error_at(c, node, "#procedure names the procedure around it, and here there is none");
            } else {
                result = constant_operand(TYPE_UNTYPED_STRING, constant_string(c, procedure_name(c->program, c->procedure)));
            }
        } else if (text_equal(name, TEXT("assert"))) {
            u32 arguments = s->node_a[node];
            if (arguments == 0 || list_count(s, arguments) < 1 || list_count(s, arguments) > 2) {
                error_at(c, node, "#assert takes a constant condition and an optional message");
            } else {
                Operand condition = check_expression(c, list_items(s, arguments)[0], TYPE_BOOL);
                if (condition.mode != MODE_CONSTANT || !type_is_boolean(c->types, condition.type)) {
                    error_at(c, node, "#assert takes a constant boolean");
                } else if (c->program->constants.integers[condition.constant].low == 0) {
                    error_at(c, node, "the condition of this #assert is false");
                }
            }
            result.mode = MODE_NO_VALUE;
            result.type = TYPE_VOID;
        } else {
            error_at(c, node, "this directive comes with a later layer of the compiler");
        }
        record(c, node, result);
        break;
    }
    case NODE_SELECTOR: result = check_selector(c, node); break;
    case NODE_IMPLICIT_SELECTOR: result = check_implicit_selector(c, node, expected); break;
    case NODE_INDEX: result = check_index(c, node); break;
    case NODE_COMPOUND: result = check_compound(c, node, expected); break;
    case NODE_SLICE: result = check_slice(c, node); break;
    case NODE_TYPE_ASSERTION: result = check_type_assertion(c, node); break;
    case NODE_OR_RETURN:
    case NODE_OR_ELSE: result = check_or(c, node, expected); break;
    case NODE_OR_BRANCH:
        if (c->target_count == c->target_first) error_at(c, node, "or_break and or_continue are in a loop");
        result = check_or(c, node, expected);
        break;
    case NODE_POLYMORPHIC_TYPE: {
        // $T or $N in the body of an instance: the name that the instance binds.
        u32 found = scope_lookup(c, token_text(s, s->node_tokens[node]));
        Entities *e = &c->program->entities;
        if (found == 0) {
            error_at(c, node, "this parameter of a polymorphic declaration has no value here");
        } else if (e->kinds[found - 1] == ENTITY_TYPE) {
            result.mode = MODE_TYPE;
            result.type = e->types[found - 1];
        } else if (e->kinds[found - 1] == ENTITY_CONSTANT) {
            result = constant_operand(e->types[found - 1], e->constants[found - 1]);
        }
        record(c, node, result);
        break;
    }
    case NODE_UNDEFINED:
        error_at(c, node, "--- is the value of a declaration only");
        break;
    default:
        error_at(c, node, "this expression comes with a later layer of the compiler");
        break;
    }
    return result;
}
