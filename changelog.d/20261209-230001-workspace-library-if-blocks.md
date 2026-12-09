type: Fixed

**A workspace driven by `message_next` builds a program that imports std:os**: it expands the top-level `#if` blocks of each module before its check, as a build does, so a library type such as `Byte_Vec16` of std:strings exists; the workspace failed with "unknown type name" before.
