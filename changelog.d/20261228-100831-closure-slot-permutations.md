type: Fixed

**Recursive callback slot reads**: Direct dereferences of permuted callback pointers no longer require checking every field order. Indexed reads still use the original layout.
