// Structure-of-Arrays entity physics and pairwise repulsion pass with
// generational handle indirection: stresses induction variables, LICM,
// and bounds checks.
#include <inttypes.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define ENTITY_COUNT 65536
#define TICK_COUNT 160

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

typedef struct {
    uint32_t index;
    uint32_t generation;
} Entity_Handle;

typedef struct {
    double *position_x;
    double *position_y;
    double *velocity_x;
    double *velocity_y;
    double *radius;
    uint32_t *generations;
    Entity_Handle *targets;
    int count;
} World;

static uint64_t step_physics(World *world, int tick) {
    int count = world->count;
    double *pos_x = world->position_x;
    double *pos_y = world->position_y;
    double *vel_x = world->velocity_x;
    double *vel_y = world->velocity_y;
    const double *radii = world->radius;
    const uint32_t *generations = world->generations;
    const Entity_Handle *targets = world->targets;
    uint64_t collisions = 0;
    double dt = 0.016;
    double damping = 0.995;
    double bound = 100.0;
    double tick_bias = (double)(tick & 7) * 0.001;

    for (int index = 0; index < count; index++) {
        Entity_Handle handle = targets[index];
        int target_index = (int)handle.index;
        if (target_index < count && generations[target_index] == handle.generation) {
            double delta_x = pos_x[index] - pos_x[target_index];
            double delta_y = pos_y[index] - pos_y[target_index];
            double dist_sq = delta_x * delta_x + delta_y * delta_y;
            double min_dist = radii[index] + radii[target_index];
            if (dist_sq < min_dist * min_dist && dist_sq > 0.0001) {
                double inv_dist = 1.0 / sqrt(dist_sq);
                double impulse = (min_dist - dist_sq * inv_dist) * 0.25;
                vel_x[index] += delta_x * inv_dist * impulse;
                vel_y[index] += delta_y * inv_dist * impulse;
                collisions++;
            }
        }

        double next_vx = vel_x[index] * damping + tick_bias;
        double next_vy = vel_y[index] * damping - 0.02;
        double next_px = pos_x[index] + next_vx * dt;
        double next_py = pos_y[index] + next_vy * dt;

        if (next_px < -bound) {
            next_px = -bound;
            next_vx = -next_vx * 0.8;
        } else if (next_px > bound) {
            next_px = bound;
            next_vx = -next_vx * 0.8;
        }
        if (next_py < -bound) {
            next_py = -bound;
            next_vy = -next_vy * 0.8;
        } else if (next_py > bound) {
            next_py = bound;
            next_vy = -next_vy * 0.8;
        }

        vel_x[index] = next_vx;
        vel_y[index] = next_vy;
        pos_x[index] = next_px;
        pos_y[index] = next_py;
    }
    return collisions;
}

int main(void) {
    World world;
    world.count = ENTITY_COUNT;
    world.position_x = (double *)malloc(ENTITY_COUNT * sizeof(double));
    world.position_y = (double *)malloc(ENTITY_COUNT * sizeof(double));
    world.velocity_x = (double *)malloc(ENTITY_COUNT * sizeof(double));
    world.velocity_y = (double *)malloc(ENTITY_COUNT * sizeof(double));
    world.radius = (double *)malloc(ENTITY_COUNT * sizeof(double));
    world.generations = (uint32_t *)malloc(ENTITY_COUNT * sizeof(uint32_t));
    world.targets = (Entity_Handle *)malloc(ENTITY_COUNT * sizeof(Entity_Handle));
    if (!world.position_x || !world.position_y || !world.velocity_x || !world.velocity_y ||
        !world.radius || !world.generations || !world.targets) {
        return 1;
    }
    for (int index = 0; index < ENTITY_COUNT; index++) {
        world.position_x[index] = (double)((int32_t)(random_next() & 1023u) - 512) * 0.125;
        world.position_y[index] = (double)((int32_t)(random_next() & 1023u) - 512) * 0.125;
        world.velocity_x[index] = (double)((int32_t)(random_next() & 255u) - 128) * 0.0625;
        world.velocity_y[index] = (double)((int32_t)(random_next() & 255u) - 128) * 0.0625;
        world.radius[index] = 1.0 + (double)(random_next() & 15u) * 0.25;
        world.generations[index] = ((uint32_t)index & 7u) + 1u;
    }
    for (int index = 0; index < ENTITY_COUNT; index++) {
        uint32_t target = random_next() & (ENTITY_COUNT - 1u);
        uint32_t gen = world.generations[target];
        if ((index & 7) == 0) gen += 1;
        world.targets[index].index = target;
        world.targets[index].generation = gen;
    }

    uint64_t total_collisions = 0;
    for (int tick = 0; tick < TICK_COUNT; tick++) {
        total_collisions += step_physics(&world, tick);
    }

    uint64_t checksum = total_collisions;
    for (int index = 0; index < ENTITY_COUNT; index++) {
        uint64_t qx = (uint64_t)(int64_t)(world.position_x[index] * 1000.0);
        uint64_t qy = (uint64_t)(int64_t)(world.position_y[index] * 1000.0);
        checksum = (checksum * 1099511628211ULL) ^ qx ^ (qy << 13);
    }
    printf("%" PRIu64 "\n", checksum);
    free(world.targets);
    free(world.generations);
    free(world.radius);
    free(world.velocity_y);
    free(world.velocity_x);
    free(world.position_y);
    free(world.position_x);
    return 0;
}
