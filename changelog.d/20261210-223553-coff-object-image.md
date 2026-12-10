type: Changed

**`formula build --emit obj --target windows` writes a COFF object as a build program does**, with `pe.file_object` of `std:binary/pe` from the image of the program: each global holds its first value in `.data`, where it held zeros that `main` filled, and `.rdata` holds the default context. The object of `src/driver` is 0.10% larger; its code, its thread-local block and its directives are the same.
