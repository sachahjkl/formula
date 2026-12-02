// Counts the ways to put N queens on an N x N board with no two on one row,
// column or diagonal: a depth-first search with one call for each row, and
// the taken columns and diagonals as bit masks.
package nqueens

import "core:fmt"

N :: 14

// columns, left and right hold the columns that a queen above takes, in this
// row, by its column and by its two diagonals.
solve :: proc(columns, left, right, all: u32) -> u64 {
	if columns == all do return 1
	count: u64
	free := all & ~(columns | left | right)
	for free != 0 {
		bit := free & -free
		free ~= bit
		count += solve(columns | bit, (left | bit) << 1, (right | bit) >> 1, all)
	}
	return count
}

main :: proc() {
	fmt.println(solve(0, 0, 0, (1 << N) - 1))
}
