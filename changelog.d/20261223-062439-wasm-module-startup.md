type: Fixed

**WebAssembly module startup**: Global initializers and `@(init)` procedures run once at instantiation. Global pointers and slices can refer to literals that stay valid for the lifetime of the instance.
