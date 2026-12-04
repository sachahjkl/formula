// The text of the IR of each procedure, for the reader of a fault of the
// backend: "formula ir <file>".
#include "ir.h"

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

static void print_field(Ir *ir, Output *out, u8 kind, u32 value) {
    switch ((Ir_Field_Kind)kind) {
    case IR_FIELD_VALUE:
        print_value(ir, out, value);
        break;
    case IR_FIELD_BLOCK:
        output_c(out, "b");
        output_u64(out, value);
        break;
    case IR_FIELD_PROC:
        output_c(out, "p");
        output_u64(out, value);
        break;
    case IR_FIELD_IMM:
    case IR_FIELD_TYPE:
        output_c(out, "#");
        output_u64(out, value);
        break;
    case IR_FIELD_LIST:
        if (value != IR_NO_VALUE) {
            for (u32 i = 0; i < ir->extra.items[value]; i++) {
                if (i > 0) output_c(out, ", ");
                print_value(ir, out, ir->extra.items[value + 1 + i]);
            }
        }
        break;
    case IR_FIELD_NONE:
        break;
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
            const Ir_Op_Info *info = &ir_op_info[op];
            output_c(out, "    v");
            output_u64(out, v);
            output_c(out, " = ");
            output_c(out, info->name);
            bool addressed = op == IR_LOAD || op == IR_STORE || op == IR_VECTOR_LOAD || op == IR_VECTOR_STORE;
            bool started = false;
            if (info->a != IR_FIELD_NONE) {
                output_c(out, " ");
                print_field(&ir, out, info->a, ir.a[v]);
                started = true;
            }
            if (info->b != IR_FIELD_NONE && !(info->b == IR_FIELD_VALUE && ir.b[v] == IR_NO_VALUE)) {
                output_c(out, started ? ", " : " ");
                print_field(&ir, out, info->b, ir.b[v]);
                started = true;
            }
            if (!addressed && info->c != IR_FIELD_NONE && !(info->c == IR_FIELD_VALUE && ir.c[v] == IR_NO_VALUE)) {
                output_c(out, started ? ", " : " ");
                print_field(&ir, out, info->c, ir.c[v]);
            }
            if (op == IR_X86) {
                output_c(out, " #");
                output_u64(out, ir.b2[v]);
            }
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
            output_c(out, "\n");
        }
    }
}
