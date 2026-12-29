type: Fixed

**Closure captures on failure paths**: The compiler tracks closure captures separately on the success and failure paths of fallible expressions. It rejects local captures that escape through a loop jump, `or_return`, or a bare return of named results.
