type: Fixed

**Inactive conditional arms**: Constant checks such as `#assert` no longer execute `#run` in an inactive arm. The compiler still checks the names and types of an ordinary conditional.
