type: Fixed

**Integer shifts inside `#run`**: If an operator supplies its parameter type after execution, the compiler now checks the width of intermediate results. It rejects conversions that can change the answer.
