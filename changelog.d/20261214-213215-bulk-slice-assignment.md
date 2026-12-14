type: Added

**Bulk slice assignment**: `dst[:] = a[:] * scale + b[:]` evaluates each operand once and writes the result in one loop without a temporary array. Unequal lengths and partial overlap trap before the first write.
