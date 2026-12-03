// Tagged union bytecode VM with dense switch dispatch and value stack:
// stresses tagged union layout, switch jump tables, and hot loop regalloc.
#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define LOOP_ITERS 800000

typedef enum {
    OP_HALT,
    OP_PUSH_INT,
    OP_PUSH_FLOAT,
    OP_PUSH_BOOL,
    OP_LOAD_LOCAL,
    OP_STORE_LOCAL,
    OP_ADD,
    OP_SUB,
    OP_MUL,
    OP_XOR,
    OP_NEGATE,
    OP_COMPARE_LESS,
    OP_JUMP,
    OP_JUMP_IF_FALSE,
    OP_DUP,
    OP_POP,
} Opcode;

typedef struct {
    uint8_t opcode;
    int32_t operand;
} Instruction;

typedef enum {
    VAL_INT = 1,
    VAL_FLOAT = 2,
    VAL_BOOL = 3,
} Value_Tag;

typedef struct {
    union {
        int64_t integer;
        double floating;
        bool boolean;
    } data;
    uint8_t tag;
} Value;

static inline Value make_int(int64_t v) { Value r; r.data.integer = v; r.tag = VAL_INT; return r; }
static inline Value make_float(double v) { Value r; r.data.floating = v; r.tag = VAL_FLOAT; return r; }
static inline Value make_bool(bool v) { Value r; r.data.boolean = v; r.tag = VAL_BOOL; return r; }

static inline int64_t value_as_int(Value val) {
    switch (val.tag) {
    case VAL_INT:   return val.data.integer;
    case VAL_FLOAT: return (int64_t)val.data.floating;
    case VAL_BOOL:  return val.data.boolean ? 1 : 0;
    default:        return 0;
    }
}

static uint64_t run_vm(const Instruction *code) {
    Value stack[64];
    Value locals[8];
    int sp = 0;
    int pc = 0;

    for (;;) {
        Instruction inst = code[pc++];
        switch (inst.opcode) {
        case OP_HALT:
            return (uint64_t)value_as_int(stack[sp - 1]);
        case OP_PUSH_INT:
            stack[sp++] = make_int((int64_t)inst.operand);
            break;
        case OP_PUSH_FLOAT:
            stack[sp++] = make_float((double)inst.operand * 0.25);
            break;
        case OP_PUSH_BOOL:
            stack[sp++] = make_bool(inst.operand != 0);
            break;
        case OP_LOAD_LOCAL:
            stack[sp++] = locals[inst.operand];
            break;
        case OP_STORE_LOCAL:
            locals[inst.operand] = stack[--sp];
            break;
        case OP_ADD: {
            Value right = stack[--sp];
            Value left = stack[sp - 1];
            if (left.tag == VAL_INT) {
                stack[sp - 1] = make_int(left.data.integer + value_as_int(right));
            } else if (left.tag == VAL_FLOAT) {
                double r = right.tag == VAL_FLOAT ? right.data.floating
                         : (right.tag == VAL_INT ? (double)right.data.integer : (right.data.boolean ? 1.0 : 0.0));
                stack[sp - 1] = make_float(left.data.floating + r);
            } else {
                stack[sp - 1] = make_int((left.data.boolean ? 1 : 0) + value_as_int(right));
            }
            break;
        }
        case OP_SUB: {
            Value right = stack[--sp];
            Value left = stack[sp - 1];
            if (left.tag == VAL_INT) {
                stack[sp - 1] = make_int(left.data.integer - value_as_int(right));
            } else if (left.tag == VAL_FLOAT) {
                double r = right.tag == VAL_FLOAT ? right.data.floating
                         : (right.tag == VAL_INT ? (double)right.data.integer : (right.data.boolean ? 1.0 : 0.0));
                stack[sp - 1] = make_float(left.data.floating - r);
            } else {
                stack[sp - 1] = make_int((left.data.boolean ? 1 : 0) - value_as_int(right));
            }
            break;
        }
        case OP_MUL: {
            Value right = stack[--sp];
            Value left = stack[sp - 1];
            if (left.tag == VAL_INT) {
                stack[sp - 1] = make_int(left.data.integer * value_as_int(right));
            } else if (left.tag == VAL_FLOAT) {
                double r = right.tag == VAL_FLOAT ? right.data.floating
                         : (right.tag == VAL_INT ? (double)right.data.integer : (right.data.boolean ? 1.0 : 0.0));
                stack[sp - 1] = make_float(left.data.floating * r);
            } else {
                stack[sp - 1] = left.data.boolean ? right : make_int(0);
            }
            break;
        }
        case OP_XOR: {
            int64_t right = value_as_int(stack[--sp]);
            int64_t left = value_as_int(stack[sp - 1]);
            stack[sp - 1] = make_int(left ^ right);
            break;
        }
        case OP_NEGATE: {
            Value top = stack[sp - 1];
            if (top.tag == VAL_INT) stack[sp - 1] = make_int(-top.data.integer);
            else if (top.tag == VAL_FLOAT) stack[sp - 1] = make_float(-top.data.floating);
            else stack[sp - 1] = make_bool(!top.data.boolean);
            break;
        }
        case OP_COMPARE_LESS: {
            int64_t right = value_as_int(stack[--sp]);
            int64_t left = value_as_int(stack[sp - 1]);
            stack[sp - 1] = make_bool(left < right);
            break;
        }
        case OP_JUMP:
            pc = inst.operand;
            break;
        case OP_JUMP_IF_FALSE: {
            Value cond = stack[--sp];
            bool take = false;
            if (cond.tag == VAL_BOOL) take = !cond.data.boolean;
            else if (cond.tag == VAL_INT) take = cond.data.integer == 0;
            else take = cond.data.floating == 0.0;
            if (take) pc = inst.operand;
            break;
        }
        case OP_DUP:
            stack[sp] = stack[sp - 1];
            sp++;
            break;
        case OP_POP:
            sp--;
            break;
        }
    }
}

int main(void) {
    static const Instruction program[] = {
        {OP_PUSH_INT, 0},           // 0
        {OP_STORE_LOCAL, 0},        // 1
        {OP_PUSH_INT, 17},          // 2
        {OP_STORE_LOCAL, 1},        // 3
        {OP_PUSH_FLOAT, 6},         // 4
        {OP_STORE_LOCAL, 2},        // 5

        {OP_LOAD_LOCAL, 0},         // 6
        {OP_PUSH_INT, LOOP_ITERS},  // 7
        {OP_COMPARE_LESS, 0},       // 8
        {OP_JUMP_IF_FALSE, 35},     // 9

        {OP_LOAD_LOCAL, 1},         // 10
        {OP_PUSH_INT, 3},           // 11
        {OP_MUL, 0},                // 12
        {OP_LOAD_LOCAL, 0},         // 13
        {OP_ADD, 0},                // 14
        {OP_PUSH_INT, 7},           // 15
        {OP_ADD, 0},                // 16
        {OP_LOAD_LOCAL, 0},         // 17
        {OP_PUSH_INT, 5},           // 18
        {OP_MUL, 0},                // 19
        {OP_XOR, 0},                // 20
        {OP_STORE_LOCAL, 1},        // 21

        {OP_LOAD_LOCAL, 2},         // 22
        {OP_PUSH_FLOAT, 3},         // 23
        {OP_ADD, 0},                // 24
        {OP_PUSH_FLOAT, 2},         // 25
        {OP_MUL, 0},                // 26
        {OP_PUSH_FLOAT, 1},         // 27
        {OP_SUB, 0},                // 28
        {OP_STORE_LOCAL, 2},        // 29

        {OP_LOAD_LOCAL, 0},         // 30
        {OP_PUSH_INT, 1},           // 31
        {OP_ADD, 0},                // 32
        {OP_STORE_LOCAL, 0},        // 33
        {OP_JUMP, 6},               // 34
        {OP_LOAD_LOCAL, 1},         // 35
        {OP_LOAD_LOCAL, 2},         // 36
        {OP_PUSH_FLOAT, 4000},      // 37
        {OP_MUL, 0},                // 38
        {OP_ADD, 0},                // 39
        {OP_HALT, 0},               // 40
    };
    printf("%" PRIu64 "\n", run_vm(program));
    return 0;
}
