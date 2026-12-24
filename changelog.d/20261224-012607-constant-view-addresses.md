type: Fixed

**Addresses of constant slice and string elements.** Local and module constants can take an element address with `&view[i]`. The pointer keeps the original storage and byte offset. An index at or beyond the view length reports E7083.
