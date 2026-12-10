type: Fixed

**A `#foreign` block whose library its file does not declare is an error**: `#foreign winsock { ... }` with no `winsock :: #foreign "..."` in the file gave its procedures the library of the system with no error.
