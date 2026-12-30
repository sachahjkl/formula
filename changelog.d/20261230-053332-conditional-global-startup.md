type: Fixed

**Conditional global initialization.** A global declared inside a selected module-level `#if` branch now initializes in source order. A later initializer can read its value at startup.
