# Build View

The root build program selects the native window with `GUI=true`. The worker runs the
same workspace operation as the build program. It measures load, check and generation
with a monotonic clock. The clock stays outside the data available to pure compile-time code.

The self-build is a native workspace inspector. The overview shows measured compiler
phases on a shared time axis and compares the largest generated procedures. Profile
views group recorded procedure sizes and declaration kinds. The other views expose
the typed report in source order. The inspector does not parse a log.

The window owns navigation and selection. A worker compiles and publishes one
immutable report and prepares the profile counts and procedure ranking. If a
procedure name maps to more than one declaration module, omit its module label.
Rebuilding retires the previous report on the worker. A frame draws only the
visible rows; the report stays valid while a frame uses it.

The native window uses the same controls and software renderer as the headless
capture. Headless mode runs the same build and captures the resulting views without
connecting to a display server.
