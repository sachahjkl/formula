// Windows x86-64 in-memory runner for `formula run` and `formula test`.
// Bridges the host Win64 C ABI (rcx, rdx, r8; callee-saved rdi, rsi, r15,
// xmm6..xmm15) to Formula's System V calling convention (rdi, rsi, rdx, rcx,
// r8, r9; context in r15).
#include "runner.h"
#include "system.h"

typedef u64 (*Win_Runner_Trampoline)(void *procedure, const i64 *arguments, void *context);

// Position-independent Win64 -> System V call trampoline.
// Saves Win64 callee-saved registers (rdi, rsi, r15, xmm6..xmm15), loads up to
// six integer arguments and r15 context, calls `procedure`, and restores them.
static const u8 win_runner_trampoline_code[] = {
    0x57,                                                       // push rdi
    0x56,                                                       // push rsi
    0x41, 0x57,                                                 // push r15
    0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00,                   // sub rsp, 160
    0xF3, 0x0F, 0x7F, 0x34, 0x24,                               // movdqu [rsp + 0], xmm6
    0xF3, 0x0F, 0x7F, 0x7C, 0x24, 0x10,                         // movdqu [rsp + 16], xmm7
    0xF3, 0x44, 0x0F, 0x7F, 0x44, 0x24, 0x20,                   // movdqu [rsp + 32], xmm8
    0xF3, 0x44, 0x0F, 0x7F, 0x4C, 0x24, 0x30,                   // movdqu [rsp + 48], xmm9
    0xF3, 0x44, 0x0F, 0x7F, 0x54, 0x24, 0x40,                   // movdqu [rsp + 64], xmm10
    0xF3, 0x44, 0x0F, 0x7F, 0x5C, 0x24, 0x50,                   // movdqu [rsp + 80], xmm11
    0xF3, 0x44, 0x0F, 0x7F, 0x64, 0x24, 0x60,                   // movdqu [rsp + 96], xmm12
    0xF3, 0x44, 0x0F, 0x7F, 0x6C, 0x24, 0x70,                   // movdqu [rsp + 112], xmm13
    0xF3, 0x44, 0x0F, 0x7F, 0xB4, 0x24, 0x80, 0x00, 0x00, 0x00, // movdqu [rsp + 128], xmm14
    0xF3, 0x44, 0x0F, 0x7F, 0xBC, 0x24, 0x90, 0x00, 0x00, 0x00, // movdqu [rsp + 144], xmm15
    0x48, 0x89, 0xC8,                                           // mov rax, rcx (procedure)
    0x49, 0x89, 0xD3,                                           // mov r11, rdx (arguments)
    0x4D, 0x89, 0xC7,                                           // mov r15, r8  (context)
    0x49, 0x8B, 0x3B,                                           // mov rdi, [r11 + 0]
    0x49, 0x8B, 0x73, 0x08,                                     // mov rsi, [r11 + 8]
    0x49, 0x8B, 0x53, 0x10,                                     // mov rdx, [r11 + 16]
    0x49, 0x8B, 0x4B, 0x18,                                     // mov rcx, [r11 + 24]
    0x4D, 0x8B, 0x43, 0x20,                                     // mov r8,  [r11 + 32]
    0x4D, 0x8B, 0x4B, 0x28,                                     // mov r9,  [r11 + 40]
    0xFF, 0xD0,                                                 // call rax
    0xF3, 0x0F, 0x6F, 0x34, 0x24,                               // movdqu xmm6, [rsp + 0]
    0xF3, 0x0F, 0x6F, 0x7C, 0x24, 0x10,                         // movdqu xmm7, [rsp + 16]
    0xF3, 0x44, 0x0F, 0x6F, 0x44, 0x24, 0x20,                   // movdqu xmm8, [rsp + 32]
    0xF3, 0x44, 0x0F, 0x6F, 0x4C, 0x24, 0x30,                   // movdqu xmm9, [rsp + 48]
    0xF3, 0x44, 0x0F, 0x6F, 0x54, 0x24, 0x40,                   // movdqu xmm10, [rsp + 64]
    0xF3, 0x44, 0x0F, 0x6F, 0x5C, 0x24, 0x50,                   // movdqu xmm11, [rsp + 80]
    0xF3, 0x44, 0x0F, 0x6F, 0x64, 0x24, 0x60,                   // movdqu xmm12, [rsp + 96]
    0xF3, 0x44, 0x0F, 0x6F, 0x6C, 0x24, 0x70,                   // movdqu xmm13, [rsp + 112]
    0xF3, 0x44, 0x0F, 0x6F, 0xB4, 0x24, 0x80, 0x00, 0x00, 0x00, // movdqu xmm14, [rsp + 128]
    0xF3, 0x44, 0x0F, 0x6F, 0xBC, 0x24, 0x90, 0x00, 0x00, 0x00, // movdqu xmm15, [rsp + 144]
    0x48, 0x81, 0xC4, 0xA0, 0x00, 0x00, 0x00,                   // add rsp, 160
    0x41, 0x5F,                                                 // pop r15
    0x5E,                                                       // pop rsi
    0x5F,                                                       // pop rdi
    0xC3,                                                       // ret
};

static Win_Runner_Trampoline win_runner_trampoline_get(void) {
    static Win_Runner_Trampoline cached;
    if (cached == NULL) {
        void *page = system_code_memory(4096);
        if (page != NULL) {
            memcpy(page, win_runner_trampoline_code, sizeof(win_runner_trampoline_code));
            if (system_memory_protect(page, 4096, true, false)) {
                cached = (Win_Runner_Trampoline)page;
            } else {
                system_release(page, 4096);
            }
        }
    }
    return cached;
}

u64 runner_call_raw(void *procedure, const i64 *arguments, void *context) {
    Win_Runner_Trampoline trampoline = win_runner_trampoline_get();
    u64 result = trampoline != NULL ? trampoline(procedure, arguments, context) : 0;
    return result;
}

static i64 extend(Types *types, u32 type, u64 raw) {
    u32 bits = (u32)types->sizes[type] * 8;
    bool is_signed = (types->flags[type] & TYPE_FLAG_SIGNED) != 0;
    i64 result = (i64)raw;
    if (bits > 0 && bits < 64) {
        u64 mask = ((u64)1 << bits) - 1;
        raw &= mask;
        if (is_signed && ((raw >> (bits - 1)) & 1)) raw |= ~mask;
        result = (i64)raw;
    }
    return result;
}

bool run(Program *program, u32 procedure, const i64 *arguments, i64 *result) {
    Win_Runner_Trampoline trampoline = win_runner_trampoline_get();
    u64 size = program->image_size;
    u8 *memory = trampoline != NULL ? (u8 *)system_code_memory(size) : NULL;
    bool ok = memory != NULL;
    if (ok) {
        memcpy(memory, program->image, size);
        for (u32 i = 0; i < program->rebases.count; i++) {
            u64 word;
            memcpy(&word, memory + program->rebases.items[i], 8);
            word += (u64)memory;
            memcpy(memory + program->rebases.items[i], &word, 8);
        }
        ok = system_memory_protect(memory, program->rodata_start, true, false) &&
             system_memory_protect(memory + program->rodata_start, program->data_start - program->rodata_start, false, false);
        if (ok) {
            u64 context_words[512];
            u64 context_size = program->types.sizes[program->context_type];
            if (context_size > sizeof(context_words)) fault_stop(__FILE__, __LINE__, "the context of the runner passed its bound");
            memcpy(context_words, memory + program->rodata_start + program->context_default_offset, context_size);
            u64 raw = trampoline(memory + program->code_starts[procedure], arguments, context_words);
            Types *types = &program->types;
            u32 type = program->procedure_types[procedure];
            u32 result_type = types->result_counts[type] > 0 ? types->field_types[types->field_firsts[type] + types->field_counts[type]] : TYPE_VOID;
            *result = extend(types, result_type, raw);
        }
        system_release(memory, size);
    }
    return ok;
}
