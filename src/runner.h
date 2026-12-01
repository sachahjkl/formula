// The in-memory runner of the tests: it copies the code of a program into
// executable memory and calls one procedure. It writes no file format.
#ifndef FORMULA_RUNNER_H
#define FORMULA_RUNNER_H

#include "program.h"

// Calls the procedure with the arguments, and gives its result extended by
// its result type. Gives false when the system refuses executable memory.
bool run(Program *program, u32 procedure, const i64 *arguments, i64 *result);

#endif
