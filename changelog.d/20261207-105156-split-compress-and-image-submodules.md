type: Changed

**Split compression and image standard library modules**: Replaced `std:archive/compress` with `std:compress` and single-codec submodules (`deflate`, `zlib`, `gzip`, `lz4`, `bzip2`, `lzma`, `ppmd`, `xz`), and moved `std:media/image` codecs into `png`, `qoi`, `ppm`, `bmp`, and `jpeg` submodules. Programs import only the codecs they need, and duplicate checksum helpers moved into `std:hash` with no compatibility shims.
