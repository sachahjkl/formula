type: Added

**Reuse complete arithmetic test runs.** On Linux amd64, use `formula test --reuse-results --cache always` for closed integer suites.
Tests can update private integers and call arithmetic helpers directly. A filter or an unproved call forces execution.
Both checks still run. The terminal and JSON report executed and reused tests per mode. Use `--cache verify` to force execution.
