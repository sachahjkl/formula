type: Fixed

**Cycles in compile-time constraints**: The checker reports circular module constants once per declaration, including cycles reached through `#modify`, `where` or `#if`.
