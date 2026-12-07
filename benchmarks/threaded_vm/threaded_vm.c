// Dense 16-opcode bytecode interpreter using computed-goto threaded dispatch:
// C reference matching Formula threaded_vm.fm.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>

#define OUTER_ITERS 1200000

enum {
    OP_HALT = 0,
    OP_LOAD_IMM = 1,
    OP_MOV_REG = 2,
    OP_ADD_REG = 3,
    OP_SUB_REG = 4,
    OP_MUL_IMM = 5,
    OP_XOR_REG = 6,
    OP_AND_IMM = 7,
    OP_SHR_IMM = 8,
    OP_SHL_IMM = 9,
    OP_ADD_IMM = 10,
    OP_LOAD_SLOT = 11,
    OP_STORE_SLOT = 12,
    OP_JMP = 13,
    OP_JZ = 14,
    OP_JLT = 15,
};

typedef struct {
    uint8_t op;
    uint8_t dst;
    uint8_t src;
    uint8_t aux;
    int32_t imm;
} Inst;

__attribute__((cold, noinline))
static uint64_t vm_trap_fault(int pc, int code_len, uint64_t acc) {
    return ((uint64_t)pc << 32) ^ (uint64_t)code_len ^ (acc * 1099511628211ULL) ^ 0xDEADBEEFCAFE0001ULL;
}

static uint64_t run_threaded(const Inst *code, int code_len, int32_t limit) {
    if (__builtin_expect(code_len == 0, 0)) return vm_trap_fault(0, 0, 0);
    uint64_t regs[8] = {0};
    uint64_t slots[16] = {0};
    regs[7] = (uint64_t)(int64_t)limit;
    int pc = 0;

    static const void *dispatch[16] = {
        &&L_HALT, &&L_LOAD_IMM, &&L_MOV_REG, &&L_ADD_REG,
        &&L_SUB_REG, &&L_MUL_IMM, &&L_XOR_REG, &&L_AND_IMM,
        &&L_SHR_IMM, &&L_SHL_IMM, &&L_ADD_IMM, &&L_LOAD_SLOT,
        &&L_STORE_SLOT, &&L_JMP, &&L_JZ, &&L_JLT
    };

#define DISPATCH() do { \
    uint8_t next_op = code[pc].op; \
    if (__builtin_expect(next_op >= 16, 0)) return vm_trap_fault(pc, code_len, regs[0]); \
    goto *dispatch[next_op]; \
} while (0)

    DISPATCH();

L_HALT:
    return regs[0] ^ (regs[1] << 7) ^ slots[0] ^ slots[1];

L_LOAD_IMM: {
    Inst ins = code[pc++];
    regs[ins.dst] = (uint64_t)(int64_t)ins.imm;
    DISPATCH();
}
L_MOV_REG: {
    Inst ins = code[pc++];
    regs[ins.dst] = regs[ins.src];
    DISPATCH();
}
L_ADD_REG: {
    Inst ins = code[pc++];
    regs[ins.dst] = regs[ins.src] + regs[ins.aux];
    DISPATCH();
}
L_SUB_REG: {
    Inst ins = code[pc++];
    regs[ins.dst] = regs[ins.src] - regs[ins.aux];
    DISPATCH();
}
L_MUL_IMM: {
    Inst ins = code[pc++];
    regs[ins.dst] = regs[ins.src] * (uint64_t)(uint32_t)ins.imm;
    DISPATCH();
}
L_XOR_REG: {
    Inst ins = code[pc++];
    regs[ins.dst] = regs[ins.src] ^ regs[ins.aux];
    DISPATCH();
}
L_AND_IMM: {
    Inst ins = code[pc++];
    regs[ins.dst] = regs[ins.src] & (uint64_t)(uint32_t)ins.imm;
    DISPATCH();
}
L_SHR_IMM: {
    Inst ins = code[pc++];
    regs[ins.dst] = regs[ins.src] >> (uint32_t)ins.imm;
    DISPATCH();
}
L_SHL_IMM: {
    Inst ins = code[pc++];
    regs[ins.dst] = regs[ins.src] << (uint32_t)ins.imm;
    DISPATCH();
}
L_ADD_IMM: {
    Inst ins = code[pc++];
    regs[ins.dst] = regs[ins.src] + (uint64_t)(int64_t)ins.imm;
    DISPATCH();
}
L_LOAD_SLOT: {
    Inst ins = code[pc++];
    regs[ins.dst] = slots[regs[ins.src] & 15u];
    DISPATCH();
}
L_STORE_SLOT: {
    Inst ins = code[pc++];
    slots[regs[ins.dst] & 15u] = regs[ins.src];
    DISPATCH();
}
L_JMP: {
    int target = code[pc].imm;
    if (__builtin_expect(target < 0 || target >= code_len, 0)) {
        return vm_trap_fault(pc, code_len, regs[0]);
    }
    pc = target;
    DISPATCH();
}
L_JZ: {
    Inst ins = code[pc];
    pc = (regs[ins.src] == 0) ? ins.imm : (pc + 1);
    DISPATCH();
}
L_JLT: {
    Inst ins = code[pc];
    pc = (regs[ins.src] < regs[ins.aux]) ? ins.imm : (pc + 1);
    DISPATCH();
}
}

int main(void) {
    static const Inst program[] = {
        {OP_LOAD_IMM,   0, 0, 0, 0x12345},
        {OP_LOAD_IMM,   1, 0, 0, 42},
        {OP_LOAD_IMM,   2, 0, 0, 0},
        {OP_SHL_IMM,    3, 1, 0, 13},
        {OP_XOR_REG,    1, 1, 3, 0},
        {OP_SHR_IMM,    3, 1, 0, 7},
        {OP_XOR_REG,    1, 1, 3, 0},
        {OP_MUL_IMM,    1, 1, 0, 2654435},
        {OP_ADD_IMM,    1, 1, 0, 1013904223},
        {OP_AND_IMM,    4, 1, 0, 1},
        {OP_JZ,         0, 4, 0, 16},
        {OP_LOAD_SLOT,  5, 1, 0, 0},
        {OP_ADD_REG,    0, 0, 5, 0},
        {OP_XOR_REG,    0, 0, 1, 0},
        {OP_STORE_SLOT, 2, 0, 0, 0},
        {OP_JMP,        0, 0, 0, 21},
        {OP_SHR_IMM,    5, 1, 0, 3},
        {OP_SUB_REG,    0, 0, 5, 0},
        {OP_ADD_REG,    0, 0, 2, 0},
        {OP_LOAD_SLOT,  6, 2, 0, 0},
        {OP_XOR_REG,    0, 0, 6, 0},
        {OP_MOV_REG,    6, 0, 0, 0},
        {OP_STORE_SLOT, 1, 6, 0, 0},
        {OP_ADD_IMM,    2, 2, 0, 1},
        {OP_JLT,        0, 2, 7, 3},
        {OP_HALT,       0, 0, 0, 0},
    };
    printf("%" PRIu64 "\n", run_threaded(program, (int)(sizeof(program) / sizeof(program[0])), OUTER_ITERS));
    return 0;
}
