// The Mandelbrot set on a SIZE x SIZE grid over [-1.5, 0.5] x [-1, 1]: a
// point is in the set when |z| stays at most 2 for 50 steps of z = z * z + c.
// Each row packs 8 points in a byte, the first one in the high bit. The result
// is a checksum of the bytes.
package mandelbrot

import "core:fmt"

SIZE :: 1600
STEPS :: 50

inside :: proc(cr, ci: f64) -> bool {
	zr := 0.0
	zi := 0.0
	for _ in 0..<STEPS {
		zr2 := zr * zr
		zi2 := zi * zi
		if zr2 + zi2 > 4.0 do return false
		zi = 2.0 * zr * zi + ci
		zr = zr2 - zi2 + cr
	}
	return true
}

main :: proc() {
	checksum: u64
	for y in 0..<SIZE {
		ci := 2.0 * f64(y) / SIZE - 1.0
		for x := 0; x < SIZE; x += 8 {
			bits: u8
			for bit in 0..<8 {
				cr := 2.0 * f64(x + bit) / SIZE - 1.5
				bits = bits << 1 | u8(inside(cr, ci))
			}
			checksum = checksum * 31 + u64(bits)
		}
	}
	fmt.println(checksum)
}
