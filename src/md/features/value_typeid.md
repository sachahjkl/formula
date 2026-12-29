# Type identifiers from values

`typeid_of(value)` returns the identifier of the value's static type. It uses the same default types and procedure type identity as `typeid_of(type_of(value))`. The operand is checked without executing it.

A type operand keeps its meaning. A named type, a type parameter, or an instance of a parametric type names the type whose identifier the call returns. An expression of type `typeid` is a value operand unless it names a type.

A record specialization can publish its type parameters as lexical type declarations in a cloned scope. Use the checked type binding for an identifier as well as a selector. This lets `size_of`, `align_of` and `typeid_of` use the specialized type. An ordinary value of type `typeid` still gives the type `typeid`.

The checker resolves the operand once per checked call. It records the resolved type on the operand, where the IR lowering and the runtime type descriptor collector already read it. Constant evaluation uses the same resolution as body checking.

The constant initializer walk checks the values needed to compute the constant. A type query needs no value from its operand.
For example, `RESULT :: typeid_of(pair())` reads the result type of `pair`. The call requires neither a body nor permission to run.
Check the operand's names, arguments and types even at module scope. A user procedure with the same spelling remains an ordinary call.
Resolve an alias before deciding whether the call needs operand values. A later declaration has the same meaning as an earlier one.
Use the builtin identity through an alias chain. For `offset_of`, the second argument still names a field of the first argument's type.
An unresolved alias follows the ordinary dependency rules. Do not treat its name alone as proof of a builtin.

For `size_of`, `align_of` and the first operand of `offset_of`, keep the parser's distinction between type syntax and value syntax.
A name, a selector or a call can denote either a type or a value. Keep the expression in the syntax graph.
Parse named and spread arguments before examining the callee. A local procedure can accept either spelling.
An expression call named `type_of` only supplies a type when no visible declaration takes its name.
Record the selected builtin on its callee. A later source edit must not repeat name lookup outside the lexical scope.
Explicit type syntax already identifies the query and carries its value operand directly.
Only the selected builtin interprets the argument as a layout query. An ordinary call checks the argument as a value.
Keep explicit type syntax for operands whose syntax identifies a type. The parser does not resolve a name to make this choice.
Only a signature can name an earlier parameter before its local binding exists.
Use ordinary selector resolution for values. A selector can name an enum member or an array column.
An explicit field can hide a promoted record parameter. A query must bind and mark the same local as an ordinary selection.
When the parser supplies a value expression, check it in the same unevaluated context as `typeid_of`.
The enclosing expression consumes the type. The operand supplies no runtime input to that expression.
This includes `#run` inside the operand. A failure there belongs to the expression. Do not retry it as type syntax.
Only a fixed length can use the separate layout inference that avoids reading an array value.

A type inquiry can check a value block with statements without reading the block's value.
Bind the local declarations in lexical order. Defer their runs until a dimension, branch choice or specialization key needs a value.
Resolve that value at its declaration and reuse it across the layout and operand checks.
If a run initializer reads another deferred local directly, settle that local first in its own declaration scope.
A module declaration with the same name cannot supply the local's value.
If an optional bake has no available value, keep it in the runtime signature as for a direct run argument.
Checking that signature still diagnoses a type or constraint that requires the optional value.
A procedure literal inside the inquiry supplies a signature. Check its parameter defaults without evaluating them.
Check every default of a selected polymorphic instance with the instance's final bindings, including bindings changed by `#modify`.
This check also covers defaults for arguments that the call supplies and instances that need no body.
An unevaluated call does not request the body or an omitted default. A call that computes a required input can request both.
Replay a required key in its lexical block, with the declarations selected by the original check.
Resolve a deferred constant read by a selected procedure at the constant's declaration before retrying the key.
Keep each procedure's captured scope. A later binding or a same-named module declaration cannot replace a captured local.
Reject incompatible candidates before replay. Evaluate only omitted defaults when the selected call executes.
Keep completed default values on the same procedure across calls. A wait during static validation must suspend the inquiry without marking the value as checked.
Keep the template when a checked instance survives replay. The template supplies the cache key for that instance.
A default that calls its own specialization reads the in-progress signature during validation.
Only a procedure reached by such execution needs its body after the inquiry.
Ordinary declarations outside the inquiry keep their own checks. An unused ordinary procedure still initializes its parameter defaults.
This does not make the block's value a constant. A dynamic length still reads its operand and requires the ordinary value check.
