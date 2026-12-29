# Runtime type information

A type has one public shape. The checker constructs the same Type_Info object for constant evaluation and runtime lookup. A second registry can disagree about field offsets, signedness and union tags. It also requires startup code and synchronization.

Declaration flags describe the type itself. An alias shares its descriptor. A distinct type exposes its base through element.
Boxing a callable in `any` uses the public identity of `typeid_of`.
The original signature still supplies call metadata and the payload layout.
Prepare the public identity during checking. Lowering and image emission can only look up that identity.
Only an enum declared with `#specified` sets `Type_Info.specified`. Explicit values alone give no guarantee about later edits.
Only a direct field declared with `#as` sets `Field_Info.is_as`. Promotion through `using` adds no descriptor entries.
Only a field declared with `#place` sets `Field_Info.is_placed`. A placed field remains in the field list with its original index.
Read these flags from the checked layout. This keeps generic instances independent of source spelling.
Append `is_placed` in the existing tail padding so the descriptor keeps its size, alignment and earlier field offsets.

`Float_Key` and `Bits_Key` each expose an `f32` and a `u32` at the same offset.
Only `Bits_Key` stores the `u32` as a primary field. Only `Float_Key` compares positive and negative zero as equal.
Their field names, types, indices and offsets agree. The checked placement flag supplies the distinction that these properties lack.

Only a reachable runtime lookup needs the static table. Its roots include implicit conversions to any and type IDs in constant aggregates. References use type IDs, so a pointer cycle needs no special fixup. The index follows type ID order, independent of worker scheduling.

Build the static table in the [image's private storage](../infrastructure/outputs.md).
The table can refer to an object from static initialization. It must not extend the lifetime of those objects to the next image.
The interpreter still owns a separate table for each active run. Only that table can request the values of member notes.

Build one constant object for the table and its two slices. The native and WebAssembly writers use the same checked layout.
The image decides whether the prelude table is reachable. Pass the IDs collected while writing other static values before building the table.
The checker supplies the descriptor data. The writers place the objects and resolve their addresses with the same rules as other constants.
A Wasm instance needs the table in active data before its start function can call `type_info`.

Visit each type once. A reference to an unmarked type adds it to the work list.
Scanning every type after each edge took 2 seconds on a chain of 16,384 records in one declaration order and 34 ms in the other.
Discovery order must not affect layout. Group the records by kind, in type ID order within each kind.
Write the index in type ID order. Fill the record storage in position order so that relocations append in increasing address order.
The empty table needs no backing storage. A failed reservation must report a single error and leave the checked program reusable.

Root collection reads the dense node type table. It inspects the symbol only at nodes checked as `typeid` values.
At a checked `typeid_of` call, it reads the operand's type. At another `typeid` node with a type symbol, it reads that symbol's type.
An intrinsic such as `type_elem_type` or `type_proc_parameter_type` can produce a different type ID without a type symbol at the call.
Keep that checked result even when a local, global, aggregate or context field supplies the only runtime use.
The collector also reads type IDs from constant values. Image writers cannot repeat a query in a different scope.

`typeid_of(pair())` describes the result tuple when `pair` returns several values. `typeid_of(pair)` describes the procedure.
Neither query calls the procedure. The interpreter and a native image expose the same tuple layout through `Type_Info.fields`.
Follow each field type and each note type when collecting descriptors. The program can inspect these types through the tuple alone.
`Code` and `Scope` have type IDs even though a runtime value cannot carry code or a lexical scope.
A query exposes their type descriptors. It does not expose any compiler data stored in a value of either type.
An invalid ID has no descriptor. An arbitrary integer does not cause the compiler to retain every type.

An enum qualifier keeps its binding for name tracking and has no expression type. This excludes the qualifier from the runtime descriptor roots. An enum name used as a `typeid` value keeps its expression type and contributes a root.

A named record keeps its kind and its name. Only distinct and atomic layers need unwrapping through element. Formatters keep the outer name and read the base representation. A union member has a numeric tag. A struct member has a separate string, struct_tag, which tools can parse without allocation.

A type name qualifies its declarations or enum members. A descriptor projection such as `field.type` or `field.owner` produces a type ID. Keep that distinction even when the checker encodes both with the same known type. A kind query on a type ID cannot select a declaration from the type that the ID describes. Unrelated record namespaces cannot change the result.
Resolve descriptor projections in the active iteration scope. The syntax graph does not store this distinction.
