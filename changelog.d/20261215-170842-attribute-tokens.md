type: Changed

**Use less memory when parsing large sources.** Each syntax node now occupies 64 bytes instead of 80. In `std:lang/parser`, use `attribute_tokens(nodes, node.attribute_metadata)` to read the link name, link prefix, stack budget and SIMD width.
