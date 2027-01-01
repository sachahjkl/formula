#include <stdbool.h>
#include <stdint.h>

enum {
    // Four legal stack residues fit in a record. Two Apple Silicon pages force stack probes.
    record_alignment = 64,
    apple_stack_page = 16 * 1024,
    large_alignment = 2 * apple_stack_page
};

typedef struct __attribute__((aligned(record_alignment))) {
    uint64_t first;
    uint8_t bytes[record_alignment - 2 * sizeof(uint64_t)];
    uint64_t last;
} Record;

_Static_assert(_Alignof(Record) == record_alignment && sizeof(Record) == record_alignment, "record layout");
extern Record formula_make_aligned_record(uint64_t seed);
extern int check_with_stack_residue(uintptr_t residue, uint64_t seed);

bool c_touch_record(void *address, uint64_t seed) {
    if ((uintptr_t)address % record_alignment != 0) return false;
    Record *record = address;
    if (record->first != seed || record->last != seed + 1 ||
        record->bytes[sizeof(record->bytes) - 1] != (uint8_t)seed) return false;
    record->last = seed + 2;
    return true;
}

Record c_make_record(uint64_t seed) {
    Record value = {0};
    value.first = seed;
    value.last = seed + 3;
    value.bytes[sizeof(value.bytes) - 1] = (uint8_t)seed;
    return value;
}

bool c_check_large(const void *address, uintptr_t size, uint8_t seed) {
    const uint8_t *bytes = address;
    return size == large_alignment && (uintptr_t)address % large_alignment == 0 &&
           bytes[0] == seed && bytes[apple_stack_page] == seed + 1 && bytes[size - 1] == seed + 2;
}

bool c_check_stack_argument(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e,
                            uint64_t f, uint64_t g, uint64_t h, uint64_t limit) {
    // The assembly caller numbers the seven registers after the seed from two through eight.
    return limit == a + h && b == 2 && c == 3 && d == 4 && e == 5 && f == 6 && g == 7;
}

// Two calls choose SP residues 0 and 16 modulo 64. Leave room for the ninth integer at incoming SP.
__asm__(
    ".text\n"
    ".set probe_stack_alignment, 16\n"
    ".set probe_residue_period, 64\n"
    ".globl _check_with_stack_residue\n"
    "_check_with_stack_residue:\n"
    "stp x29, x30, [sp, #-probe_stack_alignment]!\n"
    "mov x29, sp\n"
    "and x9, x29, #-probe_residue_period\n"
    "sub x9, x9, #probe_residue_period\n"
    "add x9, x9, x0\n"
    "mov sp, x9\n"
    "mov x0, x1\n"
    "mov x1, #2\n"
    "mov x2, #3\n"
    "mov x3, #4\n"
    "mov x4, #5\n"
    "mov x5, #6\n"
    "mov x6, #7\n"
    "mov x7, #8\n"
    "add x9, x0, x7\n"
    "str x9, [sp]\n"
    "bl _formula_check_aligned_locals\n"
    "mov sp, x29\n"
    "ldp x29, x30, [sp], #probe_stack_alignment\n"
    "ret\n"
);

int main(int argc, char **argv) {
    // Use a nonzero seed distinct from the seven register arguments. Keep failure ranges disjoint.
    enum { apple_stack_alignment = 16, witness_seed = 19,
           second_residue_failure_base = 32, return_to_c_failure = 2 * second_residue_failure_base };
    if (argc > 1) {
        uintptr_t residue = argv[1][0] == '0' ? 0 : apple_stack_alignment;
        return check_with_stack_residue(residue, witness_seed);
    }

    int first = check_with_stack_residue(0, witness_seed);
    if (first != 0) return first;
    int second = check_with_stack_residue(apple_stack_alignment, witness_seed);
    if (second != 0) return second_residue_failure_base + second;
    Record value = formula_make_aligned_record(witness_seed);
    if (value.first != witness_seed || value.last != witness_seed + 2 ||
        value.bytes[sizeof(value.bytes) - 1] != witness_seed) return return_to_c_failure;
    return 0;
}
