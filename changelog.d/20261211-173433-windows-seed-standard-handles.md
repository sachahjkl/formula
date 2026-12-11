type: Fixed

**Windows bootstrap `seed.exe` standard output and error redirection**: `seed.exe` now writes to `STD_OUTPUT_HANDLE` and `STD_ERROR_HANDLE` via `GetStdHandle` instead of opening `CONOUT$` directly, so pipes and redirected logs capture its diagnostics.
