type: Added

**`compiler.foreign_library`, `compiler.foreign_slot`, `compiler.output_code_size`, `compiler.output_rodata_size` and `compiler.output_startup_place`** give a build program the library of the `#foreign` block of each foreign procedure, the slot of each weak import, the bytes of code and constant data that the image uses, and the start of a Windows image. `pe.windows_file` writes a Windows executable from such an image, given as plain data (`pe.Windows_Image`), and `pe.windows_missing_import` names a procedure that the DLL of its block does not export.
