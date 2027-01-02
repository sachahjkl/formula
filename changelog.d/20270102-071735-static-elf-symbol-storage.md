type: Changed

**Static ELF file storage.** Release builds can reuse the image buffer when the ELF symbol tables need more room. This avoids allocating and copying the image again.
