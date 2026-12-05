type: Added

**Standard library Wave 15**: added baseline JPEG decoding (`image.jpeg_decode`, `image.jpeg_decode_header`), UAX #29 grapheme cluster iteration (`utf8.decode_grapheme_iterator_make`, `utf8.decode_grapheme_iterate`, `utf8.grapheme_count`), `rune`-overloaded `unicode` predicates/case maps and `utf8.encode_rune`, `sync.cond_wait_with_timeout`, `crypto.rand_bytes`, `collections.array_alloc_shrink` target capacity, `strings.repeat_alloc`, `os.error_string`, `hash.fnv64a`, `posix.nfds_t`/`access`/`sigaltstack`, and overloaded `linux.syscall`.
