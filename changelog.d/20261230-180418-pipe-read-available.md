type: Added

**Read buffered child output**: `std:os.pipe_read_available` reads from a single-reader pipe without waiting for more bytes. An empty pipe returns zero even after the last writer closes.
