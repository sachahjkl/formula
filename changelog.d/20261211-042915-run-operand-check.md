type: Changed

**The operand of `#run` is checked as code**: the value of a module constant (`X :: #run f(...)`), the condition of an `#assert` of the module, a `#run` in a constant expression of the module and a `#run` in a body are type-checked before they run. A wrong type in such an expression gives the error of the check, as in the rest of the program, where the interpreter met it while it ran.
