type: Changed

**An error underlines its whole expression**: an error of an operator, a comparison, a call, an index, a literal, a conversion or a value starts at the first byte of its expression and underlines it to its last, closing brackets included: `small + large` under ``mismatched types `u32` and `u64` ``, where the head named the column of the `+`, and `plain(values, 1)` under `` `plain` needs the context ``, where it named the `(`. An expression on two lines is underlined to its end on the first line. The column of the head moves to the start of the expression.
