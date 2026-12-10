type: Added

**`formula build` writes the identity of a Windows program with no build program**: a constant of the root module marked `@(identity)`, of the type `pe.Program_Identity`, gives its icon, its version and its names, and the flags `--icon`, `--version`, `--product`, `--description`, `--publisher` and `--copyright` replace each its field. The executable and the COFF object for Windows hold the resources.
