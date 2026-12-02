// The Mandelbrot set on a SIZE x SIZE grid over [-1.5, 0.5] x [-1, 1]: a
// point is in the set when |z| stays at most 2 for 50 steps of z = z * z + c.
// Each row packs 8 points in a byte, the first one in the high bit. The result
// is a checksum of the bytes.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>

#define SIZE 1600
#define STEPS 50

static int inside(double cr, double ci) {
    double zr = 0;
    double zi = 0;
    for (int step = 0; step < STEPS; step++) {
        double zr2 = zr * zr;
        double zi2 = zi * zi;
        if (zr2 + zi2 > 4.0) return 0;
        zi = 2.0 * zr * zi + ci;
        zr = zr2 - zi2 + cr;
    }
    return 1;
}

int main(void) {
    uint64_t checksum = 0;
    for (int y = 0; y < SIZE; y++) {
        double ci = 2.0 * y / SIZE - 1.0;
        for (int x = 0; x < SIZE; x += 8) {
            uint8_t bits = 0;
            for (int bit = 0; bit < 8; bit++) {
                double cr = 2.0 * (x + bit) / SIZE - 1.5;
                bits = (uint8_t)(bits << 1 | inside(cr, ci));
            }
            checksum = checksum * 31 + bits;
        }
    }
    printf("%" PRIu64 "\n", checksum);
    return 0;
}
