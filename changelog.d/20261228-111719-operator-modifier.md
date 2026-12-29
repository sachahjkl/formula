type: Fixed

**A conditional operand runs its modifier once.** When `#if` selects a `#run` call, an unrelated operator overload no longer repeats `#modify`. This also applies to comparisons nested in a constant.
