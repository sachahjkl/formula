// The spectral norm of the infinite matrix A(i, j) = 1 / ((i + j)(i + j + 1) / 2 + i + 1),
// cut to N x N: 10 steps of the power method on the product of A by its
// transpose, then sqrt(u.v / v.v).
package spectral

import "core:fmt"
import "core:math"

N :: 2000

a :: proc(i, j: int) -> f64 {
	sum := i + j
	return 1.0 / f64(sum * (sum + 1) / 2 + i + 1)
}

// output = A input
times :: proc(input, output: []f64) {
	#no_bounds_check for i in 0..<N {
		sum := 0.0
		for j in 0..<N do sum += a(i, j) * input[j]
		output[i] = sum
	}
}

// output = transpose(A) input
times_transposed :: proc(input, output: []f64) {
	#no_bounds_check for i in 0..<N {
		sum := 0.0
		for j in 0..<N do sum += a(j, i) * input[j]
		output[i] = sum
	}
}

times_both :: proc(input, output, work: []f64) {
	times(input, work)
	times_transposed(work, output)
}

main :: proc() {
	u := make([]f64, N)
	v := make([]f64, N)
	work := make([]f64, N)
	defer delete(u)
	defer delete(v)
	defer delete(work)
	for &x in u do x = 1
	for _ in 0..<10 {
		times_both(u, v, work)
		times_both(v, u, work)
	}
	uv := 0.0
	vv := 0.0
	for i in 0..<N {
		uv += u[i] * v[i]
		vv += v[i] * v[i]
	}
	fmt.printfln("%.12f", math.sqrt(uv / vv))
}
