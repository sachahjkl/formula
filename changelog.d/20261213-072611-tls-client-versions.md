type: Changed

**TLS version selection.** Set `Client_State.versions` to `.Tls_1_3_Only`, `.Tls_1_2_Only` or `.Both` before sending the first ClientHello. It replaces `max_version`.
