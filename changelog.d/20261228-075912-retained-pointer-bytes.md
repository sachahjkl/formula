type: Fixed

**Partial pointer writes in nested `#run`**: Retained aliases keep the combined bytes of pointers and slice headers, including unaligned writes. Invalid addresses in the resulting values get a diagnostic.
