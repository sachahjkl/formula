type: Added

**General `any` / `..any` coercions and thread-safe `std:reflect`**: Both the native Formula compiler and the C11 bootstrap compiler now support general `any` and variadic `..any` coercions (including literals, structs, enums, pointers, slices, unions, distinct types, and `nil`) and automatically emit compiler RTTI for every type coerced to `any`. `std:reflect` initializes primitive type infos statically and synchronizes runtime registration atomically.
