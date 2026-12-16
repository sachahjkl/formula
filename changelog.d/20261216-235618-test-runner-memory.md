type: Changed

**Lower memory use in parallel tests.** `formula test` shares parsed syntax across workers and releases compiler memory before it runs each test executable.
