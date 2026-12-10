type: Changed

**`std:os` keeps each name that Windows gives**: a file name of a listing, an argument, an environment value, the current folder, the path of the executable, the target of a link or a name of `std:os/watch` that holds an unpaired surrogate, which NTFS allows, decodes to WTF-8 (`0xD800` is `ED A0 80`) instead of U+FFFD, and each call of `std:os` encodes it back to the same units, so the listed file opens, reads and deletes. A valid name gives the same UTF-8 as before.
