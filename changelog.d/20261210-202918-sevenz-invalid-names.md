type: Fixed

**A 7z name that is not UTF-8 no longer hides a `/`**: the writer read an overlong or broken sequence as a character, so the bytes `C0 AF` of a name became `/`, a separator in the archive. Each byte that is not UTF-8 now becomes U+FFFD, by the rule of `std:text/utf16`. A name with an unpaired surrogate, which a Windows file can have, keeps it as before: the reader gives its WTF-8, and the writer encodes that back to the same unit, so the entry extracts under its own name.
