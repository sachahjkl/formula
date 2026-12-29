type: Fixed

**Closures in switch cases**: The compiler follows writes in tests and guards when it checks a returned closure. An unreachable default no longer causes a false error, and `fallthrough` keeps the values from the jump.
