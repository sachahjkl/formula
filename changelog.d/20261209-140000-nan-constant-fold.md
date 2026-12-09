type: Fixed

**NaN comparisons of constants in release mode**: a comparison of two float constants now follows float rules, so `NaN == NaN` is false and `NaN != NaN` is true. Before, release mode compared their bits and gave the opposite answer.
