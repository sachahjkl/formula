type: Fixed

**Static local initialization.** Native and WebAssembly programs initialize static locals in declaration order, including declarations in global initializers and parameter defaults. An earlier reader sees zero.
