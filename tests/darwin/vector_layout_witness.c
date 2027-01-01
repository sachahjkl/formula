#include <stdint.h>

typedef unsigned char byte;
typedef byte Small __attribute__((vector_size(2)));
typedef byte Bytes32 __attribute__((vector_size(32)));
typedef byte Bytes64 __attribute__((vector_size(64)));

typedef struct {
    Small small;
    Bytes32 wide;
} Probe;

typedef struct {
    Probe nested;
    Bytes64 payload;
    byte tail;
} Record;

// Small, wide, payload and tail each start on the next 16-byte boundary.
enum {
    neon_bytes = 16,
    probe_bytes = neon_bytes + sizeof(Bytes32),
    tail_offset = probe_bytes + sizeof(Bytes64),
    record_bytes = tail_offset + neon_bytes,
    wide_last = sizeof(Bytes32) - 1,
    payload_last = sizeof(Bytes64) - 1
};
_Static_assert(_Alignof(Bytes32) == neon_bytes && _Alignof(Bytes64) == neon_bytes, "wide vector alignment");
_Static_assert(sizeof(Probe) == probe_bytes && __builtin_offsetof(Probe, wide) == neon_bytes, "probe layout");
_Static_assert(sizeof(Record) == record_bytes && __builtin_offsetof(Record, payload) == probe_bytes &&
               __builtin_offsetof(Record, tail) == tail_offset, "nested layout");

extern int formula_probe_lane(Probe value);
extern Record formula_vector_layout(Record value, byte delta);
extern const Record *formula_vector_global(Record value);
extern int formula_check_c_vector_layout(void);
extern int formula_check_vector_locals(void);

int c_probe_lane(Probe value) {
    return value.wide[0];
}

Record c_vector_layout(Record value, byte delta) {
    value.nested.wide[wide_last] += delta;
    value.payload[payload_last] += value.nested.small[1];
    value.tail += delta;
    return value;
}

static int check_formula(void) {
    // Distinguish the correct field offset from the old offset one register later.
    enum { first = 73, second_half = 149 };
    // Give each field a different nonzero value. All sums fit in a byte.
    enum { small_tail = 7, wide_tail = 151, payload_tail = 181, record_tail = 97, delta = 13 };
    // The reverse direction reports separate failures in vector_layout.fm.
    enum { offset_failure = 1, lane_failure, wide_failure, payload_failure, input_failure,
           global_alignment_failure, global_value_failure };
    Record value = {0};
    value.nested.wide[0] = first;
    value.nested.wide[neon_bytes] = second_half;
    if (formula_probe_lane(value.nested) != first) return offset_failure;
    value.nested.small[1] = small_tail;
    value.nested.wide[wide_last] = wide_tail;
    value.payload[payload_last] = payload_tail;
    value.tail = record_tail;

    Record result = formula_vector_layout(value, delta);
    if (result.nested.wide[0] != first || result.nested.wide[neon_bytes] != second_half) return lane_failure;
    if (result.nested.small[1] != small_tail || result.nested.wide[wide_last] != wide_tail + delta) return wide_failure;
    if (result.payload[payload_last] != payload_tail + small_tail || result.tail != record_tail + delta) return payload_failure;
    if (value.nested.wide[wide_last] != wide_tail || value.payload[payload_last] != payload_tail ||
        value.tail != record_tail) return input_failure;

    const Record *saved = formula_vector_global(value);
    if ((uintptr_t)saved % _Alignof(Record) != 0) return global_alignment_failure;
    if (saved->nested.wide[neon_bytes] != second_half || saved->payload[payload_last] != payload_tail ||
        saved->tail != record_tail) return global_value_failure;
    return 0;
}

int main(int argc, char **argv) {
    // Run the Formula caller separately when the first direction fails.
    if (argc > 1 && argv[1][0] == 'f') return formula_check_c_vector_layout();
    int status = check_formula();
    if (status != 0) return status;
    status = formula_check_c_vector_layout();
    if (status != 0) return status;
    return formula_check_vector_locals();
}
