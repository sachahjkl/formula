// An interpreter of a small register machine: a loop that reads one
// instruction and switches on its operation. The program sums the lengths of
// the Collatz sequences of the numbers from 1 to LIMIT.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>

#define LIMIT 300000

typedef enum : uint8_t {
    HALT,
    LOAD,              // r[a] = value
    ADD,               // r[a] = r[b] + value
    MULTIPLY,          // r[a] = r[b] * value
    AND,               // r[a] = r[b] & value
    SHIFT_RIGHT,       // r[a] = r[b] >> value
    JUMP,              // pc = value
    JUMP_IF_ZERO,      // if r[a] == 0, pc = value
    JUMP_IF_ONE,       // if r[a] == 1, pc = value
    JUMP_IF_LESS,      // if r[a] < r[b], pc = value
} Operation;

typedef struct {
    Operation operation;
    uint8_t a;
    uint8_t b;
    int32_t value;
} Instruction;

static const Instruction PROGRAM[] = {
    {LOAD, 0, 0, 1},              //  0: n = 1
    {LOAD, 2, 0, 0},              //  1: total = 0
    {LOAD, 3, 0, LIMIT + 1},      //  2: end
    {ADD, 1, 0, 0},               //  3: x = n
    {JUMP_IF_ONE, 1, 0, 13},      //  4: while x != 1
    {AND, 4, 1, 1},               //  5:   odd = x & 1
    {JUMP_IF_ZERO, 4, 0, 10},     //  6:   if odd
    {MULTIPLY, 1, 1, 3},          //  7:     x = 3 x + 1
    {ADD, 1, 1, 1},               //  8:
    {JUMP, 0, 0, 11},             //  9:   else
    {SHIFT_RIGHT, 1, 1, 1},       // 10:     x = x / 2
    {ADD, 2, 2, 1},               // 11:   total += 1
    {JUMP, 0, 0, 4},              // 12:
    {ADD, 0, 0, 1},               // 13: n += 1
    {JUMP_IF_LESS, 0, 3, 3},      // 14: while n < end
    {HALT, 0, 0, 0},              // 15
};

static int64_t run(const Instruction *code) {
    int64_t r[8] = {0};
    for (size_t pc = 0;;) {
        Instruction i = code[pc++];
        switch (i.operation) {
        case HALT: return r[2];
        case LOAD: r[i.a] = i.value; break;
        case ADD: r[i.a] = r[i.b] + i.value; break;
        case MULTIPLY: r[i.a] = r[i.b] * i.value; break;
        case AND: r[i.a] = r[i.b] & i.value; break;
        case SHIFT_RIGHT: r[i.a] = r[i.b] >> i.value; break;
        case JUMP: pc = (size_t)i.value; break;
        case JUMP_IF_ZERO: if (r[i.a] == 0) pc = (size_t)i.value; break;
        case JUMP_IF_ONE: if (r[i.a] == 1) pc = (size_t)i.value; break;
        case JUMP_IF_LESS: if (r[i.a] < r[i.b]) pc = (size_t)i.value; break;
        }
    }
}

int main(void) {
    printf("%" PRId64 "\n", run(PROGRAM));
    return 0;
}
