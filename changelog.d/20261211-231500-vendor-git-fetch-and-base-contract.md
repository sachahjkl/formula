type: Added

**Added `std:net/git`, `std:vendor/fetch`, `formula vendor add|update|sync`, and `BASE_CONTRACT` checking for vendored `std` (steps 4 & 5 of `formula vendor`).** `std:net/git` reads remote Git references over smart HTTP (`info/refs`, pkt-lines, peeled tags, semver `newest_tag`); `std:vendor/fetch` downloads and unpacks `.tar.gz` archives into `vendor/` while verifying MODTREEC v3 hashes; `base:runtime.BASE_CONTRACT` and `library/base_contract.fm` check compiler/stdlib compatibility for vendored `std`.
