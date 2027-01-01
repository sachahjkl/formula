#include <stdbool.h>
#include <stdint.h>

enum {
    // A general register pair holds sixteen bytes. The copy record must exceed that size.
    Pair_Alignment = 2 * sizeof(uint64_t), Copy_Alignment = 2 * Pair_Alignment,
    General_Total = 1 + 2 + 3 + 4 + 5 + 6 + 7,
    Full_General_Total = General_Total + 8, Float_Total = 2 * General_Total,
    // These distinct stack markers expose a misplaced argument. Both halfword bytes differ.
    After_Aligned = 0x7d, After_Floats = 0x96, After_Packed = 0xd683, After_Vectors = 0xc3,
};

typedef struct __attribute__((aligned(Pair_Alignment))) { uint8_t tag; uint16_t value; } Aligned;
typedef struct __attribute__((packed)) { uint8_t tag; uint64_t value; } Packed;
typedef struct __attribute__((aligned(Pair_Alignment))) { double first, second; } Float_Pair;
typedef uint32_t Vector __attribute__((vector_size(Pair_Alignment)));
typedef struct __attribute__((packed)) { Vector first, second; } Vector_Pair;
typedef struct __attribute__((aligned(Copy_Alignment))) { uint8_t tag; uint64_t value; } Copy_Record;

_Static_assert(sizeof(Aligned) == Pair_Alignment && _Alignof(Aligned) == Pair_Alignment, "Aligned layout");
_Static_assert(sizeof(Packed) == sizeof(uint8_t) + sizeof(uint64_t) && _Alignof(Packed) == 1, "Packed layout");
_Static_assert(sizeof(Float_Pair) == Pair_Alignment && _Alignof(Float_Pair) == Pair_Alignment, "HFA layout");
_Static_assert(sizeof(Vector_Pair) == 2 * sizeof(Vector) && _Alignof(Vector_Pair) == 1, "HVA layout");
_Static_assert(sizeof(Copy_Record) == Copy_Alignment && _Alignof(Copy_Record) == Copy_Alignment, "Indirect layout");

// Nonzero, distinct bytes expose partial loads from either record.
#define PACKED_TAG 0xeb
#define PACKED_WORD UINT64_C(0xf0e1d2c3b4a59687)
static const Aligned aligned_input = {0x31, 0xa2e5};
static const Packed packed_input = {PACKED_TAG, PACKED_WORD};
static const Copy_Record copy_input = {PACKED_TAG, PACKED_WORD};
// Exact binary fractions distinguish a swapped return from a scalar read at the wrong offset.
static const Float_Pair float_input = {-13.5, 29.25};
static const float late_input = -37.5f;
// Use different values in all lanes to expose member and lane swaps.
static const Vector_Pair vector_input = {{101, 103, 107, 109}, {113, 127, 131, 137}};

// Seven fillers leave one register free in each bank. The pairs need two registers.
#define GENERAL uint64_t g1, uint64_t g2, uint64_t g3, uint64_t g4, uint64_t g5, uint64_t g6, uint64_t g7
#define FLOATS double f1, double f2, double f3, double f4, double f5, double f6, double f7
#define GENERAL_VALUES 1, 2, 3, 4, 5, 6, 7
#define GENERAL_SUM (g1 + g2 + g3 + g4 + g5 + g6 + g7)
#define MIXED_STACK \
    Aligned aligned, uint8_t after_aligned, Float_Pair floats, uint8_t after_floats, float late_float, \
    Packed packed, uint16_t after_packed, Vector_Pair vectors, uint8_t after_vectors
#define COPY_STACK \
    uint8_t prefix, Copy_Record first, uint8_t between, Copy_Record second, uint16_t suffix

extern Float_Pair formula_stack_bank(GENERAL, FLOATS, MIXED_STACK);
extern bool formula_stack_copies(GENERAL, uint64_t g8, COPY_STACK);
extern int32_t formula_stack_bank_calls(void);

Float_Pair c_stack_bank(GENERAL, FLOATS, MIXED_STACK) {
    if (GENERAL_SUM != General_Total || f1 + f2 + f3 + f4 + f5 + f6 + f7 != Float_Total) return (Float_Pair){0};
    if (aligned.tag != aligned_input.tag || aligned.value != aligned_input.value || after_aligned != After_Aligned) return (Float_Pair){0};
    if (floats.first != float_input.first || floats.second != float_input.second ||
        after_floats != After_Floats || late_float != late_input) return (Float_Pair){0};
    if (packed.tag != packed_input.tag || packed.value != packed_input.value ||
        after_packed != After_Packed || after_vectors != After_Vectors) return (Float_Pair){0};
    for (unsigned lane = 0; lane < sizeof(Vector) / sizeof(uint32_t); ++lane) {
        if (vectors.first[lane] != vector_input.first[lane] ||
            vectors.second[lane] != vector_input.second[lane]) return (Float_Pair){0};
    }
    return (Float_Pair){floats.second, floats.first};
}

bool c_stack_copies(GENERAL, uint64_t g8, COPY_STACK) {
    if (GENERAL_SUM + g8 != Full_General_Total || prefix != After_Aligned ||
        between != After_Floats || suffix != After_Packed) return false;
    // Force reads of the actual addresses. Clang otherwise assumes the declared alignment.
    const volatile uintptr_t first_address = (uintptr_t)&first;
    const volatile uintptr_t second_address = (uintptr_t)&second;
    if (first_address % Copy_Alignment != 0 || second_address % Copy_Alignment != 0) return false;
    if (first.tag != copy_input.tag || first.value != copy_input.value || second.value != copy_input.value) return false;

    // Force the write before reading the other copy. The marker differs from the original tag.
    *(volatile uint8_t *)&first.tag = After_Vectors;
    return *(volatile uint8_t *)&second.tag == copy_input.tag;
}

int main(void) {
    // Formula uses codes 1 and 2. The next two codes identify failures in the reverse direction.
    enum { Mixed_Stack = 3, Aligned_Copies };
    int32_t failure = formula_stack_bank_calls();
    if (failure != 0) return failure;

    Float_Pair returned = formula_stack_bank(GENERAL_VALUES, 2, 4, 6, 8, 10, 12, 14,
        aligned_input, After_Aligned, float_input, After_Floats, late_input,
        packed_input, After_Packed, vector_input, After_Vectors);
    if (returned.first != float_input.second || returned.second != float_input.first) return Mixed_Stack;

    if (!formula_stack_copies(GENERAL_VALUES, 8, After_Aligned, copy_input, After_Floats, copy_input, After_Packed))
        return Aligned_Copies;
    return 0;
}
