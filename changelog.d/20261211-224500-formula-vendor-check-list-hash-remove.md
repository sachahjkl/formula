type: Added

**Added `formula vendor check`, `list`, `hash`, and `remove`, removing `formula pins` (step 3 of `formula vendor`).** `formula vendor check` verifies `lexicon.lex`, canonical `pins.lex`, every `vendor/<name>` tree hash, transitive inputs in `vendor/<name>/lexicon.lex`, and imported project collections; `list` prints input states; `hash` prints MODTREEC v3 digests; `remove` deletes an input from `lexicon.lex`, `pins.lex`, and `vendor/`.
