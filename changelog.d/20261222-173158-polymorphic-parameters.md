type: Fixed

**Use long parameter lists in generic code.** Polymorphic procedures, records and unions now accept more than 16 type or value parameters. Polymorphic calls, `#expand` and `#bake_arguments` keep parameters past position 32. The compiler also distinguishes instances whose integer arguments differ only in their high bits.
