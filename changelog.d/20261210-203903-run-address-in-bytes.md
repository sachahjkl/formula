type: Fixed

**`#run` refuses to put an address through bytes**: a string, a slice or a pointer stored into bytes (`unaligned_store`, `write`, `mem_copy`, a byte view of a variable) or read from bytes that are not zero is an error at its place, `` `#run` cannot keep the address of `name` in bytes ``, where the address was lost with no error and a string came back empty. An empty string and a nil pointer still go through.
