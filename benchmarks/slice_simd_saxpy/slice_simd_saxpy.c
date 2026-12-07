// Element-wise numeric slice ops over large f32 and i32 buffers:
// C reference matching Formula slice_simd_saxpy.fm.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BUFFER_LEN 262151
#define F32_PASSES 160
#define I32_PASSES 160

static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005ULL + 1442695040888963407ULL;
    return (uint32_t)(random_state >> 32);
}

static void saxpy_f32_step(float * __restrict dst, float * __restrict a,
                           const float * __restrict b, int n, float scale, float bias) {
    for (int i = 0; i < n; i++) dst[i] = a[i] + b[i];
    for (int i = 0; i < n; i++) dst[i] *= scale;
    for (int i = 0; i < n; i++) dst[i] += b[i];
    for (int i = 0; i < n; i++) dst[i] += bias;
    for (int i = 0; i < n; i++) a[i] = dst[i] * scale;
}

static void mix_i32_step(int32_t * __restrict dst, int32_t * __restrict a,
                         const int32_t * __restrict b, int n, int32_t factor, int32_t mask) {
    for (int i = 0; i < n; i++) dst[i] = (int32_t)((uint32_t)a[i] + (uint32_t)b[i]);
    for (int i = 0; i < n; i++) dst[i] = (int32_t)((uint32_t)dst[i] * (uint32_t)factor);
    for (int i = 0; i < n; i++) dst[i] = (int32_t)((uint32_t)dst[i] + (uint32_t)b[i]);
    for (int i = 0; i < n; i++) dst[i] ^= mask;
    for (int i = 0; i < n; i++) a[i] = (int32_t)((uint32_t)dst[i] - (uint32_t)b[i]);
}

int main(void) {
    float *fa = (float *)malloc((size_t)BUFFER_LEN * sizeof(float));
    float *fb = (float *)malloc((size_t)BUFFER_LEN * sizeof(float));
    float *fd = (float *)malloc((size_t)BUFFER_LEN * sizeof(float));
    int32_t *ia = (int32_t *)malloc((size_t)BUFFER_LEN * sizeof(int32_t));
    int32_t *ib = (int32_t *)malloc((size_t)BUFFER_LEN * sizeof(int32_t));
    int32_t *id = (int32_t *)malloc((size_t)BUFFER_LEN * sizeof(int32_t));
    if (!fa || !fb || !fd || !ia || !ib || !id) return 1;

    for (int i = 0; i < BUFFER_LEN; i++) {
        fa[i] = (float)((int32_t)(random_next() & 255u) - 128) * 0.25f;
        fb[i] = (float)((int32_t)(random_next() & 127u) - 64) * 0.125f;
        ia[i] = (int32_t)(random_next() & 0xFFFFu);
        ib[i] = (int32_t)(random_next() & 0xFFFFu);
    }

    for (int pass = 0; pass < F32_PASSES; pass++) {
        float bias = (float)((pass & 7) - 3) * 0.0625f;
        saxpy_f32_step(fd, fa, fb, BUFFER_LEN, 0.5f, bias);
    }

    for (int pass = 0; pass < I32_PASSES; pass++) {
        int32_t factor = 3 + (pass & 3) * 2;
        int32_t mask = (int32_t)(0x5A5A1234u ^ (uint32_t)(pass * 0x10101));
        mix_i32_step(id, ia, ib, BUFFER_LEN, factor, mask);
    }

    uint64_t checksum = 14695981039346656037ULL;
    for (int i = 0; i < BUFFER_LEN; i++) {
        uint32_t fbits = 0;
        memcpy(&fbits, &fd[i], sizeof(uint32_t));
        uint64_t ibits = (uint64_t)(uint32_t)id[i];
        checksum = (checksum ^ (uint64_t)fbits ^ (ibits << 32)) * 1099511628211ULL;
    }

    printf("%" PRIu64 "\n", checksum);
    free(id); free(ib); free(ia);
    free(fd); free(fb); free(fa);
    return 0;
}
