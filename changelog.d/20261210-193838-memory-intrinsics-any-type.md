type: Fixed

**`unaligned_store`, `unaligned_load`, `volatile_load`, `read` and `write` take a value of any type**: a record, an array, a union, a string and a 128-bit integer build and give their bytes, where they stopped the build with an internal error, so the module writer of modus builds. In `#run`, `read` and `write` of a record, an array or a float, a union through bytes, and `volatile_*` and `atomic_*` through a pointer into bytes give the bytes of the layout, where they gave a wrong value.
