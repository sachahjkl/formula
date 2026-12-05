type: Added

**Zero-tool Trusting-Trust bootstrap seed chain for Linux and Windows:** Add `bootstrap/seed/` implementing a W^X `hex0 -> hex2 -> m0 -> fm0` chain for both Linux ELF64 (decodable with POSIX `sh`/`awk`) and Windows PE32+ (decodable with built-in `certutil -decodehex` or PowerShell, separate RX `.text` and R `.rdata` sections, `kernel32.dll` imports only), with byte-identical self-reproduction and a closed-loop Formula-0 rebuild of Stage 0 `hex0`.
