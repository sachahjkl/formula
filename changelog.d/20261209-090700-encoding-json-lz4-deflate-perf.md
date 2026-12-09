type: Changed

**Optimized `std:encoding/base`, `std:encoding/json`, `std:compress/lz4`, and `std:compress/deflate`**: added zero-SIMD LUT/SWAR codecs (`hex_encode_into` 1,502 MiB/s [4.7x], `base64_encode_into` 2,202 MiB/s [1.8x], `json_quote_into` 2,318 MiB/s [5.2x]), unaligned 8-byte/16-byte LZ4 wild-copy (`decompress` 2,127 MiB/s [3.3x], `compress` 577 MiB/s [1.4x]), and 64-bit bit-reader + 10-bit Huffman fast-table Deflate (`inflate` 524 MiB/s [3.9x], `compress` 201 MiB/s [2.2x]).
