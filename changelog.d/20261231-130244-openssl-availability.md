type: Fixed

**Reject an incompatible OpenSSL library.** `openssl.available()` now checks that the library can initialize a TLS client. A library that loads but lacks the required TLS functions returns `false`.
