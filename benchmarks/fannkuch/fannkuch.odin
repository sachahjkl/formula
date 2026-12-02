// Pancake flips over each permutation of N elements: for each one, reverse
// the first p[0] + 1 elements until p[0] is 0, and count the flips. The
// permutations come in the order of the rotations of a counter. The result is
// a checksum (plus the flips of the even permutations, minus those of the odd
// ones) and the greatest count of flips.
package fannkuch

import "core:fmt"

N :: 10

main :: proc() {
	permutation: [N]int
	counter: [N]int
	for i in 0..<N do permutation[i] = i
	checksum := 0
	max_flips := 0
	index := 0
	r := N
	#no_bounds_check for {
		for ; r != 1; r -= 1 do counter[r - 1] = r
		flipped := permutation
		flips := 0
		for first := flipped[0]; first != 0; first = flipped[0] {
			for low, high := 0, first; low < high; low, high = low + 1, high - 1 {
				flipped[low], flipped[high] = flipped[high], flipped[low]
			}
			flips += 1
		}
		max_flips = max(max_flips, flips)
		checksum += index % 2 == 0 ? flips : -flips
		// The next permutation: rotate the first r + 1 elements left by one,
		// until a counter does not wrap.
		for {
			if r == N {
				fmt.println(checksum, max_flips)
				return
			}
			head := permutation[0]
			for i in 0..<r do permutation[i] = permutation[i + 1]
			permutation[r] = head
			counter[r] -= 1
			if counter[r] > 0 do break
			r += 1
		}
		index += 1
	}
}
