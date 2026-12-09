type: Added

**Pure-Formula SSHv2 client (`std:net/ssh`) and DNS search-domain/`/etc/hosts` resolution**: added a clean-room, zero-C-dependency SSHv2 client supporting `curve25519-sha256`, strict KEX, `ssh-ed25519` host-key verification (`known_hosts`), `chacha20-poly1305@openssh.com` / `aes128-gcm@openssh.com` AEAD, OpenSSH key files and OS SSH agents (Ed25519 and RSA-SHA2-512), `~/.ssh/config`, and multiplexed `direct-streamlocal@openssh.com`, `direct-tcpip`, and `session` channels. Also added `/etc/hosts` and `/etc/resolv.conf` `search` domain resolution to `std:net/http` `resolve_host`.
