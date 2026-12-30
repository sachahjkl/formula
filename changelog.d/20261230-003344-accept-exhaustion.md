type: Fixed

**HTTP service under resource pressure.** The server keeps existing connections open while it waits for descriptors or socket buffers.
`socket.tcp_accept_nonblocking` reports `.Resource_Exhausted` so callers can delay the next attempt.
