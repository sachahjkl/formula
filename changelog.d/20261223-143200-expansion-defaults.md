type: Fixed

**Defaults in `#expand`.** Omitted arguments follow the usual rules for `any`, `or_return` and dependency cycles. Each expansion runs a default's `#run` only if it uses that default.
