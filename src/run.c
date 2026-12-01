// The interpreter of compile-time code: it runs the SSA IR of the compiler,
// with the memory model of the target, in a memory of its own
// (src/md/features/metaprogramming.md, "The interpreter").
#include "checker.h"
#include "data.h"
#include "ir.h"

#define RUN_DEPTH_MOST 1024
#define RUN_STEPS_MOST ((u64)1 << 32)
#define RUN_MEMORY_MOST ((u64)1 << 32)

typedef struct Interpreter {
    Checker *checker;
    Program *program;
    Arena arena;         // the IR of the procedures, for the whole compile
    Ir **irs;            // for each procedure, its IR, or NULL before its first call
    Arena memory;        // the stack of the runs, at VIRTUAL_RUN
    Arena data;          // the copy of data that runs write, at VIRTUAL_DATA
    u64 data_copied;
    u64 context;
    u64 steps;
    u32 depth;
    const char *fault;   // NULL, or why the run stopped
    u32 fault_procedure; // where it stopped
} Interpreter;

static void fault(Interpreter *in, const char *what, u32 procedure) {
    if (in->fault == NULL) {
        in->fault = what;
        in->fault_procedure = procedure;
    }
}

// The bytes at an address of the interpreter, or NULL after a fault.
static u8 *memory_at(Interpreter *in, u64 address, u64 size, bool write, u32 procedure) {
    Program *program = in->program;
    u8 *result = NULL;
    if (address >= VIRTUAL_RUN && address - VIRTUAL_RUN + size <= in->memory.used) {
        result = in->memory.base + (address - VIRTUAL_RUN);
    } else if (address >= VIRTUAL_RODATA && address - VIRTUAL_RODATA + size <= program->rodata.used) {
        if (write) fault(in, "a write to constant data", procedure);
        else result = program->rodata.base + (address - VIRTUAL_RODATA);
    } else if (address >= VIRTUAL_DATA && address - VIRTUAL_DATA + size <= program->data.used) {
        // The variables of the file: a copy, so a run does not change the image.
        if (in->data_copied < program->data.used) {
            u64 count = program->data.used - in->data_copied;
            u8 *to = arena_push(&in->data, count, 1);
            memcpy(to, program->data.base + in->data_copied, count);
            in->data_copied = program->data.used;
        }
        result = in->data.base + (address - VIRTUAL_DATA);
    } else {
        fault(in, address < 4096 ? "a read or a write through nil" : "a read or a write outside the memory of the run", procedure);
    }
    return result;
}

static i64 canonical(Ir_Type type, i64 value) {
    i64 result = value;
    switch (type) {
    case IR_S8: result = (i8)value; break;
    case IR_U8: result = (u8)value; break;
    case IR_S16: result = (i16)value; break;
    case IR_U16: result = (u16)value; break;
    case IR_S32: result = (i32)value; break;
    case IR_U32: case IR_F32: result = (u32)value; break;
    default: break;
    }
    return result;
}

static u64 type_size(Ir_Type type) {
    u64 result = 8;
    switch (type) {
    case IR_S8: case IR_U8: result = 1; break;
    case IR_S16: case IR_U16: result = 2; break;
    case IR_S32: case IR_U32: case IR_F32: result = 4; break;
    default: break;
    }
    return result;
}

static float bits_f32(i64 value) {
    u32 bits = (u32)value;
    float result;
    memcpy(&result, &bits, 4);
    return result;
}

static double bits_f64(i64 value) {
    double result;
    memcpy(&result, &value, 8);
    return result;
}

static i64 f32_bits(float value) {
    u32 bits;
    memcpy(&bits, &value, 4);
    return (i64)bits;
}

static i64 f64_bits(double value) {
    i64 bits;
    memcpy(&bits, &value, 8);
    return bits;
}

// cvttsd2si with a 64-bit target: toward zero, and 2^63 as the integer of a
// NaN or of a value out of range, as the processor gives.
static i64 truncate_signed(double value) {
    i64 result = (i64)((u64)1 << 63);
    if (value > -9223372036854775808.0 - 1.0 && value < 9223372036854775808.0) result = (i64)value;
    return result;
}

static i64 float_convert(Ir_Type to, Ir_Type from, u8 signs, i64 value) {
    bool source_signed = (signs & 1) != 0;
    bool target_signed = (signs & 2) != 0;
    bool from_float = ir_type_is_float(from);
    bool to_float = ir_type_is_float(to);
    i64 result = 0;
    if (from_float && to_float) {
        double x = from == IR_F32 ? (double)bits_f32(value) : bits_f64(value);
        result = to == IR_F32 ? f32_bits((float)x) : f64_bits(x);
    } else if (to_float) {
        if (!source_signed && from == IR_64) result = to == IR_F32 ? f32_bits((float)(u64)value) : f64_bits((double)(u64)value);
        else result = to == IR_F32 ? f32_bits((float)value) : f64_bits((double)value);
    } else {
        double x = from == IR_F32 ? (double)bits_f32(value) : bits_f64(value);
        if (!target_signed && to == IR_64 && x >= 9223372036854775808.0) {
            result = (i64)((u64)truncate_signed(x - 9223372036854775808.0) ^ ((u64)1 << 63));
        } else {
            result = truncate_signed(x);
        }
        result = canonical(to, result);
    }
    return result;
}

static i64 float_binary(Ir_Op op, Ir_Type type, i64 a, i64 b) {
    i64 result = 0;
    if (type == IR_F32) {
        float x = bits_f32(a);
        float y = bits_f32(b);
        float r = op == IR_ADD ? x + y : op == IR_SUBTRACT ? x - y : op == IR_MULTIPLY ? x * y : x / y;
        result = f32_bits(r);
    } else {
        double x = bits_f64(a);
        double y = bits_f64(b);
        double r = op == IR_ADD ? x + y : op == IR_SUBTRACT ? x - y : op == IR_MULTIPLY ? x * y : x / y;
        result = f64_bits(r);
    }
    return result;
}

static bool float_compare(Ir_Op op, Ir_Type type, i64 a, i64 b) {
    double x = type == IR_F32 ? (double)bits_f32(a) : bits_f64(a);
    double y = type == IR_F32 ? (double)bits_f32(b) : bits_f64(b);
    bool result = false;
    switch (op) {
    case IR_EQUAL: result = x == y; break;
    case IR_NOT_EQUAL: result = x != y; break;
    case IR_LESS: result = x < y; break;
    case IR_LESS_EQUAL: result = x <= y; break;
    case IR_GREATER: result = x > y; break;
    case IR_GREATER_EQUAL: result = x >= y; break;
    default: break;
    }
    return result;
}

static Ir *procedure_ir(Interpreter *in, u32 procedure) {
    Checker *c = in->checker;
    Program *program = in->program;
    Ir *result = in->irs[procedure];
    if (result == NULL) {
        u32 errors = program->source.error_count;
        if (!c->procedure_done[procedure]) check_procedure_body(c, procedure);
        if (program->procedure_imports[procedure]) {
            fault(in, "it calls a procedure with no body: the build binds it, and a run has no binding", procedure);
        } else if (!c->procedure_complete[procedure]) {
            fault(in, "it calls a procedure whose check is not complete: a #run inside it", procedure);
        } else if (program->source.error_count != errors) {
            fault(in, "it calls a procedure with faults", procedure);
        } else {
            result = ARENA_PUSH_ARRAY(&in->arena, Ir, 1);
            lower(&in->arena, program, procedure, result);
            if (program->source.error_count != errors) {
                fault(in, "it calls a procedure that the compiler cannot lower yet", procedure);
                result = NULL;
            } else {
                in->irs[procedure] = result;
            }
        }
    }
    return result;
}

static void execute(Interpreter *in, Ir *ir, u32 procedure, const i64 *arguments, u32 argument_count, i64 *results, bool keep);

static void call(Interpreter *in, u32 target, const i64 *arguments, u32 count, i64 *results, u32 procedure) {
    Ir *ir = target < in->program->procedure_count ? procedure_ir(in, target) : NULL;
    if (target >= in->program->procedure_count) fault(in, "a call of an address that is no procedure", procedure);
    if (ir != NULL && in->fault == NULL) {
        if (in->depth == RUN_DEPTH_MOST) {
            fault(in, "the calls go deeper than 1024", target);
        } else {
            in->depth++;
            execute(in, ir, target, arguments, count, results, false);
            in->depth--;
        }
    }
}

// The arguments of a call. The list holds the hidden pointer of the results
// first, when the callee has one.
static u32 call_arguments(Ir *ir, i64 *values, u32 v, i64 *out) {
    u32 count = 0;
    u32 list = ir->c[v];
    for (u32 i = 0; i < ir->extra.items[list] && count < 260; i++) out[count++] = values[ir->extra.items[list + 1 + i]];
    return count;
}

// keep: the slots of the frame stay, for the value of a #run that lives in them.
static void execute(Interpreter *in, Ir *ir, u32 procedure, const i64 *arguments, u32 argument_count, i64 *results, bool keep) {
    Temp frame = temp_begin(&in->memory);
    Temp scratch = scratch_begin(NULL, 0);
    i64 *values = ARENA_PUSH_ARRAY(scratch.arena, i64, ir->count + 1);
    // The results 1 to 3 of each call, for IR_RESULT.
    i64 *more = ARENA_PUSH_ARRAY(scratch.arena, i64, (u64)ir->count * 3 + 1);
    i64 *incoming = ARENA_PUSH_ARRAY(scratch.arena, i64, ir->count + 1);
    // The values that are no instruction: constants, slots, data, procedures.
    for (u32 v = 0; v < ir->count; v++) {
        switch ((Ir_Op)ir->ops[v]) {
        case IR_CONSTANT: values[v] = ir->constants[v]; break;
        case IR_SLOT: {
            u8 *slot = arena_push(&in->memory, ir->a[v], ir->b[v] < 8 ? 8 : ir->b[v]);
            if (in->memory.used > RUN_MEMORY_MOST) fault(in, "the stack of the run passed 4 GiB", procedure);
            values[v] = (i64)(VIRTUAL_RUN + (u64)(slot - in->memory.base));
            break;
        }
        case IR_DATA: values[v] = (i64)((ir->a[v] == SECTION_RODATA ? VIRTUAL_RODATA : VIRTUAL_DATA) + ir->b[v]); break;
        case IR_PROCEDURE: values[v] = (i64)(VIRTUAL_CODE + (u64)ir->a[v] * 16); break;
        default: break;
        }
    }
    u32 block = 0;
    u32 previous = 0xFFFFFFFFu;
    bool done = false;
    while (!done && in->fault == NULL) {
        U32_Array *list = &ir->block_instructions[block];
        // The phis take their values from the edge, all at once.
        u32 first = 0;
        if (previous != 0xFFFFFFFFu) {
            U32_Array *predecessors = &ir->block_predecessors[block];
            u32 index = 0;
            while (index < predecessors->count && predecessors->items[index] != previous) index++;
            while (first < list->count && ir->ops[list->items[first]] == IR_PHI) {
                u32 phi = list->items[first];
                incoming[first] = values[ir->extra.items[ir->c[phi] + 1 + index]];
                first++;
            }
            for (u32 i = 0; i < first; i++) values[list->items[i]] = incoming[i];
        }
        u32 next = 0xFFFFFFFFu;
        for (u32 k = first; k < list->count && next == 0xFFFFFFFFu && !done && in->fault == NULL; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir->ops[v];
            Ir_Type type = (Ir_Type)ir->types[v];
            u32 a = ir->a[v];
            u32 b = ir->b[v];
            i64 x = a != IR_NO_VALUE && a < ir->count ? values[a] : 0;
            i64 y = b != IR_NO_VALUE && b < ir->count ? values[b] : 0;
            bool is_signed = ir->b2[v] != 0;
            Ir_Type operand_type = a != IR_NO_VALUE && a < ir->count ? (Ir_Type)ir->types[a] : IR_VOID;
            if (++in->steps > RUN_STEPS_MOST) fault(in, "the run passed its bound of 2^32 instructions", procedure);
            switch (op) {
            case IR_NOP: case IR_CONSTANT: case IR_SLOT: case IR_DATA: case IR_PROCEDURE: case IR_PHI: break;
            case IR_PARAMETER: values[v] = a < argument_count ? canonical(type, arguments[a]) : 0; break;
            case IR_ADD: case IR_SUBTRACT: case IR_MULTIPLY:
                if (ir_type_is_float(operand_type)) values[v] = float_binary(op, operand_type, x, y);
                else values[v] = canonical(type, (i64)(op == IR_ADD ? (u64)x + (u64)y : op == IR_SUBTRACT ? (u64)x - (u64)y : (u64)x * (u64)y));
                break;
            case IR_DIVIDE: case IR_REMAINDER:
                if (ir_type_is_float(operand_type)) {
                    values[v] = float_binary(IR_DIVIDE, operand_type, x, y);
                } else if (y == 0) {
                    fault(in, "a division by zero", procedure);
                } else if (is_signed) {
                    if (x == (i64)((u64)1 << 63) && y == -1) fault(in, "a division of the least integer by -1", procedure);
                    else values[v] = canonical(type, op == IR_DIVIDE ? x / y : x % y);
                } else {
                    values[v] = canonical(type, (i64)(op == IR_DIVIDE ? (u64)x / (u64)y : (u64)x % (u64)y));
                }
                break;
            case IR_AND: values[v] = canonical(type, x & y); break;
            case IR_OR: values[v] = canonical(type, x | y); break;
            case IR_XOR: values[v] = canonical(type, x ^ y); break;
            case IR_SHIFT_LEFT:
            case IR_SHIFT_RIGHT: {
                u64 count = (u64)y;
                i64 r;
                if (count >= ir->c[v]) r = op == IR_SHIFT_RIGHT && is_signed ? (x < 0 ? -1 : 0) : 0;
                else if (op == IR_SHIFT_LEFT) r = (i64)((u64)x << count);
                else if (is_signed) r = x < 0 ? (i64)~(~(u64)x >> count) : (i64)((u64)x >> count);
                else r = (i64)((u64)x >> count);
                values[v] = canonical(type, r);
                break;
            }
            case IR_NEGATE:
                if (ir_type_is_float(type)) values[v] = type == IR_F32 ? (i64)((u32)x ^ 0x80000000u) : (i64)((u64)x ^ ((u64)1 << 63));
                else values[v] = canonical(type, (i64)(0 - (u64)x));
                break;
            case IR_NOT: values[v] = canonical(type, ~x); break;
            case IR_EQUAL: case IR_NOT_EQUAL: case IR_LESS: case IR_LESS_EQUAL: case IR_GREATER: case IR_GREATER_EQUAL: {
                bool r;
                if (ir_type_is_float(operand_type)) {
                    r = float_compare(op, operand_type, x, y);
                } else if (op == IR_EQUAL || op == IR_NOT_EQUAL) {
                    r = (x == y) == (op == IR_EQUAL);
                } else if (is_signed) {
                    r = op == IR_LESS ? x < y : op == IR_LESS_EQUAL ? x <= y : op == IR_GREATER ? x > y : x >= y;
                } else {
                    u64 p = (u64)x;
                    u64 q = (u64)y;
                    r = op == IR_LESS ? p < q : op == IR_LESS_EQUAL ? p <= q : op == IR_GREATER ? p > q : p >= q;
                }
                values[v] = r ? 1 : 0;
                break;
            }
            case IR_CONVERT:
                if (ir_type_is_float(type) || ir_type_is_float(operand_type)) values[v] = float_convert(type, operand_type, ir->b2[v], x);
                else values[v] = canonical(type, x);
                break;
            case IR_SELECT: values[v] = x != 0 ? y : values[ir->c[v]]; break;
            case IR_LOAD: {
                u64 size = type_size(type);
                u8 *at = memory_at(in, (u64)x, size, false, procedure);
                if (at != NULL) {
                    u64 raw = 0;
                    memcpy(&raw, at, size);
                    values[v] = canonical(type, (i64)raw);
                }
                break;
            }
            case IR_STORE: {
                u64 size = type_size((Ir_Type)ir->types[b]);
                u8 *at = memory_at(in, (u64)x, size, true, procedure);
                if (at != NULL) memcpy(at, &y, size);
                break;
            }
            case IR_COPY: {
                u8 *to = memory_at(in, (u64)x, ir->c[v], true, procedure);
                u8 *from = memory_at(in, (u64)y, ir->c[v], false, procedure);
                if (to != NULL && from != NULL) memmove(to, from, ir->c[v]);
                break;
            }
            case IR_ZERO: {
                u8 *to = memory_at(in, (u64)x, ir->c[v], true, procedure);
                if (to != NULL) memset(to, 0, ir->c[v]);
                break;
            }
            case IR_BOUNDS:
                if ((u64)x >= (u64)y) fault(in, "an index out of its bounds", procedure);
                break;
            case IR_CALL:
            case IR_CALL_INDIRECT: {
                i64 passed[262];
                u32 count = call_arguments(ir, values, v, passed);
                u32 target = a;
                if (op == IR_CALL_INDIRECT) {
                    u64 address = (u64)x;
                    target = address >= VIRTUAL_CODE && (address - VIRTUAL_CODE) % 16 == 0 ? (u32)((address - VIRTUAL_CODE) / 16) : 0xFFFFFFFFu;
                }
                i64 returned[4] = {0, 0, 0, 0};
                call(in, target, passed, count, returned, procedure);
                values[v] = canonical(type, returned[0]);
                more[(u64)v * 3] = returned[1];
                more[(u64)v * 3 + 1] = returned[2];
                more[(u64)v * 3 + 2] = returned[3];
                break;
            }
            case IR_RESULT: values[v] = canonical(type, b >= 1 && b <= 3 ? more[(u64)a * 3 + b - 1] : 0); break;
            case IR_JUMP: next = a; break;
            case IR_BRANCH: next = x != 0 ? b : ir->c[v]; break;
            case IR_RETURN: {
                u32 returned = ir->c[v];
                for (u32 i = 0; i < ir->extra.items[returned] && i < 4; i++) results[i] = values[ir->extra.items[returned + 1 + i]];
                done = true;
                break;
            }
            case IR_TRAP: fault(in, "a trap: an assert, a panic or an unreachable", procedure); break;
            case IR_CONTEXT: values[v] = (i64)in->context; break;
            case IR_ATOMIC: {
                // One thread: an atomic is its plain operation.
                u32 kind = ir->b2[v] & 15;
                u64 size = type_size(type);
                u8 *at = memory_at(in, (u64)x, size, true, procedure);
                if (at != NULL) {
                    u64 raw = 0;
                    memcpy(&raw, at, size);
                    i64 old = canonical(type, (i64)raw);
                    i64 next = y;
                    switch (kind) {
                    case ATOMIC_ADD: next = (i64)((u64)old + (u64)y); break;
                    case ATOMIC_SUBTRACT: next = (i64)((u64)old - (u64)y); break;
                    case ATOMIC_AND: next = old & y; break;
                    case ATOMIC_OR: next = old | y; break;
                    case ATOMIC_XOR: next = old ^ y; break;
                    case ATOMIC_NAND: next = ~(old & y); break;
                    case ATOMIC_CAS: next = old == y ? values[ir->c[v]] : old; break;
                    default: break;
                    }
                    if (kind == ATOMIC_CAS) more[(u64)v * 3] = old == y ? 1 : 0;
                    memcpy(at, &next, size);
                    values[v] = old;
                }
                break;
            }
            case IR_FENCE: break;
            case IR_CYCLES: fault(in, "read_cycle_counter at compile time: the output must not depend on the time", procedure); break;
            case IR_CPUID: fault(in, "x86_cpuid at compile time: the output must not depend on the host", procedure); break;
            case IR_BREAKPOINT: fault(in, "a debug trap", procedure); break;
            case IR_SET_CONTEXT: in->context = (u64)x; break;
            }
        }
        if (!done && next == 0xFFFFFFFFu && in->fault == NULL) fault(in, "a block with no end", procedure);
        previous = block;
        block = next;
    }
    scratch_end(scratch);
    if (!keep) temp_end(frame);
}

static bool type_holds_pointers(Types *types, u32 type) {
    bool result = false;
    switch ((Type_Kind)types->kinds[type]) {
    case KIND_STRUCT:
        for (u32 i = 0; i < types->field_counts[type] && !result; i++) result = type_holds_pointers(types, types->field_types[types->field_firsts[type] + i]);
        break;
    case KIND_ARRAY: result = type_holds_pointers(types, types->elements[type]); break;
    case KIND_INTEGER: case KIND_FLOAT: case KIND_BOOLEAN: case KIND_ENUM: case KIND_BIT_SET: break;
    default: result = true; break;
    }
    return result;
}

static Interpreter *interpreter_of(Checker *c) {
    if (c->interpreter == NULL) {
        Interpreter *in = ARENA_PUSH_ARRAY(c->arena, Interpreter, 1);
        in->checker = c;
        in->program = c->program;
        if (!arena_create(&in->arena, (u64)1 << 36) || !arena_create(&in->memory, RUN_MEMORY_MOST + ((u64)1 << 20)) || !arena_create(&in->data, VIRTUAL_SECTION_SIZE)) {
            fault_stop(__FILE__, __LINE__, "the system refused to reserve the memory of the interpreter");
        }
        in->irs = ARENA_PUSH_ARRAY(&in->arena, Ir *, c->program->procedure_capacity);
        c->interpreter = in;
    }
    return c->interpreter;
}

void interpreter_destroy(Checker *c) {
    Interpreter *in = c->interpreter;
    if (in != NULL) {
        arena_destroy(&in->arena);
        arena_destroy(&in->memory);
        arena_destroy(&in->data);
    }
}

Operand run_expression(Checker *c, u32 node, u32 expression, u32 type) {
    Interpreter *in = interpreter_of(c);
    Program *program = c->program;
    Types *types = c->types;
    Operand result = {MODE_INVALID, TYPE_INVALID, 0};
    Ir ir;
    u32 errors = program->source.error_count;
    lower_run(&in->arena, program, expression, &ir);
    if (program->source.error_count == errors) {
        in->fault = NULL;
        in->steps = 0;
        in->depth = 0;
        in->memory.used = 0;
        // The default context, in the memory of the run.
        u64 context_size = types->sizes[program->context_type];
        u8 *context = arena_push(&in->memory, context_size, 16);
        memcpy(context, program->rodata.base + program->context_default_offset, context_size);
        in->context = VIRTUAL_RUN + (u64)(context - in->memory.base);
        i64 results[4] = {0, 0, 0, 0};
        execute(in, &ir, NO_PROCEDURE, NULL, 0, results, true);
        if (in->fault != NULL) {
            Output *out = program->source.diagnostics;
            error_at(c, node, "the #run stopped");
            output_c(out, "    ");
            output_c(out, in->fault);
            if (in->fault_procedure != NO_PROCEDURE) {
                output_c(out, ", in ");
                output_text(out, procedure_name(program, in->fault_procedure));
            }
            output_c(out, "\n");
        } else if (type == TYPE_VOID) {
            result.mode = MODE_NO_VALUE;
            result.type = TYPE_VOID;
        } else {
            Type_Kind kind = (Type_Kind)types->kinds[type];
            u64 value = (u64)results[0];
            result.type = type;
            result.mode = MODE_CONSTANT;
            if (kind == KIND_FLOAT) {
                result.constant = constant_float(c, types->sizes[type] == 4 ? (double)bits_f32((i64)value) : bits_f64((i64)value));
            } else if (kind == KIND_BOOLEAN) {
                result.constant = constant_boolean(c, value != 0);
            } else if ((kind == KIND_INTEGER || kind == KIND_ENUM) && types->sizes[type] == 16) {
                u8 *at = memory_at(in, value, 16, false, NO_PROCEDURE);
                Int128 wide = int128_from_u64(0);
                if (at != NULL) {
                    memcpy(&wide.low, at, 8);
                    memcpy(&wide.high, at + 8, 8);
                }
                result.constant = constant_integer(c, wide);
            } else if (kind == KIND_INTEGER || kind == KIND_ENUM) {
                bool negative = (types->flags[type] & TYPE_FLAG_SIGNED) && (i64)value < 0;
                Int128 wide = int128_from_u64(value);
                if (negative) wide.high = ~(u64)0;
                result.constant = constant_integer(c, wide);
            } else if (kind == KIND_STRING) {
                u8 *at = memory_at(in, value, 16, false, NO_PROCEDURE);
                u64 data = 0;
                u64 count = 0;
                if (at != NULL) {
                    memcpy(&data, at, 8);
                    memcpy(&count, at + 8, 8);
                }
                u8 *bytes = count > 0 ? memory_at(in, data, count, false, NO_PROCEDURE) : NULL;
                if (at == NULL || (count > 0 && bytes == NULL)) {
                    error_at(c, node, "the string of the #run is outside the memory of the run");
                    result.mode = MODE_INVALID;
                } else {
                    u8 *copy = arena_push(c->arena, count + 1, 1);
                    if (count > 0) memcpy(copy, bytes, count);
                    result.constant = constant_string(c, (Text){copy, count});
                }
            } else if ((kind == KIND_STRUCT || kind == KIND_ARRAY) && !type_holds_pointers(types, type)) {
                u64 size = types->sizes[type];
                u8 *at = memory_at(in, value, size, false, NO_PROCEDURE);
                if (at == NULL) {
                    error_at(c, node, "the value of the #run is outside the memory of the run");
                    result.mode = MODE_INVALID;
                } else {
                    u8 *copy = arena_push(c->arena, size, 16);
                    memcpy(copy, at, size);
                    result.constant = constant_bytes(c, (Text){copy, size});
                }
            } else {
                error_with_type(c, node, "a #run gives a value with no pointer, or a string, and this value has the type", type);
                result.mode = MODE_INVALID;
            }
        }
    }
    return result;
}
