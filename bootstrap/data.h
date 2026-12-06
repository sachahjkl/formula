// The constant data and the variables of the file. A constant string, a
// constant record and a variable each get bytes in a section; the code
// reaches them by their address relative to rip, and a pointer inside the
// data is a rebase of the image.
#ifndef FORMULA_DATA_H
#define FORMULA_DATA_H

#include "program.h"

typedef enum Section {
    SECTION_CODE = 0,
    SECTION_RODATA = 1,
    SECTION_DATA = 2,
    // The data of one procedure from the parallel lowering: an offset in its
    // piece, which the generator places in rodata (ir.h, Data_Piece).
    SECTION_PIECE = 3,
    // The target of a pointer in the data that is a procedure: the offset is
    // the procedure, whose place the image gives.
    SECTION_PROCEDURE = 4,
    // Deferred reference to a global entity during parallel lowering: the
    // offset is the entity index, resolved after reachability places live globals.
    SECTION_GLOBAL = 5,
} Section;

// The addresses of the interpreter of compile-time code: each section at a
// base of its own, so a pointer of a run never shows an address of the host.
#define VIRTUAL_RUN ((u64)1 << 32)
#define VIRTUAL_RODATA ((u64)2 << 32)
#define VIRTUAL_DATA ((u64)3 << 32)
#define VIRTUAL_CODE ((u64)4 << 32)
#define VIRTUAL_SECTION_SIZE ((u64)1 << 32)

void data_create(Arena *arena, Program *program);
// The offset in rodata of the bytes, with a 0 after them for a cstring. Two
// equal strings have one offset.
u64 data_string_bytes(Program *program, Text bytes);
// Writes the address of the target place at the offset: a pointer inside the data.
void data_pointer(Program *program, Section section, u64 offset, Section target, u64 target_offset);
// Writes a constant of the type, from the node of its value, at the place in
// the section. The bytes are zero there.
void data_write(Program *program, Section section, u64 offset, u32 type, u32 node);
// Reserves zeroed bytes in the section: the offset.
u64 data_reserve(Program *program, Section section, u64 size, u32 align);
// The offset of a variable of the file in data, or of a constant in memory
// in rodata: its bytes are placed at its first use.
u64 data_global(Program *program, u32 entity);
// Reports whether a writable global variable is purely zero-initialized with
// no non-zero bytes and no data relocations, so generate() can pack it at the
// tail of .data for .bss elision.
bool data_global_is_zero(Program *program, u32 entity);
// The offset in rodata of the bytes of a constant of the kind CONSTANT_BYTES.
u64 data_bytes(Program *program, u32 constant, u32 align);
// The default context, in rodata, from the defaults of #add_context.
void data_context_default(Program *program);
// Resets section data before final reachability-driven placement in generate().
void data_reset_for_generate(Program *program);
// Collects procedure indices referenced by a constant initializer node without
// mutating section buffers.
void data_collect_procedures(Program *program, u32 type, u32 node, Arena *arena, U32_Array *out);
// Emits `.rodata` `std:reflect.Type_Info` descriptors and populates `reflect.__compiler_type_infos` when reachable.
void data_emit_compiler_rtti(Program *program);
// Lays the image out from the code and the sections, and resolves the references.
bool data_image(Arena *arena, Program *program);

#endif
