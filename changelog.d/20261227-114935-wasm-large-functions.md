type: Fixed

**Large WebAssembly functions.** Long chains of branches and deeply nested control flow no longer exhaust the compiler stack. Functions can reuse locals of the same type. If the function still needs more than 50,000 parameters and locals in total, the compiler reports E7007.
