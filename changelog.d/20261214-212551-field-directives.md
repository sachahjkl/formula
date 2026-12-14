type: Removed

**Use type descriptors in static loops.** Replace `#fields(T)` with `type_info(T).fields` and `#variants(T)` with `type_info(T).variants`. Run `formula migrate --apply src` to update source files.
