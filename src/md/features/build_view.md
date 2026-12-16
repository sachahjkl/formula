# Build View

## Profiles and navigation

Keep the reusable calculations in `std:devenv/build_profile`. Accept plain records
and caller storage. Neither the compiler nor the window is a dependency of that
module. A native report borrows from its workspace until the worker retires it.
Keep only compact history samples and a copy of the previous procedure keys and
sizes for comparison. Never retain a chain of compiler arenas.

Use the procedure's symbol and module, not a match on the displayed name. A jump
to the binary converts a code offset relative to the image into a file offset in
the emitted text section. Use the same selection for source, IR and disassembly.
Generate expensive text on request, off the window thread. Ignore stale requests
on rebuild. Index navigation targets when the report changes.

Structure layouts distinguish actual field extents from gaps and tail padding.
Dependencies come from resolved imports, not source text. The treemap, structure
layout and import graph can all be computed without a display.

Keep clock values out of deterministic compile-time execution. The native worker
collects timings and memory observations only for the inspector. A span belongs
to the worker that executed it. Unobserved activity is not a measured wait.
Distinguish arena use at a phase boundary from a high-water mark.

The root build program selects the native window with `GUI=true`. The worker runs the
same workspace operation as the build program. It measures load, check and generation
with a monotonic clock. The clock stays outside the data available to pure compile-time code.

The self-build is a native workspace inspector. The overview shows measured compiler
phases on a shared time axis and compares the largest generated procedures. Profile
views group recorded procedure sizes and declaration kinds. The other views expose
the typed report in source order. The inspector does not parse a log.

After code generation the worker passes the same image to the executable writer as
the root build. Inspect that file in memory. A path can name a different build or
an older successful run. Keep file extents separate from mapped sizes: padding and
zero-filled memory differ. ELF segments can overlap sections. PE resources belong
to their section. Never add those overlapping ranges to the file size. Only a
bounded byte preview and visible rows depend on the selection.

The window owns navigation and selection. A worker compiles and publishes one
immutable report and prepares the profile counts and procedure ranking.
Each procedure carries its module qualifier, even when names repeat.
Rebuilding retires the previous report on the worker. A frame draws only the
visible rows; the report stays valid while a frame uses it.

The native window uses the same controls and software renderer as the headless
capture. The default theme uses a near-black background. Reserve bright colors
for actions, measurements and addresses. Keep labels readable on selected rows.
Use the built-in Material Symbols as landmarks for views and toolbar actions.
Keep text labels and omit the icon first when a tab becomes narrow. Reuse
the same symbol in search results so each destination stays recognizable.
Changing the theme does not reset the selected region or issue another build.
Headless mode runs the same build and captures the resulting views without
connecting to a display server.
