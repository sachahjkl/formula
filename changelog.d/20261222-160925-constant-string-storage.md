type: Fixed

**Long constant strings keep all their bytes.** The compiler now uses the complete result for lengths, comparisons and target feature checks. Long chains of string additions no longer overflow the compiler stack.
