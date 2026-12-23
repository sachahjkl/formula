type: Fixed

**Constant fields and elements in `#run` bodies**: A compile-time procedure can read an independent field or array element before the whole constant is ready. A cyclic read or a failed initializer stops with its diagnostic.
