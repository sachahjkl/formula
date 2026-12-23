type: Fixed

**Repeated diagnostics in default arguments and `#run`**: The compiler reports a failed default once for its signature. If a body called by `#run` fails its check, the compiler reports the body error at its source.
