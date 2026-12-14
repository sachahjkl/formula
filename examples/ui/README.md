# Signal bench

Run `formula run examples/ui` on a Windows desktop or an X11 display. Xwayland also works.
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
Call it after a text field to give the field priority.

## Text and fonts

Give `ui.Text_Field` a writable UTF-8 buffer. A separate `history` buffer of the same size enables
one undo and redo. Use `ui.value(&field)` to read the current line. Copy it to keep a snapshot.
The field rejects multiline input and edits that exceed its capacity.

Use Shift to select, Ctrl with the arrows to move by word, and Ctrl+A, C, X, V, Z and Y to
select all, copy, cut, paste, undo and redo. Double-click to select a word.
The X11 clipboard transfers up to 64 KiB of UTF-8.

Controls use IBM Plex Mono. See `specimen` for proportional labels. `#run ui.typeface(plex.SANS)`
and `#run ui.typeface(plex.SERIF)` rasterize the faces at compile time. The compact table covers
printable Latin-1 and selected punctuation. Other graphemes keep their UTF-8 bytes and display as `?`.
For other sizes and code points, use `std:media/font` with the original
[TrueType files and license](../../library/media/font/plex/).

## Use your own host

Keep one `ui.Context` per surface. Call `ui.begin(&state, nil, event)` for each input event.
Call your controls, then `ui.end(&state)`. Read `state.clipboard` before the next pass.
Pass committed UTF-8 as `.Text` and clipboard input as `.Paste`.

To paint, call `ui.begin(&state, &renderer)`, draw the controls and call `ui.end(&state)`.
The renderer borrows your `[4]f32` pixels. Use `render.write_bgra8` for presentation.
