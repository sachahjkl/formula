#include <stdint.h>

struct Pair { int64_t first, second; };
struct Pair caller_pair;
extern int64_t *formula_write_pair(int64_t first, int64_t second);

int main(void)
{
    // Distinct nonzero values expose a missing field offset and a write to private storage.
    const int64_t first = -31;
    const int64_t second = 47;
    const int64_t *selected = formula_write_pair(first, second);
    return selected != &caller_pair.second || caller_pair.first != first || caller_pair.second != second;
}
