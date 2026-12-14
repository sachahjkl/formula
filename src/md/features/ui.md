# Small graphical tools

A form, debug menu or inspector needs a keyboard contract more than a scene graph.
Keep application values in ordinary variables. A frame describes the visible controls in tab order.
Stable nonzero IDs survive label changes and conditional rows. No tree, global context or retained
callbacks are needed. A vertical layout can supply rectangles, but explicit rectangles remain useful
for overlays. Use caller storage for the pixels and editable text.

Feed one event per pass in delivery order. A paint pass has no event. A host can process events
without painting by passing a null renderer. Paint only when state changes. Tab uses the previous
pass's enabled controls. Focus, pointer capture and open menus have separate lifetimes. Losing
window focus cancels transient interaction. A popup takes input before underlying controls.
Draw it while the menu labels are alive. Clip later controls around it instead of retaining a
slice into a callback's stack. Dismissal must not activate a control underneath.

Keep committed UTF-8 separate from physical keys. The editor owns byte offsets at grapheme
boundaries. Selection, word movement, deletion and clipboard shortcuts belong to the editor.
The host transports clipboard data. Drawing and hit testing use the same cell advances.
Use IBM Plex Mono for controls and editable cells. Keep Sans and Serif available for prose.
The source distribution contains the original TrueType files and the OFL. No system font lookup
or download can change the result. Rasterize the common glyphs once at compile time with
`std:media/font`. Keep the TrueType sources available to clients that need other sizes or scripts.
Use coverage masks for anti-aliasing. A desaturated blue marks the focused title or control.
Title bars have one-pixel horizontal edges. Tabs have a closed outline even when keyboard
focus moves into the panel. The outline communicates selection independently of focus.
The CPU renderer clips each control. Avoid system calls, font loading and allocation in widgets.

The source tree must suffice to build a desktop tool. Dynamic loading of a toolkit breaks that
contract just as linking one does. The optional window adapter uses the X11 wire protocol over
a local socket or Win32 system calls. The visualiser and the window adapter share X11 transport.
Keep the adapter outside the widget module so another host can supply its own event loop.
