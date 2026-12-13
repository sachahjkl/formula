type: Changed

**TLS server certificates**: `std:net/tls` checks subject alternative names, DNS and IP name constraints, and extended key usage. A trust store can exclude certificates issued after a root's distrust date.
