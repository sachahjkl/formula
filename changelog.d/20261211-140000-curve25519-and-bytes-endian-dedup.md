type: Added

**Shared Curve25519 field arithmetic in `std:crypto`.** Exported constant-time `Fe25519` field operations (`fe25519_*`) in `std:crypto` (`library/crypto/fe25519.fm`), shared by `std:crypto/ed25519` and `std:crypto/x25519`, and replaced duplicate endianness helpers across `std:crypto/*`, `std:compress/zstd`, `std:net/*`, and `std:media/image/*` with `std:bytes`.
