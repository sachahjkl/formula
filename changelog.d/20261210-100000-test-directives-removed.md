type: Removed

**The comment directives of test files**: `// run:`, `// trap:`, `// error:`, `// fault:`, `// code:` and `// host:` no longer mean anything to `formula test`; each file of `tests/` is a test as code, with `@(test)` procedures, `expect_trap`, error annotations and IR patterns. A file that still holds one fails, with the line of the directive.
