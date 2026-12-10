type: Changed

**A Windows executable holds only the bytes that its code and its constant data use**, not the zeros up to the next page: each of the two sections takes up to 3.5 KiB less in the file. `formula.exe` is 6 KiB smaller in release.
