type: Fixed

**Collection loop indices**: Assigning to a named index or to `it_index` affects only the current iteration, including when the assignment uses a pointer. Enumeration, array, slice, column, string, `#soa` and zipped loops advance from the original position, including after `continue`.
