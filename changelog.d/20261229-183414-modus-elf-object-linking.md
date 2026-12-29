type: Added

**Modus ELF object linking**: Link objects with read-only data, zero-fill data, and static GOT references. The loader rebases pointers before it removes write access from read-only data and GOT pages.
