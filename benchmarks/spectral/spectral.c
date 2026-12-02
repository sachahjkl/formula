// The spectral norm of the infinite matrix A(i, j) = 1 / ((i + j)(i + j + 1) / 2 + i + 1),
// cut to N x N: 10 steps of the power method on the product of A by its
// transpose, then sqrt(u.v / v.v).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define N 2000

static double a(int i, int j) {
    int sum = i + j;
    return 1.0 / (sum * (sum + 1) / 2 + i + 1);
}

// out = A in
static void times(const double *in, double *out) {
    for (int i = 0; i < N; i++) {
        double sum = 0;
        for (int j = 0; j < N; j++) sum += a(i, j) * in[j];
        out[i] = sum;
    }
}

// out = transpose(A) in
static void times_transposed(const double *in, double *out) {
    for (int i = 0; i < N; i++) {
        double sum = 0;
        for (int j = 0; j < N; j++) sum += a(j, i) * in[j];
        out[i] = sum;
    }
}

static void times_both(const double *in, double *out, double *work) {
    times(in, work);
    times_transposed(work, out);
}

int main(void) {
    double *u = malloc(N * sizeof(double));
    double *v = malloc(N * sizeof(double));
    double *work = malloc(N * sizeof(double));
    if (u == NULL || v == NULL || work == NULL) return 1;
    for (int i = 0; i < N; i++) u[i] = 1;
    for (int step = 0; step < 10; step++) {
        times_both(u, v, work);
        times_both(v, u, work);
    }
    double uv = 0;
    double vv = 0;
    for (int i = 0; i < N; i++) {
        uv += u[i] * v[i];
        vv += v[i] * v[i];
    }
    printf("%.12f\n", sqrt(uv / vv));
    free(u);
    free(v);
    free(work);
    return 0;
}
