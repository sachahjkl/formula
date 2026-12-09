type: Fixed

**Enumerated arrays check their index**: an index into a `[Enum]T` whose least member is not 0 has the bounds check of an array, as one whose least member is 0 already had. Before, a value outside the members of the enumeration read or wrote outside the array.
