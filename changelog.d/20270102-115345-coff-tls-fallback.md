type: Fixed

**Windows COFF thread-local storage without a CRT.** Objects with thread-local variables now share one TLS directory. It covers all Formula objects in either link order, even when the entry object has no thread-local variables.
