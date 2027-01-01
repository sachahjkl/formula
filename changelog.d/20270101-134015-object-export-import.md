type: Fixed

**Object builds report an import that hides an explicit export.** The compiler names the conflicting export before writing an ELF, COFF or Mach-O object. This includes imports that the writer adds for startup or thread-local storage.
