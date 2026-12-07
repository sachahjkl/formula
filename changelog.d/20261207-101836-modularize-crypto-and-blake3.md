type: Changed

**Modular cryptography and BLAKE3 packages**: `std:crypto` now provides only secure memory wiping, constant-time primitives, and operating-system randomness. Individual algorithms now live in single-algorithm modules (`std:crypto/sha256`, `std:crypto/sha512`, `std:crypto/hmac`, `std:crypto/hkdf`, `std:crypto/chacha20poly1305`, `std:crypto/aes`, `std:crypto/x25519`, `std:crypto/ed25519`, `std:crypto/slh_dsa`, `std:crypto/minisign2`, `std:crypto/legacy/sha1`, `std:crypto/legacy/md5`, and `std:hash/blake3`), while `std:hash` keeps non-cryptographic hashes.
