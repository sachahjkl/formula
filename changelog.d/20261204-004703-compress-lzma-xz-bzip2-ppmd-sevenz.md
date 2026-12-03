type: Added

**Freestanding LZMA, XZ, Bzip2, PPMd, and 7z archive support**: `formula:compress` now provides zero-OS-import LZMA1, standalone LZMA, LZMA2, XZ (with complete `Check_Type` and `Filter_Id` sets, CRC-64-ECMA-182, SHA-256, x86 BCJ, and Delta filters), Bzip2, and PPMd codecs; `formula:sevenz` adds a freestanding 7z archive reader and writer with complete 7z property and coder enums, UTF-16LE filenames, and encoded headers; `formula:zip` now supports Bzip2 (12), LZMA (14), and PPMd (98) alongside Stored and Deflated entries.
