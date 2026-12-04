// The base types and helpers of the compiler. The compiler includes no
// header of a C library: chibicc builds it with no system header, and the
// same source runs as a module of modus.
#ifndef FORMULA_BASE_H
#define FORMULA_BASE_H

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
#if defined(FORMULA_SANITIZE)
typedef unsigned long u64;
#else
typedef unsigned long long u64;
#endif
typedef signed char i8;
typedef short i16;
typedef int i32;
typedef long long i64;
typedef _Bool bool;

#define true 1
#define false 0
#ifndef NULL
#define NULL ((void *)0)
#endif

#define COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

// A range of bytes that the compiler does not own: a name, a part of a source.
typedef struct Text {
    const u8 *bytes;
    u64 count;
} Text;

#define TEXT(literal) ((Text){(const u8 *)(literal), sizeof(literal) - 1})

#if defined(_WIN32)
// Route memory primitives to our scalar/SSE2 implementations on Windows so
// MSVC CRT's AVX2 memcpy/memset never fault inside VEH demand-commit arenas
// with live upper YMM registers.
void *formula_memcpy(void *destination, const void *source, u64 count);
void *formula_memmove(void *destination, const void *source, u64 count);
void *formula_memset(void *destination, int value, u64 count);
int formula_memcmp(const void *a, const void *b, u64 count);
#define memcpy formula_memcpy
#define memmove formula_memmove
#define memset formula_memset
#define memcmp formula_memcmp
#else
void *memcpy(void *destination, const void *source, u64 count);
void *memmove(void *destination, const void *source, u64 count);
void *memset(void *destination, int value, u64 count);
int memcmp(const void *a, const void *b, u64 count);
#endif

bool text_equal(Text a, Text b);
Text text_of_c(const char *bytes);
u32 text_hash(Text text);

// A fault of the compiler itself: it stops the process with the place.
void fault_stop(const char *file, int line, const char *what);
#define ASSERT(condition) ((condition) ? (void)0 : fault_stop(__FILE__, __LINE__, #condition))

#endif
