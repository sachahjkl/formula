// The text of the IR of each procedure, for the reader of a fault of the
// backend: "formula ir <file>".
#include "ir.h"

static const char *const op_names[] = {
    "nop", "constant", "parameter", "phi", "add", "subtract", "multiply", "divide", "remainder", "and", "or", "xor",
    "shift_left", "shift_right", "negate", "not", "equal", "not_equal", "less", "less_equal", "greater", "greater_equal",
    "convert", "select", "slot", "load", "store", "call", "result", "jump", "branch", "return", "trap", "copy", "zero",
    "bounds", "data", "procedure", "call_indirect", "context", "set_context", "atomic", "fence", "cycles", "cpuid", "xgetbv", "rdrand", "rdseed", "breakpoint", "syscall", "host", "multiply_high", "vector", "vector_load", "vector_store", "vector_value", "vector_extract", "vector_insert",
    "move", "fill", "pause", "sqrt", "x86", "vector_broadcast", "vector_pair", "rotate",
};

static void print_value(Ir *ir, Output *out, u32 v) {
    if (v == IR_NO_VALUE) {
        output_c(out, "_");
    } else if (ir->ops[v] == IR_CONSTANT) {
        output_i64(out, ir->constants[v]);
    } else {
        output_c(out, "v");
        output_u64(out, v);
    }
}

void ir_print(Arena *arena, Program *program, u32 procedure, Output *out) {
    Ir ir;
    lower(arena, program, procedure, &ir, NULL);
    if (program->source.options != NULL && program->source.options->release) {
        if (program->procedure_call_counts == NULL) call_counts_compute(program, arena);
        optimize_release(&ir, program, procedure, arena, NULL);
    }
    output_text(out, procedure_name(program, procedure));
    output_c(out, ":\n");
    for (u32 b = 0; b < ir.block_count; b++) {
        output_c(out, "  b");
        output_u64(out, b);
        output_c(out, " (from");
        for (u32 p = 0; p < ir.block_predecessors[b].count; p++) {
            output_c(out, " b");
            output_u64(out, ir.block_predecessors[b].items[p]);
        }
        output_c(out, "):\n");
        U32_Array *list = &ir.block_instructions[b];
        for (u32 k = 0; k < list->count; k++) {
            u32 v = list->items[k];
            Ir_Op op = (Ir_Op)ir.ops[v];
            output_c(out, "    v");
            output_u64(out, v);
            output_c(out, " = ");
            output_c(out, op_names[op]);
            output_c(out, " ");
            switch (op) {
            case IR_PHI:
            case IR_CALL:
            case IR_RETURN: {
                if (op == IR_CALL) {
                    output_c(out, "p");
                    output_u64(out, ir.a[v]);
                    output_c(out, " ");
                }
                u32 list_index = ir.c[v];
                for (u32 i = 0; list_index != IR_NO_VALUE && i < ir.extra.items[list_index]; i++) {
                    if (i > 0) output_c(out, ", ");
                    print_value(&ir, out, ir.extra.items[list_index + 1 + i]);
                }
                break;
            }
            case IR_JUMP:
                output_c(out, "b");
                output_u64(out, ir.a[v]);
                break;
            case IR_BRANCH:
                print_value(&ir, out, ir.a[v]);
                output_c(out, " b");
                output_u64(out, ir.b[v]);
                output_c(out, " b");
                output_u64(out, ir.c[v]);
                break;
            case IR_PARAMETER:
                output_u64(out, ir.a[v]);
                break;
            case IR_RESULT:
                print_value(&ir, out, ir.a[v]);
                output_c(out, " #");
                output_u64(out, ir.b[v]);
                break;
            default:
                print_value(&ir, out, ir.a[v]);
                if (ir.b[v] != IR_NO_VALUE) {
                    output_c(out, ", ");
                    print_value(&ir, out, ir.b[v]);
                }
                if (op == IR_SELECT || op == IR_VECTOR || op == IR_MOVE || (op == IR_X86 && ir.c[v] != IR_NO_VALUE)) {
                    output_c(out, ", ");
                    print_value(&ir, out, ir.c[v]);
                }
                if (op == IR_X86) {
                    output_c(out, " #");
                    output_u64(out, ir.b2[v]);
                }
                bool addressed = op == IR_LOAD || op == IR_STORE || op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE;
                if (addressed && ir.c[v] != IR_NO_VALUE) {
                    output_c(out, " + ");
                    print_value(&ir, out, ir.c[v]);
                    output_c(out, " * ");
                    output_u64(out, (u64)1 << (ir.b2[v] >> ADDRESS_SCALE_SHIFT));
                }
                if (addressed && ir.constants[v] != 0) {
                    output_c(out, " +");
                    output_i64(out, ir.constants[v]);
                }
                break;
            }
            output_c(out, "\n");
        }
    }
}
