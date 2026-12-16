type: Fixed

**Procedure conversion checks**: The compiler rejects changes to the implicit context of nested callbacks and reports incompatible forwarded results during type checking. Explicit casts that build a static closure adapter retain the callback's allocation proof.
