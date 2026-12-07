type: Added

**Promote `std:text/ascii`, SIMD `std:text/utf8` control rejection, and `std:encoding/json` path/quote/sort helpers.** Add freestanding `std:text/ascii` (ASCII case folding, natural and Latin-accented ordering, `#simd[16]u8` `lower_run` and `index_any_byte`), upgrade `std:text/utf8.is_valid` with Keiser-Lemire 16-byte SIMD validation and optional `reject_controls`, and extend `std:encoding/json` with default-returning path accessors (`text`, `number`, `integer`, `boolean`, `array`, `object`), `quote`/`quote_into`, `write_raw`, `marshal_string`, and deterministic `sort_keys`.
