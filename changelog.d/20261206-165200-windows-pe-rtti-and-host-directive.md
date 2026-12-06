type: Fixed

**Windows PE32+ reflection descriptors and `// host: linux` test directives**: `workspace_img.fm` now emits compiler RTTI descriptors (`reflect.__compiler_type_infos`) for PE32+ executables that import Windows DLLs (enabling `std:reflect`, `std:format`, `std:log`, and `std:testing` on Windows), and `formula test` now honors `// host: linux` by typechecking against the Linux target while skipping native execution on Windows hosts.
