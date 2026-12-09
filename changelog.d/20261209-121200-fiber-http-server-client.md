type: Added

**Pure-Formula fiber runtime and HTTP/1.1 + WebSocket server**: added `std:threads/fiber` (stackful cooperative fibers with guard-paged stacks, Linux `epoll` / Windows `WSAPoll` readiness polling, and Linux signal + Windows VEH hardware/software fault isolation) and upgraded `std:net/http` with a fiber-backed `Http_Server`, `Router`, RFC 9112 smuggling rejection, URL/query/cookie parsers, redirect-following client, `ws://`/`wss://` WebSocket client and server upgrade, and deterministic wire fuzzer.
