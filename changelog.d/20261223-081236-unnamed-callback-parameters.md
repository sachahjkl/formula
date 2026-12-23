type: Fixed

**Unnamed callback parameters and results preserve type inference.** A typed callback can supply `T` through `proc($T) -> T` or `proc() -> ($T, bool)` without another generic parameter.
