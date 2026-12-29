# Field metadata

The prelude supplies two procedure names: `type_info` and `field_note`. Look them up after lexical declarations and imports. Resolve them before following aliases so a generic alias keeps its template and source edits keep the name that the author used.

A module constant can alias either procedure. Calling one to compute its value requires `#run`, just like any other procedure call. Probes and the descriptor loop in `#for` keep their own evaluation rules.

The body of the prelude's `type_info` searches a table that exists only in an image.
During `#run`, keep the call in the IR so the interpreter can supply the descriptor for that run.
This applies even when all arguments fold and the call is the entire expression. Calling the body directly returned `nil` for a known type.
Identify the prelude procedure after resolving aliases. A user procedure with the same name keeps its own body.
If the run returns a descriptor pointer, preserve its object and references as for any other pointer result.

The descriptor owns the order of struct fields and procedure parameters. A validator carries one field through filtering, note lookup and error reporting. It never has to recover the original index.

The interpreter attaches the place of the identifier and the typed values of its notes to that field. An unnamed or synthetic field has an empty place. The first matching note wins. A zero-sized marker needs only its type identity.

Runtime descriptors keep the note identities. They omit the values and places so a runtime lookup alone never embeds source paths or annotation payloads. A generator can still return a selected value from `#run`.

Evaluating a note does not make its contents reachable. Even an intermediate `#run` inside a note belongs to the interpreter.
A call to `field.note(T)` in a body retains the first matching value for that body. A call to `field.has_note(T)` retains no value.
This keeps an unused string and a procedure named only by an unread note out of the image.

The checker owns note evaluation. It checks a local declaration while the enclosing constants and types are in scope.
If a note creates another annotated type, that type inherits the note's visible bindings. Local scope indices belong to one body checker.
An instance of a generic record uses the same arguments for its notes and its layout.
An instance keeps its nesting depth across both operations. A note that requests the next instance cannot reset the depth by deferring its layout.
Check the notes of a procedure instance with its bound arguments. A parameter or result uses the same declaration scope as its default.
Two signatures with the same shape can carry different notes. Keep the metadata with its declaration even for an anonymous procedure type.
A signature probe does not select a body or execute its notes.
A probe does not evaluate or complete notes of the declarations that it creates, including the declaration notes of methods and the parameter and result notes of their signatures. A probe that is kept leaves those notes for completion after acceptance.
A rejected candidate, a discarded probe and a child whose parent is rejected keep their note checks provisional and execute no note.
When an accepted group decision creates a generic record, the record and its concrete method symbols belong to the retained declarations. Promote only declarations that survive the outermost acceptance, not signature trials of the candidate. The retained record, its method signatures and the nested types reached from their fields and signatures become concrete together, and their notes complete once after acceptance.
Save the scope of each procedure instance or expansion with its pending notes. A caller or module can bind the same name to another value.
Restore pending notes with the declaration checkpoint on rejection. After outermost acceptance, detach the list before evaluation because a note can start another decision.
When a call selects a specialization, check the notes on all its parameters. A compile-time argument can remove a parameter from the calling convention.
Its notes still belong to the declaration. They have no entry in the descriptor of the runtime parameters.
An expanded generic procedure has no separate instance symbol. Check its declaration notes, constant parameter notes and signature notes in the selected expansion with the same bound arguments.
Discarded instances have no pending note checks. A later use can create a new instance and owns its diagnostics.
Complete pending notes on concrete types before the checker reports success, including types introduced by a note or a top-level run.
This keeps `check`, `source freeze` and `build` consistent even when no code reads a descriptor.
The interpreter can request a descriptor during checking. The image writer only reads the result.
Building the image twice from one checked program must preserve the types, symbols, notes and output bytes.

Notes on different members can depend on each other in either source order. The unit of evaluation is one member's list.
Reading that list while it is active is a cycle (E6077). Access to a name or an index alone does not read the list.
The interpreter materializes the two note slices on their first read if a descriptor belongs to an unfinished type.
Opening a descriptor never checks an unrelated member. Otherwise a dependency between two types can look circular in one declaration order.
A copy of a member includes both slices. This also covers indirect reads through a pointer and a call to `field_note`.
The original declaration owns the bindings even when the reader is another `#run`. Each run owns its descriptor addresses.
The checked program owns the backing objects of an escaped descriptor. This includes a pointer saved in a `#no_reset` global.
An unresolved note list is different from an empty list. A run can save a pointer before the checker finishes that member.
Register the destination with the member and the backing object. Store object IDs and offsets there, never addresses from a run.
When the checker completes the member, fill the two slices in each waiting object. Do not evaluate notes just to save a pointer.
If another run loads the object earlier, bind its outstanding reads to that run's addresses.
On the first read, ask the checker to complete the member. Copy the checked slices into the run.
Constant folding can read the same slice without entering the interpreter. Resolve the member before using the slice length or storage.
Projecting through the enclosing record to its name or index still needs no note values.
This keeps aliases, interior pointers and copies consistent. Reading an active list through a saved pointer still reports E6077.
Only a descriptor retained explicitly by the program carries these compile-time values into an image.
The checker uses the same member lookup for `#for`, which has no interpreter memory.
An enum member index stays valid when a note defines another enum and grows the member table. A pointer into the old table sees a stale copy.
Check the full index supplied to an enum query before converting it to the table index.

The fields migration follows the compiler import in the source file. It replaces tokens so that argument evaluation order and comments survive. It assumes valid field indices. The old host returned zero values for missing fields, but a slice access checks its bounds. Review sentinel probes manually. A boolean note test also needs review: `field_note` returns a pair, and only the caller knows where to bind its second result.
