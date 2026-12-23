type: Fixed

**Big-endian integers in constant objects.** WebAssembly globals preserve the byte order of big-endian fields and array elements. Compile-time reads of these elements and scalar `#run` results preserve their numeric value and sign.
