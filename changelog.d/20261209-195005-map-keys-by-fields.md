type: Fixed

**A map finds each key whose record has padding**: `collections.Map` and `collections.Fixed_Map` hash and compare a key by its fields, its elements and the variant of its unions, never by the bytes of its padding. A key copied from a large record, built field by field after `---`, or held in a union that held a longer variant before, is now found after its `map_set`. A float key is one key for `-0` and `0`, and every NaN is one key, so a map finds a NaN key that it holds.
