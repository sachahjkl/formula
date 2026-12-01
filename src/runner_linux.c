#include "runner.h"
#include "system.h"

typedef i64 (*Procedure_Six)(i64, i64, i64, i64, i64, i64);

bool run(Program *program, u32 procedure, const i64 *arguments, i64 *result) {
    u64 size = ((u64)program->code_size + 4095) & ~(u64)4095;
    if (size == 0) size = 4096;
    u8 *memory = system_code_memory(size);
    if (memory == NULL) return false;
    memcpy(memory, program->code, program->code_size);
    if (!system_code_seal(memory, size)) {
        system_release(memory, size);
        return false;
    }
    // Six arguments in the six registers: a callee reads the ones it has.
    Procedure_Six call = (Procedure_Six)(void *)(memory + program->code_starts[procedure]);
    i64 raw = call(arguments[0], arguments[1], arguments[2], arguments[3], arguments[4], arguments[5]);
    *result = type_extend((Type)program->result_types[procedure], (u64)raw);
    system_release(memory, size);
    return true;
}
