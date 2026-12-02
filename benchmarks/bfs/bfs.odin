// Breadth-first search on a SIDE x SIDE grid where 30% of the cells are walls,
// from each of the four corners: a queue of cell numbers and an array of
// distances. The result is the count of the cells reached and the sum of
// their distances, over the four searches.
package bfs

import "core:fmt"
import "core:slice"

SIDE :: 2048
CELLS :: SIDE * SIDE

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
Random :: struct {
	state: u64,
}

random_next :: proc(r: ^Random) -> u32 {
	r.state = r.state * 6364136223846793005 + 1442695040888963407
	return u32(r.state >> 32)
}

main :: proc() {
	wall := make([]bool, CELLS)
	distance := make([]i32, CELLS)
	queue := make([]u32, CELLS)
	defer delete(wall)
	defer delete(distance)
	defer delete(queue)
	r := Random{42}
	for &w in wall do w = random_next(&r) % 100 < 30
	corners := [4]u32{0, SIDE - 1, CELLS - SIDE, CELLS - 1}
	for corner in corners do wall[corner] = false

	reached, distances: u64
	#no_bounds_check for corner in corners {
		slice.fill(distance, -1)
		head := 0
		tail := 0
		distance[corner] = 0
		queue[tail] = corner
		tail += 1
		for head < tail {
			cell := queue[head]
			head += 1
			x := cell % SIDE
			y := cell / SIDE
			next := distance[cell] + 1
			reached += 1
			distances += u64(distance[cell])
			neighbours: [4]u32
			count := 0
			if y > 0 {
				neighbours[count] = cell - SIDE
				count += 1
			}
			if y < SIDE - 1 {
				neighbours[count] = cell + SIDE
				count += 1
			}
			if x > 0 {
				neighbours[count] = cell - 1
				count += 1
			}
			if x < SIDE - 1 {
				neighbours[count] = cell + 1
				count += 1
			}
			for other in neighbours[:count] {
				if !wall[other] && distance[other] < 0 {
					distance[other] = next
					queue[tail] = other
					tail += 1
				}
			}
		}
	}
	fmt.println(reached, distances)
}
