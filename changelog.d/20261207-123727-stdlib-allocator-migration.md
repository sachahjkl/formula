type: Changed

**Standard library default-context `Allocator` migration**: `std:archive`, `std:compress`, `std:handles`, `std:lang/lexer`, `std:lang/parser`, `std:media/audio`, `std:media/font`, `std:media/image`, and `std:sort` now take `allocator: Allocator = context.allocator` with matching cleanup procedures, removing redundant fixed-arena overloads (`compress_block_arena`, `frame_decompress_arena`).
