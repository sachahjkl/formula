#include <stdint.h>

extern const uint64_t *aligned_zero(void);
extern const uint64_t *aligned_initialized(void);
extern const uint64_t *aligned_constant(void);
extern const void *aligned_empty(void);
extern const uint64_t *aligned_backing(void);

int main(void) {
    // Darwin preserves page alignment. Distinguish initialized values from zero-filled storage.
    enum { PAGE_ALIGNMENT = 16 * 1024, EXPECTED_VALUE = 42 };
    // Keep the failure codes identical to the standalone program. Zero means success.
    enum {
        zero_alignment = 1, initialized_alignment, constant_alignment, empty_alignment,
        zero_value, initialized_value, constant_value, backing_alignment, backing_value
    };
    const uint64_t *zero = aligned_zero();
    const uint64_t *initialized = aligned_initialized();
    const uint64_t *constant = aligned_constant();
    if ((uintptr_t)zero % PAGE_ALIGNMENT != 0) return zero_alignment;
    if ((uintptr_t)initialized % PAGE_ALIGNMENT != 0) return initialized_alignment;
    if ((uintptr_t)constant % PAGE_ALIGNMENT != 0) return constant_alignment;
    if ((uintptr_t)aligned_empty() % PAGE_ALIGNMENT != 0) return empty_alignment;
    if (*zero != 0) return zero_value;
    if (*initialized != EXPECTED_VALUE) return initialized_value;
    if (*constant != EXPECTED_VALUE) return constant_value;
    const uint64_t *backing = aligned_backing();
    if ((uintptr_t)backing % PAGE_ALIGNMENT != 0) return backing_alignment;
    if (*backing != EXPECTED_VALUE) return backing_value;
    return 0;
}
