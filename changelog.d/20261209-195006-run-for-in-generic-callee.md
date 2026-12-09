type: Fixed

**`#run` runs the `#for` of a polymorphic procedure that another one calls**: in `#run`, a polymorphic procedure with `#for` that the body of another polymorphic procedure called ran no iteration, so its result was wrong. It now runs as in compiled code.
