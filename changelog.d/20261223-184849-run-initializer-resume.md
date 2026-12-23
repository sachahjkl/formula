type: Fixed

**Independent fields in a constant literal**: A nested `#run` can read a global or call another procedure that needs the reader of a different field. The compiler resumes the initializer without repeating its effects.
