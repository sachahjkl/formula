type: Fixed

**Windows `os.environ_list` implementation**: Implemented `os.environ_list` on Windows using `windows.environment_strings_utf16` and `windows.environment_strings_free` so Windows callers enumerating or modifying child environments receive the full inherited environment block instead of `nil, false`.
