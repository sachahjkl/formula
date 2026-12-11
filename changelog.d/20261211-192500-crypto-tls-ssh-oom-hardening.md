type: Security

**Crypto, TLS, SSH, PE, and vendor hardening**: OpenSSL now requires hostname and IP verification symbols, rejects invalid server names, and prevents hostname checks from being skipped under `SSL_VERIFY_NONE`. Verified TLS connections reject non-positive wall-clock times, TLS/SSH/P-256/P-384 scrub ephemeral and superseded secrets, and SSH, TLS trust stores, COFF object emission, and `std:vendor` now fail closed instead of truncating files or skipping checks on out-of-memory errors.
