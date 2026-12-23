type: Fixed

**Initialize globals on first use in `#run`.** Skipped branches no longer run initializers for globals or `@(static)` locals. Initializers see earlier writes in the same evaluation.
