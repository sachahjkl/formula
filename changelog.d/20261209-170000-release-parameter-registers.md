type: Fixed

**Lost parameters in release mode**: when a procedure copied an aggregate parameter before it read a later parameter, release mode could give both parameters one register and lose the first. ChaCha20 in `std:crypto/chacha20poly1305` gave a wrong keystream through this once its procedures took the optimising path.
