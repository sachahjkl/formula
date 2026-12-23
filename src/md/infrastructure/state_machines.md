# The state machines of the compiler

## Purpose

These tables describe the ordering guarantees shared by the checker, the build program, the interpreter and the output writers.
The workspace table uses `Workspace_Phase_State`. Unit and wave states describe the effects of the checks and delivery flags.

## Transition rules

- Give each transition one owner. Check its preconditions before publishing the result.
- Distinguish a wait from a terminal error. Neither state can publish a partial result.
- Preserve publication order across worker schedules. Compare the output and diagnostics with one and several workers.

## 1. The unit

A declaration can own several checks. A concrete instance has its own signature, defaults and body.
A nested literal can delay its enclosing unit. It has no independent delivery state.

| State | Meaning |
|---|---|
| `Parsed` | Its tree exists |
| `Held` | Modification mode only: the initial declarations await the end of the `Parsed` wave |
| `Checking` | A thread typechecks it |
| `Waiting` | A name, a dependency or a modification window blocks the current check |
| `Typechecked` | Its type and the types of its nodes are known |
| `Delivered` | The checker queued its only `Typechecked` message. The build program can still be reading earlier messages |
| `Wave_Closed` | The build program finished the wave. It can no longer edit this declaration |
| `Lowered` | Its SSA IR exists (procedures only) |
| `Generated` | Its machine code exists, before placement |
| `Failed` | A diagnostic names it |
| `Removed` | The modification mode removed it, in its `Parsed` window |

| From | To | When |
|---|---|---|
| `Parsed` | `Held` | Modification mode: the initial `Parsed` wave opens |
| `Parsed`, `Held` | `Checking` | A thread takes it. From `Held`: after the build program returns |
| `Held` | `Removed` | `declaration_remove` |
| `Held` | `Parsed` | `declaration_replace`: the new tree, parsed again |
| `Checking` | `Waiting` | It reads a unit that is not `Typechecked` |
| `Waiting` | `Checking` | A new declaration, completed dependency or closed modification window permits a retry |
| `Checking` | `Typechecked` | The end of its tree |
| `Typechecked` | `Delivered` | The declaration and its nested literals are ready. The checker adds its index to the wave |
| `Delivered` | `Wave_Closed` | The build program requests the message after the last declaration of the wave |
| `Typechecked` | `Lowered` | The body is ready and execution is allowed |
| `Lowered` | `Generated` | The phase of generation |
| `Checking`, `Waiting` | `Failed` | A terminal error, an active dependency cycle or an unresolved use after the final retry |

- **Checking and delivery have separate states.** `body_replace` in the current `Typechecked` window checks the new body against the existing signature.
  A replacement can wait for another declaration. It keeps its delivery flags and receives no second message.
- **`#run` needs a checked body.** In modification mode, a modifiable procedure also needs `Wave_Closed`.
  In addition mode the body cannot change, so execution can precede its message.
- **A wait alone does not prove a cycle.** A later addition can supply a missing name. Diagnose a constant cycle on the active dependency path.

## 2. The workspace

`workspace_begin` starts a message workspace. `message_next` advances it until `Complete`.
The phase records the next action. A phase message exposes a boundary where the build program can inspect the completed work.

| From | To | When |
|---|---|---|
| `Idle` | `Parsed_Wave` | Modification mode registers the initial declarations |
| `Idle` | `Typechecked_Wave` | Addition mode finishes the initial checks |
| `Parsed_Wave` | `After_Parsed_All` | The build program receives `Parsed_All` |
| `After_Parsed_All` | `Typechecked_Wave` | The checker consumes the initial edits and checks available declarations |
| `Typechecked_Wave` | `Typechecked_Wave` | Closing a nonempty modification wave makes more declarations ready |
| `Typechecked_Wave` | `After_Typechecked_All` | No more declarations are ready. Deliver `Typechecked_All` and close the context layout |
| `After_Typechecked_All` | `Typechecked_Wave` | Consume queued additions once. Check the new declarations and retry outstanding work |
| `After_Typechecked_All` | `After_Generated_All` | No additions remain. Final checks and code generation succeed. Deliver `Generated_All` |
| `After_Generated_All` | `After_Output` | Deliver `Output` |
| `After_Output` | `Finished` | Deliver `Complete` with the result |

Before `workspace_begin`, `code_add` appends to the initial source.
During checking, it queues text until the next round. From `Generated_All` onward it returns false.
If startup fails, `workspace_begin` returns false. If a later step fails, `Complete` carries a failed result.

- **Before delivery**, finish all declarations that the available inputs can resolve. A new constant can unlock a condition or a type.
  Repeat a check only after a new declaration or a completed unit. A successful `#run` keeps its value during retries.
- **Modification mode.** Closing a wave can unblock a waiting `#run`. Close another wave only if it delivers a previously undelivered declaration. An empty wave returns control at `Typechecked_All`. Without added text, check outstanding names with waiting disabled.
- **Close the program once.** A direct check evaluates file assertions before defaults. A workspace waits until the last retry.
  An assertion can refer to a later addition. A file `#run` must see the final procedure bodies.
  Both paths use the same active branches and finish deferred layouts, contracts, context and import guards in that order.
  Only a program without errors executes file directives. Resolve entry points and check identity before warnings.
  Keep the direct check's recorder across the call. A failed workspace returns diagnostics at `Complete` without generating output.
- **A diagnostic does not stop a phase at once.** The phase ends, so the compile gives all the diagnostics of that phase, in the order of the stable key, then stops.

- **Publish complete tables.** A wave needs declaration indices before delivery. A parsed wave visits every index directly.
  A typechecked wave reserves its index list before it marks any symbol as delivered.
  If storage runs out, discard the previous wave and stop with E5004. Keep the first storage diagnostic.
- **Collect inputs at snapshot time.** Only the final result reads them. Stable path order keeps the first source ahead of duplicate loads.
  Each snapshot owns its rows in the workspace arena until reset. The interpreter copies the result into the parent program.
- **Keep one allocation cursor per workspace.** The workspace table can move between messages. The child program and pending code builders retain the cursor address.
  Store the arena descriptor in the parent arena. Only its pointer moves with the table. Native reports and typing replay supply their own stable descriptors.
  Destroy each child, including a failed child, before resetting or releasing its storage. Release the parent arena last.

## 3. The wave

A wave contains the declarations ready for delivery. A round can contain several waves.
The checker collects the indices before delivery. File order and registration order within each file determine the list.

| State | Transition |
|---|---|
| Collecting | Reserve the index list before marking declarations for delivery |
| Delivering | Advance the cursor once per `Parsed` or `Typechecked` message |
| Closing | After the last `Typechecked` message, mark each declaration in the wave with `Wave_Closed` |
| Closed | Retry newly available work in modification mode. If no declaration becomes ready, deliver `Typechecked_All` |

A queued addition cannot change the list that the build program is reading.

## 4. The windows of modification

For each declaration, in the modification mode ([../features/metaprogramming.md](../features/metaprogramming.md), "The modification mode"):

| State | What the build program can change |
|---|---|
| `Before` | Nothing: the declaration is not delivered yet |
| `Parsed_Open` | Replace or remove the declaration, or replace its procedure body |
| `Between` | Nothing |
| `Typechecked_Open` | Replace a procedure body while preserving its signature |
| `Closed` | Nothing, for the rest of the compile |

Delivery opens a window for the current declaration. The next message closes that window.
Execution can use the procedure only after its whole `Typechecked` wave closes.

A replacement keeps one edit record and one delivery even if its body waits across several additions.
A wait can interrupt signature resolution for a later procedure literal in the same body.
Publish the literal only after its signature resolves. A later attempt still has the enclosing scope.
Keep complete literals and completed `#run` results across attempts.

## 5. A run of the interpreter

The interpreter lowers a procedure when execution reaches it. An untaken branch cannot initialize a global or force a call.
Each run owns its frames, step count and writes. The checker owns the completed value.

| State | Transition |
|---|---|
| Requested | Check the operand and lower it to IR. A waiting dependency leaves the request pending |
| Running | Push a frame for a call. On return, continue at the saved instruction in the caller |
| Waiting for a check | Resolve the dependency. Retry only a prefix that has no effects |
| Waiting for a projection | Keep the frames, registers, memory and pending initializers. Resume the interrupted instruction |
| Completed | Commit the result and retained storage together. Release temporary storage |
| Failed | Report the fault or resource limit. Publish no partial result |

A suspended projection belongs to one concrete call, constant request and entry procedure.
If the call captures execution locals or lacks concrete bindings, resolve its dependencies synchronously.
A probe cannot resume another run. Charge a suspended instruction to the step budget only when it completes.
See [calls as data](one_ir.md#calls-as-data) for the separate call and execution limits.

## 6. The arenas

| Arena | Lives until | Holds |
|---|---|---|
| Sources | `Complete` | The bytes of each file, generated files included |
| Interned names and types | `Complete` | The tables of interning |
| Trees | `Complete` | The flat trees: the build program and the debug facts read them to the end |
| Typecheck work | The end of each unit | The stack of work of a unit |
| IR | `Generated` of its unit | The SSA IR of one procedure, unless a `#run` can execute it again: then until `Typechecked_All` |
| Machine code | `Complete` | The bytes and relocations of each procedure, which each output copies |
| Interpreter | The end of its run, including suspensions | Frames, registers and target memory. Copy out the value before reset |

A reset invalidates all allocations after the restored mark. A suspended run keeps its own arenas.
The interpreter releases all reservations when the program closes, including those of suspended runs.
