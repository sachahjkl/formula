type: Added

**`--worker-code-bytes <N>`**: gives each worker of code generation N bytes of code space instead of 16 MiB. A procedure that does not fit is generated again on the main thread, so the output keeps the same bytes; the option lets a test check that.
