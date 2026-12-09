type: Fixed

**`#run` of a polymorphic procedure with `#for` gives its value**: a constant such as `X :: #run count_fields(Pair{})`, whose procedure iterates with `#for`, ran no iteration and gave a wrong value with no error. The compiler now checks the polymorphic calls of a `#run` as it checks the calls of a body, so the `#for` runs, also through a procedure group, a procedure passed as an argument, or another polymorphic procedure. A `#run` that still reaches a `#for` with no checked instance fails at its place and names the procedure.
