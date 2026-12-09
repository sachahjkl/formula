type: Fixed

**The checks of a debug build report before they trap**: a slice that overlaps a `#no_alias` slice parameter gives "the #no_alias slice A overlaps B" at the declaration of A, and a relative pointer or slice that does not fit its width gives "the target is too far for a #rel(i16) offset" or "the length is too large for a #rel(i16) slice" (or `i32`) at the stored value, to the handler of the context with the place of the check; before, the program stopped with `SIGILL` and no report. Release builds have no such check and keep their code.
