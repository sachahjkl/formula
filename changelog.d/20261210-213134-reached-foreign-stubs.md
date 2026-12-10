type: Changed

**An image holds a stub only for each foreign procedure that it reaches**: a Windows executable and the image of a build program held one for each foreign declaration. `src/driver` for Windows is 1,536 bytes smaller, `compiler.procedure_count` and `compiler.procedure_is_foreign` of a build program no longer count a foreign procedure that nothing reaches, and a `pe.Binding` of such a declaration writes nothing where `pe.write` and `pe.write_windows` refused it.
