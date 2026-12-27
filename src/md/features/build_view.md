# Build View

Group the inspector under `std:devenv/build/{profile,report,view}`. The shared parent names the domain.
The profile module accepts plain records. Keep it independent of the compiler.
Treat `library/devenv/build` as source in Git, module discovery and maintenance tools. Keep generated build directories out of those walks.
The report and view modules still use compiler adapters. Track the existing imports explicitly until those adapters move to the compiler.

## Inspecting a project

The generated analyzer driver enters through `run` with parsed options and streams.
The standalone inspector in `build.fm` enters through `open_view` with a source path.
Both own the session until the worker stops. Formula has two views, Source and Build.
The source editor hosts the same Build dashboard. Its worker serves requests and releases a retired report
before mutating the graph. Keep the shared state private so callers cannot bypass publication order.
Consumers that need data without a window use `std:devenv/build/report`.

Use the command arena policy for inspection and typing replay. A top-level program can load more
resources than a nested compiler workspace accepts. This applies to text and frozen graphs alike.
The report owns its program arena and a separate arena for settings, decoded input and indices.
Replay borrows the report inputs and releases its own arenas after destroying the temporary programs.

Keep timing allocations independent of compiler storage. The symbol count includes non-procedure symbols,
so even a short trace can need a large span table. Release that table after emission and replay.
Release raw intervals and sorting buffers after cost preparation. Keep published costs until report destruction.
If an allocation fails, mark timing incomplete and keep the build result and any available measurements.

Count an interpreted call only after execution starts. If a dependency blocks a running call,
record the attempt as stopped. The dependency owns any diagnostic. Count an execution failure
only when the interpreter reports it. An attempt that waits before execution creates no sample.

The view switch belongs to the window. Opening Build from a database compiles the checked graph.
Keep one window title and one application icon for both entry points. Switching views must keep the window and its theme.
Opening Source from a build command shows the selected procedure in the report. The report grants no write access.
Use its existing source lines and procedure index. Do not reopen the file or import it into a new database.
Keep the Build page and table position during this round trip. A rebuild retires all report indices.
Use the procedure selected in the current table before falling back to the last inspected procedure.
Keep an intentional scroll position when the selection has not changed. When the user selects another
procedure in Source, reveal its row in the previous table if that table contains it.
If the procedure has no row, keep the table selection, details and scroll position.
This includes procedures outside the summary and missing declaration links.
If the selected declaration has no procedure, open the last inspected procedure. A round trip without
a new choice must leave that declaration and its details in place.
Resolve declaration rows while indexing the report on the worker. Display order groups symbols by file.
Disable the switch if the report has no inspectable procedure. A cached result cannot supply missing code.
Escape dismisses a search or a menu first. It then returns to the view that opened the current one.

Use the native driver that already links project analyzers. A graphical invocation adds the view to
that driver. Ordinary compiler binaries need neither the window system nor a second copy of the
compiler. The driver supplies `formula:inspect` callbacks to `std:devenv/build/view`.
Keep the view, `std:devenv/build/report` and `std:devenv/build/profile` independent of compiler internals.
The driver receives the original
arguments and passes the parsed build options and streams to the worker. A rebuild uses the same
invocation, including its working directory, target, definitions and output path.

The view reports launch and capture failures separately from the build exit code. A failed build can
still produce a useful PNG. Only the driver reports the path through the command's trace. A raw path
on standard output breaks the JSON stream. Report a failed write even if compilation succeeded.
Publish an explicit capture only at a new path. A path can alias the executable or an input through
a link or a different spelling. Checking path strings cannot prevent a collision at publication time.
Only the internal test suite replaces its own images under `build/`.

Observe the command that writes the artifact. Do not execute a build program twice to reconstruct a
report. Keep the program and settings alive until the report retires. Inspect the bytes on disk with
the layout from that emission. A cache hit is not a fast run of the optimizer: identify it as a hit
and show only work that actually ran. The repository's standalone inspector can still profile
its in-memory self-build without writing an executable over the compiler.

Distinguish three kinds of evidence. Phi copies are an ordered replay for one procedure, including
the source that must survive each write. Expression timings describe work in the checker, not
the execution time of the checked program. A closed source build has its own inputs and outputs;
its addresses and diagnostics never describe the original executable.

Keep the duration of a short build consistent across the timeline, pipeline and history.
Keep the full duration below ten milliseconds. Use microseconds or nanoseconds below one millisecond.
A zero value means no time was recorded.
Keep axes legible at high zoom by reducing the number of labels before hiding the end time.
Use the same ticks for the overview and the trace. The overview adds phase durations.
The trace measures from the recording origin and includes gaps. Keep each duration visible before shortening its label.
The headless inspector checks actual text widths, including a short interval late in a build.
It also checks an allocation failure during case folding, after the field has accepted the query.

## Window and worker

The nonblocking boundary is `draw`. Check for work before sending a tick to the dashboard.
Keep progress visible during a build. For an inspection or a search, wait for the worker's completion flag.
A consumed completion must not keep an idle dashboard painting. Use the same rule inside Source and in a standalone window.
Leave report ownership and scheduling with the normal frame. The readiness check cannot consume a result.
Keep `finish_work` outside this boundary: it waits for the worker during shutdown.
The UI starts at generation one. Zero marks unused worker state.
Keep the generation outside the dashboard snapshot so headless capture cannot roll it back.
A rebuild or close detaches the current view before it retires the generation.
The worker skips retired requests. Active work stops at its cancellation points.
Keep the request's cancellation flag set until the UI consumes completion. A new generation gets a clear flag.
The worker releases retired report, comparison and embedded storage even if there is no main report.
Keep compact history snapshots across rebuilds and view switches. Join the worker before destroying the session.

The Source selection supplies the initial Build destination. Open its Code page when the worker resolves it.
A later Build page or procedure choice, or opening Build search, takes priority over that destination.
Use the selection request serial for this priority. Clear a pending request and ignore a submitted result with an older serial.
If the chosen page needs a procedure, use its normal default when the report becomes available.
Keep the current Build procedure available on return to Source. If Build has no selected procedure, keep the Source selection.

An embedded build borrows both paths from the text fields. Disable edits from submission
until the worker finishes, even if the dashboard closes and reopens. Destroy the fields
only after the worker stops. Copy both paths into the report allocator so later edits
cannot change the recorded inputs. The inspector imposes no path length limit.
After a path edit, show the inputs of the last build until the next submission.
Track that edit as an event. Do not compare the two paths during paint.
Draw paths, names and coordinates in parts. Joining them at every frame would copy invisible suffixes.
In the Run details, borrow the callee module and name separately. If there is no callee, show the run site module.

The window publishes requests with a release store. The standalone worker waits at most
25 ms before checking again, as in Source. This keeps wake calls and clock reads out
of input and paint. Shutdown wakes the worker. Capture waits for completion with a deadline.

Use the first toolbar as the Windows title bar. Drag from any passive
area, including the logo, path and build status. Reserve 112 logical
pixels between controls. Keep the group menu beside Rebuild while both fit.
At 360 × 240, a third toolbar row cuts off the first line of code.
Move commands down only when the group menu itself no longer fits.
The Formula mark identifies both
the application and its executable. Keep every page accessible at narrow
widths through the overflow menu. User zoom applies to the whole interface,
including charts, and persists independently of the monitor DPI. Reserve
Ctrl+wheel for interface zoom. Chart zoom has its own controls.
Use the same 18-pixel symbols and 36-pixel Formula mark as Source. Reduce the mark in short windows.
Use the same gray surfaces, action states, code colors and delimiter depths in both views.
Keep the five page groups separate from the Source and Build switch.

Search ranks exact names before prefixes, substrings and qualifier hits.
Only then show fuzzy subsequences. Rank once per query and filter on the worker.
Match the full candidate for highlights with the same matcher and mode as ranking.
Expand each accepted byte range to whole graphemes. Prepare boundaries and
highlights for the visible rows and cells on the worker. A long grapheme can
cross any byte offset, so a cell limit cannot impose a byte limit.
Request the first zone with the ranking. Reuse a prepared zone while it covers
the viewport. A scroll or resize outside that zone requests cells without ranking again.
Keep one zone visible while the worker fills its replacement in separate storage.
Publish the zone only if its query and report are still current.
Keep rows available for scrolling and keyboard selection while their cells
are pending. Activate a row only if its cells are ready. A click must start
on a ready row and release over the same row under the table's usual rules.
Publishing cells after a press does not validate that press.
Show the status on the first unprepared row. Keep ready rows available.
If zone preparation fails, keep the published cells. If no ready row is
selected in the viewport, Enter retries the failed zone.
The window paints prepared cells. It does not match or segment candidate text.
Zones borrow report text and keep positions only for their cells.
Visit the matcher's final ranges on the worker, from the last to the first.
Mark intersecting cells in that order. Several ranges can touch one grapheme
without requiring additional storage. Publish marks only for match classes
that the filter accepts. Filter
by destination or restrict matching to contiguous text without rebuilding
the corpus. A new query invalidates the previous selection and results.
Give the worker a text field snapshot, including pasted text. Submission
must neither copy the query nor allocate storage. Prepare and release the
folded query on the worker. Keep the field snapshot alive through the last
zone request that uses it. Retire results before taking another snapshot.
Allow edits during ranking. Discard stale results after edits or closure.
Report allocation failures separately from an empty result set.
In a short pane, omit the column headings to keep one result visible
below the filters, including in the embedded editor.
At 360 × 190, reduce the height and spacing of both control rows first.
Keep the name and context together so the user can distinguish two declarations with the same name.
Use the same result bounds for the worker request, painting, keyboard selection and clicks.
Use orange behind matched graphemes to distinguish them from gray
navigation and row selection. Keep the text dark on bright orange and
white on burnt orange.

A single letter can select almost the entire report. Sort numeric keys
with the standard radix sort instead of comparing records. Put the input
index in the low bits so equal scores keep report order. Reuse the key
and scratch buffers across queries.
Keep each destination alongside its prepared strings. This avoids a
second table of borrowed names and a cross-table index invariant.

Compute the final path component once when grouping flame frames and treemap modules.
Keep the full path for grouping and inspection. The frame only checks whether a label fits the available width.

## Following a symbol

Use the procedure index within one report for all navigation. Keep back and
forward history local to that report. A rebuild invalidates every such index.
Only qualified output identities can cross the boundary between two builds.
Prepare comparisons on the worker when the baseline changes.

Expose reusable analysis in std:devenv/build/profile. The inspector adapts
compiler data to plain records. Keep graph traversal, ranking, address lookup
and layout experiments usable without the compiler or a display.

Distinguish measured procedure generation from time spent checking a whole
module. Attribute retries to the symbol that consumed the time. Preserve
worker intervals for zoom. A pipeline path follows observed dependencies,
not the sum of overlapping spans. Only count compile-time work that ran.

The flame graph groups measured generation work by module, source file and
procedure. These are ownership levels, not sampled call stacks. Width encodes
worker time. Warm colors separate adjacent frames. Keep wall time on a separate
axis. Index cumulative boundaries on the worker so zoom and drawing can skip
subpixel frames without scanning the report.

Threads shows wall time by scheduler slot. Slot zero is
the calling thread. Partition its phase scopes at check passes, image finalization,
jobs and joins. A more specific interval replaces its parent for that time.
Keep the original procedure spans for cost and coverage. A join measures the
call, including cleanup, not time asleep. From callback return to that slot's
join completion, the slot has no task. The OS thread can already have exited.
Between a successful join and the next spawn request the slot has no worker.
Include the leading and trailing absence of each slot used by the build.
These are scheduler slots, not a census of auxiliary threads. Keep startup
and gaps inside generation unobserved unless a more precise record exists.
Only the caller publishes trace records, after joining the worker that wrote them.

Use the same ordered check steps for the measure trace and the native view.
Record boundaries once, including separate contracts, context, imports, runs
and warning checks. Do not reconstruct timestamps from accumulated totals.
Show the full step duration when the selected segment excludes nested jobs.
Report CPU time separately from wall time. Sample the calling thread at the
edges of the build and each worker inside its callback. These samples exclude
thread startup and teardown. A missing sample is not zero. Neither clock
identifies why a thread stopped running. The Linux helper that prepares
declaration pages can overlap a full registration wave, so give it a separate
lane outside the numbered slots.

The workspace inherits the command's decision to parallelize only built-in
analysis. Run that wave on the compiler slots with the caller taking slot
zero, like body checking. Otherwise the view profiles a serial workload
that the same command runs in parallel. Keep diagnostic order by file.

Keep the hot interval array fixed-width. Store two nanosecond timestamps and
the prefix maximum used for overlapping lookups, a signed procedure index,
one byte each for slot, kind, scope and flags. A scope refers to a phase,
check step or finalization in the report. Never repeat strings per procedure.

Use recorded edges to explain direct calls and reachability. Keep address
references separate from calls. Missing edges, indirect calls and roots must
not become invented callers. Attribute specializations to their source generic.
String references must come from real references to emitted data.

Inspect the selected procedure on demand. Reuse the compiler's lowering,
optimization and allocation passes. Label regenerated IR and distinguish it
from the executable's bytes. Synchronize panes only at known source or
instruction locations. Never infer correspondence from relative scroll offsets.
Only a native debug workspace collects source places during selection. Keep the
places of values that emit bytes. Rebase worker offsets when their code joins
the image. Discard places from a failed attempt and collect them on retry.
Report actual inline decisions and allocation locations when available.

Show proposed field order separately from the checked layout. Restrict the
experiment to ordinary structures and never edit source. Restrict address
navigation to validated extents. A graph or table paints bounded visible
work. Use the existing UI splitters, tooltips and menus.

## Profiles and navigation

Keep the reusable calculations in `std:devenv/build/profile`. Accept plain records
and caller storage. Neither the compiler nor the window is a dependency of that
module. A native report borrows from its workspace until the worker retires it.
Keep the last 16 successful builds that the dashboard accepts. This window
bounds the chart to 16 bars and sets the available baseline range.
Keep the measurement and, if allocation succeeds, one compact copy of the
complete procedure keys and sizes. The required storage depends on the records
and key lengths. The emitted code size imposes no storage limit.
A failed allocation leaves the measurement available and marks its snapshot
unavailable. Never retain a chain of compiler arenas.

Stage a build's snapshot on the worker. Only acceptance of the report advances
the history, so a cancelled build cannot replace a sample at wraparound.
Swap the staged snapshot into the ring in constant time. The worker releases
the evicted allocation when it next runs and releases any discarded snapshot
when it retires the report. Release comparison data before retiring any
snapshot it borrows. A frame reads the window and prepared comparison data.
Destroying the view and comparison arenas releases their chunks and keeps
their backing allocators for the next report.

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
Acquire the phase once per frame. Read only the durations published before that
boundary. Scale the timeline to those measurements and omit ticks until time is recorded.
Show Running for the current phase, including report preparation, and Pending for later phases.
Show the completed check pass count during checking. Hide retired measurements immediately.
The final total comes from the report. Report indexing must not contribute to compiler throughput.
Each procedure carries its module qualifier, even when names repeat.
Keep one selectable procedure row below the phase bars even at 360 × 240.
Measure formatted durations before placing the bars. Remove intermediate ticks
before their labels touch. Give names, byte counts and bars priority over the
module column and the summary. Keep the user's split as a fraction of the
width. A temporary limit during resize must leave that preference unchanged.
On the profile page, stack the distributions when they need more width.
Scroll them independently so the procedure list stays within reach.

A smaller window cannot remove a page, a result row or a command. Keep the two navigation bars
and the status bar outside the scrolling region. Use the actual window for flexible pages.
For a chart or a set of linked panes, reserve space for its controls, headers and at least one
row per list. If these do not fit, expose both axes of the page through the same scroll area.
Use its translated bounds for hit testing and paint. A nested table still owns its wheel events.
Keep Shift+wheel for zoom in the Threads plot. Use the horizontal track to move this page.
Keep the replay action visible above pass comparisons. Scroll the in-memory byte preview
separately so its last byte stays reachable when the detail pane narrows.
Remember the page position in navigation history. Keep search independent of the page under it.
Constrain splitter positions only for the current layout. Only user input changes the stored fraction.
Mark clipped names and paths at a grapheme boundary. A clipped label never changes the copied value.
Borrow field names, type pairs and binary map names from the report. Only format the numeric
prefix locally. A byte limit can split an accent even when the complete name fits on screen.
Code panes scroll by whole source columns. Do not insert ellipses into source or instruction text.
In a short inspector, keep the properties and the selected value above the status bar.
Drop repeated headings before a property row or the Copy button. Hide the context column
when a narrow list needs its space for the name. Reserve the right part of the footer for its action.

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
