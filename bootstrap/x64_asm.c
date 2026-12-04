// First-class inline assembly procedures (`asm(...) -> (...) [ ... ] { ... }`):
// constraint and instruction checking, deterministic register assignment, and
// direct x86-64 machine-code emission.
#include "checker.h"
#include "x64_internal.h"

enum {
    ASM_FLAG_VOLATILE       = 1,
    ASM_FLAG_CLOBBER_MEMORY = 2,
    ASM_FLAG_CLOBBER_FLAGS  = 4,
};

enum {
    ASM_SEG_NONE = 0,
    ASM_SEG_FS   = 1,
    ASM_SEG_GS   = 2,
};

#define ASM_NO_INDEX 0xFFu
#define ASM_MAX_OPERANDS 16

typedef enum Asm_Operand_Kind {
    ASM_OP_NONE = 0,
    ASM_OP_PARAM,
    ASM_OP_RESULT,
    ASM_OP_REG,
    ASM_OP_CTRL,
    ASM_OP_DBG,
    ASM_OP_IMM,
    ASM_OP_MEM,
} Asm_Operand_Kind;

typedef struct Asm_Mem {
    u8 segment;     // ASM_SEG_*
    u8 base_kind;   // ASM_OP_NONE, ASM_OP_PARAM, ASM_OP_RESULT, ASM_OP_REG
    u8 base_index;
    u8 index_kind;  // ASM_OP_NONE, ASM_OP_PARAM, ASM_OP_RESULT, ASM_OP_REG
    u8 index_index;
    u8 scale_shift; // 0, 1, 2, 3 (for scale 1, 2, 4, 8)
    u8 size;        // optional explicit byte width (0, 1, 2, 4, 8)
    i32 disp;
} Asm_Mem;

typedef struct Asm_Operand {
    u8 kind;   // Asm_Operand_Kind
    u8 index;  // param idx, result idx, GPR 0..15, CR/DR 0..15
    u8 width;  // byte width: 1, 2, 4, 8 (or 0 when inferred)
    i64 imm;
    Asm_Mem mem;
} Asm_Operand;

typedef enum Asm_Opcode {
    ASM_INS_INVALID = 0,
    // Zero-operand / fixed-encoding instructions
    ASM_INS_CPUID,
    ASM_INS_RDMSR,
    ASM_INS_WRMSR,
    ASM_INS_XGETBV,
    ASM_INS_XSETBV,
    ASM_INS_RDTSC,
    ASM_INS_RDTSCP,
    ASM_INS_CLI,
    ASM_INS_STI,
    ASM_INS_CLD,
    ASM_INS_STD,
    ASM_INS_STAC,
    ASM_INS_CLAC,
    ASM_INS_UD2,
    ASM_INS_HLT,
    ASM_INS_INT3,
    ASM_INS_NOP,
    ASM_INS_PAUSE,
    ASM_INS_LFENCE,
    ASM_INS_MFENCE,
    ASM_INS_SFENCE,
    ASM_INS_SYSCALL,
    ASM_INS_SWAPGS,
    ASM_INS_WBINVD,
    ASM_INS_INVD,
    ASM_INS_CDQ,
    ASM_INS_CQO,
    ASM_INS_PUSHFQ,
    ASM_INS_POPFQ,
    // Prefixes (standalone or inline)
    ASM_INS_REP,
    ASM_INS_REPNE,
    ASM_INS_LOCK,
    // String operations
    ASM_INS_MOVSB,
    ASM_INS_MOVSW,
    ASM_INS_MOVSD_STR,
    ASM_INS_MOVSQ,
    ASM_INS_STOSB,
    ASM_INS_STOSW,
    ASM_INS_STOSD,
    ASM_INS_STOSQ,
    ASM_INS_LODSB,
    ASM_INS_LODSW,
    ASM_INS_LODSD,
    ASM_INS_LODSQ,
    ASM_INS_SCASB,
    ASM_INS_CMPSB,
    // Port I/O
    ASM_INS_IN,
    ASM_INS_OUT,
    // RNG
    ASM_INS_RDRAND,
    ASM_INS_RDSEED,
    // Cache / TLB / descriptor tables / task register
    ASM_INS_INVLPG,
    ASM_INS_CLFLUSH,
    ASM_INS_CLFLUSHOPT,
    ASM_INS_CLWB,
    ASM_INS_LGDT,
    ASM_INS_LIDT,
    ASM_INS_SGDT,
    ASM_INS_SIDT,
    ASM_INS_LTR,
    ASM_INS_LLDT,
    // Data movement & arithmetic
    ASM_INS_MOV,
    ASM_INS_MOVZX,
    ASM_INS_MOVSX,
    ASM_INS_MOVSXD,
    ASM_INS_LEA,
    ASM_INS_XCHG,
    ASM_INS_CMPXCHG,
    ASM_INS_ADD,
    ASM_INS_OR,
    ASM_INS_AND,
    ASM_INS_SUB,
    ASM_INS_XOR,
    ASM_INS_CMP,
    ASM_INS_TEST,
    ASM_INS_IMUL,
    ASM_INS_MUL,
    ASM_INS_DIV,
    ASM_INS_IDIV,
    ASM_INS_NEG,
    ASM_INS_NOT,
    ASM_INS_INC,
    ASM_INS_DEC,
    ASM_INS_SHL,
    ASM_INS_SHR,
    ASM_INS_SAR,
    ASM_INS_ROL,
    ASM_INS_ROR,
    ASM_INS_BSWAP,
    ASM_INS_PUSH,
    ASM_INS_POP,
    ASM_INS_SETCC,
} Asm_Opcode;

typedef struct Asm_Instruction {
    u32 token;
    u8 op;            // Asm_Opcode
    u8 subop;         // condition code for SETCC, or forced width for IN/OUT (0/1/2/4)
    u8 operand_count;
    Asm_Operand operands[2];
} Asm_Instruction;

typedef struct Asm_Param_Bind {
    u8 pinned_reg;    // 0..15 or NO_REGISTER
    u8 assigned_reg;  // final 0..15
    u8 width;         // 1, 2, 4, 8
    u8 tied_result;   // result index or ASM_NO_INDEX
    Ir_Type ir_type;
} Asm_Param_Bind;

typedef struct Asm_Result_Bind {
    u8 pinned_reg;    // 0..15 or NO_REGISTER
    u8 assigned_reg;  // final 0..15 (also target reg for flag outputs)
    u8 flag_cc;       // 0..15 condition code or ASM_NO_INDEX
    u8 width;         // 1, 2, 4, 8
    u8 tied_param;    // param index or ASM_NO_INDEX
    Ir_Type ir_type;
} Asm_Result_Bind;

typedef struct Asm_Proc {
    u32 flags;
    u32 clobber_regs;
    u32 touched_regs;
    u32 callee_saved_mask;
    u32 param_count;
    u32 result_count;
    Asm_Param_Bind *params;
    Asm_Result_Bind *results;
    Asm_Instruction *instructions;
    u32 instruction_count;
} Asm_Proc;

typedef struct Asm_Mem_Resolved {
    u8 segment;
    u8 base;
    u8 index;
    u8 scale_shift;
    i32 disp;
} Asm_Mem_Resolved;

bool procedure_asm_clobbers_memory(const Program *program, u32 procedure) {
    bool result = false;
    if (procedure_is_asm(program, procedure)) {
        const Asm_Proc *ap = (const Asm_Proc *)program->procedure_asms[procedure];
        result = (ap->flags & ASM_FLAG_CLOBBER_MEMORY) != 0;
    }
    return result;
}

static void asm_error(Checker *c, u32 token, const char *message) {
    Source *s = c->source;
    if (c->speculative) {
        speculation_fail();
    } else if (!c->unit_waits) {
        u32 offset = s->token_starts[token];
        diagnostic_begin(s, offset, message);
        diagnostic_end(s, offset, token_end(s, token));
        s->error_count++;
    }
}

static bool asm_text_eq_ci(Text a, const char *lit) {
    u64 n = 0;
    while (lit[n] != 0) n++;
    bool result = a.count == n;
    for (u64 i = 0; result && i < n; i++) {
        u8 c = a.bytes[i];
        if (c >= 'A' && c <= 'Z') c = (u8)(c + ('a' - 'A'));
        if (c != (u8)lit[i]) result = false;
    }
    return result;
}

typedef enum Asm_Reg_Class {
    ASM_REG_NONE = 0,
    ASM_REG_GPR,
    ASM_REG_CTRL,
    ASM_REG_DBG,
    ASM_REG_SEG,
    ASM_REG_FLAGS,
} Asm_Reg_Class;

typedef struct Asm_Reg_Info {
    u8 cls;   // Asm_Reg_Class
    u8 index; // 0..15 for GPR/CR/DR, ASM_SEG_* for SEG
    u8 width; // 1, 2, 4, 8 for GPR
} Asm_Reg_Info;

static Asm_Reg_Info asm_parse_register(Text name) {
    Asm_Reg_Info info = {ASM_REG_NONE, 0, 0};
    static const char *const gpr64[16] = {
        "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
        "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15",
    };
    static const char *const gpr32[16] = {
        "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
        "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d",
    };
    static const char *const gpr16[16] = {
        "ax",  "cx",  "dx",  "bx",  "sp",  "bp",  "si",  "di",
        "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w",
    };
    static const char *const gpr8[16] = {
        "al",  "cl",  "dl",  "bl",  "spl", "bpl", "sil", "dil",
        "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b",
    };
    for (u32 i = 0; i < 16 && info.cls == ASM_REG_NONE; i++) {
        if (asm_text_eq_ci(name, gpr64[i])) {
            info.cls = ASM_REG_GPR; info.index = (u8)i; info.width = 8;
        } else if (asm_text_eq_ci(name, gpr32[i])) {
            info.cls = ASM_REG_GPR; info.index = (u8)i; info.width = 4;
        } else if (asm_text_eq_ci(name, gpr16[i])) {
            info.cls = ASM_REG_GPR; info.index = (u8)i; info.width = 2;
        } else if (asm_text_eq_ci(name, gpr8[i])) {
            info.cls = ASM_REG_GPR; info.index = (u8)i; info.width = 1;
        }
    }
    if (info.cls == ASM_REG_NONE && name.count >= 3 && name.count <= 4) {
        u8 c0 = name.bytes[0];
        u8 c1 = name.bytes[1];
        if (c0 >= 'A' && c0 <= 'Z') c0 = (u8)(c0 + ('a' - 'A'));
        if (c1 >= 'A' && c1 <= 'Z') c1 = (u8)(c1 + ('a' - 'A'));
        if ((c0 == 'c' || c0 == 'd') && c1 == 'r') {
            u32 num = 0;
            bool ok = true;
            for (u64 k = 2; k < name.count && ok; k++) {
                if (name.bytes[k] < '0' || name.bytes[k] > '9') ok = false;
                else num = num * 10 + (u32)(name.bytes[k] - '0');
            }
            if (ok && num <= 15) {
                info.cls = c0 == 'c' ? ASM_REG_CTRL : ASM_REG_DBG;
                info.index = (u8)num;
                info.width = 8;
            }
        }
    }
    if (info.cls == ASM_REG_NONE) {
        if (asm_text_eq_ci(name, "fs")) {
            info.cls = ASM_REG_SEG; info.index = ASM_SEG_FS;
        } else if (asm_text_eq_ci(name, "gs")) {
            info.cls = ASM_REG_SEG; info.index = ASM_SEG_GS;
        } else if (asm_text_eq_ci(name, "flags") || asm_text_eq_ci(name, "eflags") || asm_text_eq_ci(name, "rflags")) {
            info.cls = ASM_REG_FLAGS;
        }
    }
    return info;
}

static u8 asm_parse_flag_cc(Text name) {
    u8 cc = ASM_NO_INDEX;
    if (asm_text_eq_ci(name, "o")) cc = 0x0;
    else if (asm_text_eq_ci(name, "no")) cc = 0x1;
    else if (asm_text_eq_ci(name, "c") || asm_text_eq_ci(name, "b") || asm_text_eq_ci(name, "nae")) cc = 0x2;
    else if (asm_text_eq_ci(name, "nc") || asm_text_eq_ci(name, "ae") || asm_text_eq_ci(name, "nb")) cc = 0x3;
    else if (asm_text_eq_ci(name, "z") || asm_text_eq_ci(name, "e")) cc = 0x4;
    else if (asm_text_eq_ci(name, "nz") || asm_text_eq_ci(name, "ne")) cc = 0x5;
    else if (asm_text_eq_ci(name, "be") || asm_text_eq_ci(name, "na")) cc = 0x6;
    else if (asm_text_eq_ci(name, "a") || asm_text_eq_ci(name, "nbe")) cc = 0x7;
    else if (asm_text_eq_ci(name, "s")) cc = 0x8;
    else if (asm_text_eq_ci(name, "ns")) cc = 0x9;
    else if (asm_text_eq_ci(name, "p") || asm_text_eq_ci(name, "pe")) cc = 0xA;
    else if (asm_text_eq_ci(name, "np") || asm_text_eq_ci(name, "po")) cc = 0xB;
    else if (asm_text_eq_ci(name, "l") || asm_text_eq_ci(name, "nge")) cc = 0xC;
    else if (asm_text_eq_ci(name, "ge") || asm_text_eq_ci(name, "nl")) cc = 0xD;
    else if (asm_text_eq_ci(name, "le") || asm_text_eq_ci(name, "ng")) cc = 0xE;
    else if (asm_text_eq_ci(name, "g") || asm_text_eq_ci(name, "nle")) cc = 0xF;
    return cc;
}

static bool asm_parse_int_literal(Text text, i64 *out) {
    bool ok = text.count > 0;
    u64 base = 10;
    u64 i = 0;
    if (ok && text.count >= 2 && text.bytes[0] == '0') {
        u8 p = text.bytes[1];
        if (p == 'x' || p == 'X') { base = 16; i = 2; }
        else if (p == 'b' || p == 'B') { base = 2; i = 2; }
        else if (p == 'o' || p == 'O') { base = 8; i = 2; }
    }
    u64 val = 0;
    bool any = false;
    for (; i < text.count && ok; i++) {
        u8 c = text.bytes[i];
        if (c == '_') continue;
        u64 digit = 255;
        if (c >= '0' && c <= '9') digit = (u64)(c - '0');
        else if (c >= 'a' && c <= 'f') digit = (u64)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = (u64)(c - 'A' + 10);
        if (digit >= base) ok = false;
        else { val = val * base + digit; any = true; }
    }
    if (ok && any) *out = (i64)val;
    return ok && any;
}

static bool asm_newline_between(Source *s, u32 prev_tok, u32 next_tok) {
    u32 a = token_end(s, prev_tok);
    u32 b = s->token_starts[next_tok];
    bool found = false;
    for (u32 i = a; i < b && !found; i++) {
        if (s->text.bytes[i] == '\n') found = true;
    }
    return found;
}

static u8 asm_lookup_param(Types *types, u32 proc_type, Text name) {
    u32 first = types->field_firsts[proc_type];
    u32 count = types->field_counts[proc_type];
    u8 found = ASM_NO_INDEX;
    for (u32 i = 0; i < count && found == ASM_NO_INDEX; i++) {
        if (text_equal(types->field_names[first + i], name)) found = (u8)i;
    }
    return found;
}

static u8 asm_lookup_result(Types *types, u32 proc_type, Text name) {
    u32 first = types->field_firsts[proc_type] + types->field_counts[proc_type];
    u32 count = types->result_counts[proc_type];
    u8 found = ASM_NO_INDEX;
    for (u32 i = 0; i < count && found == ASM_NO_INDEX; i++) {
        if (text_equal(types->field_names[first + i], name)) found = (u8)i;
    }
    return found;
}

static Asm_Opcode asm_lookup_mnemonic(Text name, u8 *subop_out) {
    Asm_Opcode op = ASM_INS_INVALID;
    *subop_out = 0;
    if (asm_text_eq_ci(name, "cpuid")) op = ASM_INS_CPUID;
    else if (asm_text_eq_ci(name, "rdmsr")) op = ASM_INS_RDMSR;
    else if (asm_text_eq_ci(name, "wrmsr")) op = ASM_INS_WRMSR;
    else if (asm_text_eq_ci(name, "xgetbv")) op = ASM_INS_XGETBV;
    else if (asm_text_eq_ci(name, "xsetbv")) op = ASM_INS_XSETBV;
    else if (asm_text_eq_ci(name, "rdtsc")) op = ASM_INS_RDTSC;
    else if (asm_text_eq_ci(name, "rdtscp")) op = ASM_INS_RDTSCP;
    else if (asm_text_eq_ci(name, "cli")) op = ASM_INS_CLI;
    else if (asm_text_eq_ci(name, "sti")) op = ASM_INS_STI;
    else if (asm_text_eq_ci(name, "cld")) op = ASM_INS_CLD;
    else if (asm_text_eq_ci(name, "std")) op = ASM_INS_STD;
    else if (asm_text_eq_ci(name, "stac")) op = ASM_INS_STAC;
    else if (asm_text_eq_ci(name, "clac")) op = ASM_INS_CLAC;
    else if (asm_text_eq_ci(name, "ud2")) op = ASM_INS_UD2;
    else if (asm_text_eq_ci(name, "hlt")) op = ASM_INS_HLT;
    else if (asm_text_eq_ci(name, "int3")) op = ASM_INS_INT3;
    else if (asm_text_eq_ci(name, "nop")) op = ASM_INS_NOP;
    else if (asm_text_eq_ci(name, "pause")) op = ASM_INS_PAUSE;
    else if (asm_text_eq_ci(name, "lfence")) op = ASM_INS_LFENCE;
    else if (asm_text_eq_ci(name, "mfence")) op = ASM_INS_MFENCE;
    else if (asm_text_eq_ci(name, "sfence")) op = ASM_INS_SFENCE;
    else if (asm_text_eq_ci(name, "syscall")) op = ASM_INS_SYSCALL;
    else if (asm_text_eq_ci(name, "swapgs")) op = ASM_INS_SWAPGS;
    else if (asm_text_eq_ci(name, "wbinvd")) op = ASM_INS_WBINVD;
    else if (asm_text_eq_ci(name, "invd")) op = ASM_INS_INVD;
    else if (asm_text_eq_ci(name, "cdq")) op = ASM_INS_CDQ;
    else if (asm_text_eq_ci(name, "cqo")) op = ASM_INS_CQO;
    else if (asm_text_eq_ci(name, "pushfq")) op = ASM_INS_PUSHFQ;
    else if (asm_text_eq_ci(name, "popfq")) op = ASM_INS_POPFQ;
    else if (asm_text_eq_ci(name, "rep") || asm_text_eq_ci(name, "repe") || asm_text_eq_ci(name, "repz")) op = ASM_INS_REP;
    else if (asm_text_eq_ci(name, "repne") || asm_text_eq_ci(name, "repnz")) op = ASM_INS_REPNE;
    else if (asm_text_eq_ci(name, "lock")) op = ASM_INS_LOCK;
    else if (asm_text_eq_ci(name, "movsb")) op = ASM_INS_MOVSB;
    else if (asm_text_eq_ci(name, "movsw")) op = ASM_INS_MOVSW;
    else if (asm_text_eq_ci(name, "movsd")) op = ASM_INS_MOVSD_STR;
    else if (asm_text_eq_ci(name, "movsq")) op = ASM_INS_MOVSQ;
    else if (asm_text_eq_ci(name, "stosb")) op = ASM_INS_STOSB;
    else if (asm_text_eq_ci(name, "stosw")) op = ASM_INS_STOSW;
    else if (asm_text_eq_ci(name, "stosd")) op = ASM_INS_STOSD;
    else if (asm_text_eq_ci(name, "stosq")) op = ASM_INS_STOSQ;
    else if (asm_text_eq_ci(name, "lodsb")) op = ASM_INS_LODSB;
    else if (asm_text_eq_ci(name, "lodsw")) op = ASM_INS_LODSW;
    else if (asm_text_eq_ci(name, "lodsd")) op = ASM_INS_LODSD;
    else if (asm_text_eq_ci(name, "lodsq")) op = ASM_INS_LODSQ;
    else if (asm_text_eq_ci(name, "scasb")) op = ASM_INS_SCASB;
    else if (asm_text_eq_ci(name, "cmpsb")) op = ASM_INS_CMPSB;
    else if (asm_text_eq_ci(name, "in")) { op = ASM_INS_IN; *subop_out = 0; }
    else if (asm_text_eq_ci(name, "inb")) { op = ASM_INS_IN; *subop_out = 1; }
    else if (asm_text_eq_ci(name, "inw")) { op = ASM_INS_IN; *subop_out = 2; }
    else if (asm_text_eq_ci(name, "inl") || asm_text_eq_ci(name, "ind")) { op = ASM_INS_IN; *subop_out = 4; }
    else if (asm_text_eq_ci(name, "out")) { op = ASM_INS_OUT; *subop_out = 0; }
    else if (asm_text_eq_ci(name, "outb")) { op = ASM_INS_OUT; *subop_out = 1; }
    else if (asm_text_eq_ci(name, "outw")) { op = ASM_INS_OUT; *subop_out = 2; }
    else if (asm_text_eq_ci(name, "outl") || asm_text_eq_ci(name, "outd")) { op = ASM_INS_OUT; *subop_out = 4; }
    else if (asm_text_eq_ci(name, "rdrand")) op = ASM_INS_RDRAND;
    else if (asm_text_eq_ci(name, "rdseed")) op = ASM_INS_RDSEED;
    else if (asm_text_eq_ci(name, "invlpg")) op = ASM_INS_INVLPG;
    else if (asm_text_eq_ci(name, "clflush")) op = ASM_INS_CLFLUSH;
    else if (asm_text_eq_ci(name, "clflushopt")) op = ASM_INS_CLFLUSHOPT;
    else if (asm_text_eq_ci(name, "clwb")) op = ASM_INS_CLWB;
    else if (asm_text_eq_ci(name, "lgdt")) op = ASM_INS_LGDT;
    else if (asm_text_eq_ci(name, "lidt")) op = ASM_INS_LIDT;
    else if (asm_text_eq_ci(name, "sgdt")) op = ASM_INS_SGDT;
    else if (asm_text_eq_ci(name, "sidt")) op = ASM_INS_SIDT;
    else if (asm_text_eq_ci(name, "ltr")) op = ASM_INS_LTR;
    else if (asm_text_eq_ci(name, "lldt")) op = ASM_INS_LLDT;
    else if (asm_text_eq_ci(name, "mov")) op = ASM_INS_MOV;
    else if (asm_text_eq_ci(name, "movzx")) op = ASM_INS_MOVZX;
    else if (asm_text_eq_ci(name, "movsx")) op = ASM_INS_MOVSX;
    else if (asm_text_eq_ci(name, "movsxd")) op = ASM_INS_MOVSXD;
    else if (asm_text_eq_ci(name, "lea")) op = ASM_INS_LEA;
    else if (asm_text_eq_ci(name, "xchg")) op = ASM_INS_XCHG;
    else if (asm_text_eq_ci(name, "cmpxchg")) op = ASM_INS_CMPXCHG;
    else if (asm_text_eq_ci(name, "add")) op = ASM_INS_ADD;
    else if (asm_text_eq_ci(name, "or")) op = ASM_INS_OR;
    else if (asm_text_eq_ci(name, "and")) op = ASM_INS_AND;
    else if (asm_text_eq_ci(name, "sub")) op = ASM_INS_SUB;
    else if (asm_text_eq_ci(name, "xor")) op = ASM_INS_XOR;
    else if (asm_text_eq_ci(name, "cmp")) op = ASM_INS_CMP;
    else if (asm_text_eq_ci(name, "test")) op = ASM_INS_TEST;
    else if (asm_text_eq_ci(name, "imul")) op = ASM_INS_IMUL;
    else if (asm_text_eq_ci(name, "mul")) op = ASM_INS_MUL;
    else if (asm_text_eq_ci(name, "div")) op = ASM_INS_DIV;
    else if (asm_text_eq_ci(name, "idiv")) op = ASM_INS_IDIV;
    else if (asm_text_eq_ci(name, "neg")) op = ASM_INS_NEG;
    else if (asm_text_eq_ci(name, "not")) op = ASM_INS_NOT;
    else if (asm_text_eq_ci(name, "inc")) op = ASM_INS_INC;
    else if (asm_text_eq_ci(name, "dec")) op = ASM_INS_DEC;
    else if (asm_text_eq_ci(name, "shl") || asm_text_eq_ci(name, "sal")) op = ASM_INS_SHL;
    else if (asm_text_eq_ci(name, "shr")) op = ASM_INS_SHR;
    else if (asm_text_eq_ci(name, "sar")) op = ASM_INS_SAR;
    else if (asm_text_eq_ci(name, "rol")) op = ASM_INS_ROL;
    else if (asm_text_eq_ci(name, "ror")) op = ASM_INS_ROR;
    else if (asm_text_eq_ci(name, "bswap")) op = ASM_INS_BSWAP;
    else if (asm_text_eq_ci(name, "push")) op = ASM_INS_PUSH;
    else if (asm_text_eq_ci(name, "pop")) op = ASM_INS_POP;
    else if (name.count >= 4 && name.count <= 6) {
        u8 c0 = name.bytes[0], c1 = name.bytes[1], c2 = name.bytes[2];
        if (c0 >= 'A' && c0 <= 'Z') c0 = (u8)(c0 + ('a' - 'A'));
        if (c1 >= 'A' && c1 <= 'Z') c1 = (u8)(c1 + ('a' - 'A'));
        if (c2 >= 'A' && c2 <= 'Z') c2 = (u8)(c2 + ('a' - 'A'));
        if (c0 == 's' && c1 == 'e' && c2 == 't') {
            u8 cc = asm_parse_flag_cc((Text){name.bytes + 3, name.count - 3});
            if (cc != ASM_NO_INDEX) {
                op = ASM_INS_SETCC;
                *subop_out = cc;
            }
        }
    }
    return op;
}

static bool asm_is_prefix_op(Asm_Opcode op) {
    return op == ASM_INS_REP || op == ASM_INS_REPNE || op == ASM_INS_LOCK;
}

static bool asm_parse_mem_term(Checker *c, Types *types, u32 proc_type, Asm_Proc *ap,
                               u32 *tok, u32 end, Asm_Mem *mem, bool negative) {
    Source *s = c->source;
    bool ok = true;
    u8 kind = ASM_OP_NONE;
    u8 idx = 0;
    i64 imm = 0;
    bool is_imm = false;
    u32 t = *tok;
    if (t >= end) {
        asm_error(c, t > 0 ? t - 1 : 0, "expected a term in asm memory operand");
        ok = false;
    } else if (s->token_kinds[t] == TOKEN_INTEGER) {
        is_imm = asm_parse_int_literal(token_text(s, t), &imm);
        if (!is_imm) {
            asm_error(c, t, "invalid integer in asm memory operand");
            ok = false;
        }
        (*tok)++;
    } else if (s->token_kinds[t] == TOKEN_PERCENT) {
        (*tok)++;
        if (*tok >= end || s->token_kinds[*tok] != TOKEN_NAME) {
            asm_error(c, t, "expected a register name after '%'");
            ok = false;
        } else {
            Asm_Reg_Info r = asm_parse_register(token_text(s, *tok));
            if (r.cls != ASM_REG_GPR || r.width != 8) {
                asm_error(c, *tok, "memory operand requires a 64-bit general register");
                ok = false;
            } else {
                kind = ASM_OP_REG;
                idx = r.index;
            }
            (*tok)++;
        }
    } else if (s->token_kinds[t] == TOKEN_NAME || s->token_kinds[t] == TOKEN_DOLLAR) {
        if (s->token_kinds[t] == TOKEN_DOLLAR) {
            (*tok)++;
            t = *tok;
        }
        if (t >= end || s->token_kinds[t] != TOKEN_NAME) {
            asm_error(c, t > 0 ? t - 1 : 0, "expected an operand name");
            ok = false;
        } else {
            Text name = token_text(s, t);
            u8 p = asm_lookup_param(types, proc_type, name);
            u8 r = p == ASM_NO_INDEX ? asm_lookup_result(types, proc_type, name) : ASM_NO_INDEX;
            if (p != ASM_NO_INDEX) {
                if (ap->params[p].width != 8) {
                    asm_error(c, t, "memory base or index operand must be 64-bit");
                    ok = false;
                } else {
                    kind = ASM_OP_PARAM;
                    idx = p;
                }
            } else if (r != ASM_NO_INDEX) {
                if (ap->results[r].width != 8 || ap->results[r].flag_cc != ASM_NO_INDEX) {
                    asm_error(c, t, "memory base or index operand must be 64-bit");
                    ok = false;
                } else {
                    kind = ASM_OP_RESULT;
                    idx = r;
                }
            } else {
                asm_error(c, t, "unknown operand in asm memory address");
                ok = false;
            }
            (*tok)++;
        }
    } else {
        asm_error(c, t, "unexpected token in asm memory operand");
        ok = false;
    }

    // Optional '* scale' when we parsed a register or operand.
    u8 scale_shift = 0;
    bool scaled = false;
    if (ok && kind != ASM_OP_NONE && *tok < end && s->token_kinds[*tok] == TOKEN_STAR) {
        (*tok)++;
        i64 scale = 0;
        if (*tok >= end || s->token_kinds[*tok] != TOKEN_INTEGER || !asm_parse_int_literal(token_text(s, *tok), &scale)) {
            asm_error(c, *tok < end ? *tok : t, "expected scale 1, 2, 4, or 8 after '*'");
            ok = false;
        } else {
            if (scale == 1) scale_shift = 0;
            else if (scale == 2) scale_shift = 1;
            else if (scale == 4) scale_shift = 2;
            else if (scale == 8) scale_shift = 3;
            else {
                asm_error(c, *tok, "scale must be 1, 2, 4, or 8");
                ok = false;
            }
            scaled = true;
            (*tok)++;
        }
    }

    if (ok) {
        if (is_imm) {
            i64 signed_val = negative ? -imm : imm;
            i64 total = (i64)mem->disp + signed_val;
            if (total < (i64)-2147483647 - 1 || total > (i64)2147483647) {
                asm_error(c, t, "memory displacement does not fit in 32 bits");
                ok = false;
            } else {
                mem->disp = (i32)total;
            }
        } else if (negative) {
            asm_error(c, t, "memory base or index register cannot be subtracted");
            ok = false;
        } else if (scaled) {
            if (mem->index_kind != ASM_OP_NONE) {
                asm_error(c, t, "memory operand already has an index register");
                ok = false;
            } else if (kind == ASM_OP_REG && idx == RSP) {
                asm_error(c, t, "%rsp cannot be an index register");
                ok = false;
            } else {
                mem->index_kind = kind;
                mem->index_index = idx;
                mem->scale_shift = scale_shift;
            }
        } else if (mem->base_kind == ASM_OP_NONE) {
            mem->base_kind = kind;
            mem->base_index = idx;
        } else if (mem->index_kind == ASM_OP_NONE) {
            if (kind == ASM_OP_REG && idx == RSP) {
                asm_error(c, t, "%rsp cannot be an index register");
                ok = false;
            } else {
                mem->index_kind = kind;
                mem->index_index = idx;
                mem->scale_shift = 0;
            }
        } else {
            asm_error(c, t, "memory operand has too many registers");
            ok = false;
        }
    }
    return ok;
}

static bool asm_parse_operand(Checker *c, Types *types, u32 proc_type, Asm_Proc *ap,
                              u32 *tok, u32 end, Asm_Operand *out) {
    Source *s = c->source;
    memset(out, 0, sizeof(*out));
    bool ok = true;
    u8 mem_size = 0;

    // Optional size qualifier before '[': byte, word, dword, qword [ptr].
    if (*tok < end && s->token_kinds[*tok] == TOKEN_NAME) {
        Text kw = token_text(s, *tok);
        u8 sz = 0;
        if (asm_text_eq_ci(kw, "byte")) sz = 1;
        else if (asm_text_eq_ci(kw, "word")) sz = 2;
        else if (asm_text_eq_ci(kw, "dword")) sz = 4;
        else if (asm_text_eq_ci(kw, "qword")) sz = 8;
        if (sz != 0) {
            u32 next = *tok + 1;
            if (next < end && s->token_kinds[next] == TOKEN_NAME && asm_text_eq_ci(token_text(s, next), "ptr")) next++;
            if (next < end && s->token_kinds[next] == TOKEN_LEFT_BRACKET) {
                mem_size = sz;
                *tok = next;
            }
        }
    }

    u32 t = *tok;
    if (t >= end) {
        asm_error(c, t > 0 ? t - 1 : 0, "expected an operand");
        ok = false;
    } else if (s->token_kinds[t] == TOKEN_LEFT_BRACKET) {
        (*tok)++;
        out->kind = ASM_OP_MEM;
        out->mem.size = mem_size;
        out->width = mem_size;
        // Optional segment override: %gs: or %fs:
        if (*tok + 2 < end && s->token_kinds[*tok] == TOKEN_PERCENT &&
            s->token_kinds[*tok + 1] == TOKEN_NAME && s->token_kinds[*tok + 2] == TOKEN_COLON) {
            Asm_Reg_Info seg = asm_parse_register(token_text(s, *tok + 1));
            if (seg.cls != ASM_REG_SEG) {
                asm_error(c, *tok + 1, "expected %fs or %gs segment register");
                ok = false;
            } else {
                out->mem.segment = seg.index;
                *tok += 3;
            }
        }
        bool first = true;
        while (ok && *tok < end && s->token_kinds[*tok] != TOKEN_RIGHT_BRACKET) {
            bool neg = false;
            if (s->token_kinds[*tok] == TOKEN_PLUS) {
                (*tok)++;
            } else if (s->token_kinds[*tok] == TOKEN_MINUS) {
                neg = true;
                (*tok)++;
            } else if (!first) {
                asm_error(c, *tok, "expected '+', '-', or ']' in asm memory operand");
                ok = false;
                break;
            }
            first = false;
            ok = asm_parse_mem_term(c, types, proc_type, ap, tok, end, &out->mem, neg);
        }
        if (ok) {
            if (*tok >= end || s->token_kinds[*tok] != TOKEN_RIGHT_BRACKET) {
                asm_error(c, t, "expected ']' to close asm memory operand");
                ok = false;
            } else {
                (*tok)++;
            }
        }
    } else if (s->token_kinds[t] == TOKEN_PERCENT) {
        (*tok)++;
        if (*tok >= end || s->token_kinds[*tok] != TOKEN_NAME) {
            asm_error(c, t, "expected a register name after '%'");
            ok = false;
        } else {
            Asm_Reg_Info r = asm_parse_register(token_text(s, *tok));
            if (r.cls == ASM_REG_GPR) {
                out->kind = ASM_OP_REG;
                out->index = r.index;
                out->width = r.width;
            } else if (r.cls == ASM_REG_CTRL) {
                out->kind = ASM_OP_CTRL;
                out->index = r.index;
                out->width = 8;
            } else if (r.cls == ASM_REG_DBG) {
                out->kind = ASM_OP_DBG;
                out->index = r.index;
                out->width = 8;
            } else {
                asm_error(c, *tok, "unknown or invalid register in asm instruction");
                ok = false;
            }
            (*tok)++;
        }
    } else if (s->token_kinds[t] == TOKEN_INTEGER || s->token_kinds[t] == TOKEN_MINUS || s->token_kinds[t] == TOKEN_PLUS) {
        bool neg = false;
        if (s->token_kinds[t] == TOKEN_MINUS) { neg = true; (*tok)++; }
        else if (s->token_kinds[t] == TOKEN_PLUS) { (*tok)++; }
        i64 imm = 0;
        if (*tok >= end || s->token_kinds[*tok] != TOKEN_INTEGER || !asm_parse_int_literal(token_text(s, *tok), &imm)) {
            asm_error(c, t, "expected an integer immediate in asm instruction");
            ok = false;
        } else {
            out->kind = ASM_OP_IMM;
            out->imm = neg ? (i64)(0 - (u64)imm) : imm;
            (*tok)++;
        }
    } else if (s->token_kinds[t] == TOKEN_NAME || s->token_kinds[t] == TOKEN_DOLLAR) {
        if (s->token_kinds[t] == TOKEN_DOLLAR) {
            (*tok)++;
            t = *tok;
        }
        if (t >= end || s->token_kinds[t] != TOKEN_NAME) {
            asm_error(c, t > 0 ? t - 1 : 0, "expected an operand name");
            ok = false;
        } else {
            Text name = token_text(s, t);
            u8 p = asm_lookup_param(types, proc_type, name);
            u8 r = p == ASM_NO_INDEX ? asm_lookup_result(types, proc_type, name) : ASM_NO_INDEX;
            if (p != ASM_NO_INDEX) {
                out->kind = ASM_OP_PARAM;
                out->index = p;
                out->width = ap->params[p].width;
            } else if (r != ASM_NO_INDEX) {
                if (ap->results[r].flag_cc != ASM_NO_INDEX) {
                    asm_error(c, t, "a flag-bound result cannot be used as a register operand");
                    ok = false;
                } else {
                    out->kind = ASM_OP_RESULT;
                    out->index = r;
                    out->width = ap->results[r].width;
                }
            } else {
                asm_error(c, t, "unknown operand name in asm instruction");
                ok = false;
            }
            (*tok)++;
        }
    } else {
        asm_error(c, t, "unexpected token in asm operand");
        ok = false;
    }
    return ok;
}

static bool asm_is_gpr_op(const Asm_Operand *op) {
    return op->kind == ASM_OP_PARAM || op->kind == ASM_OP_RESULT || op->kind == ASM_OP_REG;
}

static bool asm_is_rm_op(const Asm_Operand *op) {
    return asm_is_gpr_op(op) || op->kind == ASM_OP_MEM;
}

static u32 asm_implicit_regs_of(Asm_Opcode op) {
    u32 mask = 0;
    switch (op) {
    case ASM_INS_CPUID: mask = (1u << RAX) | (1u << RBX) | (1u << RCX) | (1u << RDX); break;
    case ASM_INS_RDMSR:
    case ASM_INS_WRMSR:
    case ASM_INS_XGETBV:
    case ASM_INS_XSETBV:
    case ASM_INS_RDTSCP: mask = (1u << RAX) | (1u << RCX) | (1u << RDX); break;
    case ASM_INS_RDTSC:
    case ASM_INS_CDQ:
    case ASM_INS_CQO:
    case ASM_INS_MUL:
    case ASM_INS_DIV:
    case ASM_INS_IDIV:
    case ASM_INS_IN:
    case ASM_INS_OUT: mask = (1u << RAX) | (1u << RDX); break;
    case ASM_INS_SYSCALL: mask = (1u << RAX) | (1u << RCX) | (1u << R11); break;
    case ASM_INS_REP:
    case ASM_INS_REPNE: mask = (1u << RCX); break;
    case ASM_INS_MOVSB:
    case ASM_INS_MOVSW:
    case ASM_INS_MOVSD_STR:
    case ASM_INS_MOVSQ:
    case ASM_INS_CMPSB: mask = (1u << RDI) | (1u << RSI); break;
    case ASM_INS_STOSB:
    case ASM_INS_STOSW:
    case ASM_INS_STOSD:
    case ASM_INS_STOSQ:
    case ASM_INS_SCASB: mask = (1u << RAX) | (1u << RDI); break;
    case ASM_INS_LODSB:
    case ASM_INS_LODSW:
    case ASM_INS_LODSD:
    case ASM_INS_LODSQ: mask = (1u << RAX) | (1u << RSI); break;
    case ASM_INS_CMPXCHG: mask = (1u << RAX); break;
    default: break;
    }
    return mask;
}

static bool asm_validate_instruction(Checker *c, const Asm_Proc *ap, const Asm_Instruction *ins) {
    bool ok = true;
    u8 n = ins->operand_count;
    const Asm_Operand *a = &ins->operands[0];
    const Asm_Operand *b = &ins->operands[1];
    switch ((Asm_Opcode)ins->op) {
    case ASM_INS_CPUID: case ASM_INS_RDMSR: case ASM_INS_WRMSR:
    case ASM_INS_XGETBV: case ASM_INS_XSETBV: case ASM_INS_RDTSC: case ASM_INS_RDTSCP:
    case ASM_INS_CLI: case ASM_INS_STI: case ASM_INS_CLD: case ASM_INS_STD:
    case ASM_INS_STAC: case ASM_INS_CLAC: case ASM_INS_UD2: case ASM_INS_HLT:
    case ASM_INS_INT3: case ASM_INS_NOP: case ASM_INS_PAUSE:
    case ASM_INS_LFENCE: case ASM_INS_MFENCE: case ASM_INS_SFENCE:
    case ASM_INS_SYSCALL: case ASM_INS_SWAPGS: case ASM_INS_WBINVD: case ASM_INS_INVD:
    case ASM_INS_CDQ: case ASM_INS_CQO: case ASM_INS_PUSHFQ: case ASM_INS_POPFQ:
    case ASM_INS_REP: case ASM_INS_REPNE: case ASM_INS_LOCK:
    case ASM_INS_MOVSB: case ASM_INS_MOVSW: case ASM_INS_MOVSD_STR: case ASM_INS_MOVSQ:
    case ASM_INS_STOSB: case ASM_INS_STOSW: case ASM_INS_STOSD: case ASM_INS_STOSQ:
    case ASM_INS_LODSB: case ASM_INS_LODSW: case ASM_INS_LODSD: case ASM_INS_LODSQ:
    case ASM_INS_SCASB: case ASM_INS_CMPSB:
        if (n != 0) {
            asm_error(c, ins->token, "this instruction takes no operands");
            ok = false;
        }
        break;
    case ASM_INS_IN:
        if (n != 0 && n != 2) {
            asm_error(c, ins->token, "in takes 0 or 2 operands");
            ok = false;
        } else if (n == 2) {
            bool dst_is_a = (a->kind == ASM_OP_REG && a->index == RAX) ||
                            (a->kind == ASM_OP_RESULT && ap->results[a->index].pinned_reg == RAX) ||
                            (a->kind == ASM_OP_PARAM && ap->params[a->index].pinned_reg == RAX);
            bool dst_ok = dst_is_a && (a->width == 1 || a->width == 2 || a->width == 4);
            bool src_is_d = (b->kind == ASM_OP_REG && b->index == RDX) ||
                            (b->kind == ASM_OP_PARAM && ap->params[b->index].pinned_reg == RDX);
            bool src_ok = (src_is_d && b->width == 2) || (b->kind == ASM_OP_IMM && b->imm >= 0 && b->imm <= 255);
            if (!dst_ok || !src_ok) {
                asm_error(c, ins->token, "in requires %al/%ax/%eax and %dx or imm8");
                ok = false;
            }
        }
        break;
    case ASM_INS_OUT:
        if (n != 0 && n != 2) {
            asm_error(c, ins->token, "out takes 0 or 2 operands");
            ok = false;
        } else if (n == 2) {
            bool dst_is_d = (a->kind == ASM_OP_REG && a->index == RDX) ||
                            (a->kind == ASM_OP_PARAM && ap->params[a->index].pinned_reg == RDX);
            bool dst_ok = (dst_is_d && a->width == 2) || (a->kind == ASM_OP_IMM && a->imm >= 0 && a->imm <= 255);
            bool src_is_a = (b->kind == ASM_OP_REG && b->index == RAX) ||
                            (b->kind == ASM_OP_PARAM && ap->params[b->index].pinned_reg == RAX) ||
                            (b->kind == ASM_OP_RESULT && ap->results[b->index].pinned_reg == RAX);
            bool src_ok = src_is_a && (b->width == 1 || b->width == 2 || b->width == 4);
            if (!dst_ok || !src_ok) {
                asm_error(c, ins->token, "out requires %dx or imm8 and %al/%ax/%eax");
                ok = false;
            }
        }
        break;
    case ASM_INS_RDRAND:
    case ASM_INS_RDSEED:
        if (n != 1 || !asm_is_gpr_op(a) || (a->width != 2 && a->width != 4 && a->width != 8)) {
            asm_error(c, ins->token, "rdrand/rdseed requires a 16-, 32-, or 64-bit register operand");
            ok = false;
        }
        break;
    case ASM_INS_INVLPG:
    case ASM_INS_CLFLUSH:
    case ASM_INS_CLFLUSHOPT:
    case ASM_INS_CLWB:
    case ASM_INS_LGDT:
    case ASM_INS_LIDT:
    case ASM_INS_SGDT:
    case ASM_INS_SIDT:
        if (n != 1 || a->kind != ASM_OP_MEM) {
            asm_error(c, ins->token, "this instruction requires a memory operand [address]");
            ok = false;
        }
        break;
    case ASM_INS_LTR:
    case ASM_INS_LLDT:
        if (n != 1 || !asm_is_rm_op(a) || (asm_is_gpr_op(a) && a->width != 2)) {
            asm_error(c, ins->token, "ltr/lldt requires a 16-bit register or memory operand");
            ok = false;
        }
        break;
    case ASM_INS_MOV:
        if (n != 2) {
            asm_error(c, ins->token, "mov requires two operands");
            ok = false;
        } else if (a->kind == ASM_OP_CTRL || a->kind == ASM_OP_DBG) {
            if (!asm_is_gpr_op(b) || b->width != 8) {
                asm_error(c, ins->token, "mov to control/debug register requires a 64-bit register");
                ok = false;
            }
        } else if (b->kind == ASM_OP_CTRL || b->kind == ASM_OP_DBG) {
            if (!asm_is_gpr_op(a) || a->width != 8) {
                asm_error(c, ins->token, "mov from control/debug register requires a 64-bit register");
                ok = false;
            }
        } else if (asm_is_gpr_op(a) && asm_is_gpr_op(b)) {
            if (a->width != b->width) {
                asm_error(c, ins->token, "mov register operands must have the same width");
                ok = false;
            }
        } else if (a->kind == ASM_OP_MEM && b->kind == ASM_OP_MEM) {
            asm_error(c, ins->token, "mov cannot take two memory operands");
            ok = false;
        } else if (a->kind == ASM_OP_IMM) {
            asm_error(c, ins->token, "mov destination cannot be an immediate");
            ok = false;
        }
        break;
    case ASM_INS_MOVZX:
    case ASM_INS_MOVSX:
        if (n != 2 || !asm_is_gpr_op(a) || !asm_is_rm_op(b) || a->width < 2) {
            asm_error(c, ins->token, "movzx/movsx requires a destination register and a narrower source");
            ok = false;
        } else if (b->width != 1 && b->width != 2) {
            asm_error(c, ins->token, "movzx/movsx source width must be 8 or 16 bits");
            ok = false;
        }
        break;
    case ASM_INS_MOVSXD:
        if (n != 2 || !asm_is_gpr_op(a) || a->width != 8 || !asm_is_rm_op(b) || (asm_is_gpr_op(b) && b->width != 4)) {
            asm_error(c, ins->token, "movsxd requires a 64-bit register and a 32-bit source");
            ok = false;
        }
        break;
    case ASM_INS_LEA:
        if (n != 2 || !asm_is_gpr_op(a) || a->width != 8 || b->kind != ASM_OP_MEM) {
            asm_error(c, ins->token, "lea requires a 64-bit register and a memory operand");
            ok = false;
        }
        break;
    case ASM_INS_XCHG:
        if (n != 2 || !(asm_is_gpr_op(a) || asm_is_gpr_op(b)) || a->kind == ASM_OP_IMM || b->kind == ASM_OP_IMM) {
            asm_error(c, ins->token, "invalid operands for xchg");
            ok = false;
        }
        break;
    case ASM_INS_CMPXCHG:
        if (n != 2 || !asm_is_rm_op(a) || !asm_is_gpr_op(b)) {
            asm_error(c, ins->token, "cmpxchg requires a register/memory destination and a register source");
            ok = false;
        }
        break;
    case ASM_INS_ADD: case ASM_INS_OR: case ASM_INS_AND:
    case ASM_INS_SUB: case ASM_INS_XOR: case ASM_INS_CMP:
        if (n != 2 || !asm_is_rm_op(a) || (a->kind == ASM_OP_MEM && b->kind == ASM_OP_MEM)) {
            asm_error(c, ins->token, "invalid operands for ALU instruction");
            ok = false;
        } else if (asm_is_gpr_op(a) && asm_is_gpr_op(b) && a->width != b->width) {
            asm_error(c, ins->token, "ALU register operands must have the same width");
            ok = false;
        }
        break;
    case ASM_INS_TEST:
        if (n != 2 || !asm_is_rm_op(a) || (!asm_is_gpr_op(b) && b->kind != ASM_OP_IMM)) {
            asm_error(c, ins->token, "invalid operands for test");
            ok = false;
        }
        break;
    case ASM_INS_IMUL:
        if (n != 2 || !asm_is_gpr_op(a) || !asm_is_rm_op(b) || a->width < 2) {
            asm_error(c, ins->token, "imul requires a 16/32/64-bit register destination and register/memory source");
            ok = false;
        }
        break;
    case ASM_INS_MUL: case ASM_INS_DIV: case ASM_INS_IDIV:
    case ASM_INS_NEG: case ASM_INS_NOT: case ASM_INS_INC: case ASM_INS_DEC:
        if (n != 1 || !asm_is_rm_op(a)) {
            asm_error(c, ins->token, "this instruction requires one register or memory operand");
            ok = false;
        }
        break;
    case ASM_INS_SHL: case ASM_INS_SHR: case ASM_INS_SAR:
    case ASM_INS_ROL: case ASM_INS_ROR:
        if (n != 2 || !asm_is_rm_op(a)) {
            asm_error(c, ins->token, "shift/rotate requires a target and a count");
            ok = false;
        } else {
            bool cl_ok = (b->kind == ASM_OP_REG && b->index == RCX && b->width == 1) ||
                         (b->kind == ASM_OP_PARAM && ap->params[b->index].pinned_reg == RCX && b->width == 1);
            bool imm_ok = b->kind == ASM_OP_IMM && b->imm >= 0 && b->imm <= 255;
            if (!cl_ok && !imm_ok) {
                asm_error(c, ins->token, "shift/rotate count must be %cl or an 8-bit immediate");
                ok = false;
            }
        }
        break;
    case ASM_INS_BSWAP:
        if (n != 1 || !asm_is_gpr_op(a) || (a->width != 4 && a->width != 8)) {
            asm_error(c, ins->token, "bswap requires a 32- or 64-bit register");
            ok = false;
        }
        break;
    case ASM_INS_PUSH:
    case ASM_INS_POP:
        if (n != 1 || !asm_is_gpr_op(a) || a->width != 8) {
            asm_error(c, ins->token, "push/pop requires a 64-bit register");
            ok = false;
        }
        break;
    case ASM_INS_SETCC:
        if (n != 1 || !asm_is_rm_op(a) || (asm_is_gpr_op(a) && a->width != 1)) {
            asm_error(c, ins->token, "setcc requires an 8-bit register or memory operand");
            ok = false;
        }
        break;
    default:
        asm_error(c, ins->token, "unknown x86-64 instruction");
        ok = false;
        break;
    }
    return ok;
}

static u8 asm_pick_free_reg(u32 forbidden, u8 preferred, bool win64) {
    u8 chosen = NO_REGISTER;
    if (preferred != NO_REGISTER && preferred != RSP && preferred != RBP && !(forbidden & (1u << preferred))) {
        chosen = preferred;
    } else {
        // Caller-saved registers first (zero prologue/epilogue save cost),
        // then callee-saved registers if needed.
        static const u8 order_sysv[14] = {
            RAX, RCX, RDX, RDI, RSI, R8, R9, R10, R11,
            RBX, R12, R13, R14, R15,
        };
        static const u8 order_win64[14] = {
            RAX, RCX, RDX, R8, R9, R10, R11,
            RBX, RDI, RSI, R12, R13, R14, R15,
        };
        const u8 *order = win64 ? order_win64 : order_sysv;
        for (u32 i = 0; i < 14 && chosen == NO_REGISTER; i++) {
            if (!(forbidden & (1u << order[i]))) chosen = order[i];
        }
    }
    return chosen;
}

void asm_check_procedure(Checker *c, u32 procedure, u32 body_node) {
    Program *program = c->program;
    Source *s = c->source;
    Types *types = c->types;
    u32 proc_type = program->procedure_types[procedure];
    u32 param_count = types->field_counts[proc_type];
    u32 result_count = types->result_counts[proc_type];
    u32 first = types->field_firsts[proc_type];
    u32 rec = s->node_a[body_node];
    u32 spec_start = record_field(s, rec, 0);
    u32 spec_end = record_field(s, rec, 1);
    u32 body_start = record_field(s, rec, 2);
    u32 body_end = record_field(s, rec, 3);

    bool ok = true;
    if (param_count > ASM_MAX_OPERANDS || result_count > ASM_MAX_OPERANDS) {
        error_at(c, body_node, "asm procedure has too many parameters or results");
        ok = false;
    }
    if (ok && (type_call_is_sysv_c(types, proc_type))) {
        // Normal scalar parameters/results work fine; reject aggregate params below.
    }

    Asm_Proc *ap = ARENA_PUSH_ARRAY(c->arena, Asm_Proc, 1);
    ap->param_count = param_count;
    ap->result_count = result_count;
    if (param_count > 0) ap->params = ARENA_PUSH_ARRAY(c->arena, Asm_Param_Bind, param_count);
    if (result_count > 0) ap->results = ARENA_PUSH_ARRAY(c->arena, Asm_Result_Bind, result_count);

    // Validate parameter and result types.
    for (u32 i = 0; i < param_count && ok; i++) {
        u32 t = types->field_types[first + i];
        Ir_Type ir_t = ir_type_of(types, t);
        if (type_in_memory(types, t) || ir_t == IR_VOID || ir_type_is_float(ir_t) || ir_t == IR_V128) {
            error_at(c, body_node, "asm parameter must be a scalar integer, boolean, or pointer type");
            ok = false;
        } else {
            ap->params[i].pinned_reg = NO_REGISTER;
            ap->params[i].assigned_reg = NO_REGISTER;
            ap->params[i].width = (u8)ir_size(ir_t);
            ap->params[i].tied_result = ASM_NO_INDEX;
            ap->params[i].ir_type = ir_t;
        }
    }
    for (u32 i = 0; i < result_count && ok; i++) {
        u32 t = types->field_types[first + param_count + i];
        Ir_Type ir_t = ir_type_of(types, t);
        if (type_in_memory(types, t) || ir_t == IR_VOID || ir_type_is_float(ir_t) || ir_t == IR_V128) {
            error_at(c, body_node, "asm result must be a scalar integer, boolean, or pointer type");
            ok = false;
        } else if (types->field_names[first + param_count + i].count == 0) {
            error_at(c, body_node, "every result of an asm procedure must be named");
            ok = false;
        } else {
            ap->results[i].pinned_reg = NO_REGISTER;
            ap->results[i].assigned_reg = NO_REGISTER;
            ap->results[i].flag_cc = ASM_NO_INDEX;
            ap->results[i].width = (u8)ir_size(ir_t);
            ap->results[i].tied_param = ASM_NO_INDEX;
            ap->results[i].ir_type = ir_t;
        }
    }

    // Parse and validate constraint specifications in [spec_start..spec_end].
    u32 pinned_in_mask = 0;
    u32 pinned_out_mask = 0;
    u32 tok = spec_start;
    while (ok && tok < spec_end) {
        while (tok < spec_end && (s->token_kinds[tok] == TOKEN_SEMICOLON || s->token_kinds[tok] == TOKEN_COMMA)) tok++;
        if (tok >= spec_end) break;
        if (s->token_kinds[tok] == TOKEN_HASH) {
            tok++;
            Text dir = token_text(s, tok);
            tok++;
            if (text_equal(dir, TEXT("volatile"))) {
                ap->flags |= ASM_FLAG_VOLATILE;
            } else if (text_equal(dir, TEXT("clobber"))) {
                if (tok < spec_end && s->token_kinds[tok] == TOKEN_PERCENT) {
                    tok++;
                    u32 reg_tok = tok++;
                    Asm_Reg_Info r = asm_parse_register(token_text(s, reg_tok));
                    if (r.cls == ASM_REG_FLAGS) {
                        ap->flags |= ASM_FLAG_CLOBBER_FLAGS;
                    } else if (r.cls == ASM_REG_GPR) {
                        if (r.index == RSP || r.index == RBP) {
                            asm_error(c, reg_tok, "cannot clobber %rsp or %rbp");
                            ok = false;
                        } else {
                            ap->clobber_regs |= (1u << r.index);
                        }
                    } else {
                        asm_error(c, reg_tok, "unknown register in #clobber");
                        ok = false;
                    }
                } else {
                    ap->flags |= ASM_FLAG_CLOBBER_MEMORY;
                    tok++;
                }
            }
        } else if (s->token_kinds[tok] == TOKEN_NAME) {
            u32 first_tok = tok++;
            Text first_name = token_text(s, first_tok);
            bool tied = tok < spec_end && s->token_kinds[tok] == TOKEN_ARROW;
            u32 second_tok = 0;
            Text second_name = {NULL, 0};
            if (tied) {
                tok++; // '->'
                second_tok = tok++;
                second_name = token_text(s, second_tok);
            }
            bool has_pin = tok < spec_end && s->token_kinds[tok] == TOKEN_EQUAL;
            u32 reg_tok = 0;
            Asm_Reg_Info reg_info = {ASM_REG_NONE, 0, 0};
            u8 flag_cc = ASM_NO_INDEX;
            if (has_pin) {
                tok++; // '='
                tok++; // '%'
                reg_tok = tok++;
                reg_info = asm_parse_register(token_text(s, reg_tok));
                if (tok < spec_end && s->token_kinds[tok] == TOKEN_PERIOD) {
                    tok++; // '.'
                    u32 flag_tok = tok++;
                    if (reg_info.cls != ASM_REG_FLAGS) {
                        asm_error(c, reg_tok, "flag suffix '.cc' is only valid on %flags");
                        ok = false;
                    } else {
                        flag_cc = asm_parse_flag_cc(token_text(s, flag_tok));
                        if (flag_cc == ASM_NO_INDEX) {
                            asm_error(c, flag_tok, "unknown processor flag name");
                            ok = false;
                        }
                    }
                }
            }
            if (!ok) break;
            if (tied) {
                u8 p = asm_lookup_param(types, proc_type, first_name);
                u8 r = asm_lookup_result(types, proc_type, second_name);
                if (p == ASM_NO_INDEX) {
                    asm_error(c, first_tok, "left side of '->' must name a parameter");
                    ok = false;
                } else if (r == ASM_NO_INDEX) {
                    asm_error(c, second_tok, "right side of '->' must name a result");
                    ok = false;
                } else if (ap->params[p].pinned_reg != NO_REGISTER || ap->params[p].tied_result != ASM_NO_INDEX) {
                    asm_error(c, first_tok, "parameter already has a constraint");
                    ok = false;
                } else if (ap->results[r].pinned_reg != NO_REGISTER || ap->results[r].flag_cc != ASM_NO_INDEX || ap->results[r].tied_param != ASM_NO_INDEX) {
                    asm_error(c, second_tok, "result already has a constraint");
                    ok = false;
                } else {
                    ap->params[p].tied_result = r;
                    ap->results[r].tied_param = p;
                    if (has_pin) {
                        if (reg_info.cls != ASM_REG_GPR || reg_info.index == RSP || reg_info.index == RBP) {
                            asm_error(c, reg_tok, "tied constraint requires a general-purpose register");
                            ok = false;
                        } else if (ap->params[p].width != reg_info.width || ap->results[r].width != reg_info.width) {
                            asm_error(c, reg_tok, "register width does not match operand type");
                            ok = false;
                        } else if ((pinned_in_mask & (1u << reg_info.index)) || (pinned_out_mask & (1u << reg_info.index))) {
                            asm_error(c, reg_tok, "register is already bound to another operand");
                            ok = false;
                        } else {
                            ap->params[p].pinned_reg = reg_info.index;
                            ap->results[r].pinned_reg = reg_info.index;
                            pinned_in_mask |= (1u << reg_info.index);
                            pinned_out_mask |= (1u << reg_info.index);
                        }
                    }
                }
            } else {
                u8 p = asm_lookup_param(types, proc_type, first_name);
                u8 r = p == ASM_NO_INDEX ? asm_lookup_result(types, proc_type, first_name) : ASM_NO_INDEX;
                if (p != ASM_NO_INDEX) {
                    if (ap->params[p].pinned_reg != NO_REGISTER || ap->params[p].tied_result != ASM_NO_INDEX) {
                        asm_error(c, first_tok, "parameter already has a constraint");
                        ok = false;
                    } else if (reg_info.cls != ASM_REG_GPR || reg_info.index == RSP || reg_info.index == RBP) {
                        asm_error(c, reg_tok, "parameter constraint requires a general-purpose register");
                        ok = false;
                    } else if (ap->params[p].width != reg_info.width) {
                        asm_error(c, reg_tok, "register width does not match parameter type");
                        ok = false;
                    } else if (pinned_in_mask & (1u << reg_info.index)) {
                        asm_error(c, reg_tok, "register is already bound to another parameter");
                        ok = false;
                    } else {
                        ap->params[p].pinned_reg = reg_info.index;
                        pinned_in_mask |= (1u << reg_info.index);
                    }
                } else if (r != ASM_NO_INDEX) {
                    if (ap->results[r].pinned_reg != NO_REGISTER || ap->results[r].flag_cc != ASM_NO_INDEX || ap->results[r].tied_param != ASM_NO_INDEX) {
                        asm_error(c, first_tok, "result already has a constraint");
                        ok = false;
                    } else if (flag_cc != ASM_NO_INDEX) {
                        u32 rt = types->field_types[first + param_count + r];
                        if (!type_is_boolean(types, rt)) {
                            asm_error(c, first_tok, "flag constraint requires a bool result");
                            ok = false;
                        } else {
                            ap->results[r].flag_cc = flag_cc;
                        }
                    } else if (reg_info.cls != ASM_REG_GPR || reg_info.index == RSP || reg_info.index == RBP) {
                        asm_error(c, reg_tok, "result constraint requires a general-purpose register or %flags.<cc>");
                        ok = false;
                    } else if (ap->results[r].width != reg_info.width) {
                        asm_error(c, reg_tok, "register width does not match result type");
                        ok = false;
                    } else if (pinned_out_mask & (1u << reg_info.index)) {
                        asm_error(c, reg_tok, "register is already bound to another result");
                        ok = false;
                    } else {
                        ap->results[r].pinned_reg = reg_info.index;
                        pinned_out_mask |= (1u << reg_info.index);
                    }
                } else {
                    asm_error(c, first_tok, "unknown parameter or result name in asm constraint");
                    ok = false;
                }
            }
        }
    }

    // Parse and validate instructions in [body_start..body_end].
    u32 max_ins = body_end > body_start ? (body_end - body_start) : 1;
    Asm_Instruction *ins_buf = ARENA_PUSH_ARRAY(c->arena, Asm_Instruction, max_ins);
    u32 ins_count = 0;
    u32 explicit_regs = 0;
    u32 implicit_regs = 0;
    tok = body_start;
    while (ok && tok < body_end) {
        while (tok < body_end && s->token_kinds[tok] == TOKEN_SEMICOLON) tok++;
        if (tok >= body_end) break;
        u32 mn_tok = tok;
        Token_Kind mk = (Token_Kind)s->token_kinds[mn_tok];
        if (mk != TOKEN_NAME && mk != TOKEN_IN) {
            asm_error(c, mn_tok, "expected an x86-64 instruction mnemonic");
            ok = false;
            break;
        }
        u8 subop = 0;
        Asm_Opcode op = asm_lookup_mnemonic(token_text(s, mn_tok), &subop);
        if (op == ASM_INS_INVALID) {
            asm_error(c, mn_tok, "unsupported x86-64 instruction mnemonic");
            ok = false;
            break;
        }
        tok++;
        Asm_Instruction ins = {0};
        ins.token = mn_tok;
        ins.op = (u8)op;
        ins.subop = subop;

        // Parse up to 2 operands unless this is a prefix (rep/lock) or end of line/statement.
        if (!asm_is_prefix_op(op) && tok < body_end && s->token_kinds[tok] != TOKEN_SEMICOLON && !asm_newline_between(s, mn_tok, tok)) {
            ok = asm_parse_operand(c, types, proc_type, ap, &tok, body_end, &ins.operands[0]);
            if (ok) {
                ins.operand_count = 1;
                if (tok < body_end && s->token_kinds[tok] == TOKEN_COMMA) {
                    tok++;
                    ok = asm_parse_operand(c, types, proc_type, ap, &tok, body_end, &ins.operands[1]);
                    if (ok) ins.operand_count = 2;
                }
            }
            if (ok && tok < body_end && s->token_kinds[tok] != TOKEN_SEMICOLON && !asm_newline_between(s, tok - 1, tok)) {
                asm_error(c, tok, "expected end of asm instruction");
                ok = false;
            }
        }
        if (ok) ok = asm_validate_instruction(c, ap, &ins);
        if (ok) {
            implicit_regs |= asm_implicit_regs_of(op);
            for (u32 k = 0; k < ins.operand_count; k++) {
                const Asm_Operand *opnd = &ins.operands[k];
                if (opnd->kind == ASM_OP_REG) explicit_regs |= (1u << opnd->index);
                else if (opnd->kind == ASM_OP_MEM) {
                    if (opnd->mem.base_kind == ASM_OP_REG) explicit_regs |= (1u << opnd->mem.base_index);
                    if (opnd->mem.index_kind == ASM_OP_REG) explicit_regs |= (1u << opnd->mem.index_index);
                }
            }
            ins_buf[ins_count++] = ins;
        }
    }
    ap->instructions = ins_buf;
    ap->instruction_count = ins_count;

    // Deterministic register assignment for unpinned parameters, tied pairs, outputs, and flag outputs.
    if (ok) {
        bool win64 = type_call_is_win64(types, proc_type);
        const X64_Abi *abi = x64_abi_get(win64);
        bool mem_results = results_in_memory(types, proc_type);
        u32 shift = mem_results ? 1 : 0;
        static const u8 ret_regs[4] = {RAX, RDX, RCX, R8};

        // Clobbered registers must not be pinned to inputs/outputs except via explicit pin.
        u32 reserved = pinned_in_mask | pinned_out_mask | ap->clobber_regs | explicit_regs | implicit_regs | (1u << RSP) | (1u << RBP);
        u32 used_inputs = pinned_in_mask;

        // 1. Copy pinned registers into assigned_reg.
        for (u32 i = 0; i < param_count; i++) {
            if (ap->params[i].pinned_reg != NO_REGISTER) ap->params[i].assigned_reg = ap->params[i].pinned_reg;
        }
        for (u32 i = 0; i < result_count; i++) {
            if (ap->results[i].pinned_reg != NO_REGISTER) ap->results[i].assigned_reg = ap->results[i].pinned_reg;
        }

        // 2. Allocate unpinned parameters (preferring incoming ABI register when free).
        for (u32 i = 0; i < param_count && ok; i++) {
            if (ap->params[i].assigned_reg != NO_REGISTER) continue;
            u32 abi_idx = i + shift;
            u8 preferred = abi_idx < abi->int_arg_count ? abi->int_args[abi_idx] : NO_REGISTER;
            u8 reg = asm_pick_free_reg(reserved | used_inputs, preferred, win64);
            if (reg == NO_REGISTER) {
                error_at(c, body_node, "not enough free general-purpose registers for asm parameters");
                ok = false;
            } else {
                ap->params[i].assigned_reg = reg;
                used_inputs |= (1u << reg);
                if (ap->params[i].tied_result != ASM_NO_INDEX) {
                    ap->results[ap->params[i].tied_result].assigned_reg = reg;
                }
            }
        }

        // 3. Allocate unpinned non-flag, non-tied results (disjoint from all inputs so early-clobber cannot happen).
        u32 used_outputs = pinned_out_mask;
        for (u32 i = 0; i < result_count; i++) {
            if (ap->results[i].assigned_reg != NO_REGISTER) used_outputs |= (1u << ap->results[i].assigned_reg);
        }
        for (u32 i = 0; i < result_count && ok; i++) {
            if (ap->results[i].assigned_reg != NO_REGISTER || ap->results[i].flag_cc != ASM_NO_INDEX) continue;
            u8 preferred = (!mem_results && i < 4) ? ret_regs[i] : NO_REGISTER;
            u8 reg = asm_pick_free_reg(reserved | used_inputs | used_outputs, preferred, win64);
            if (reg == NO_REGISTER) {
                error_at(c, body_node, "not enough free general-purpose registers for asm results");
                ok = false;
            } else {
                ap->results[i].assigned_reg = reg;
                used_outputs |= (1u << reg);
            }
        }

        // 4. Allocate materialization registers for %flags.<cc> outputs (disjoint from live outputs).
        for (u32 i = 0; i < result_count && ok; i++) {
            if (ap->results[i].flag_cc == ASM_NO_INDEX) continue;
            u8 preferred = (!mem_results && i < 4) ? ret_regs[i] : NO_REGISTER;
            u8 reg = asm_pick_free_reg(used_outputs | (1u << RSP) | (1u << RBP), preferred, win64);
            if (reg == NO_REGISTER) {
                error_at(c, body_node, "not enough free general-purpose registers for asm flag results");
                ok = false;
            } else {
                ap->results[i].assigned_reg = reg;
                used_outputs |= (1u << reg);
            }
        }

        // 5. Compute full touched register mask and callee-saved subset.
        if (ok) {
            u32 touched = used_inputs | used_outputs | ap->clobber_regs | explicit_regs | implicit_regs;
            // For results_in_memory, ensure one register is available to hold the hidden return pointer.
            if (mem_results) {
                u8 ptr_reg = asm_pick_free_reg(used_outputs | (1u << RSP) | (1u << RBP), R11, win64);
                if (ptr_reg == NO_REGISTER) {
                    error_at(c, body_node, "not enough registers to store asm results to memory");
                    ok = false;
                } else {
                    touched |= (1u << ptr_reg);
                }
            }
            u32 callee_mask = win64
                ? ((1u << RBX) | (1u << RDI) | (1u << RSI) | (1u << R12) | (1u << R13) | (1u << R14) | (1u << R15))
                : ((1u << RBX) | (1u << R12) | (1u << R13) | (1u << R14) | (1u << R15));
            ap->touched_regs = touched;
            ap->callee_saved_mask = touched & callee_mask;
            if (ok) program->procedure_asms[procedure] = ap;
        }
    }
}

// ============================================================================
// x86-64 Machine-Code Emission for Inline Assembly Procedures
// ============================================================================

static void asm_emit_xchg64(Emitter *e, u8 a, u8 b) {
    x64_rex(e, true, a, 0, b, false);
    x64_emit(e, 0x87);
    x64_emit(e, (u8)(0xC0 | ((a & 7) << 3) | (b & 7)));
}

// Parallel register-to-register move using zero scratch registers: cycles break via xchg.
static void asm_parallel_reg_move(Emitter *e, u8 *dsts, u8 *srcs, u32 count) {
    bool done[ASM_MAX_OPERANDS];
    u32 remaining = 0;
    for (u32 i = 0; i < count; i++) {
        done[i] = dsts[i] == srcs[i];
        if (!done[i]) remaining++;
    }
    while (remaining > 0) {
        bool progress = false;
        for (u32 i = 0; i < count; i++) {
            if (done[i]) continue;
            bool blocked = false;
            for (u32 j = 0; j < count && !blocked; j++) {
                if (j != i && !done[j] && srcs[j] == dsts[i]) blocked = true;
            }
            if (!blocked) {
                x64_move(e, dsts[i], srcs[i]);
                done[i] = true;
                remaining--;
                progress = true;
            }
        }
        if (!progress) {
            u32 i = 0;
            while (done[i]) i++;
            u8 a = dsts[i];
            u8 b = srcs[i];
            asm_emit_xchg64(e, a, b);
            done[i] = true;
            remaining--;
            for (u32 j = 0; j < count; j++) {
                if (!done[j] && srcs[j] == a) {
                    srcs[j] = b;
                    if (srcs[j] == dsts[j]) {
                        done[j] = true;
                        remaining--;
                    }
                }
            }
        }
    }
}

static u8 asm_resolve_gpr(const Asm_Proc *ap, const Asm_Operand *op) {
    u8 reg = RAX;
    if (op->kind == ASM_OP_PARAM) reg = ap->params[op->index].assigned_reg;
    else if (op->kind == ASM_OP_RESULT) reg = ap->results[op->index].assigned_reg;
    else if (op->kind == ASM_OP_REG) reg = op->index;
    return reg;
}

static Asm_Mem_Resolved asm_resolve_mem(const Asm_Proc *ap, const Asm_Mem *m) {
    Asm_Mem_Resolved r = {m->segment, NO_REGISTER, NO_REGISTER, m->scale_shift, m->disp};
    if (m->base_kind == ASM_OP_PARAM) r.base = ap->params[m->base_index].assigned_reg;
    else if (m->base_kind == ASM_OP_RESULT) r.base = ap->results[m->base_index].assigned_reg;
    else if (m->base_kind == ASM_OP_REG) r.base = m->base_index;
    if (m->index_kind == ASM_OP_PARAM) r.index = ap->params[m->index_index].assigned_reg;
    else if (m->index_kind == ASM_OP_RESULT) r.index = ap->results[m->index_index].assigned_reg;
    else if (m->index_kind == ASM_OP_REG) r.index = m->index_index;
    return r;
}

static void asm_emit_seg_prefix(Emitter *e, u8 seg) {
    if (seg == ASM_SEG_FS) x64_emit(e, 0x64);
    else if (seg == ASM_SEG_GS) x64_emit(e, 0x65);
}

static void asm_emit_mem_rex(Emitter *e, bool wide, u8 reg, Asm_Mem_Resolved m, bool force) {
    u8 idx = m.index == NO_REGISTER ? 0 : m.index;
    u8 base = m.base == NO_REGISTER ? 0 : m.base;
    x64_rex(e, wide, reg, idx, base, force);
}

static void asm_emit_mem_modrm(Emitter *e, u8 reg, Asm_Mem_Resolved m) {
    if (m.base == NO_REGISTER && m.index == NO_REGISTER) {
        // 64-bit absolute [disp32] (e.g. [%gs: 16]): SIB 0x25 avoids RIP-relative.
        x64_emit(e, (u8)(((reg & 7) << 3) | 4));
        x64_emit(e, 0x25);
        x64_emit_u32(e, (u32)m.disp);
    } else if (m.base == NO_REGISTER) {
        x64_emit(e, (u8)(((reg & 7) << 3) | 4));
        x64_emit(e, (u8)((m.scale_shift << 6) | ((m.index & 7) << 3) | 5));
        x64_emit_u32(e, (u32)m.disp);
    } else {
        Memory mem = {m.base, m.index, m.scale_shift, m.disp};
        x64_memory_at(e, reg, mem);
    }
}

static void asm_emit_imm_sized(Emitter *e, u8 width, i64 val) {
    if (width == 1) {
        x64_emit(e, (u8)val);
    } else if (width == 2) {
        x64_emit(e, (u8)val);
        x64_emit(e, (u8)((u64)val >> 8));
    } else {
        x64_emit_u32(e, (u32)val);
    }
}

// Emit a unary r/m instruction: 8-bit opcode op8, 16/32/64-bit opcode op_wide, ModRM /ext.
static void asm_emit_unary_rm(Emitter *e, const Asm_Proc *ap, const Asm_Operand *opnd, u8 op8, u8 op_wide, u8 ext) {
    if (opnd->kind == ASM_OP_MEM) {
        Asm_Mem_Resolved m = asm_resolve_mem(ap, &opnd->mem);
        u8 w = opnd->mem.size != 0 ? opnd->mem.size : 8;
        asm_emit_seg_prefix(e, m.segment);
        if (w == 2) x64_emit(e, 0x66);
        asm_emit_mem_rex(e, w == 8, 0, m, false);
        x64_emit(e, w == 1 ? op8 : op_wide);
        asm_emit_mem_modrm(e, ext, m);
    } else {
        u8 r = asm_resolve_gpr(ap, opnd);
        u8 w = opnd->width;
        if (w == 2) x64_emit(e, 0x66);
        x64_rex(e, w == 8, 0, 0, r, w == 1 && r >= 4);
        x64_emit(e, w == 1 ? op8 : op_wide);
        x64_emit(e, (u8)(0xC0 | (ext << 3) | (r & 7)));
    }
}

// Emit a binary ALU instruction: add=0, or=1, and=4, sub=5, xor=6, cmp=7.
static void asm_emit_alu(Emitter *e, const Asm_Proc *ap, const Asm_Operand *dst, const Asm_Operand *src, u8 ext) {
    u8 base_op = (u8)(ext << 3);
    if (src->kind == ASM_OP_IMM) {
        i64 imm = src->imm;
        bool small = imm >= -128 && imm <= 127;
        if (dst->kind == ASM_OP_MEM) {
            Asm_Mem_Resolved m = asm_resolve_mem(ap, &dst->mem);
            u8 w = dst->mem.size != 0 ? dst->mem.size : 8;
            asm_emit_seg_prefix(e, m.segment);
            if (w == 2) x64_emit(e, 0x66);
            asm_emit_mem_rex(e, w == 8, 0, m, false);
            x64_emit(e, w == 1 ? 0x80 : (small ? 0x83 : 0x81));
            asm_emit_mem_modrm(e, ext, m);
            if (w == 1 || small) x64_emit(e, (u8)imm);
            else asm_emit_imm_sized(e, w, imm);
        } else {
            u8 r = asm_resolve_gpr(ap, dst);
            u8 w = dst->width;
            if (w == 2) x64_emit(e, 0x66);
            x64_rex(e, w == 8, 0, 0, r, w == 1 && r >= 4);
            x64_emit(e, w == 1 ? 0x80 : (small ? 0x83 : 0x81));
            x64_emit(e, (u8)(0xC0 | (ext << 3) | (r & 7)));
            if (w == 1 || small) x64_emit(e, (u8)imm);
            else asm_emit_imm_sized(e, w, imm);
        }
    } else if (dst->kind == ASM_OP_MEM) {
        Asm_Mem_Resolved m = asm_resolve_mem(ap, &dst->mem);
        u8 r = asm_resolve_gpr(ap, src);
        u8 w = src->width;
        asm_emit_seg_prefix(e, m.segment);
        if (w == 2) x64_emit(e, 0x66);
        asm_emit_mem_rex(e, w == 8, r, m, w == 1 && r >= 4);
        x64_emit(e, w == 1 ? base_op : (u8)(base_op + 1));
        asm_emit_mem_modrm(e, r, m);
    } else if (src->kind == ASM_OP_MEM) {
        Asm_Mem_Resolved m = asm_resolve_mem(ap, &src->mem);
        u8 r = asm_resolve_gpr(ap, dst);
        u8 w = dst->width;
        asm_emit_seg_prefix(e, m.segment);
        if (w == 2) x64_emit(e, 0x66);
        asm_emit_mem_rex(e, w == 8, r, m, w == 1 && r >= 4);
        x64_emit(e, w == 1 ? (u8)(base_op + 2) : (u8)(base_op + 3));
        asm_emit_mem_modrm(e, r, m);
    } else {
        u8 rd = asm_resolve_gpr(ap, dst);
        u8 rs = asm_resolve_gpr(ap, src);
        u8 w = dst->width;
        if (w == 2) x64_emit(e, 0x66);
        x64_rex(e, w == 8, rs, 0, rd, w == 1 && (rs >= 4 || rd >= 4));
        x64_emit(e, w == 1 ? base_op : (u8)(base_op + 1));
        x64_emit(e, (u8)(0xC0 | ((rs & 7) << 3) | (rd & 7)));
    }
}

static u8 asm_infer_port_width(const Asm_Proc *ap, const Asm_Instruction *ins) {
    u8 w = ins->subop;
    if (w == 0) {
        if (ins->operand_count == 2) {
            w = ins->op == ASM_INS_IN ? ins->operands[0].width : ins->operands[1].width;
        } else {
            // Bare `in` / `out`: infer width from the operand pinned to %al/%ax/%eax.
            for (u32 i = 0; i < ap->param_count && w == 0; i++) {
                if (ap->params[i].pinned_reg == RAX) w = ap->params[i].width;
            }
            for (u32 i = 0; i < ap->result_count && w == 0; i++) {
                if (ap->results[i].pinned_reg == RAX) w = ap->results[i].width;
            }
            if (w == 0) w = 1;
        }
    }
    return w;
}

static void asm_emit_instruction(Emitter *e, const Asm_Proc *ap, const Asm_Instruction *ins) {
    const Asm_Operand *a = &ins->operands[0];
    const Asm_Operand *b = &ins->operands[1];
    switch ((Asm_Opcode)ins->op) {
    case ASM_INS_CPUID:   x64_emit(e, 0x0F); x64_emit(e, 0xA2); break;
    case ASM_INS_RDMSR:   x64_emit(e, 0x0F); x64_emit(e, 0x32); break;
    case ASM_INS_WRMSR:   x64_emit(e, 0x0F); x64_emit(e, 0x30); break;
    case ASM_INS_XGETBV:  x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xD0); break;
    case ASM_INS_XSETBV:  x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xD1); break;
    case ASM_INS_RDTSC:   x64_emit(e, 0x0F); x64_emit(e, 0x31); break;
    case ASM_INS_RDTSCP:  x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xF9); break;
    case ASM_INS_CLI:     x64_emit(e, 0xFA); break;
    case ASM_INS_STI:     x64_emit(e, 0xFB); break;
    case ASM_INS_CLD:     x64_emit(e, 0xFC); break;
    case ASM_INS_STD:     x64_emit(e, 0xFD); break;
    case ASM_INS_STAC:    x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xCB); break;
    case ASM_INS_CLAC:    x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xCA); break;
    case ASM_INS_UD2:     x64_emit(e, 0x0F); x64_emit(e, 0x0B); break;
    case ASM_INS_HLT:     x64_emit(e, 0xF4); break;
    case ASM_INS_INT3:    x64_emit(e, 0xCC); break;
    case ASM_INS_NOP:     x64_emit(e, 0x90); break;
    case ASM_INS_PAUSE:   x64_emit(e, 0xF3); x64_emit(e, 0x90); break;
    case ASM_INS_LFENCE:  x64_emit(e, 0x0F); x64_emit(e, 0xAE); x64_emit(e, 0xE8); break;
    case ASM_INS_MFENCE:  x64_emit(e, 0x0F); x64_emit(e, 0xAE); x64_emit(e, 0xF0); break;
    case ASM_INS_SFENCE:  x64_emit(e, 0x0F); x64_emit(e, 0xAE); x64_emit(e, 0xF8); break;
    case ASM_INS_SYSCALL: x64_emit(e, 0x0F); x64_emit(e, 0x05); break;
    case ASM_INS_SWAPGS:  x64_emit(e, 0x0F); x64_emit(e, 0x01); x64_emit(e, 0xF8); break;
    case ASM_INS_WBINVD:  x64_emit(e, 0x0F); x64_emit(e, 0x09); break;
    case ASM_INS_INVD:    x64_emit(e, 0x0F); x64_emit(e, 0x08); break;
    case ASM_INS_CDQ:     x64_emit(e, 0x99); break;
    case ASM_INS_CQO:     x64_emit(e, 0x48); x64_emit(e, 0x99); break;
    case ASM_INS_PUSHFQ:  x64_emit(e, 0x9C); break;
    case ASM_INS_POPFQ:   x64_emit(e, 0x9D); break;
    case ASM_INS_REP:     x64_emit(e, 0xF3); break;
    case ASM_INS_REPNE:   x64_emit(e, 0xF2); break;
    case ASM_INS_LOCK:    x64_emit(e, 0xF0); break;
    case ASM_INS_MOVSB:   x64_emit(e, 0xA4); break;
    case ASM_INS_MOVSW:   x64_emit(e, 0x66); x64_emit(e, 0xA5); break;
    case ASM_INS_MOVSD_STR: x64_emit(e, 0xA5); break;
    case ASM_INS_MOVSQ:   x64_emit(e, 0x48); x64_emit(e, 0xA5); break;
    case ASM_INS_STOSB:   x64_emit(e, 0xAA); break;
    case ASM_INS_STOSW:   x64_emit(e, 0x66); x64_emit(e, 0xAB); break;
    case ASM_INS_STOSD:   x64_emit(e, 0xAB); break;
    case ASM_INS_STOSQ:   x64_emit(e, 0x48); x64_emit(e, 0xAB); break;
    case ASM_INS_LODSB:   x64_emit(e, 0xAC); break;
    case ASM_INS_LODSW:   x64_emit(e, 0x66); x64_emit(e, 0xAD); break;
    case ASM_INS_LODSD:   x64_emit(e, 0xAD); break;
    case ASM_INS_LODSQ:   x64_emit(e, 0x48); x64_emit(e, 0xAD); break;
    case ASM_INS_SCASB:   x64_emit(e, 0xAE); break;
    case ASM_INS_CMPSB:   x64_emit(e, 0xA6); break;
    case ASM_INS_IN: {
        u8 w = asm_infer_port_width(ap, ins);
        if (w == 2) x64_emit(e, 0x66);
        if (ins->operand_count == 2 && b->kind == ASM_OP_IMM) {
            x64_emit(e, w == 1 ? 0xE4 : 0xE5);
            x64_emit(e, (u8)b->imm);
        } else {
            x64_emit(e, w == 1 ? 0xEC : 0xED);
        }
        break;
    }
    case ASM_INS_OUT: {
        u8 w = asm_infer_port_width(ap, ins);
        if (w == 2) x64_emit(e, 0x66);
        if (ins->operand_count == 2 && a->kind == ASM_OP_IMM) {
            x64_emit(e, w == 1 ? 0xE6 : 0xE7);
            x64_emit(e, (u8)a->imm);
        } else {
            x64_emit(e, w == 1 ? 0xEE : 0xEF);
        }
        break;
    }
    case ASM_INS_RDRAND:
    case ASM_INS_RDSEED: {
        u8 r = asm_resolve_gpr(ap, a);
        u8 ext = ins->op == ASM_INS_RDRAND ? 6 : 7;
        if (a->width == 2) x64_emit(e, 0x66);
        x64_rex(e, a->width == 8, 0, 0, r, false);
        x64_emit(e, 0x0F);
        x64_emit(e, 0xC7);
        x64_emit(e, (u8)(0xC0 | (ext << 3) | (r & 7)));
        break;
    }
    case ASM_INS_INVLPG:
    case ASM_INS_LGDT:
    case ASM_INS_LIDT:
    case ASM_INS_SGDT:
    case ASM_INS_SIDT: {
        Asm_Mem_Resolved m = asm_resolve_mem(ap, &a->mem);
        u8 ext = ins->op == ASM_INS_SGDT ? 0 : ins->op == ASM_INS_SIDT ? 1 : ins->op == ASM_INS_LGDT ? 2 : ins->op == ASM_INS_LIDT ? 3 : 7;
        asm_emit_seg_prefix(e, m.segment);
        asm_emit_mem_rex(e, false, 0, m, false);
        x64_emit(e, 0x0F);
        x64_emit(e, 0x01);
        asm_emit_mem_modrm(e, ext, m);
        break;
    }
    case ASM_INS_CLFLUSH:
    case ASM_INS_CLFLUSHOPT:
    case ASM_INS_CLWB: {
        Asm_Mem_Resolved m = asm_resolve_mem(ap, &a->mem);
        u8 ext = ins->op == ASM_INS_CLWB ? 6 : 7;
        asm_emit_seg_prefix(e, m.segment);
        if (ins->op == ASM_INS_CLWB || ins->op == ASM_INS_CLFLUSHOPT) x64_emit(e, 0x66);
        asm_emit_mem_rex(e, false, 0, m, false);
        x64_emit(e, 0x0F);
        x64_emit(e, 0xAE);
        asm_emit_mem_modrm(e, ext, m);
        break;
    }
    case ASM_INS_LTR:
    case ASM_INS_LLDT: {
        u8 ext = ins->op == ASM_INS_LTR ? 3 : 2;
        if (a->kind == ASM_OP_MEM) {
            Asm_Mem_Resolved m = asm_resolve_mem(ap, &a->mem);
            asm_emit_seg_prefix(e, m.segment);
            asm_emit_mem_rex(e, false, 0, m, false);
            x64_emit(e, 0x0F);
            x64_emit(e, 0x00);
            asm_emit_mem_modrm(e, ext, m);
        } else {
            u8 r = asm_resolve_gpr(ap, a);
            x64_rex(e, false, 0, 0, r, false);
            x64_emit(e, 0x0F);
            x64_emit(e, 0x00);
            x64_emit(e, (u8)(0xC0 | (ext << 3) | (r & 7)));
        }
        break;
    }
    case ASM_INS_MOV: {
        if (a->kind == ASM_OP_CTRL || a->kind == ASM_OP_DBG) {
            u8 src = asm_resolve_gpr(ap, b);
            u8 num = a->index;
            x64_rex(e, false, num, 0, src, false);
            x64_emit(e, 0x0F);
            x64_emit(e, a->kind == ASM_OP_CTRL ? 0x22 : 0x23);
            x64_emit(e, (u8)(0xC0 | ((num & 7) << 3) | (src & 7)));
        } else if (b->kind == ASM_OP_CTRL || b->kind == ASM_OP_DBG) {
            u8 dst = asm_resolve_gpr(ap, a);
            u8 num = b->index;
            x64_rex(e, false, num, 0, dst, false);
            x64_emit(e, 0x0F);
            x64_emit(e, b->kind == ASM_OP_CTRL ? 0x20 : 0x21);
            x64_emit(e, (u8)(0xC0 | ((num & 7) << 3) | (dst & 7)));
        } else if (a->kind == ASM_OP_MEM && b->kind == ASM_OP_IMM) {
            Asm_Mem_Resolved m = asm_resolve_mem(ap, &a->mem);
            u8 w = a->mem.size != 0 ? a->mem.size : 8;
            asm_emit_seg_prefix(e, m.segment);
            if (w == 2) x64_emit(e, 0x66);
            asm_emit_mem_rex(e, w == 8, 0, m, false);
            x64_emit(e, w == 1 ? 0xC6 : 0xC7);
            asm_emit_mem_modrm(e, 0, m);
            asm_emit_imm_sized(e, w, b->imm);
        } else if (a->kind == ASM_OP_MEM) {
            Asm_Mem_Resolved m = asm_resolve_mem(ap, &a->mem);
            u8 rs = asm_resolve_gpr(ap, b);
            u8 w = a->mem.size != 0 ? a->mem.size : b->width;
            asm_emit_seg_prefix(e, m.segment);
            if (w == 2) x64_emit(e, 0x66);
            asm_emit_mem_rex(e, w == 8, rs, m, w == 1 && rs >= 4);
            x64_emit(e, w == 1 ? 0x88 : 0x89);
            asm_emit_mem_modrm(e, rs, m);
        } else if (b->kind == ASM_OP_MEM) {
            Asm_Mem_Resolved m = asm_resolve_mem(ap, &b->mem);
            u8 rd = asm_resolve_gpr(ap, a);
            u8 w = b->mem.size != 0 ? b->mem.size : a->width;
            asm_emit_seg_prefix(e, m.segment);
            if (w == 2) x64_emit(e, 0x66);
            asm_emit_mem_rex(e, w == 8, rd, m, w == 1 && rd >= 4);
            x64_emit(e, w == 1 ? 0x8A : 0x8B);
            asm_emit_mem_modrm(e, rd, m);
        } else if (b->kind == ASM_OP_IMM) {
            u8 rd = asm_resolve_gpr(ap, a);
            u8 w = a->width;
            if (w == 8) {
                x64_move_constant(e, rd, b->imm);
            } else if (w == 4) {
                x64_rex(e, false, 0, 0, rd, false);
                x64_emit(e, (u8)(0xB8 + (rd & 7)));
                x64_emit_u32(e, (u32)b->imm);
            } else if (w == 2) {
                x64_emit(e, 0x66);
                x64_rex(e, false, 0, 0, rd, false);
                x64_emit(e, (u8)(0xB8 + (rd & 7)));
                x64_emit(e, (u8)b->imm);
                x64_emit(e, (u8)((u64)b->imm >> 8));
            } else {
                x64_rex(e, false, 0, 0, rd, rd >= 4);
                x64_emit(e, (u8)(0xB0 + (rd & 7)));
                x64_emit(e, (u8)b->imm);
            }
        } else {
            u8 rd = asm_resolve_gpr(ap, a);
            u8 rs = asm_resolve_gpr(ap, b);
            u8 w = a->width;
            if (w == 2) x64_emit(e, 0x66);
            x64_rex(e, w == 8, rs, 0, rd, w == 1 && (rs >= 4 || rd >= 4));
            x64_emit(e, w == 1 ? 0x88 : 0x89);
            x64_emit(e, (u8)(0xC0 | ((rs & 7) << 3) | (rd & 7)));
        }
        break;
    }
    case ASM_INS_MOVZX:
    case ASM_INS_MOVSX: {
        u8 rd = asm_resolve_gpr(ap, a);
        u8 op2 = ins->op == ASM_INS_MOVZX ? (b->width == 1 ? 0xB6 : 0xB7) : (b->width == 1 ? 0xBE : 0xBF);
        if (b->kind == ASM_OP_MEM) {
            Asm_Mem_Resolved m = asm_resolve_mem(ap, &b->mem);
            asm_emit_seg_prefix(e, m.segment);
            if (a->width == 2) x64_emit(e, 0x66);
            asm_emit_mem_rex(e, a->width == 8, rd, m, false);
            x64_emit(e, 0x0F);
            x64_emit(e, op2);
            asm_emit_mem_modrm(e, rd, m);
        } else {
            u8 rs = asm_resolve_gpr(ap, b);
            if (a->width == 2) x64_emit(e, 0x66);
            x64_rex(e, a->width == 8, rd, 0, rs, b->width == 1 && rs >= 4);
            x64_emit(e, 0x0F);
            x64_emit(e, op2);
            x64_emit(e, (u8)(0xC0 | ((rd & 7) << 3) | (rs & 7)));
        }
        break;
    }
    case ASM_INS_MOVSXD: {
        u8 rd = asm_resolve_gpr(ap, a);
        if (b->kind == ASM_OP_MEM) {
            Asm_Mem_Resolved m = asm_resolve_mem(ap, &b->mem);
            asm_emit_seg_prefix(e, m.segment);
            asm_emit_mem_rex(e, true, rd, m, false);
            x64_emit(e, 0x63);
            asm_emit_mem_modrm(e, rd, m);
        } else {
            u8 rs = asm_resolve_gpr(ap, b);
            x64_rex(e, true, rd, 0, rs, false);
            x64_emit(e, 0x63);
            x64_emit(e, (u8)(0xC0 | ((rd & 7) << 3) | (rs & 7)));
        }
        break;
    }
    case ASM_INS_LEA: {
        u8 rd = asm_resolve_gpr(ap, a);
        Asm_Mem_Resolved m = asm_resolve_mem(ap, &b->mem);
        asm_emit_mem_rex(e, true, rd, m, false);
        x64_emit(e, 0x8D);
        asm_emit_mem_modrm(e, rd, m);
        break;
    }
    case ASM_INS_XCHG: {
        if (a->kind == ASM_OP_MEM || b->kind == ASM_OP_MEM) {
            const Asm_Operand *mo = a->kind == ASM_OP_MEM ? a : b;
            const Asm_Operand *ro = a->kind == ASM_OP_MEM ? b : a;
            Asm_Mem_Resolved m = asm_resolve_mem(ap, &mo->mem);
            u8 r = asm_resolve_gpr(ap, ro);
            u8 w = ro->width;
            asm_emit_seg_prefix(e, m.segment);
            if (w == 2) x64_emit(e, 0x66);
            asm_emit_mem_rex(e, w == 8, r, m, w == 1 && r >= 4);
            x64_emit(e, w == 1 ? 0x86 : 0x87);
            asm_emit_mem_modrm(e, r, m);
        } else {
            u8 rd = asm_resolve_gpr(ap, a);
            u8 rs = asm_resolve_gpr(ap, b);
            u8 w = a->width;
            if (w == 2) x64_emit(e, 0x66);
            x64_rex(e, w == 8, rs, 0, rd, w == 1 && (rs >= 4 || rd >= 4));
            x64_emit(e, w == 1 ? 0x86 : 0x87);
            x64_emit(e, (u8)(0xC0 | ((rs & 7) << 3) | (rd & 7)));
        }
        break;
    }
    case ASM_INS_CMPXCHG: {
        u8 rs = asm_resolve_gpr(ap, b);
        u8 w = b->width;
        if (a->kind == ASM_OP_MEM) {
            Asm_Mem_Resolved m = asm_resolve_mem(ap, &a->mem);
            asm_emit_seg_prefix(e, m.segment);
            if (w == 2) x64_emit(e, 0x66);
            asm_emit_mem_rex(e, w == 8, rs, m, w == 1 && rs >= 4);
            x64_emit(e, 0x0F);
            x64_emit(e, w == 1 ? 0xB0 : 0xB1);
            asm_emit_mem_modrm(e, rs, m);
        } else {
            u8 rd = asm_resolve_gpr(ap, a);
            if (w == 2) x64_emit(e, 0x66);
            x64_rex(e, w == 8, rs, 0, rd, w == 1 && (rs >= 4 || rd >= 4));
            x64_emit(e, 0x0F);
            x64_emit(e, w == 1 ? 0xB0 : 0xB1);
            x64_emit(e, (u8)(0xC0 | ((rs & 7) << 3) | (rd & 7)));
        }
        break;
    }
    case ASM_INS_ADD: asm_emit_alu(e, ap, a, b, 0); break;
    case ASM_INS_OR:  asm_emit_alu(e, ap, a, b, 1); break;
    case ASM_INS_AND: asm_emit_alu(e, ap, a, b, 4); break;
    case ASM_INS_SUB: asm_emit_alu(e, ap, a, b, 5); break;
    case ASM_INS_XOR: asm_emit_alu(e, ap, a, b, 6); break;
    case ASM_INS_CMP: asm_emit_alu(e, ap, a, b, 7); break;
    case ASM_INS_TEST: {
        if (b->kind == ASM_OP_IMM) {
            if (a->kind == ASM_OP_MEM) {
                Asm_Mem_Resolved m = asm_resolve_mem(ap, &a->mem);
                u8 w = a->mem.size != 0 ? a->mem.size : 8;
                asm_emit_seg_prefix(e, m.segment);
                if (w == 2) x64_emit(e, 0x66);
                asm_emit_mem_rex(e, w == 8, 0, m, false);
                x64_emit(e, w == 1 ? 0xF6 : 0xF7);
                asm_emit_mem_modrm(e, 0, m);
                asm_emit_imm_sized(e, w, b->imm);
            } else {
                u8 r = asm_resolve_gpr(ap, a);
                u8 w = a->width;
                if (w == 2) x64_emit(e, 0x66);
                x64_rex(e, w == 8, 0, 0, r, w == 1 && r >= 4);
                x64_emit(e, w == 1 ? 0xF6 : 0xF7);
                x64_emit(e, (u8)(0xC0 | (r & 7)));
                asm_emit_imm_sized(e, w, b->imm);
            }
        } else {
            u8 rs = asm_resolve_gpr(ap, b);
            u8 w = b->width;
            if (a->kind == ASM_OP_MEM) {
                Asm_Mem_Resolved m = asm_resolve_mem(ap, &a->mem);
                asm_emit_seg_prefix(e, m.segment);
                if (w == 2) x64_emit(e, 0x66);
                asm_emit_mem_rex(e, w == 8, rs, m, w == 1 && rs >= 4);
                x64_emit(e, w == 1 ? 0x84 : 0x85);
                asm_emit_mem_modrm(e, rs, m);
            } else {
                u8 rd = asm_resolve_gpr(ap, a);
                if (w == 2) x64_emit(e, 0x66);
                x64_rex(e, w == 8, rs, 0, rd, w == 1 && (rs >= 4 || rd >= 4));
                x64_emit(e, w == 1 ? 0x84 : 0x85);
                x64_emit(e, (u8)(0xC0 | ((rs & 7) << 3) | (rd & 7)));
            }
        }
        break;
    }
    case ASM_INS_IMUL: {
        u8 rd = asm_resolve_gpr(ap, a);
        u8 w = a->width;
        if (b->kind == ASM_OP_MEM) {
            Asm_Mem_Resolved m = asm_resolve_mem(ap, &b->mem);
            asm_emit_seg_prefix(e, m.segment);
            if (w == 2) x64_emit(e, 0x66);
            asm_emit_mem_rex(e, w == 8, rd, m, false);
            x64_emit(e, 0x0F);
            x64_emit(e, 0xAF);
            asm_emit_mem_modrm(e, rd, m);
        } else {
            u8 rs = asm_resolve_gpr(ap, b);
            if (w == 2) x64_emit(e, 0x66);
            x64_rex(e, w == 8, rd, 0, rs, false);
            x64_emit(e, 0x0F);
            x64_emit(e, 0xAF);
            x64_emit(e, (u8)(0xC0 | ((rd & 7) << 3) | (rs & 7)));
        }
        break;
    }
    case ASM_INS_NOT:  asm_emit_unary_rm(e, ap, a, 0xF6, 0xF7, 2); break;
    case ASM_INS_NEG:  asm_emit_unary_rm(e, ap, a, 0xF6, 0xF7, 3); break;
    case ASM_INS_MUL:  asm_emit_unary_rm(e, ap, a, 0xF6, 0xF7, 4); break;
    case ASM_INS_DIV:  asm_emit_unary_rm(e, ap, a, 0xF6, 0xF7, 6); break;
    case ASM_INS_IDIV: asm_emit_unary_rm(e, ap, a, 0xF6, 0xF7, 7); break;
    case ASM_INS_INC:  asm_emit_unary_rm(e, ap, a, 0xFE, 0xFF, 0); break;
    case ASM_INS_DEC:  asm_emit_unary_rm(e, ap, a, 0xFE, 0xFF, 1); break;
    case ASM_INS_ROL:
    case ASM_INS_ROR:
    case ASM_INS_SHL:
    case ASM_INS_SHR:
    case ASM_INS_SAR: {
        u8 ext = ins->op == ASM_INS_ROL ? 0 : ins->op == ASM_INS_ROR ? 1 : ins->op == ASM_INS_SHL ? 4 : ins->op == ASM_INS_SHR ? 5 : 7;
        bool by_imm = b->kind == ASM_OP_IMM;
        u8 op8 = by_imm ? 0xC0 : 0xD2;
        u8 opw = by_imm ? 0xC1 : 0xD3;
        asm_emit_unary_rm(e, ap, a, op8, opw, ext);
        if (by_imm) x64_emit(e, (u8)b->imm);
        break;
    }
    case ASM_INS_BSWAP: {
        u8 r = asm_resolve_gpr(ap, a);
        x64_rex(e, a->width == 8, 0, 0, r, false);
        x64_emit(e, 0x0F);
        x64_emit(e, (u8)(0xC8 + (r & 7)));
        break;
    }
    case ASM_INS_PUSH: x64_push(e, asm_resolve_gpr(ap, a)); break;
    case ASM_INS_POP:  x64_pop(e, asm_resolve_gpr(ap, a)); break;
    case ASM_INS_SETCC: {
        if (a->kind == ASM_OP_MEM) {
            Asm_Mem_Resolved m = asm_resolve_mem(ap, &a->mem);
            asm_emit_seg_prefix(e, m.segment);
            asm_emit_mem_rex(e, false, 0, m, false);
            x64_emit(e, 0x0F);
            x64_emit(e, (u8)(0x90 + ins->subop));
            asm_emit_mem_modrm(e, 0, m);
        } else {
            u8 r = asm_resolve_gpr(ap, a);
            x64_rex(e, false, 0, 0, r, r >= 4);
            x64_emit(e, 0x0F);
            x64_emit(e, (u8)(0x90 + ins->subop));
            x64_emit(e, (u8)(0xC0 | (r & 7)));
        }
        break;
    }
    default: break;
    }
}

void x64_emit_asm_procedure(Program *program, u32 procedure, Emitter *e) {
    const Asm_Proc *ap = (const Asm_Proc *)program->procedure_asms[procedure];
    Types *types = &program->types;
    u32 proc_type = program->procedure_types[procedure];
    bool win64 = type_call_is_win64(types, proc_type);
    const X64_Abi *abi = x64_abi_get(win64);
    bool mem_results = results_in_memory(types, proc_type);
    u32 shift = mem_results ? 1 : 0;
    bool has_stack_params = (ap->param_count + shift) > abi->int_arg_count;
    bool has_frame = has_stack_params || mem_results;

    // 1. Prologue: frame pointer (only when stack args or hidden return pointer exist),
    // save hidden return pointer at [rbp - 8], then push touched callee-saved registers.
    if (has_frame) {
        x64_push(e, RBP);
        x64_move(e, RBP, RSP);
        if (mem_results) x64_push(e, abi->int_args[0]);
    }
    u8 saved[8];
    u32 saved_count = 0;
    for (u8 r = 0; r < 16; r++) {
        if (ap->callee_saved_mask & (1u << r)) {
            saved[saved_count++] = r;
            x64_push(e, r);
        }
    }

    // 2. Move incoming ABI register arguments into their assigned parameter registers,
    // then load any stack-passed arguments from [rbp + offset].
    u8 in_dsts[ASM_MAX_OPERANDS];
    u8 in_srcs[ASM_MAX_OPERANDS];
    u32 in_move_count = 0;
    for (u32 i = 0; i < ap->param_count; i++) {
        u32 abi_idx = i + shift;
        if (abi_idx < abi->int_arg_count) {
            in_dsts[in_move_count] = ap->params[i].assigned_reg;
            in_srcs[in_move_count] = abi->int_args[abi_idx];
            in_move_count++;
        }
    }
    asm_parallel_reg_move(e, in_dsts, in_srcs, in_move_count);
    for (u32 i = 0; i < ap->param_count; i++) {
        u32 abi_idx = i + shift;
        if (abi_idx >= abi->int_arg_count) {
            i32 offset = (i32)(16 + abi->shadow_space + 8 * (abi_idx - abi->int_arg_count));
            x64_load_frame(e, ap->params[i].assigned_reg, offset);
        }
    }

    // 3. Emit the exact x86-64 instructions of the asm body.
    for (u32 i = 0; i < ap->instruction_count; i++) {
        asm_emit_instruction(e, ap, &ap->instructions[i]);
    }

    // 4. Materialize any %flags.<cc> outputs BEFORE any instruction can clobber flags.
    // Neither setcc nor movzx modifies EFLAGS.
    for (u32 i = 0; i < ap->result_count; i++) {
        if (ap->results[i].flag_cc != ASM_NO_INDEX) {
            u8 r = ap->results[i].assigned_reg;
            x64_rex(e, false, 0, 0, r, r >= 4);
            x64_emit(e, 0x0F);
            x64_emit(e, (u8)(0x90 + ap->results[i].flag_cc));
            x64_emit(e, (u8)(0xC0 | (r & 7)));
            x64_rex(e, false, r, 0, r, r >= 4);
            x64_emit(e, 0x0F);
            x64_emit(e, 0xB6);
            x64_emit(e, (u8)(0xC0 | ((r & 7) << 3) | (r & 7)));
        }
    }

    // 5. Move outputs to ABI return locations (RAX, RDX, RCX, R8) or hidden return buffer.
    if (mem_results) {
        u32 out_mask = (1u << RSP) | (1u << RBP);
        for (u32 i = 0; i < ap->result_count; i++) out_mask |= (1u << ap->results[i].assigned_reg);
        u8 ptr_reg = asm_pick_free_reg(out_mask, R11, win64);
        x64_load_frame(e, ptr_reg, -8);
        u64 offsets[ASM_MAX_OPERANDS];
        u32 align = 8;
        results_layout(types, proc_type, offsets, &align);
        for (u32 i = 0; i < ap->result_count; i++) {
            x64_memory_move(e, false, ap->results[i].width, ap->results[i].assigned_reg, ptr_reg, (i32)offsets[i]);
        }
    } else if (ap->result_count > 0) {
        static const u8 ret_regs[4] = {RAX, RDX, RCX, R8};
        u8 out_dsts[4];
        u8 out_srcs[4];
        for (u32 i = 0; i < ap->result_count; i++) {
            out_dsts[i] = ret_regs[i];
            out_srcs[i] = ap->results[i].assigned_reg;
        }
        asm_parallel_reg_move(e, out_dsts, out_srcs, ap->result_count);
        for (u32 i = 0; i < ap->result_count; i++) {
            // Flag outputs were already zero-extended by movzx above.
            if (ap->results[i].flag_cc == ASM_NO_INDEX) {
                x64_canonical(e, ret_regs[i], ap->results[i].ir_type);
            }
        }
    }

    // 6. Epilogue: restore callee-saved registers (never overlaps RAX/RDX/RCX/R8), tear down frame, ret.
    for (u32 i = saved_count; i > 0; i--) x64_pop(e, saved[i - 1]);
    if (has_frame) {
        x64_move(e, RSP, RBP);
        x64_pop(e, RBP);
    }
    x64_emit(e, 0xC3);
}
