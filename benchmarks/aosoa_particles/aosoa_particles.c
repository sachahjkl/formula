// AoSoA[8] + SoA particle integrator with cold metadata separation:
// C reference matching Formula aosoa_particles.fm.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TILE_COUNT 16384
#define PARTICLE_COUNT (TILE_COUNT * 8)
#define SOA_COUNT 131079
#define STEP_COUNT 180

typedef struct __attribute__((aligned(64))) {
    float x[8];
    float y[8];
    float vx[8];
    float vy[8];
} Tile;

typedef struct {
    float inv_mass;
    uint32_t bounce_count;
    uint64_t name_hash;
    uint32_t spawn_tick;
    uint32_t debug_flags;
} Particle_Meta;

typedef struct {
    float x[SOA_COUNT];
    float y[SOA_COUNT];
    float vx[SOA_COUNT];
    float vy[SOA_COUNT];
} Particle_Soa;

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

__attribute__((cold, noinline))
static uint64_t record_anomaly(Particle_Meta *meta, uint32_t tick) {
    meta->bounce_count += 1;
    return meta->name_hash ^ (uint64_t)meta->spawn_tick ^ (uint64_t)tick;
}

static void step_aosoa(Tile * __restrict tiles, const float * __restrict forces_x,
                       const float * __restrict forces_y, float dt, float gravity) {
    const float damp = 0.0625f;
    for (int ti = 0; ti < TILE_COUNT; ti++) {
        Tile *t = &tiles[ti];
        int base = ti * 8;
        for (int lane = 0; lane < 8; lane++) {
            float vx = t->vx[lane];
            float vy = t->vy[lane];
            float px = t->x[lane];
            float py = t->y[lane];
            float fx = forces_x[base + lane];
            float fy = forces_y[base + lane];

            vx = vx - vx * damp + fx * dt;
            vy = vy - vy * damp + (fy + gravity) * dt;
            px = px + vx * dt;
            py = py + vy * dt;

            t->vx[lane] = vx;
            t->vy[lane] = vy;
            t->x[lane] = px;
            t->y[lane] = py;
        }
    }
}

static void step_soa(Particle_Soa * __restrict ps, float dt, float gravity) {
    const float damp = 0.0625f;
    for (int i = 0; i < SOA_COUNT; i++) {
        ps->vx[i] = ps->vx[i] - ps->vx[i] * damp;
        ps->vy[i] = ps->vy[i] - ps->vy[i] * damp + gravity * dt;
        ps->x[i] += ps->vx[i] * dt;
        ps->y[i] += ps->vy[i] * dt;
    }
}

int main(void) {
    Tile *tiles = (Tile *)aligned_alloc(64, (size_t)TILE_COUNT * sizeof(Tile));
    float *forces_x = (float *)malloc((size_t)PARTICLE_COUNT * sizeof(float));
    float *forces_y = (float *)malloc((size_t)PARTICLE_COUNT * sizeof(float));
    Particle_Meta *metas = (Particle_Meta *)malloc((size_t)PARTICLE_COUNT * sizeof(Particle_Meta));
    Particle_Soa *soa = (Particle_Soa *)malloc(sizeof(Particle_Soa));
    if (!tiles || !forces_x || !forces_y || !metas || !soa) return 1;

    for (int i = 0; i < PARTICLE_COUNT; i++) {
        int ti = i >> 3;
        int lane = i & 7;
        float px = (float)((int32_t)(random_next() & 511u) - 256) * 0.125f;
        float py = (float)((int32_t)(random_next() & 511u) - 256) * 0.125f;
        float vx = (float)((int32_t)(random_next() & 127u) - 64) * 0.0625f;
        float vy = (float)((int32_t)(random_next() & 127u) - 64) * 0.0625f;
        tiles[ti].x[lane] = px;
        tiles[ti].y[lane] = py;
        tiles[ti].vx[lane] = vx;
        tiles[ti].vy[lane] = vy;
        forces_x[i] = (float)((int32_t)(random_next() & 31u) - 16) * 0.0625f;
        forces_y[i] = (float)((int32_t)(random_next() & 31u) - 16) * 0.0625f;
        metas[i].name_hash = (uint64_t)i * 0x9E3779B97F4A7C15ULL;
        metas[i].spawn_tick = (uint32_t)(i & 255);
        metas[i].debug_flags = (uint32_t)((i >> 8) & 15);
        metas[i].inv_mass = 1.0f;
        metas[i].bounce_count = 0;
        soa->x[i] = px;
        soa->y[i] = py;
        soa->vx[i] = vx;
        soa->vy[i] = vy;
    }
    for (int i = PARTICLE_COUNT; i < SOA_COUNT; i++) {
        soa->x[i] = (float)(i & 63) * 0.25f;
        soa->y[i] = (float)(i & 31) * -0.25f;
        soa->vx[i] = 0.5f;
        soa->vy[i] = -0.25f;
    }

    const float dt = 0.0625f;
    const float gravity = -0.25f;
    uint64_t anomaly_hash = 0;

    for (int tick = 0; tick < STEP_COUNT; tick++) {
        step_aosoa(tiles, forces_x, forces_y, dt, gravity);
        step_soa(soa, dt, gravity);

        int probe = (tick * 997) & (PARTICLE_COUNT - 1);
        if (__builtin_expect(tiles[probe >> 3].x[probe & 7] > 10000.0f, 0)) {
            anomaly_hash ^= record_anomaly(&metas[probe], (uint32_t)tick);
        }
    }

    uint64_t checksum = 14695981039346656037ULL ^ anomaly_hash;
    for (int ti = 0; ti < TILE_COUNT; ti++) {
        for (int lane = 0; lane < 8; lane++) {
            uint32_t bx = 0, by = 0;
            memcpy(&bx, &tiles[ti].x[lane], 4);
            memcpy(&by, &tiles[ti].y[lane], 4);
            checksum = (checksum ^ (uint64_t)bx ^ ((uint64_t)by << 32)) * 1099511628211ULL;
        }
    }
    for (int i = 0; i < SOA_COUNT; i++) {
        uint32_t sx = 0, sy = 0;
        memcpy(&sx, &soa->x[i], 4);
        memcpy(&sy, &soa->y[i], 4);
        checksum = (checksum ^ (uint64_t)sx ^ ((uint64_t)sy << 17)) * 1099511628211ULL;
    }

    printf("%" PRIu64 "\n", checksum);
    free(soa); free(metas); free(forces_y); free(forces_x); free(tiles);
    return 0;
}
