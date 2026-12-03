type: Added

**Modern HTTP additions in `formula:http` (`QUERY`, complete IANA status registry, SSE, `ETag`, `Range`)**: Add the `QUERY` method (with `method_is_safe`, `method_is_idempotent`, `method_is_cacheable`), the complete 62-code IANA HTTP Status Code Registry (`102`, `103 Early Hints`, `206`, `402 Payment Required`, `418`, `422 Unprocessable Content`, `425`, `451`, `511`, etc.), Server-Sent Events formatting (`write_sse_event`), conditional `etag_matches`, and `parse_byte_range`.
