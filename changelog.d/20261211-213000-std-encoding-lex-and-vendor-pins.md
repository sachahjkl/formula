type: Added

**Added `std:encoding/lex` and `std:vendor` pin parsing, removing the hand-rolled parser in `src/checker/pins.fm` (step 1 of `formula vendor`).** `std:encoding/lex` parses Lex data files (`lexicon.lex`, `pins.lex`) with line/column diagnostics for unsupported forms and writes canonical Modus Lex form; `std:vendor` parses and verifies `pins.lex` (including the `path` field) through `std:encoding/lex` and `std:hash/tree`.
