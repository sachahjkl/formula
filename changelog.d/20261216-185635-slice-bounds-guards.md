type: Changed

**Fewer slice bounds checks.** Release builds remove slice bounds checks that an existing guard proves, including the fixed-width reads of the ELF header parser.
