type: Changed

**EditorConfig results**: `parse`, `matching_properties` and `resolve` in `std:devenv/editorconfig` return an `Error` with the result. Check this value to distinguish an empty result from an allocation, read or pattern limit error.
