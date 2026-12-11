type: Fixed

**Phantom parameters in procedures that instantiate polymorphic procedures.** Lowering a procedure no longer emits dead `Parameter` instructions for parameters of polymorphic instances or nested procedure literals created during its check, removing wasted callee-saved register saves and stack spills in those prologues.
