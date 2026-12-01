// Sorts 5,000,000 random u32 with a quicksort (median of three, insertion
// sort below 16 elements), then prints a checksum of the sorted array.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define COUNT 5000000
#define SMALL 16

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
static uint64_t random_state = 42;

static uint32_t random_next(void) {
    random_state = random_state * 6364136223846793005u + 1442695040888963407u;
    return (uint32_t)(random_state >> 32);
}

static void insertion_sort(uint32_t *a, long low, long high) {
    for (long i = low + 1; i <= high; i++) {
        uint32_t value = a[i];
        long j = i - 1;
        while (j >= low && a[j] > value) {
            a[j + 1] = a[j];
            j--;
        }
        a[j + 1] = value;
    }
}

static void swap(uint32_t *a, long i, long j) {
    uint32_t t = a[i];
    a[i] = a[j];
    a[j] = t;
}

// Sorts a[low..high]: recursion into the smaller part, a loop on the larger.
static void quick_sort(uint32_t *a, long low, long high) {
    while (high - low > SMALL) {
        long middle = low + (high - low) / 2;
        if (a[middle] < a[low]) swap(a, middle, low);
        if (a[high] < a[low]) swap(a, high, low);
        if (a[high] < a[middle]) swap(a, high, middle);
        uint32_t pivot = a[middle];
        long i = low;
        long j = high;
        while (i <= j) {
            while (a[i] < pivot) i++;
            while (a[j] > pivot) j--;
            if (i <= j) {
                swap(a, i, j);
                i++;
                j--;
            }
        }
        if (j - low < high - i) {
            quick_sort(a, low, j);
            low = i;
        } else {
            quick_sort(a, i, high);
            high = j;
        }
    }
    insertion_sort(a, low, high);
}

int main(void) {
    uint32_t *a = malloc(COUNT * sizeof *a);
    if (a == NULL) return 1;
    for (long i = 0; i < COUNT; i++) a[i] = random_next();
    quick_sort(a, 0, COUNT - 1);
    uint64_t checksum = 0;
    for (long i = 0; i < COUNT; i++) checksum = checksum * 31 + a[i];
    printf("%" PRIu64 "\n", checksum);
    free(a);
    return 0;
}
