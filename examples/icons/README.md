# Vector icons

Run `formula run examples/icons`. Select a symbol to see its Iconify name and a 48 px preview.
The diamond on the tint button comes from the application.

The [catalog](../../library/media/icons/icons.fm) contains 96 Google Material Symbols Filled
from Iconify. The sources include the [attribution](../../library/media/icons/NOTICE.txt)
and [Apache 2.0 license](../../library/media/icons/LICENSE.txt). Keep them with redistributions.

## Standard icons

The compiler prepares the 16 px masks once. The UI centers each mask in the supplied
rectangle. A button without a label draws just the icon.

```formula
ui.icon(state, bounds, .Search)
if ui.icon_button(state, 1, save_bounds, .Save, "Save") do save()
ui.paint_icon(state, warning_bounds, icons.get(.Warning), ui.rgb(0xe4c078))
```

For another size, allocate a square byte buffer. Before drawing, call
`icons.prepare(.Search, pixels[:], size, allocator)`. If preparation succeeds,
pass `icons.Mask{pixels[:], size}` to `ui.paint_icon` or `ui.mask_button`.
Keep the buffer alive while the UI reads it. To use the original SVG path data,
call `icons.path(.Search)`. Each path uses a 24 by 24 view box.

## Application icons

Import `std:media/vector` and `std:media/icons`. Supply the filled path's SVG
`d` attribute and the side length of its square view box. Prepare the mask before
`window.run`, on a worker, or at compile time:

```formula
diamond :: proc() -> [24 * 24]u8 {
    pixels: [24 * 24]u8
    assert(vector.rasterize_path("M12 2L22 12 12 22 2 12Z", 24, pixels[:], 24))
    return pixels
}

mark: [24 * 24]u8 = #run diamond()
```

In the draw callback, call `ui.mask_button(state, 2, bounds, {mark[:], 24}, "Tint")`.
The mask also accepts square 8-bit coverage from a TrueType glyph.

The path reader accepts absolute and relative M, L, H, V, Q, T and Z commands.
It closes open contours and uses nonzero winding. It rejects unsupported commands.
It does not read XML, strokes, transforms, arcs or cubic curves.
For icons from another set, use filled paths with the supported commands.
