# TLS and application cryptography

The application selects the implementation. A package that fetches a document
must not choose the cryptographic library for every caller. Separate the client,
server, application cryptography and secure random source. An outbound request
never needs server credentials. Plain HTTP does not require a TLS provider.

## TLS

Bind a complete handshake through `Tls_Client` or `Tls_Server`. OpenSSL owns the
protocol, certificate processing and its own random source. Replacing a hash alone
still requires the application to trust the rest of the Formula handshake.
The native engine remains an explicit choice for independent targets such as Modus.
It obtains fresh bytes from `Secure_Random`. Test recordings stay in the simulation layer.

Modus has no system sockets. Its system clock reads uptime. Pass the encrypted
bytes through a `tls.Transport`: a TCP socket or the caller's `io.Read_Writer`.
The Formula client and server run the same protocol over either transport.
An I/O stream transports TLS records only. Never hand it directly to the HTTP
parser. OpenSSL needs a socket and rejects other transports. The owner of a
custom transport supplies its deadlines and keeps its callback state alive
until close. A provider must authenticate the same transport it received.

The Formula client obtains wall time from `clock.Clock` for each handshake.
Supply a trusted Unix time source on Modus. Reject a missing or invalid date.
OpenSSL owns its wall clock. The direct socket API uses host time.

Keep the typed service boundary above the modules that the cold bootstrap imports.
The seed cannot read service declarations. Reuse the same HTTP and WebSocket framing
after a successful handshake. Keep the requested host separate from the resolved IP.
Check the certificate chain and the host before sending application data.
On missing credentials, library errors, short entropy reads or verification errors,
stop the request. Never retry with another provider or send plaintext.
An external session must supply its read, write and close operations together.
Test a failed handshake with a scripted provider. A script can reject a peer
but cannot declare an unauthenticated stream secure.

Use `Secure_Random` for the WebSocket nonce and each client frame mask.
The WebSocket can outlive the binding that opened it. Keep the TLS session and
its allocator in the connection. Use that allocator for frames larger than the
stack buffer, even if the caller changes its context. Ask the current provider
for each mask, including automatic Pong and Close frames. A short fill stops
the exchange. Release the transport even when a final frame cannot be sent.

OpenSSL keeps an error queue on each thread. Clear it before starting a TLS
operation. Classify a nonpositive read or write with `SSL_get_error` on the
same thread. Only `SSL_ERROR_ZERO_RETURN` means a clean close. After a fatal
error, free the session without trying another protocol operation. If the
client requests ALPN, require OpenSSL to install the offer successfully.

On Linux, OpenSSL can write from any handshake, read, write or shutdown call.
Its socket BIO cannot request `MSG_NOSIGNAL`. Block `SIGPIPE` on the calling
thread during that operation and consume the signal before unblocking it.
Preserve an existing block and the application's process-wide signal handlers.
A broken TCP connection must fail the current operation without ending the process.

On macOS, use `SO_NOSIGPIPE` on the socket. The socket module sets it on
connect and accept. Set it before attaching OpenSSL as well, since callers
can supply a descriptor from outside the socket module. Refuse the attachment
if the option fails. Leave the thread and process signal settings alone.
XNU rejects `setsockopt` after a full shutdown. To test `EPIPE` during a
handshake, shut down only the caller's write side. The read side must stay
open so the provider can still set the option.

Open one OpenSSL 3 `libssl` on Apple Silicon. Ask dyld for its dependencies
through that handle so the TLS session and the error queue use the same
`libcrypto`. A bare dylib name can search the working directory. Use the
Homebrew install path by default. Allow an absolute or executable-relative
install path at build time. An explicit path is the only candidate.
Use OpenSSL's configured roots or the caller's store. A PEM bundle does not
reproduce the trust policy of the macOS Keychain.

Opening a library does not establish that it provides TLS. In particular,
`libcrypto` can load successfully without providing any TLS session methods.
Probe availability by creating and releasing a client context. Keep CA loading
and server credentials out of this check. They belong to the requested session.

The caller supplies stable storage for each stream. A live TLS stream owns its
socket. A failed transfer leaves exactly one owner responsible for closing it.
Close sessions before unloading their shared library. A scheduled callback cannot
retain a pointer borrowed from a lexical provider. The application owns the server
credentials and passes them as an operation argument. OpenSSL needs its context
after the operation, so the provider cannot lend it to a session. Bind the server
provider in each HTTP connection fiber. Keep the credentials alive until the last
session closes. A provider rejects credentials for another engine.

Keep the native loopback test in the normal suite. On Linux, dynamic loading
and `std:threads` require pthreads. Run the same test with pthreads in the HTTP
test step to cover both engines. Windows and macOS can use both engines with native threads.
The Nix project check supplies both libraries and requires the hosted tests to run.
Neither library enters the compiler package.

Other programs can send an HTTP request to the loopback port between test clients.
Reject that request at the TLS header. Keep the listener available for the test
client. Never retry a failed client handshake.

Run the same in-memory exchange and cryptography cases in a Modus module.
`module_run` supplies no Modus kernel, thread record or heap. The module owns a
fixed arena and calls the tests directly. This checks the target code and
the provider calls without requiring the hosted test runner or a network.

## Application cryptography

`Crypto` selects the implementation for application operations. Keep TLS and
Minisign 2 independent of this choice. The compiler must still verify releases
without loading a library from the machine that runs the upgrade.

An application can load AWS-LC once and share its function table across calls.
The application selects the file at run time and can handle a missing library
before binding the service. A direct `#foreign` import fixes the symbol names
at build time and requires the shared library at startup. Neither approach
changes how `#provide` selects a service.
Check the AWS-LC API marker and resolve the complete set of operations before use.
Dynamic lookup can return symbols from a dependency or a forwarded export. Ask
`std:sys/dynlib` to check the owning image for each address. This checks API
consistency. The embedder still has to supply a trusted library path.
The loader can support dynamic lookup without supporting this ownership check.
Keep the GNU link map calls specific to Linux. If the platform cannot check
ownership, or if an operation is unavailable, reject the provider.

On Darwin, `dlsym` can follow dependencies and re-exports. Identify the
image containing the address with `dladdr`. Ask dyld for the handle of that
image with `RTLD_NOLOAD` and compare it with the original handle. Release
the extra reference even on a mismatch. This works with images in the dyld
shared cache, which can have no corresponding file on disk. Keep ordinary
dependency lookup available to OpenSSL.

OpenSSL and AWS-LC export some of the same symbol names. Test both in the
same process. Send ciphertext from AWS-LC over HTTPS with OpenSSL. After the
request closes its TLS session, authenticate the returned bytes with AWS-LC.

The Formula provider uses the existing standard modules. Keep the same data
formats, authentication results and buffer ownership for both implementations.
Compare known answers and cross-provider reads.

The caller owns keys, input and output buffers. Generate fresh nonces for application
encryption through the existing `Secure_Random` service. Discard a partial fill.
Do not expose unauthenticated plaintext. A simulated source must be an explicit
binding. A production binding never substitutes a clock, address or sample generator.
