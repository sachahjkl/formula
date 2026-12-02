type: Changed

**Lexer under 150 cycles per line**: replaced the sequential lexer scan with first-byte dispatch, 8-byte SWAR scanning for horizontal whitespace and quoted strings, inline keyword matching, and on-demand token-end rescanning without storing `token_ends`, cutting single-thread lexing on the 1,000,000-line corpus from 45.9 ms to 22.8 ms (22.8 ns/line, ~103 cycles/line at 4.5 GHz, 43.8M lines/s on one thread and 97M lines/s across threads).
