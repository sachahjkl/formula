#include "runner.h"
#include "system.h"

u64 runner_call(void *procedure, const i64 *arguments, void *context);

u64 runner_call_raw(void *procedure, const i64 *arguments, void *context) {
    u64 result = runner_call(procedure, arguments, context);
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
    u64 size = program->image_size;
    u8 *memory = system_code_memory(size);
    bool ok = memory != NULL;
    if (ok) {
        // The image at its base: each rebase adds the base, as the loader of modus does.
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
            // Six arguments in the six registers: a callee reads the ones it
            // has. The context is a copy of the default one, as at the entry of a thread.
            u64 context_words[512];
            u64 context_size = program->types.sizes[program->context_type];
            if (context_size > sizeof(context_words)) fault_stop(__FILE__, __LINE__, "the context of the runner passed its bound");
            memcpy(context_words, memory + program->rodata_start + program->context_default_offset, context_size);
            u64 raw = runner_call(memory + program->code_starts[procedure], arguments, context_words);
            Types *types = &program->types;
            u32 type = program->procedure_types[procedure];
            u32 result_type = types->result_counts[type] > 0 ? types->field_types[types->field_firsts[type] + types->field_counts[type]] : TYPE_VOID;
            *result = extend(types, result_type, raw);
        }
        system_release(memory, size);
    }
    return ok;
}
