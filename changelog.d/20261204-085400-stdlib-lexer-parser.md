type: Added

**Standard library `formula:lexer` and `formula:parser`:** Exposed the freestanding Formula tokenizer and flat-arena AST parser in the standard library (50 modules total, Layer 1 freestanding) as the single source of truth shared directly with the self-hosting compiler, plus `parser.parse_source` convenience entry point.
