// Pancake flips over each permutation of N elements: for each one, reverse
// the first p[0] + 1 elements until p[0] is 0, and count the flips. The
// permutations come in the order of the rotations of a counter. The result is
// a checksum (plus the flips of the even permutations, minus those of the odd
// ones) and the greatest count of flips.
#include <stdio.h>
#include <string.h>

#define N 10

int main(void) {
    int permutation[N];
    int flipped[N];
    int counter[N];
    for (int i = 0; i < N; i++) permutation[i] = i;
    int checksum = 0;
    int max_flips = 0;
    int index = 0;
    int r = N;
    for (;;) {
        for (; r != 1; r--) counter[r - 1] = r;
        memcpy(flipped, permutation, sizeof(permutation));
        int flips = 0;
        for (int first = flipped[0]; first != 0; first = flipped[0]) {
            for (int low = 0, high = first; low < high; low++, high--) {
                int t = flipped[low];
                flipped[low] = flipped[high];
                flipped[high] = t;
            }
            flips++;
        }
        if (flips > max_flips) max_flips = flips;
        checksum += index % 2 == 0 ? flips : -flips;
        // The next permutation: rotate the first r + 1 elements left by one,
        // until a counter does not wrap.
        for (;;) {
            if (r == N) {
                printf("%d %d\n", checksum, max_flips);
                return 0;
            }
            int head = permutation[0];
            for (int i = 0; i < r; i++) permutation[i] = permutation[i + 1];
            permutation[r] = head;
            counter[r]--;
            if (counter[r] > 0) break;
            r++;
        }
        index++;
    }
}
