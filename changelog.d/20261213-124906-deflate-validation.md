type: Fixed

**Deflate and zlib decoding**: Deflate rejects incomplete Huffman tables outside the single-symbol and empty-distance exceptions. Both whole-stream zlib decoders enforce the declared window and reject trailing bytes.
