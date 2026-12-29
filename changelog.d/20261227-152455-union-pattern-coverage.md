type: Fixed

**Union patterns**: A `#no_nil` switch covers its first variant and rejects `nil`, including in nested patterns. Missing-case diagnostics name the variant and the field used in the split. A nullable union still allows a catchall for `nil` after all variants have cases.
