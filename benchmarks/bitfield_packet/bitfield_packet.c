// 64-bit bitfield + big-endian network header parsing and packing:
// C reference matching Formula bitfield_packet.fm.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PACKET_COUNT 262144
#define PACKET_STRIDE 24
#define PASS_COUNT 16

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

static inline uint16_t read_u16be(const uint8_t *p) {
    uint16_t v;
    memcpy(&v, p, 2);
    return __builtin_bswap16(v);
}

static inline uint32_t read_u32be(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return __builtin_bswap32(v);
}

static inline uint64_t read_u64be(const uint8_t *p) {
    uint64_t v;
    memcpy(&v, p, 8);
    return __builtin_bswap64(v);
}

static inline void write_u16be(uint8_t *p, uint16_t v) {
    v = __builtin_bswap16(v);
    memcpy(p, &v, 2);
}

static inline void write_u32be(uint8_t *p, uint32_t v) {
    v = __builtin_bswap32(v);
    memcpy(p, &v, 4);
}

static inline void write_u64be(uint8_t *p, uint64_t v) {
    v = __builtin_bswap64(v);
    memcpy(p, &v, 8);
}

static uint64_t process_packets(uint8_t *wire, uint32_t pass) {
    uint64_t acc = 0;
    for (int i = 0; i < PACKET_COUNT; i++) {
        uint8_t *p = wire + (size_t)i * PACKET_STRIDE;
        uint16_t src_port = read_u16be(p + 0);
        uint16_t dst_port = read_u16be(p + 2);
        uint32_t seq_num  = read_u32be(p + 4);
        uint32_t ack_num  = read_u32be(p + 8);
        uint32_t hdr_hash = read_u32be(p + 12);
        uint64_t meta     = read_u64be(p + 16);

        uint32_t flow = (uint32_t)(meta & 0xFFFFFULL);
        uint8_t class_id = (uint8_t)((meta >> 20) & 0x3FULL);
        int32_t prio = (int32_t)((int64_t)(meta << 34) >> 60); // signed 4-bit at bit 26..29
        int urgent = (int)((meta >> 30) & 1ULL);
        int ecn = (int)((meta >> 31) & 1ULL);
        uint32_t sdelta = (uint32_t)((meta >> 32) & 0x3FFFULL);
        uint32_t plen = (uint32_t)((meta >> 46) & 0xFFFULL);
        uint32_t flags = (uint32_t)((meta >> 58) & 0x3FULL);

        uint32_t new_seq = seq_num + sdelta + plen + pass;
        uint32_t new_ack = ack_num ^ (flow << 4) ^ (uint32_t)src_port;
        if (urgent) new_ack += (uint32_t)dst_port;
        if (ecn) prio -= 1; else prio += 1;

        uint32_t new_sdelta = (sdelta + 17u) & 0x3FFFu;
        uint32_t new_flags = (flags ^ (uint32_t)class_id ^ pass) & 0x3Fu;
        uint64_t new_urgent = ((new_seq & 7u) == 0u) ? 1ULL : 0ULL;
        uint64_t new_ecn = ((new_ack & 3u) == 1u) ? 1ULL : 0ULL;

        meta = (meta & ~(0xFULL << 26)) | (((uint64_t)(uint32_t)prio & 0xFULL) << 26);
        meta = (meta & ~(0x3FFFULL << 32)) | ((uint64_t)new_sdelta << 32);
        meta = (meta & ~(0x3FULL << 58)) | ((uint64_t)new_flags << 58);
        meta = (meta & ~(1ULL << 30)) | (new_urgent << 30);
        meta = (meta & ~(1ULL << 31)) | (new_ecn << 31);

        uint32_t new_hash = (hdr_hash * 2654435761u) ^ new_seq ^ new_ack ^ flow;
        uint16_t new_src = (uint16_t)((src_port + 1u) & 0xFFFFu);
        uint16_t new_dst = (uint16_t)((dst_port ^ new_flags) & 0xFFFFu);

        write_u16be(p + 0, new_src);
        write_u16be(p + 2, new_dst);
        write_u32be(p + 4, new_seq);
        write_u32be(p + 8, new_ack);
        write_u32be(p + 12, new_hash);
        write_u64be(p + 16, meta);

        int32_t stored_prio = (int32_t)((int64_t)(meta << 34) >> 60);
        acc = (acc + (uint64_t)new_hash + (uint64_t)(uint32_t)(stored_prio + 16)) ^ ((uint64_t)new_sdelta << 20);
    }
    return acc;
}

int main(void) {
    uint8_t *wire = (uint8_t *)malloc((size_t)PACKET_COUNT * PACKET_STRIDE);
    if (!wire) return 1;

    for (int i = 0; i < PACKET_COUNT; i++) {
        uint8_t *p = wire + (size_t)i * PACKET_STRIDE;
        uint32_t w0 = random_next();
        uint32_t w1 = random_next();
        uint32_t w2 = random_next();
        uint32_t w3 = random_next();

        uint64_t meta = 0;
        meta |= (uint64_t)(w0 & 0xFFFFFu);
        meta |= (uint64_t)((w0 >> 20) & 0x3Fu) << 20;
        meta |= (uint64_t)((uint32_t)((int32_t)((w0 >> 26) & 0xFu) - 8) & 0xFu) << 26;
        meta |= (uint64_t)((w0 >> 30) & 1u) << 30;
        meta |= (uint64_t)((w0 >> 31) & 1u) << 31;
        meta |= (uint64_t)(w1 & 0x3FFFu) << 32;
        meta |= (uint64_t)((w1 >> 14) & 0xFFFu) << 46;
        meta |= (uint64_t)((w1 >> 26) & 0x3Fu) << 58;

        write_u16be(p + 0, (uint16_t)(w2 & 0xFFFFu));
        write_u16be(p + 2, (uint16_t)(w2 >> 16));
        write_u32be(p + 4, w3);
        write_u32be(p + 8, w2 ^ w3);
        write_u32be(p + 12, w0 ^ w1);
        write_u64be(p + 16, meta);
    }

    uint64_t total = 14695981039346656037ULL;
    for (uint32_t pass = 0; pass < PASS_COUNT; pass++) {
        total = (total ^ process_packets(wire, pass)) * 1099511628211ULL;
    }

    for (size_t i = 0; i < (size_t)PACKET_COUNT * PACKET_STRIDE; i += 8) {
        total = (total ^ read_u64be(wire + i)) * 1099511628211ULL;
    }

    printf("%" PRIu64 "\n", total);
    free(wire);
    return 0;
}
