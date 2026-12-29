type: Fixed

**Short circuits in compile-time assertions**: A compile-time assertion can call a procedure and skip an operand that contains an unevaluated `#run`. The compiler still checks the operand for name and type errors.
