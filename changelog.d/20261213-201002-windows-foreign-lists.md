type: Fixed

**Resolve Windows imports from ordered library lists.** A `#foreign` block can import procedures from several DLLs. Formula uses the first listed library known to export each name. If no export list confirms the name, Formula uses the first library. This keeps `CreateDXGIFactory2` in `dxgi.dll` when the declaration also lists User32 and GDI32.
