type: Fixed

**Nested scopes in type inquiries**: Type queries now resolve compile-time arguments and array lengths inside nested statements. A required `#run` uses its declaration scope, including captured constants and procedures.
