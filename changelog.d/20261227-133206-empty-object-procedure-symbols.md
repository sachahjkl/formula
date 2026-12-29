type: Fixed

**Empty procedure symbols in objects**: ELF and COFF objects retain symbols for emitted empty procedures, so other objects can link to them. Empty procedures keep their own names when they share the entry address. DWARF units without subprograms no longer declare an empty child list.
