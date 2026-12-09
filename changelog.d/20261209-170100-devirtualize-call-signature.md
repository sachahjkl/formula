type: Fixed

**Calls through a transmuted procedure value in release mode**: a procedure value that `transmute` gives another signature is now called with the ABI of that signature. Release mode called the target with the ABI of its declaration, and a `"win64"` call through `transmute` crashed.
