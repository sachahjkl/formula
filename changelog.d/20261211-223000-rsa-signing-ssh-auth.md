type: Added

**RSA signing and SSH RSA authentication**: `std:crypto/rsa` now supports freestanding RSASSA-PKCS1-v1_5 and RSASSA-PSS signing up to 4096 bits with constant-time Montgomery exponentiation, CRT acceleration, Bellcore fault checking, and PKCS#1 DER private key parsing. `std:net/ssh` now parses OpenSSH v1 and legacy PKCS#1 RSA private keys, authenticates with RFC 8332 `rsa-sha2-512` and `rsa-sha2-256` signatures (from files, memory, or `ssh-agent`), and honours `IdentitiesOnly` in `~/.ssh/config` and `Client_Options`.
