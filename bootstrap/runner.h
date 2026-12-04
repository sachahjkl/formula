// The in-memory runner of the tests: it copies the code of a program into
// executable memory and calls one procedure. It writes no file format.
#ifndef FORMULA_RUNNER_H
#define FORMULA_RUNNER_H

#include "program.h"

// Calls the procedure with up to six integer arguments, and gives its first
// result extended by its type. Gives false when the system refuses executable memory.
bool run(Program *program, u32 procedure, const i64 *arguments, i64 *result);
// Low-level ABI trampoline into executable Formula x86-64 code with context in r15.
u64 runner_call_raw(void *procedure, const i64 *arguments, void *context);

#endif
