# Graphical compilation visualiser

## Purpose

A graphical program in Formula that displays the compilation of a multi-module Formula workspace in a native window, driven by `compiler.message_next`. It shows phases, modules, declaration units, code-generation sizes, and live events while running a concurrent interactive graphical animation alongside the compilation timeline.

## Design

- **Pure compile-time observation, zero determinism loss.** Compile-time `#run` code in Formula runs inside the deterministic SSA interpreter and never opens sockets, windows, or clocks ([metaprogramming.md](metaprogramming.md), "Determinism"). Instead, `examples/visualiser/build.fm` drives a real multi-module target workspace with `compiler.workspace_begin` and `compiler.message_next`, records every deterministic event (modules, declarations via `declaration_module`/`declaration_name`/`declaration_kind`, typecheck rounds, `code_add` synthesis at `Typechecked_All`, generated procedure byte sizes via `procedure_count`/`procedure_name`/`procedure_size`, and section sizes), injects that trace into the visualiser workspace, and emits native graphical executables for both Linux and Windows.
- **One shared pure-Formula 2D framebuffer (`formula:canvas`).** `library/canvas/canvas.fm` draws into a 32-bit `0x00RRGGBB` pixel surface with clipping, primitives, and a 5x7 ASCII bitmap font. Both X11 24-bit `ZPixmap` and Windows 32-bit top-down `BI_RGB` DIBs accept this pixel layout directly with zero conversion.
- **Two dependency-free native window hosts.**
  - **Linux (`examples/visualiser/host_linux.fm`)**: speaks raw X11 over a Unix domain socket (`/tmp/.X11-unix/X<N>`) through `formula:linux`, reading `DISPLAY` and `XAUTHORITY` (MIT-MAGIC-COOKIE-1) from `/proc/self/environ`, sending `CreateWindow`, `CreateGC`, `MapWindow`, and striped `PutImage` requests, and polling X11 keyboard and pointer events. Zero Xlib, zero C library, zero external linker.
  - **Windows (`examples/visualiser/host_windows.fm`)**: imports `user32.dll` and `gdi32.dll` directly through `formula:windows` and `formula:pe`, registers a `proc "win64"` window class, pumps `PeekMessageW`, and presents the framebuffer via `StretchDIBits`. Zero MSVC, zero MinGW, zero external linker.
- **Artificial slow mode and interactive concurrent demo.** `--define SLOW_MS=<ms>` (default `45`) paces each compilation event so a person can watch phases, modules, units, and code injection unfold in real time, with keyboard controls (`Space` pause, `R` replay, `+`/`-` adjust delay, `Esc` quit). An interactive orbital wave canvas runs concurrently at 60 FPS inside the same window, spawning colored pulse rings on each compilation event and reacting to pointer movement and clicks.
- **Deterministic headless verification.** `--define HEADLESS=1 --define SLOW_MS=0` runs the full event state machine and framebuffer renderer without opening any OS window, checks invariants across every compilation phase and pixel checksums, and exits `0`. Automated test suites always run with `HEADLESS=1` so no window opens on the desktop.

## Refused forms

- **Opening a window or sleeping inside `#run`.** Violates Formula's byte-for-byte determinism invariant across threads, hosts, and Modus build recipes.
- **Linking Xlib, SDL, or GLFW.** Formula builds native Linux and Windows executables with zero external C toolchain or linker; raw X11 over `AF_UNIX` and Win32 `StretchDIBits` keep the entire stack pure Formula.
