// Sorts 5,000,000 random u32 with a quicksort (median of three, insertion
// sort below 16 elements), then prints a checksum of the sorted array.
package sort

import "core:fmt"

COUNT :: 5_000_000
SMALL :: 16

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
Random :: struct {
	state: u64,
}

random_next :: proc(r: ^Random) -> u32 {
	r.state = r.state * 6364136223846793005 + 1442695040888963407
	return u32(r.state >> 32)
}

insertion_sort :: proc(a: []u32, low, high: int) {
	#no_bounds_check for i in low + 1..=high {
		value := a[i]
		j := i - 1
		for j >= low && a[j] > value {
			a[j + 1] = a[j]
			j -= 1
		}
		a[j + 1] = value
	}
}

// Sorts a[low..=high]. It recurses into the smaller part and loops on the
// larger one, so the stack stays below log2(COUNT) frames.
quick_sort :: proc(a: []u32, low_start, high_start: int) {
	low := low_start
	high := high_start
	#no_bounds_check for high - low > SMALL {
		middle := low + (high - low) / 2
		if a[middle] < a[low] {
			t := a[middle]
			a[middle] = a[low]
			a[low] = t
		}
		if a[high] < a[low] {
			t := a[high]
			a[high] = a[low]
			a[low] = t
		}
		if a[high] < a[middle] {
			t := a[high]
			a[high] = a[middle]
			a[middle] = t
		}
		pivot := a[middle]
		i := low
		j := high
		for i <= j {
			for a[i] < pivot do i += 1
			for a[j] > pivot do j -= 1
			if i <= j {
				t := a[i]
				a[i] = a[j]
				a[j] = t
				i += 1
				j -= 1
			}
		}
		if j - low < high - i {
			quick_sort(a, low, j)
			low = i
		} else {
			quick_sort(a, i, high)
			high = j
		}
	}
	insertion_sort(a, low, high)
}

main :: proc() {
	a := make([]u32, COUNT)
	defer delete(a)
	r := Random{42}
	for &value in a do value = random_next(&r)
	quick_sort(a, 0, COUNT - 1)
	checksum: u64
	for value in a do checksum = checksum * 31 + u64(value)
	fmt.println(checksum)
}
