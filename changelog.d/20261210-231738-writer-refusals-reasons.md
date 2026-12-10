type: Fixed

**A build that cannot write its output, or that a writer refuses, names the file and the reason**: ``cannot write `build/program`: a running program holds it``, where the build said "failed to write output executable". `compiler.output_write` of a build program gives that error, and the error of a refused name, at its call. A build for Windows on many threads could fail with no error at all, once in about 200 builds under load, because the error of an import lost its text: each build now gives it.
