type: Fixed

**Explicit calling convention registers**: The compiler rejects duplicate registers within one argument or result list. On AMD64, it rejects operands that use `r15` when the convention uses that register for the implicit context.
