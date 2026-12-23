type: Fixed

**Convert cstrings to strings at the first zero byte.** Executable conversions see changes to a loaded file's bytes. Constant views keep their computed length and the address of their backing storage, even when the visible length is zero. Cstrings from unterminated file subranges use a separate terminated copy.
