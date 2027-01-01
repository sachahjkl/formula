# LPF execution policy

The default provider checks editor buffers and their imports without running
project code. The policy belongs to each checker program. The normal compiler
commands and action workers can check with their own policy.

The execution boundary applies to the whole graph. A collection name or a pin
does not grant trust. The checker folds static expressions and can keep the
type of a result without computing its value. It skips top-level runs, which
include build programs. It does not interpret calls or run specialization
blocks. When a declaration needs a computed value or generated source, the
checker can report that it cannot resolve the declaration.

Source `#load` directives cannot read files in this mode. This prevents a
project from reading arbitrary data or blocking the check on a special file.
The loader still reads source imports and project configuration.

A checked conversion can keep its result type when a blocked `#load` leaves
its value unknown. The constant keeps no value, even through nested conversions
or references to the constant. A condition that needs this value cannot select
a compile-time branch. Keep diagnostics for invalid paths, operands, and types.

After type checking, the restricted scalar folder can read a known bit set
as an integer of the same size with `transmute`. Use the integer's signedness
to interpret the bits and keep both words of a 128-bit set. If the set is
unknown, the result stays unknown. This fold lets inspection check assertions
without the interpreter.

If the backing type or destination specifies big-endian byte order, inspection
leaves the result unknown. The scalar mask alone does not establish which
bytes the target will read. Do not execute project code to resolve the value.

Built-in rule packs ship with the compiler and can inspect the resulting
checked syntax. Project rule callbacks are native code, so the default provider
does not register them.

## Grant for native packs

The host asks `formula lpf --inspect-project ROOT` for one JSON object. It contains
the canonical `root`, ordered canonical `packs`, the `compiler` digest and a
`fingerprint` that binds the root, compiler, host and executable input closure.
The `inputs` array lists absolute paths to watch, including external dependencies,
module directories and optional files that do not yet exist. On a change, inspect
again. If the fingerprint differs, revoke the grant before issuing another request.
Use the same BLAKE3 spelling as pins. Inspection never calls project code.
Labels and severity settings do not grant permission to execute a callback.

The host passes `--project-root ROOT --approval FINGERPRINT` together. Reconstruct
the input snapshot before running anything. Reject incomplete inputs or a mismatch.
Check the bytes the compiler actually consumes. Do not trust a cached driver by path.
Launch the driver from private storage. Scope the process to one canonical project.
A grant covers native packs only. Keep document execution disabled in both modes.
On revocation, the host discards outstanding requests and stops the entire process
group before reopening documents in the default provider.
The host uses a dedicated process group on Linux and Darwin, and a Job Object on Windows.
On Darwin, [arm the owner watch](lpf.md#provider-lifetime-on-darwin) before loading the project.
The generated driver watches the launcher before it runs pack initializers.
Select one checked initializer from the generated root. Remove it from the ordinary init list so it runs once.
With no selection, keep the usual module order. A project cannot request early initialization through a source attribute.
Stopping an approved provider consumes its grant, even if the group leader has
already exited. The supervisor never restarts an approved provider automatically.
