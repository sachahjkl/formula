# Pure-Formula Fibers and HTTP Client/Server

`std:threads/fiber` gives each cooperative fiber a stack and isolates faults in the active fiber.
`std:net/http` uses these fibers to serve HTTP/1.1, TLS 1.3 and WebSocket requests.
The Darwin backend calls libSystem.

## Purpose

- Share the HTTP and WebSocket protocols across Formula and Trame. Let the caller select the TLS implementation.
- Serve thousands of concurrent HTTP/1.1 keep-alive, SSE, TLS 1.3, and WebSocket connections on lightweight guard-paged fiber stacks instead of 2 MiB OS threads.
- Isolate faults on a request stack so the server can reclaim that request and continue serving other clients.

## Apple Silicon

Tower uses the HTTP server for its local agent service. The previous Darwin reactor refused initialization.
The first switch also trapped on arm64. Building the executable cannot detect either failure.
Exercise the scheduler and the HTTP server with real sockets on the target.

- Use the [arm64 context switch](../infrastructure/backends.md#the-arm64-context-switch) on the same thread.
  Keep the initial stack pointer aligned above an inaccessible page. A new fiber enters through the C trampoline.
  Each suspension saves the Formula context register, including changes inside a nested `push_context`.
- Use `kqueue` for one-shot descriptor readiness and an `EVFILT_USER` event to wake a blocked scheduler.
  A timeout retires only its own wait. The scheduler owns its registrations until it removes them or receives the event.
  A readable socket can still contain bytes when the peer closes. Let the read consume them before reporting EOF.
- Install the signal stack for the duration of a run on its calling thread. A server can be destroyed on another thread.
  Recover only from a synchronous fault on the active fiber stack. Resume the saved scheduler through the signal return.
  Preserve the thread's previous alternate stack and process signal dispositions. Reject incompatible handlers.
  Refuse a run when the caller blocks a required fault signal. Leave the caller's mask unchanged.
  Do not resume the scheduler with the temporary mask of another signal handler.
  The application must keep its signal dispositions and the scheduler thread's mask stable during a run.
  The system has no atomic operation to replace a handler only if its address still matches.
  Software failure uses the assertion callback. A faulted stack never returns to the free pool.
- Requesting shutdown wakes the scheduler. Only the serving thread or its owner after join can retire the listener.
  This keeps the accept loop from using a recycled descriptor.
  Bind and serve claim exclusive use of the listener. A second caller must leave the owner's connections intact.
  A stop before the serving thread starts still retires the listener.
  The server retains each connection until normal completion, fault recovery or cancellation.
  A suspended stack cannot run deferred cleanup. Keep header storage in the connection arena before the request mark.
  Give each accepted socket one closing owner, including a failed TLS handshake. Other copies of its handle are borrowed.
  A large WebSocket write can suspend. Keep its temporary storage reachable from the connection until the write completes.
  Repeated writes must not retain a separate buffer for every frame.

## Scheduling and admission

The ready queue owns at most one position per live fiber. Reserve it at spawn, before publishing a stack.
An append-only queue grew at each turn when two fibers yielded to each other. A failed growth stranded a live fiber.
Use a circular queue and give each ready fiber one turn before checking pending I/O and expired deadlines.
Reserve the guard page before rounding the requested stack size. Reject an unrepresentable mapping before allocating it.
Recompute deadlines after an interrupted poll. A permanent polling error stops the scheduler and reports failure.
Retrying that error can spin forever and strand an HTTP listener with live connections.
After a failure the owner can destroy the scheduler and its suspended stacks.
Collect readiness for all registered waits before expiring deadlines, even when the kernel fills an event batch.
Bound each poll by the registrations present at its start. A stream of wake notifications must not starve timers.
Reject an invalid Windows socket before polling so unrelated waits can still progress.
The owner of a descriptor must keep it open until its wait returns or the scheduler stops.
Closing a descriptor can silently remove its kernel registration without notifying an indefinite waiter.

The entry procedure inherits the context of `scheduler_spawn`, including application fields and the logger.
Only the assertion handler changes. A nested context on one stack must not change its peers or the scheduler.

The HTTP accept loop yields between bounded batches. Otherwise a queue of incoming connections can keep the
first connection from running. A lost peer leaves the listener usable.
If the system runs out of descriptors or socket buffers, suspend only the accept fiber before retrying.
Waiting for readability can spin because a connection already waits in the queue.
Existing handlers can finish and release descriptors. Shutdown must interrupt the wait.
A permanent accept failure stops the scheduler so the serving thread can close the listener and release its connections.

## Fiber Design (`std:threads/fiber`)

- **Context switch**: x86-64 `#asm(...)` procedures save and restore callee-saved registers (`rbx`, `rbp`, `r12`–`r15`, `rsp`, `rip` on SysV Linux; plus `rdi`, `rsi`, and `xmm6`–`xmm15` on Win64).
- **Guard-paged stacks**: Linux and Darwin protect the lowest page of a mapping. Windows uses `VirtualProtect` with `PAGE_NOACCESS`.
  The default usable stack size is 64 KiB. Only a clean stack can return to the pool.
- **Software fault isolation**: each running fiber installs a custom `context.assertion_failed` procedure. On `panic`, `assert`, or a failed check of the language (a bound, a division, `u.(T)`, `m.?`, `unreachable()`), it records the message and `Source_Place`, marks the fiber `.Faulted`, and switches directly back to the scheduler context without executing the trailing trap.
- **Hardware fault isolation**:
  - **Linux**: the alternate stack belongs to the calling thread, while all concurrent schedulers share signal dispositions.
    Preserve the original stack and dispositions. Refuse an incompatible handler before running any fiber.
    Recover a synchronous fault only when the interrupted stack belongs to the active fiber.
  - **Windows**: registers a Vectored Exception Handler (`AddVectoredExceptionHandler`) for `EXCEPTION_ACCESS_VIOLATION`, `EXCEPTION_INT_DIVIDE_BY_ZERO`, and `EXCEPTION_STACK_OVERFLOW`. When a fault occurs inside an active fiber, the handler records the fault, rewrites `ContextRecord` registers to the scheduler context, and returns `EXCEPTION_CONTINUE_EXECUTION`.
  - **Darwin**: [the alternate stack and signal return](#apple-silicon) cover memory faults on a running fiber.
- **Reactor**: Linux uses `epoll` and `eventfd2`. Darwin uses `kqueue`. Windows uses `WSAPoll`.
  The scheduler checks deadlines between batches of ready fibers.
  Every waiting socket must participate in the Windows poll. A fixed prefix can leave a ready socket waiting forever.
  Linux must retire the original wait before a descriptor can be reused. Descriptor zero is valid.

## Host names on macOS

HTTPS and WebSocket clients keep the original host for certificate checks.
Only the connection uses the resolved address. Keep IP literals and localhost
local. Ask `getaddrinfo` for other names so the system can apply its search
domains, VPN configuration and per-interface DNS policy. A failure is final.
Retrying a private name on a public resolver can disclose it.

Use the first TCP address in system order that `Ip_Address` can represent.
Skip IPv6 addresses with a scope identifier. Removing the scope can route a
connection to the wrong interface. Copy the address before `freeaddrinfo`.
The system controls the timeout for this blocking call. Run it on a worker.

## HTTP Security & Protocol Invariants (`std:net/http`)

- A response head ends at the blank line. The caller chooses body framing from the headers, request method and status.
- The chunk reader borrows payload bytes from each input. Only a split size or trailer line needs persistent storage. The reader stops at the final blank line so the caller can detect extra bytes.

- **Smuggling rejection (RFC 9112 §6.3)**: reject any request with both `Transfer-Encoding` and `Content-Length`, duplicate differing `Content-Length` values, missing or multiple `Host` headers in HTTP/1.1, obsolete line folding (`obs-fold`), whitespace before `:`, bare CR/LF, NUL/CTL bytes, or chunk-size integer overflow.
- **Bounded resources**: enforce `max_header_bytes`, `max_header_count`, `max_uri_bytes`, `max_body_bytes`, `max_connections`, and separate `read_header_timeout`, `read_body_timeout`, `write_timeout`, and `idle_timeout` deadlines to defeat Slowloris attacks.
- **Per-request arena**: each HTTP request runs with a dedicated arena reset between keep-alive requests so steady-state memory stays flat and faulted fibers leak no request memory.
- **Client**: `Http_Client` adds keep-alive connection pooling, bounded redirect following with cross-origin credential stripping, transparent gzip/deflate decoding, streaming uploads, and RFC 6455 `ws://` / `wss://` WebSocket client connections.

## TLS selection

Keep the wire parser usable during the cold bootstrap. Direct clients choose
`Native_Tls` or an external backend. The [typed services](security_services.md)
can resolve and dial separately, authenticate the original host and then call
`https_request_over` or `wss_upgrade`. Both require an open client TLS stream.
The caller supplies the transport and read deadlines on a target without sockets.
HTTPS borrows the stream for one exchange. A successful client upgrade transfers
it to the WebSocket. A failed upgrade leaves the stream with the caller.
A server WebSocket borrows its transport for the duration of the handler.
Keep frame encoding and buffering in HTTP. Expose one frame at a time to the
typed client. It handles control frames in the caller's scope so it can obtain
a fresh mask without retaining a provider or calling the host generator.

Use the same URL parser for the redirect decision and the next request.
An authority beginning with `//` inherits the scheme and can change the origin.
Compare the scheme, host and effective port. On a new origin, remove the
verification name override, Host, authorization and cookies. Never follow
an HTTPS redirect to HTTP.

One handshake callback serves a listener. The application owns the credentials.
The server must never send plaintext on TLS overload, a handshake failure or a fault.
Set the receive timeout for each HTTP phase and each WebSocket read.
Set the send timeout separately so reads cannot extend it.
If the socket rejects a timeout, stop the operation.
Release live sessions before `server_serve` returns so the caller can then release credentials.

## Borrowed HTTP streams

`http_request_over` borrows a connected `io.Read_Writer` for one HTTP/1.1 exchange.
It accepts only `http://` URLs. The URL gives the request target and Host header.
The caller sets deadlines and closes the stream. This path shares framing, decompression
and limits with the native client. It never dials, performs TLS or retains read-ahead bytes.
The [network example](../../../examples/http_simulation/main.fm) uses a simulated connection.
It exercises the production wire parser without adding a simulation dependency to HTTP.

## Refused Alternatives

- **One OS thread per connection**: 2 MiB default stack per thread exhausts memory under thousands of idle keep-alive/WebSocket clients and lacks clean per-request fault recovery.
- **State-machine callbacks everywhere (stackless coroutines)**: forces handlers, routers, TLS handshakes, and WebSocket loops to split across manual state enums; stackful fibers keep straightforward blocking-style handler code while still multiplexing on `epoll`/`WSAPoll`.
- **Mandatory external libraries**: keep independent builds possible. The entry point can select OpenSSL on a host with a compatible library.
- **HTTP/2 in this pass**: HPACK and binary stream multiplexing add large surface area; HTTP/1.1 + TLS 1.3 + WebSocket covers current needs and is fuzzed thoroughly first.

## Fuzzing Strategy

A deterministic, seedable SplitMix64/Xoshiro fuzzer (`tests/http_fuzz_test.fm` and `formulatool fuzz --http`) exercises:
1. Pure wire parsers (`parse_request`, `parse_response`, `decode_chunked`, `Sse_Parser`, `websocket_decode_frame`, `parse_url`, `query_next`, cookies) with structured mutations, smuggling payloads, truncation, and overflow cases.
2. Live loopback fiber `Http_Server` fault injection: slow-trickle 1-byte reads, half-closed sockets, malformed frames, and handlers triggering `panic`, `assert`, bounds failures, and null-pointer dereferences while concurrent valid clients verify uninterrupted `200 OK` service.
