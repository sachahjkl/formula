type: Fixed

**Closure returns through `#expand`.** The checker follows callbacks through expansion parameters, tuple results and inserted iterator bodies. It reports E5051 when the caller returns a closure that captures its locals.
