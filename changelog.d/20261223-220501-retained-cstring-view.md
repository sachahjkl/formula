type: Fixed

**Constant C string views**: Converting a C string returned by `#run` to a constant string keeps its address and its original length. Later writes change the bytes visible through the string.
