type: Changed

**A call of a `base:compiler` procedure in the code of a program traps**: these procedures run only inside `#run`; a call in compiled code did nothing and gave garbage. It now calls the assertion handler of the context with "a procedure of base:compiler runs only in #run", then traps.
