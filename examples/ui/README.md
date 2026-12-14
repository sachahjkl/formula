# Signal bench

Run `formula run examples/ui` on Linux or Windows. On Linux, a nonempty `WAYLAND_DISPLAY`
selects native Wayland. Otherwise the window uses X11. Pass `backend = .Wayland` or
`backend = .X11` to `window.run` to select one explicitly. Windows uses Win32.
Pass `scale = 2` to double the pixels without changing layout or pointer coordinates.
The program compiles offline. The executable contains the glyphs it uses.

- Edit the channel name. Choose a waveform or a preset. Adjust a slider with the pointer or arrow keys.
- Use Tab and Shift+Tab to move between controls. Use Space or Enter to activate a control.
- Use Ctrl+Tab to switch between the signal and the type specimen. F1 and F2 select them directly.
- Use Ctrl+R to restore the signal. Use Ctrl+Q to quit. Escape closes an open menu first.

## Start a smaller program

Run `formula init my_app --template ui`. Run `formula run my_app/src`.

`window.run` calls your procedure once per input event and once per repaint. Return `false` to close.
Describe the same controls on each pass. Give each control a stable positive integer ID.
The window keeps the order of up to 256 enabled controls for Tab. Check `state.overflow` for excess controls.

Keep your application values outside the callback. A button returns `true` when activated.
A checkbox, radio button, slider, text field or drop-down returns `true` when its value changes.
Use `ui.Column` and `ui.row` for a vertical form or pass `ui.Rect{left, top, right, bottom}` directly.
The right and bottom edges are exclusive. `ui.shortcut` consumes a matching key once.
Call it after a text field to give the field priority. A shortcut matches the exact set
of modifiers. For example, `ui.shortcut(state, .S, {.Ctrl, .Shift})` excludes Ctrl+S.
The other modifiers are `.Alt` and `.Super`.

## Panels and overlays

Run `formula run examples/inspector`. Drag the divider. Select a row and press End to jump
to the last sample. Right-click the color controls to open the context menu.

- Use `ui.Row` with `ui.column` for horizontal placement. Use `ui.cell` with a zero-based
  column and row in a `ui.Grid`. Keep the position of a `ui.splitter` in pixels.
- If `ui.begin_viewport` succeeds, draw the range from `ui.visible_rows` with `ui.row_bounds`.
  Call `ui.end_viewport` once. The viewport clips drawing and pointer input.
- For a table, reserve one ID for the body and one per header. Draw rows from `view.first`
  up to, but excluding, `view.end`. A header click sets `view.sort_requested`.
  Keep the row order in your model. Use -1 for no selection or no sort.
- Keep each node's expansion flag in your model. Draw its children only when
  `ui.tree_node` or `ui.section` returns true. Use `ui.number_field` for an integer.
  Reserve four consecutive IDs for `ui.color_picker`.
- Draw a tooltip after its target. Draw a modal dialog last. Keep a second `ui.Context`
  for its controls. The dialog closes on Escape or when its callback returns false.
  These overlays share the parent window.

## Icons

Use `ui.icon(state, bounds, .Search)` or `ui.icon_button(state, id, bounds, .Save, "Save")`.
The [icon gallery](../icons/) shows all 96 symbols and how to add a custom SVG path.

## Images from another process

Use `ui.blit(state, bounds, image)` with a borrowed `render.Image`. Supply BGRA8 bytes,
width, height and the row stride in bytes. Zero stride means tightly packed rows.
Choose `.Opaque`, `.Straight` or `.Premultiplied` alpha. Keep the image stable during the call.
The destination rectangle sets the scale. Clipping preserves the sampling origin.

The [frame viewer](../frame_viewer/) requests `refresh_milliseconds = 33` from `window.run`.
On each `.Tick`, it checks for a completed image in shared memory. The default interval
is zero. An idle window then waits for input instead of repainting.

## Text and fonts

Give `ui.Text_Field` a writable UTF-8 buffer. A separate `history` buffer holds up to 16 edits,
limited by its byte capacity. Use `ui.value(&field)` to read the text. Copy it to keep a snapshot.
`ui.text_field` accepts one line. `ui.text_area` accepts multiple lines and scrolls on both axes.
Use Ctrl+Home and Ctrl+End to reach the start and end of the document.

Use Shift to select, Ctrl with the arrows to move by word, and Ctrl+A, C, X, V, Z and Y to
select all, copy, cut, paste, undo and redo. Double-click to select a word.
The X11 clipboard transfers up to 64 KiB of UTF-8.

Controls use IBM Plex Mono. See `specimen` for proportional labels. `#run ui.typeface(plex.SANS)`
and `#run ui.typeface(plex.SERIF)` rasterize the faces at compile time. The compact table covers
printable Latin-1 and selected punctuation. To extend it, call
`ui.glyph_cache_prepare(&cache, plex.MONO, text, entries[:])` before drawing.
Keep the `ui.Glyph_Entry` array alive and assign `state.glyph_cache = &cache`.
Missing graphemes keep their UTF-8 bytes and display as `?`.
For other sizes and code points, use `std:media/font` with the original
[TrueType files and license](../../library/media/font/plex/).

## Use your own host

Keep one `ui.Context` per surface. Call `ui.begin(&state, nil, event)` for each input event.
Call your controls, then `ui.end(&state)`. Read `state.clipboard` before the next pass.
Pass committed UTF-8 as `.Text` and clipboard input as `.Paste`.

To paint, call `ui.begin(&state, &renderer)`, draw the controls and call `ui.end(&state)`.
The renderer borrows your `[4]f32` pixels. Use `render.write_bgra8` for presentation.
