#include "runner.h"
#include "system.h"

typedef i64 (*Procedure_Six)(i64, i64, i64, i64, i64, i64);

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
    u64 size = ((u64)program->code_size + 4095) & ~(u64)4095;
    if (size == 0) size = 4096;
    u8 *memory = system_code_memory(size);
    bool ok = memory != NULL;
    if (ok) {
        memcpy(memory, program->code, program->code_size);
        ok = system_code_seal(memory, size);
        if (ok) {
            // Six arguments in the six registers: a callee reads the ones it has.
            Procedure_Six call = (Procedure_Six)(void *)(memory + program->code_starts[procedure]);
            u64 raw = (u64)call(arguments[0], arguments[1], arguments[2], arguments[3], arguments[4], arguments[5]);
            Types *types = &program->types;
            u32 type = program->procedure_types[procedure];
            u32 result_type = types->result_counts[type] > 0 ? types->field_types[types->field_firsts[type] + types->field_counts[type]] : TYPE_VOID;
            *result = extend(types, result_type, raw);
        }
        system_release(memory, size);
    }
    return ok;
}
