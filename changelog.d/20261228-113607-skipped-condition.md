type: Fixed

**Skipped logical operands no longer run modifiers.** Directives and constants check arguments and known branches without executing a skipped `#run` or `#modify`. A nested `#if` accepts fixed lengths and type queries. It reports E4107 for runtime inputs such as a cycle counter.
