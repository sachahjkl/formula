# Field metadata

The prelude supplies two procedure names: `type_info` and `field_note`. Look them up after lexical declarations and imports. Resolve them before following aliases so a generic alias keeps its template and source edits keep the name that the author used.

A module constant can alias either procedure. Calling one to compute its value requires `#run`, just like any other procedure call. Probes and the descriptor loop in `#for` keep their own evaluation rules.

The descriptor owns the order of struct fields and procedure parameters. A validator carries one field through filtering, note lookup and error reporting. It never has to recover the original index.

The interpreter attaches the place of the identifier and the typed values of its notes to that field. An unnamed or synthetic field has an empty place. The first matching note wins. A zero-sized marker needs only its type identity.

Runtime descriptors keep the note identities. They omit the values and places so a runtime lookup alone never embeds source paths or annotation payloads. A generator can still return a selected value from `#run`.

The fields migration follows the compiler import in the source file. It replaces tokens so that argument evaluation order and comments survive. It assumes valid field indices. The old host returned zero values for missing fields, but a slice access checks its bounds. Review sentinel probes manually. A boolean note test also needs review: `field_note` returns a pair, and only the caller knows where to bind its second result.
