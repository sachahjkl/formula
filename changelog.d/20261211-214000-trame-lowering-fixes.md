type: Fixed

**128-bit zero literals, indirect `#c_vararg` calls, and scalar-to-array broadcasts**: Empty literals (`{}` and `T{}`) now work for `i128`, `u128`, and distinct 128-bit integer types at run time and compile time; indirect calls through `#c_vararg` procedure pointers now lower and follow the C variadic ABI on Linux and Windows; scalar procedure calls and compile-time scalar constants now broadcast cleanly into arrays and SIMD vectors in element-wise operations and assignments.
