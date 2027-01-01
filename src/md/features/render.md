# Offscreen rendering

The first comparison with Trame isolates its software rasterizer from scheduling, window ownership,
and graphics drivers. Software is a backend in its own right. Reject a missing or mismatched driver. Never
substitute a different backend for an explicit choice.

## Device boundary

The Vulkan binding keeps C size_t unsigned in both structures and allocation callbacks.
Layout checks alone miss signedness because int and size_t occupy the same space on amd64.
Convert Formula slice lengths at the driver boundary. Keep shader stage masks separate
from bit indices: VK_SHADER_STAGE_ALL covers bits 0 through 30 and excludes bit 31.

Follow Trame's split between the frame and the driver. Import drivers explicitly so a
software program needs neither a loader nor a GPU SDK. Select the driver once per renderer.
Keep the software rasterizer immediate: it needs no command copy and callers can inspect pixels.
GPU draws append clipped quads in painter order. Copy borrowed masks and images before
returning to the caller. A clear starts a new frame and discards earlier commands.
Accumulate allocation failures and report them at submission, never submit a partial frame.

`std:render/device` owns the command layout shared by the recorder and the tile driver.
The three GPU drivers use its vertex count and draw limit. Each command covers two triangles.
Reject a draw before touching the device if the vertex count overflows or any command record is truncated.
An empty draw needs only the clear color. The recorder owns the validity of the payload offsets.
Keep the shader and the frame tests independent of the host constants. A changed offset must
fail a comparison even when the recorder and the tile driver agree on the wrong layout.

Each successful Direct3D 12 device creation gives the driver one COM reference, even when
two renderers share the same adapter. Release that reference after the child objects on
both initialization failure and normal shutdown. Otherwise each open retains the device.

DXGI exposes adapter capabilities as masks. Formula bit sets name the bit positions,
so the SDK mask 0x04 maps to position 2. Check each mask against the SDK separately:
a round trip through the same declaration hides a shifted capability.

Use the Windows LPCWSTR type for optional shared resource names in DXGI and Direct3D.
A pointer to a signed integer has the same width but rejects the UTF-16 strings that
the Windows bindings supply. Check the call signature as well as the method offset.

Check both forms of a Direct3D identifier against the SDK. A correct binary GUID can
hide a truncated string because COM calls only use the binary representation.
Each interface uses the same pair of names. The UUID suffix denotes a pointer for
QueryInterface. The UUID_STRING suffix denotes the text used in diagnostics.

Use the DirectX headers that define the byte-offset views to check the entire enclosing
union. Both offset and size are 64-bit byte counts. A narrow size also moves the stride,
counter and flags, even for small views. Root descriptors use SDK masks starting at bit
one, independently of the adjacent descriptor range flags.

Use the pinned DirectX-Headers revision for version-dependent enumeration limits.
Old end markers can become real subobject or diagnostic identifiers. Do not infer
runtime feature support from a numeric limit. Query wave matrix support through
OPTIONS9 because the SDK assigns no feature query to slot 38.

One Bento source produces the Vulkan SPIR-V, Direct3D 12 DXIL and Metal AIR entry points offline.
Submit a single ordered draw with six vertices per quad, no vertex buffer, one packed
storage buffer and premultiplied source-over blending. Keep resources until completion.
Use BGRA8 for readback, not the software float frame. Native presentation can bypass
readback when the host and driver share a surface. Test clipping, alpha, gradients,
images and masks against the same software scene with a byte tolerance for target rounding.
The GPU rounds to BGRA8 after each draw. Software rounds once on readback. A tolerance of two
channel levels covers this scene's clear and at most two translucent draws at a pixel.
It does not bound the accumulated error of a longer stack of translucent layers.
Use one [pixel comparison](../../../tests/data/render_scene/scene.fm) for the tile and GPU drivers.
The reference draws immediately. The other driver must copy the inputs and replay them twice at different row strides.
Compare opaque samples exactly, including images whose visible area is one pixel at the edge of a large rectangle.
Clip an opaque image on all sides and force both axes to use tables. Verify all four colors and the untouched border.
Run it in the tile suite, the Metal executable and `tests/gpu` on Vulkan and Direct3D 12.

Prefer host-cached coherent memory for Vulkan readback. The CPU reads every byte of the
frame. The first coherent memory type can favor writes and make those reads expensive.
Keep the upload buffer independent. A device without cached coherent memory can still
provide readback through coherent memory.

## Vulkan presentation under Xvfb

Debug and release run concurrently on one screen. GetImage leaves obscured window pixels
undefined. Move both windows away from the shared map position and each other before
attaching XCB. GetGeometry on the owning connection confirms the move and size.

Vulkan readback draws to a separate target. QueuePresentKHR can return before X11 shows
the frame. Read the actual window until both rows match the last frame or the deadline
expires. Only the last frame has 56 red pixels followed by eight blue pixels.

## X11 window size

The requested size is only the initial size. A window manager can resize an owner while its modal child has focus.
Route ConfigureNotify by the configured window ID, independently of the input target.
Keep the newest valid pixel size per window. A move alone needs no new frame.

Coalesce size changes until the next paint. Recreate the renderer and its buffers before layout and reattach a direct surface.
Present the same dimensions that the renderer used. An exposure or input event cannot correct a stale frame size.
For example, shrinking a 1200 × 800 window to 760 × 480 must move the right and bottom edges into view.

Reject an invalid initial size and ignore invalid notifications. PutImage uses signed 16-bit pixel coordinates.
The last pixel must fit on each axis. A display resolution gives no useful bound on the area of a window.
Compute the pixel count from the requested dimensions. Check each buffer's byte count against the allocator's integer range.
Release the old frame before allocation. If allocation fails, release partial buffers and stop the host before drawing.

## The first frame

Keep the software kernels on interleaved RGBA. Four vector accesses cover a batch of
4, 8 or 16 pixels without transposing the frame. Select the widest supported batch
that fits the row. Process remaining pixels individually. Keep the arithmetic in
the scalar helpers at the baseline level too: implicit FMA changes rounding.
Preserve the order of the floating-point operations, including division by 255 for
coverage. A zero sample skips the store even when the destination contains a NaN.
Clipped tile draws can pass premultiplied colors directly to the same kernels.

`render.init(Config{backend = .Software, width = w, height = h, pixels = frame})` returns a
`Renderer` and an `Error`. The caller lends the first w × h elements of a row-major `[][4]f32`.
Initialization validates positive dimensions and capacity without overflowing and leaves the pixels
untouched. The caller must keep the slice alive and clear it before drawing unless it already holds
valid premultiplied RGBA. No operation allocates, frees, or retains an output buffer. No teardown
is needed. The caller chooses the execution thread and synchronizes access.

`clear` replaces the frame. `fill_rectangle` composites a solid color over a half-open
`Rect{left, top, right, bottom}` in integer pixels from the top left. Clip before computing offsets.
Opaque fills replace pixels without reading the destination. Transparent fills do no work.
Empty or reversed rectangles do nothing. Both operations accept straight RGBA `[4]f32` in sRGB
values. Clamp finite input channels to [0, 1]. Blend in these values, as in Trame's sRGB CPU stage:
multiply source RGB by source alpha, then add destination RGBA times one minus source alpha.

`write_bgra8` writes premultiplied BGRA bytes to a separate caller slice. The optional
`stride_bytes` defaults to zero for tight packing. A nonzero stride must hold a full row.
Validate the storage once for the full rectangle before assigning any tiles. A check inside a worker
can fail after another tile has written pixels. Use the same `std:render/device` calculation for
image inputs, immediate readback and all four drivers. Divide before multiplying to keep the size in range.
Leave padding untouched and require only the visible bytes of the last row. Round
each clamped channel with `u8(value * 255 + 0.5)`. Reject short output before writing. Leave spare
capacity untouched. The byte order is explicit and independent of alignment.

The encoder reuses a converted pixel through a run of identical colors. Compare the bits
of each batch with the repeated pixel. Different representations of zero can miss the
cache but must give the same bytes. An odd stride can change alignment between rows.
Convert NaN channels to zero before packing.

## Image blits

A source describes a borrowed BGRA8 byte slice, dimensions, stride and alpha convention.
Validate storage before writes. Scale by nearest-neighbor sampling in the original destination
rectangle, then clip to the target. A clipped viewport must not stretch the visible portion.
The caller keeps source and destination storage separate.

Select the same source pixel on every backend. Two signed bounds can round to the same `f32`
on opposite sides of a sample boundary. Keep floating-point interpolation for gradients only.
For masks and images, start each axis at the first visible integer coordinate. Retain the
offset from the original origin and the original extent. An unscaled axis only needs addition.
For a scaled axis, the shader divides the integer center numerator by the extent.

Check the largest visible numerator before narrowing it. If the numerator or extent exceeds
`u32`, store the exact source index for each visible coordinate on that axis after the pixels.
An extent of zero selects this table. It cannot describe a valid draw. Store offsets relative
to the image data so that repeated submission only relocates the payload once.
The table uses space proportional to one visible axis, even for an image with extreme signed bounds.
This keeps the shader independent of optional wide integer support. The software tiles keep their
original signed bounds and share the sample calculation with the table writer.

## Coverage masks

The renderer accepts a row-major 8-bit coverage mask and a straight color. Multiply premultiplied
color and alpha by coverage before composition. The source rectangle places the full mask.
Intersect it with the frame and a caller clip without shifting the source. Validate the mask
before any write. This keeps the renderer independent of font formats.

## Why these boundaries

`std:media/canvas` stores packed RGB. It loses alpha and rounds between draws. `std:media/image`
holds RGBA8 for codecs. `std:media/color` composites in linear light. None is the premultiplied
floating-point frame that Trame's CPU stage and paint operations share. Keep font rasterization in
`std:media/font` and presentation in the application. Test the arithmetic before adding paths,
glyphs, color conversion, or driver resources.

For comparison, clear a 3 × 2 frame to transparent black. Draw red at alpha 0.5 over
[-1, 2) × [0, 2), then blue at alpha 0.5 over [1, 4) × [1, 3). The overlap must be
BGRA (128, 0, 64, 191). Compare all 24 bytes, including the transparent corner.

## Shader generation and validation

Pin Shokado 0.1.1-alpha by source hash. Build it outside the Formula bootstrap.
On a tracked checkout, use `nix build .#shokado --no-link --print-out-paths` to get its prefix.
Pass that prefix to `./build/formulatool shaders` to regenerate the six renderer shaders.

The vertex entry point reads its storage buffer through a DXIL unordered access view (UAV).
Match the DXIL validator rule: set shader flag bit 16 when a vertex entry point declares a UAV.
The same flag maps to feature bit `0x0004` in the `SFI0` container part.
Fragment and compute entry points do not require this flag. Patch the generator so
the metadata and container checksums come from the normal emission path.

The Nix `shaders` check runs the same command and compares all six files byte for byte.
It validates both DXIL files with `dxv` and both SPIR-V files against Vulkan 1.3.
