type: Changed

**`// code: name` in a test file names a procedure only**: the runner never compared the bytes that followed the name, and each list in the tests of the compiler was stale, so the lists are gone; `// code: name` checks that the procedure exists, and a later test will check a property of the code on the output of `formula ir`.
