# Signal bench

Run `formula run examples/ui` on Linux or Windows. On Linux, a nonempty `WAYLAND_DISPLAY`
selects native Wayland. Otherwise the window uses X11. Pass `backend = .Wayland` or
`backend = .X11` to `window.run` to select one explicitly. Windows uses Win32.
Pass `scale = 1.5` for 150% zoom. Layout and pointer events use logical coordinates.
The program compiles offline. The executable contains the glyphs it uses.

- Edit the channel name. Choose a waveform or a preset. Adjust a slider with the pointer or arrow keys.
- Use Tab and Shift+Tab to move between controls. Use Space or Enter to activate a control.
- Use Ctrl+Tab to switch between the signal and the type specimen. F1 and F2 select them directly.
- Use Ctrl+R to restore the signal. Use Ctrl+Q to quit. Escape closes an open menu first.

## Choose a render driver

The window system and the render driver are separate choices. Software is the default.
On x86-64, the software renderer selects SSE2, AVX2 or AVX-512 at runtime.
For parallel software rendering, import `std:render/tiles` and pass `driver = tiles.driver(4)` to `window.run`.
The budget includes the calling thread. The driver reuses the other threads across frames.
On Linux, import `std:render/vulkan` and pass `driver = vulkan.driver()` to `window.run`.
On Windows, import `std:render/d3d12` and pass `driver = d3d12.driver()`.
An unavailable driver makes `window.run` return false. Modal windows use the same driver.

At scale 1, Vulkan presents directly to X11 through XCB. Direct3D 12 presents to Win32 through DXGI.
Wayland and scaled windows read the frame back before presentation.
On Linux, Formula writes the dynamic executable directly. The Nix package supplies
the Vulkan loader and XCB. The system supplies the graphics driver.

Run `formula run tests/gpu` to compare three frames with software on a machine with a compatible driver.
Build `tests/gpu` and pass `inspector` to the executable to open the palette inspector with that driver.
The shaders ship precompiled. To rebuild them, run `./build/formulatool shaders <shokado-prefix>`.

## Start a smaller program

Run `formula init my_app --template ui`. Run `formula run my_app/src`.

`window.run` calls your procedure once per input event and once per repaint. Return `false` to close.
Describe the same controls on each pass. Give each control a stable positive integer ID.
The window grows the Tab order and clip stack as needed. Check `state.error` for allocation failures.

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
  `ui.tree_node` or `ui.section` returns true.
  Reserve four consecutive IDs for `ui.color_picker`.
- Draw a tooltip after its target. To open a separate native dialog, call
  `window.modal(state, "Restore", 320, 90, reset_dialog)` in response to an input event.
  The host keeps painting the owner but sends input to the dialog. Return false from
  `reset_dialog` to dismiss it. An unhandled Escape also dismisses it.
  Press Ctrl+R in the inspector to try it.

Use `ui.number_field(state, id, bounds, &field, &value)` with a persistent `ui.Number_Field`.
The value can be a signed or unsigned integer through 64 bits, an `f32` or an `f64`.
Try `0,375` or `3.75e-1` in the Opacity field. Enter or loss of focus commits a valid draft.
Escape cancels it. Call `ui.number_field_destroy(&field)` when the field goes out of use.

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

Start with an empty `ui.Text_Field` or lend it a writable UTF-8 buffer. Text and undo history
grow as you edit. Read the current text with `ui.value(&field)`. Copy it to keep a snapshot.
Call `ui.text_field_reset(&field)` to clear text and history while keeping the storage.
Call `ui.text_field_destroy(&field)` to release owned storage. The initial buffer stays yours.

To budget undo and redo together, set `history_limit_bytes` before the first edit.
For example, `field := ui.Text_Field{history_limit_bytes = 64 * 1024}` reserves at most
64 KiB for records and saved text. Zero allows growth without a preset limit.
To isolate the history from document storage, set `field.history_allocator` to a separate allocator.
Keep that allocator alive until you destroy the field.

When storage fills or the allocator refuses growth, the editor reuses the oldest records first.
If one change cannot fit, the editor applies it and clears history. If the document itself
cannot grow, the editor preserves the text, selection and history. Check `field.error`.

`ui.text_field` accepts one line. `ui.text_area` accepts multiple lines and scrolls on both axes.
Use Ctrl+Home and Ctrl+End to reach the start and end of the document.

Use Shift to select, Ctrl with the arrows to move by word, and Ctrl+A, C, X, V, Z and Y to
select all, copy, cut, paste, undo and redo. Double-click to select a word.

Controls use Selawik (`&ui.sans`). Set `state.face = &ui.mono` for Cascadia Mono
or `state.face = &ui.serif` for Literata. Dialogs inherit their owner's face.
Pass the same face and cache to `ui.text_width(text, state.face, state.glyph_cache)`.
The default lowercase x measures 8 pixels. Baselines are 19 pixels apart.
For another size, import `std:media/font/bundled` and prepare a face before drawing:

```formula
heading: ui.Typeface = #run ui.typeface(bundled.SANS, x_height = 12, line_height = 28)
```

Changing the line height alone does not resize the letters. Use `ui.line_height(state.face)`
to size rows. For a runtime font, call `ui.typeface_prepare` with its TrueType bytes.
Check the result and call `ui.typeface_destroy` with the same allocator after use.
The compact table covers
printable Latin-1 and selected punctuation. To extend it, call
`ui.glyph_cache_prepare(&cache, bundled.SANS, text, typeface = &heading)` before drawing.
Assign `state.glyph_cache = &cache`. When no window uses the cache, call
`ui.glyph_cache_destroy(&cache)`.
Missing graphemes keep their UTF-8 bytes and display as `?`.
For other sizes and code points, use `std:media/font` with the original
[TrueType files and licenses](../../library/media/font/bundled/).

## Use your own host

Keep one `ui.Context` per surface. Call `ui.begin(&state, nil, event)` for each input event.
When the surface closes, call `ui.destroy(&state)`. With `window.run`, the host does this for you.
Call your controls, then `ui.end(&state)`. Read `state.clipboard` before the next pass.
Pass committed UTF-8 as `.Text` and clipboard input as `.Paste`.

To paint, call `ui.begin(&state, &renderer)`, draw the controls and call `ui.end(&state)`.
For software, lend the renderer your `[4]f32` pixels. For a device, pass both `driver` and
`backend = driver.backend` to `render.init`. Call `render.destroy` after the last frame.
Use `render.write_bgra8` for readback or `render.attach` and `render.present` for native presentation.
