type: Added

**Portable file rename and permissions in `formula:os`**: added `os.rename_file` (atomic replace via Linux `rename` / `linux.file_rename` and Windows `MoveFileExW(MOVEFILE_REPLACE_EXISTING)` / `windows.file_rename`) and `os.set_file_mode` (Linux `chmod` / `linux.file_mode_set`, Windows existence-checked no-op, and freestanding stub), along with `linux.SYS_RENAME`, `linux.SYS_CHMOD`, `windows.MOVEFILE_REPLACE_EXISTING`, and `windows.MOVEFILE_WRITE_THROUGH`.
