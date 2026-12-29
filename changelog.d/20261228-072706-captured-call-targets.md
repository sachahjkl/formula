type: Fixed

**Callbacks captured by value.** The checker now follows calls through stable copies of a callback. It detects returns of local closures and recognizes writes that replace them with borrowed callbacks.
