type: Changed

**`formula test` fails a file that states no test**: a file with no `// run:`, `// trap:` or `// error:` line and no `@(test)` procedure checked nothing and passed. It now fails with the reason. A test program finds the compiler that runs it in `FORMULA_TEST_BIN`.
