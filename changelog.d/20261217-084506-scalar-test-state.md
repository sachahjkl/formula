type: Changed

**Recognize private scalar updates in test reuse reports.** `formula test --explain-reuse` can prove local scalar updates, including in statically selected replacements with scalar state passed by value. Tests still run.
