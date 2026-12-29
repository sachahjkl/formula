type: Fixed

**Dead writes in switch tests.** A0002 now reports initial values that tests or scalar guards overwrite before any read.
Its note identifies a replacement on a path from the reported write, including across a `break`.
