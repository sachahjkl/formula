type: Fixed

**A variable of the file with no declared type has the type of its value**: `g := #run half()`, a type assertion, `u.?`, `or_else`, the call of a procedure literal, a slice, `#config` and a default parameter of `#run` took `int`, so a float lost its fraction with no error (2.5 became 2) and a record, an array, a string or a union of `#run` had no fields or elements. A value whose type the checker cannot infer from its form, such as an `#insert`, is now an error that asks to declare the type.
