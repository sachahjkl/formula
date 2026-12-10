type: Changed

**`formula build --target windows` refuses an import that kernel32.dll does not export**: the program imports each foreign procedure from kernel32.dll, so a procedure of another DLL gave a program that Windows refused to start and that Wine started. The build now stops with an error at the declaration, which names the procedure.
