# Pure-Formula SSHv2 Client (`std:net/ssh`)

## Purpose

Provide a clean-room, zero-C-dependency SSHv2 client in Formula's standard library (`std:net/ssh`) that runs identically on Linux, Windows, and freestanding targets (wire codec + key parsing), supporting `direct-streamlocal@openssh.com` (remote Unix socket tunneling in-process), `direct-tcpip`, and `session` (`exec`).

## Decisions

- **Destination syntax precedes configuration.** Keep the original alias and leave omitted users and ports unset so callers can apply host settings.
  Only an SSH URL can specify a port. In a bare destination, colons belong to an IPv6 literal.
  Borrow both names from the input. Reject percent escapes so decoding cannot introduce a second interpretation of the separators.

- **Modern-only cryptography.** Only `curve25519-sha256` (RFC 8731) for key exchange, `ssh-ed25519` (RFC 8709) for host keys and user public keys, and AEAD ciphers (`chacha20-poly1305@openssh.com` preferred, `aes128-gcm@openssh.com` RFC 5647 fallback). Legacy CBC, CTR+EtM, SHA-1, RSA, and DSA are refused.
- **Strict KEX (`kex-strict-c-v00@openssh.com`).** Prevents CVE-2023-48795 (Terrapin) by rejecting unexpected packets before `SSH_MSG_NEWKEYS` and resetting both sequence numbers to 0 at `NEWKEYS`.
- **Two-layer separation.** `wire.fm` and `keys.fm` import zero OS modules so every RFC 4251/4253/4252/4254 encoder, decoder, cipher, key parser, and `known_hosts` matcher can be unit-tested and fuzzed deterministically without sockets.
- **In-process channel multiplexing.** One `Ssh_Client` owns a single TCP connection and multiplexes multiple `Ssh_Channel` handles (`direct-streamlocal@openssh.com`, `direct-tcpip`, `session`) with per-channel window flow control (`SSH_MSG_CHANNEL_WINDOW_ADJUST`). Callers (such as `ardoise` talking to a remote Rex `/run/rex/server.sock`) need no `ssh` subprocess and no local socket or ephemeral port.
- **Host-key verification.** Supports `Strict`, `Trust_On_First_Use` (default: verifies against `~/.ssh/known_hosts`, appends on first connect, rejects any key mismatch), and custom callback policies.
- **Agent and key file authentication.** Tries the OS SSH agent (`SSH_AUTH_SOCK` Unix socket on Linux, `\\.\pipe\openssh-ssh-agent` named pipe on Windows) and `~/.ssh/id_ed25519` OpenSSH private key files, plus optional password auth.

## Refused Alternatives

- **Binding libssh2 / libssh.** Adds C/OpenSSL runtime dependencies and breaks single-binary portability on Linux and Windows.
- **Spawning system `ssh` as the only transport.** Requires external `ssh` on `PATH`, creates local sockets/ports per host, and adds process startup latency. Applications can still offer system `ssh` as an opt-in fallback for exotic `~/.ssh/config` setups (`ProxyJump`, `ProxyCommand`, FIDO2 `sk-*` keys).
