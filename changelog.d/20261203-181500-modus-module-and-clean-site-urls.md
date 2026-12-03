type: Added

**`formula:modus` kernel ring ABI module and clean folder URLs on the reference site**: Add `library/modus/modus.fm` defining Modus's 32-operation kernel ring ABI alongside `formula:linux` and `formula:windows`, wire `formula:os` monotonic time to it under `target.OS == .Modus`, serve all non-root site pages at trailing-slash folder URLs (`/sources/`, `/notes/speed/`, `/ref/<module>/`), and fix double-escaped `&amp;` entities in `<title>` tags.
