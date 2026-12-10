type: Fixed

**One error for a call of an unknown name, and complete switches with patterns**: a call of a name that is not declared gave a second error, `callee is not a procedure`. A switch on an enumeration with a guard or a `_` that missed a member gave no error; a `_` after cases that cover each value gave none; a record pattern that binds each field did not cover the record. The name of a record, a union or an enumeration with no name read `any`, and a pointer lost its `volatile`, in errors and in `type_name` of a build program.
