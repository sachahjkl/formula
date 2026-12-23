type: Fixed

**WebAssembly startup**: WebAssembly modules now skip initializers for unreachable globals, as native builds do. Unreachable procedures no longer add imports to the module.
