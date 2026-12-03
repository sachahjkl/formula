type: Added

**Complete WebSocket close codes and DNS protocol tables**: Add the complete IANA/RFC 6455 `Close_Code` enum and `close_code_is_valid_wire` to `formula:websocket`, and expand `formula:net` with full standard DNS record types (`SOA`, `PTR`, `MX`, `SRV`, `NAPTR`, `OPT`, `DS`, `RRSIG`, `NSEC`, `DNSKEY`, `TLSA`, `SVCB`, `HTTPS`, `CAA`, `ANY`), `Dns_Rcode`, DNS classes, and all RFC 1035/4035 header flags.
