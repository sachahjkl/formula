type: Fixed

**Callback selection in range loops**: The checker tracks tests of an outer index inside nested loops. At a matching index or the last iteration, it reads the selected array or slice element when checking callback returns.
