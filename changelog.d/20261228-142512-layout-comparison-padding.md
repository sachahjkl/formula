type: Fixed

**Byte comparison and padding predicates**: `type_is_simple_compare` checks the storage used by equality, including column alignment. `type_struct_has_implicit_padding` detects alignment gaps even when struct fields overlap.
