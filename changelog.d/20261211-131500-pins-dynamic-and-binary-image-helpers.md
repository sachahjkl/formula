type: Changed

**Unlimited `pins.lex` entries and shared `std:binary/image` helpers.** Removed the fixed 32-pin limit in `pins.lex` parsing, moved `compiler_bytes_allocator` and `data_initialized_size` to `std:binary/image`, and collapsed identical freestanding/Modus platform files (`sync`, `dynlib`, `crypto/random`, `temporal`) into `*_other.fm`.
