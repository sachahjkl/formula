// The product of two random 512x512 matrices of f64 in the order i-k-j. The
// elements are integers from 0 to 15, so the checksum is exact.
package matmul

import "core:fmt"

SIZE :: 512

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
Random :: struct {
	state: u64,
}

random_next :: proc(r: ^Random) -> u32 {
	r.state = r.state * 6364136223846793005 + 1442695040888963407
	return u32(r.state >> 32)
}

multiply :: proc(a, b, c: []f64) {
	#no_bounds_check for i in 0..<SIZE {
		row_c := c[i * SIZE:(i + 1) * SIZE]
		for k in 0..<SIZE {
			a_ik := a[i * SIZE + k]
			row_b := b[k * SIZE:(k + 1) * SIZE]
			for j in 0..<SIZE do row_c[j] += a_ik * row_b[j]
		}
	}
}

main :: proc() {
	a := make([]f64, SIZE * SIZE)
	b := make([]f64, SIZE * SIZE)
	c := make([]f64, SIZE * SIZE)
	defer delete(a)
	defer delete(b)
	defer delete(c)
	r := Random{42}
	for &value in a do value = f64(random_next(&r) >> 28)
	for &value in b do value = f64(random_next(&r) >> 28)
	multiply(a, b, c)
	sum := 0.0
	for value in c do sum += value
	fmt.println(u64(sum))
}
