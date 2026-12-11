type: Changed

**Resolved project collections automatically from `lexicon.lex`, `pins.lex`, and `vendor/`, removing `--pins`, `workspace_set_pins`, and `build.fm` collection scraping (step 2 of `formula vendor`).** The loader now finds the nearest ancestor `lexicon.lex`, maps each pin in `pins.lex` to `vendor/<name>` with priority `--collection > vendor/ > #collection > std:` without hashing `vendor/` on normal builds, suppresses warnings inside `vendor/`, and re-verifies vendored tree hashes on warm cache hits.
