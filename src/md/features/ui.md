# Small graphical tools

Put the nonblocking contract on a frame callback, not every drawing helper.
The checker can then reject a known blocking call several helpers away. The contract does not
bound CPU work or prove that unmarked foreign calls return promptly. A modal event loop
can wait for input. Mark its drawing callback, not the procedure that opens the loop.

The host combines monitor scale and user zoom once. Use that scale for both
physical rendering and pointer conversion. Keep the physical window size
when zoom changes. Give the hovered control its cursor each frame. Capture
keeps the drag cursor until release. Let native window borders take priority.

On Windows an opt-in client title bar keeps the native resize frame and
system commands. Hit-test only the drag region and caption buttons as
non-client space. Keep the maximize hit target for the system snap menu.
Register the caption before its controls. Exclude their painted bounds
from dragging, including disabled controls and open menus. Keep those
pixel bounds through input passes until the next paint.
Tab overflow uses the same measured widths for drawing and hit testing.
Reserve the selected tab and the overflow button before filling the row.

## Formula window

Keep the Formula mark, view switch, action styles and syntax palette in `std:devenv/workbench`.
Source and Build share these controls. The general UI library has no knowledge of the language or application.
Make the selected view and keyboard focus distinct. Preserve a visible label when space permits.
Keep the view switch in the same position in both modes. On narrow Windows frames, reserve space for dragging
before the switch or after the last command. Keep the native caption buttons clear.
Use the white tile and dark glyph from `docs/logo.svg` in both themes and in the application icon.
Rasterize the 36 and 26 pixel tiles directly from that SVG. Nearest-neighbor scaling breaks the small glyph.
At small heights, reduce toolbar height before sacrificing a row of code. Use the same bounds for input and paint.
Use neutral surfaces in both themes. Keep color for syntax, relationships, measurements and action states.
The window owns its zoom. The worker reads and saves the preference. A shortcut during startup takes priority.
When the active canvas uses zoom to move between code and dependencies, pass the gesture to that canvas.
Return zoom to the window for a build report or a resize notice. A zoomed window must still allow the user to reduce it.

## Interaction

A form, debug menu or inspector needs a keyboard contract more than a scene graph.
Keep application values in ordinary variables. A frame describes the visible controls in tab order.
Drop focus and capture before a fully clipped control can consume input. Use the same
integer boundaries for tab painting and selection. Translate only unconsumed keys to text.
Stable nonzero IDs survive label changes and conditional rows. No tree, global context or retained
callbacks are needed. A vertical layout can supply rectangles, but explicit rectangles remain useful
for overlays. The host owns the pixels. Each editor can start with a borrowed text buffer.

An asynchronous reader can hold one immutable text snapshot per field.
Taking it borrows the current bytes without copying. An append can reuse the free tail.
If an edit overwrites the snapshot or moves its storage, switch to a second buffer first.
Keep that buffer for later edits. Protect the snapshot through reset, cut, undo and redo.
Only take another snapshot or destroy the field after the reader finishes.

Feed one event per pass in delivery order. A paint pass has no event. A host can process events
without painting by passing a null renderer. Paint only when state changes. Tab uses the previous
pass's enabled controls. Focus, pointer capture and open menus have separate lifetimes. Losing
window focus cancels transient interaction. A popup takes input before underlying controls.
Draw it while the menu labels are alive. Clip later controls around it instead of retaining a
slice into a callback's stack. Dismissal must not activate a control underneath.
Fit menu titles, selected values and visible popup rows to their text bounds.
On overflow, draw whole graphemes followed by three dots. Keep the original text for selection.
Measure only what can be painted. Keep the control and row hit bounds independent of the text.

Activate a pointer command only when the pointer releases inside the target it pressed.
Cancel the press if the target disappears or its bounds or visible hit region changes on any pass.
Keep the cancellation if a later pass restores the target. Apply this rule to individual tabs,
table rows and popup options. Drag controls keep their capture when their bounds change.

Keep committed UTF-8 separate from physical keys. The editor owns byte offsets at grapheme
boundaries. Selection, word movement, deletion and clipboard shortcuts belong to the editor.
The host transports clipboard data. Drawing and hit testing use the same cell advances.
Prepare a field's positions when its bytes or font change. Start each byte block at a grapheme
boundary. Store cumulative advances, line breaks, word transitions and drawable cells at that boundary.
Within a block, stop at the next possible suffix boundary. For the built-in mono face, count
ASCII letters, digits and underscores as a run of visible cells with the same advance.
Use the same byte reader as the lexer. Read other printable ASCII metrics directly from the face.
Leave the last base before a non-ASCII byte to the grapheme iterator, even across a block
boundary. A combining mark can extend it. All paths update the same totals.
Validate the printable ASCII prefix of text input by scanning bytes. Decode the rest only
once so the same pass can reject malformed UTF-8, controls and line breaks.
A grapheme larger than a block occupies one block. The next boundary gives its end. Seek to a block
before walking visible cells. Skip blocks with no ink. Use the same positions for the caret, selection,
scrolling and pointer input.
An edit invalidates positions from before the splice so contextual clusters can join or split.
Keep the unaffected prefix. Build through the splice and try successive old boundaries after it.
Reuse the suffix when a grapheme boundary and its word state match again and adjacent blocks
cannot merge. Rebase its totals without decoding it. If index storage is refused, keep the text
and walk it with the same grapheme iterator until the index can be prepared again.
An ellipsized label can span several borrowed strings. Keep the boundaries between graphemes.
Measure only through the first clipped grapheme and draw a single ellipsis for the whole label.
Return the painted width so an adjacent label can start without measuring the full input again.
Fit a tooltip once before painting its box. Keep six pixels on each side of the visible text.
Skip measurement when the hint lies outside the clip. Borrow each part until painting ends.
If a caller only needs to know whether a label fits, stop measuring as soon as its width exceeds the limit.
X11 and Wayland decode different wire events into the same key symbols. Dispatch the key
before composing text. Consumption, closing a window or opening a modal cancels the accent.
Keep clipboard transport specific to the protocol. Use the system socket definitions for
both protocols and the process environment API for display and authority lookup.
Unix stream clients supply path fragments. The system layer owns the terminator, address
length, close-on-exec flag and cleanup on failure. Reject truncation before opening a socket.
For monospaced ASCII lines, use byte offsets as cell positions. Keep the grapheme path
for combining marks, emoji and CRLF. Appending a character must not decode the entire line.
For prepared code, borrow the worker's grapheme boundaries with the matching text slice.
Use offsets relative to the first boundary so a clipped run can borrow a subrange without copying it.
Draw only the cells within the horizontal clip. Keep the same glyph lookup and rasterization as for general text.
Choose a typeface per window and inherit it in dialogs. Use the same glyph advances for
painting, selection and pointer input. Default to Selawik for controls. Use Cascadia Mono
for fixed columns and code, and Literata for long passages.
Size text by the outline height of lowercase x, not the font's ascent and descent.
Those include different amounts of whitespace in different fonts. If x is missing,
estimate the height from the em. Set the distance between baselines independently.
Center the lowercase body in the line. Use the same metrics for cached characters,
caret height, scrolling and hit testing. Keep only the coverage each glyph needs.
The source distribution contains the original TrueType files and the OFL. No system font lookup
or download can change the result. Rasterize the common glyphs once at compile time with
`std:media/font`. Keep the TrueType sources available to clients that need other sizes or scripts.
Use coverage masks for anti-aliasing. A desaturated blue marks the focused title or control.
Title bars have a one-pixel outline on all four sides. Tabs keep their outline when keyboard
focus moves into the panel. The outline communicates selection independently of focus.
Keep controls and hit testing in logical coordinates. Request server decorations for
top-level Wayland windows. Size the buffer for the compositor's preferred scale instead
of stretching a fixed bitmap into a tile. Convert shared edges once at the paint boundary.
Rasterize text at the physical size and keep logical advances for selection and input.
Cache the resulting masks per window and release them when the scale changes.

On Wayland, the initial size of a main window is a preference. A compositor can give it a smaller tile.
If the client acknowledges the tile but keeps its original surface, the compositor can clip commands and the status bar.
Keep modal dialogs fixed in logical units. Apply the last proposed main window size only at the accompanying
`xdg_surface.configure`. A zero dimension lets the client keep its current value. Never draw a partly applied configuration.
Keep the viewport destination in surface coordinates. Derive the buffer size from those coordinates and the current scale.
An independent scale event also requires a new frame. Neither change waits for pointer input.
When the image size changes, retire both old buffers. The compositor can still hold either mapping.

On Windows, opt the host thread into per-monitor DPI awareness for the lifetime
of its windows. Use the actual client pixels for the renderer and the same scale
for layout, glyphs and pointer events. Never stretch a completed frame for DPI.
The system owns the message loop during an interactive resize. Service paint
requests there with the window's saved context. Keep owned dialogs fixed in
logical units and ignore empty client areas during minimization.
Gradients follow the same clip and popup rules as images. Clip writes, not the domain
of interpolation: otherwise each visible region restarts the gradient.

The renderer clips each control. Grow storage on demand and reuse it across passes.
Do not truncate the focus order or clip stack.

The source tree must suffice to build a desktop tool. Dynamic loading of a toolkit breaks that
contract just as linking one does. The optional window adapter uses native Wayland, X11 or
Win32. Display protocols belong under `std:windowing`, independent of system call bindings.
Prefer a configured Wayland socket. Keep an explicit backend choice for reproducible tests.
Present only complete frames. Do not reuse a shared Wayland buffer before its release.
The visualiser and the window adapter share X11 transport.
Keep the adapter outside the widget module so another host can supply its own event loop.

## Input and composition

The host sets one modifier bit set per input. Match a shortcut by exact equality so that
Ctrl+Shift+S cannot also trigger Ctrl+S. Key repeat belongs to editing and navigation, not commands.
An idle window waits for events. A caller can request a periodic tick to display external frames.
Keep the timer independent of painting. With a readiness callback, ask the caller before dispatching a tick.
If the caller has no work, advance the deadline and leave focus, capture and pending paints untouched.
Native input, exposure, resize, a new zoom preference and a refused close can still require a paint.
Without a callback, deliver every periodic tick. Keep the same rule on Wayland, X11 and Win32.
Keep controls in logical coordinates. A fractional zoom rounds the surface size up.
Map the pointer and the displayed pixels through the same inverse transform.

Rows, columns and grids distribute integer remainders without gaps. Resizable splits use pointer
capture. A scroll viewport clips painting and hit testing together. Large lists draw only visible
rows. A modal dialog or context menu owns input until dismissed and restores focus. A tooltip
never takes focus. Menus and tooltips share the surface. A modal dialog has its own native
window, renderer and focus order. Link it to the owner in the window system. Keep servicing
the owner's window while suppressing its input. Closing the child restores the owner's focus.
Some compositors omit window decorations. Paint a contrasting two-pixel frame inside every
modal surface after the controls so it stays visible over a panel of the same color.
Request creation during an input pass. The host owns the child until dismissal or shutdown.

Composite panels such as Build calls and inspection need room for controls even in a small window.
Reserve a track only on overflow. Either track can force the other. Clamp both offsets on resize.
Return the visible clip and the translated layout rectangle in absolute logical pixels.
The caller scopes the clip around its children so painting and hit testing exclude the tracks.
Each track takes wheel input for its axis. Over content, reserve Shift+wheel for horizontal
motion and leave ordinary wheel input to nested tables. A chart that already uses
Shift+wheel for zoom can reserve that gesture. Its tracks still accept the wheel.
Keep the same ellipsis in Source and Build. Count whole graphemes only until the first overflow.
A long file path must never require measuring the entire string to paint a short label.

Tables, trees and folding sections borrow the caller's data and expansion state.
Each table keeps its last positive row capacity with its scroll position. This keeps independent
navigation histories separate, even when they share a control ID. On shrink, move the first row
only enough to keep a previously visible selection in view. Respect a wheel scroll that hid it.
If no row fits, keep the position and capacity. An empty data set clears both and the selection.
The body keeps the table's horizontal bounds even when no rows fit. A table inside a wider
scrolling panel can lie entirely to the left of the window. Never use a coordinate as a presence flag.
Apply the same rule before hit testing, drawing a frozen table or positioning a scrollbar.
Repeating it during the table pass must preserve input from those controls.

Numeric controls
and color pickers report changes like sliders. A multiline editor uses the same grapheme and
selection rules as a field. Grow edit records and history bytes with the document. Discard
redo on a new edit. The application can dedicate an allocator and a byte budget to history.
Count record metadata and saved text against the budget. Zero means no explicit budget.
When growth fails or reaches the budget, reuse storage from the oldest complete records first.
Keep the newest contiguous sequence: if a single edit cannot fit, clear the undo chain and
apply that edit anyway. Reserve document space first so a failed text allocation preserves
the selection and both branches. Release owned storage when the editor closes. Keep partial decimal
and exponent input separate from the last valid value. Parse floats at the destination precision.
Prepare glyphs outside the built-in Latin tables before drawing. Grow the cache with the
distinct characters in the text. Keep the actual bitmap sizes for application fonts.
The cache owns this storage until the caller rebuilds or destroys it.

## Vector icons

Use Material Symbols Filled for legibility at 16 px. Keep the SVG paths from Iconify in the source tree.
The paths use a 24-unit square and quadratic curves. Share the signed-area rasterizer with TrueType so text
and symbols use the same coverage convention. A path is data, not an SVG document: do not
interpret styles, scripts, references or external resources.

Keep icon layout in logical units. Rasterize named symbols at the physical
size and share the window's glyph cache across rows. The atlas supplies
the default physical size directly. A custom mask already has pixel dimensions.
Keep the standard set in a separate
module so applications can choose individual paths or supply a different collection.
An icon button uses the same focus, activation and clipping rules as a text button.
Use icons for actions and disclosure state, not as decoration next to titles.

## Other applications

A panel can show a borrowed BGRA image without knowing where it came from. A cooperating
producer can publish frames in shared memory. The consumer must own a complete frame while
drawing it. Never read an in-progress frame or wait for the producer on the UI thread.
This is not access to arbitrary windows. Native window capture needs a separate source.
