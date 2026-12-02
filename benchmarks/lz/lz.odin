// LZ77 matching over SIZE bytes of generated text (words of a vocabulary of
// 4096): a hash of the next 4 bytes finds the last place with the same hash,
// in a window of 65,535 bytes; a match of 4 to 255 bytes gives a pair
// (distance, length), else the byte is a literal. The result is the count of
// literals, the count of matches and a checksum of the tokens.
package lz

import "base:intrinsics"
import "core:fmt"

SIZE :: 32 << 20
VOCABULARY :: 4096
WORD_MAX :: 8
HASH_BITS :: 16
WINDOW :: 65535
MATCH_MIN :: 4
MATCH_MAX :: 255

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
Random :: struct {
	state: u64,
}

random_next :: proc(r: ^Random) -> u32 {
	r.state = r.state * 6364136223846793005 + 1442695040888963407
	return u32(r.state >> 32)
}

hash_at :: proc(data: []u8, at: int) -> u32 {
	word := intrinsics.unaligned_load((^u32)(&data[at]))
	return (word * 2654435761) >> (32 - HASH_BITS)
}

main :: proc() {
	r := Random{42}
	vocabulary: [VOCABULARY][WORD_MAX]u8
	lengths: [VOCABULARY]int
	for w in 0..<VOCABULARY {
		lengths[w] = 2 + int(random_next(&r) % (WORD_MAX - 1))
		for i in 0..<lengths[w] do vocabulary[w][i] = u8('a' + random_next(&r) % 26)
	}
	data := make([dynamic]u8, 0, SIZE)
	defer delete(data)
	for len(data) + WORD_MAX + 1 <= SIZE {
		w := random_next(&r) % VOCABULARY
		append(&data, ..vocabulary[w][:lengths[w]])
		append(&data, ' ')
	}
	size := len(data)

	// The last place of each hash, plus 1: 0 marks no place.
	head := make([]u32, 1 << HASH_BITS)
	defer delete(head)
	literals, matches, checksum: u64
	i := 0
	#no_bounds_check {
		for i + MATCH_MIN <= size {
			h := hash_at(data[:], i)
			candidate := int(head[h])
			head[h] = u32(i + 1)
			length := 0
			if candidate != 0 && i - (candidate - 1) <= WINDOW {
				before := candidate - 1
				limit := min(size - i, MATCH_MAX)
				for length < limit && data[before + length] == data[i + length] do length += 1
			}
			if length >= MATCH_MIN {
				distance := i - (candidate - 1)
				matches += 1
				checksum = checksum * 31 + u64(distance << 8 | length)
				for j := i + 1; j < i + length && j + MATCH_MIN <= size; j += 1 do head[hash_at(data[:], j)] = u32(j + 1)
				i += length
			} else {
				literals += 1
				checksum = checksum * 31 + u64(data[i])
				i += 1
			}
		}
		for ; i < size; i += 1 {
			literals += 1
			checksum = checksum * 31 + u64(data[i])
		}
	}
	fmt.println(literals, matches, checksum)
}
