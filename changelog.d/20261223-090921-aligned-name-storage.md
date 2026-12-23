type: Fixed

**Aligned identifiers**: File, fragment and token range parsers now report E3001 when the lexer cannot allocate identifier names. If node allocation fails, the parser releases the private name buffer.
