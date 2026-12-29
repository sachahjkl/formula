type: Fixed

**Closures in switch results**: The compiler tracks captures in fields and through pointers from arms that yield a value. Returning a safe field no longer depends on captures in other fields.
