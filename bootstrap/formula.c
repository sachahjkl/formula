// The compiler as one translation unit: each compiler of C (clang, and the
// chibicc of the chain) compiles this file once, with no list of objects to
// link, and clang -O2 sees each procedure when it inlines. The files of
// another system (*_modus.c) come in the build of that system.
#include "arena.c"
#include "check_context.c"
#include "check_declaration.c"
#include "check_expression.c"
#include "check_memory.c"
#include "check_pattern.c"
#include "check_polymorphic.c"
#include "check_statement.c"
#include "check_unit.c"
#include "data.c"
#include "docs.c"
#include "inline.c"
#include "int128.c"
#include "ir.c"
#include "ir_cfg.c"
#include "ir_print.c"
#include "jobs.c"
#include "lexer.c"
#include "lower.c"
#include "main.c"
#include "memory.c"
#include "optimize.c"
#include "output.c"
#include "parser.c"
#include "run.c"
#include "slp.c"
#include "source_load.c"
#if defined(_WIN32)
#include "runner_windows.c"
#include "system_windows.c"
#else
#include "runner_linux.c"
#if defined(FORMULA_SANITIZE)
#include "system_sanitize_linux.c"
#endif
#include "system_linux.c"
#endif
#include "test.c"
#include "types.c"
#include "vectorize.c"
#include "x64_abi.c"
#include "x64_asm.c"
#include "x64_encode.c"
#include "x64_regalloc.c"
#include "x64_select.c"
