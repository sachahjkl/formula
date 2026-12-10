// A tokenizer and a string search over SIZE bytes of generated text: words
// of 1 to 10 lowercase letters from a vocabulary of 1024, between spaces and
// newlines. One pass counts the lines and the words and sums the FNV-1a hash
// of each word; a second pass counts the places of a pattern. The result is
// the four counts.
package words

import "core:fmt"

SIZE :: 32 << 20
VOCABULARY :: 1024
WORD_MAX :: 10
PATTERN :: "es t"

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
	r := Random{42}
	vocabulary: [VOCABULARY][WORD_MAX]u8
	lengths: [VOCABULARY]int
	for w in 0..<VOCABULARY {
		lengths[w] = 1 + int(random_next(&r) % WORD_MAX)
		for i in 0..<lengths[w] do vocabulary[w][i] = u8('a' + random_next(&r) % 26)
	}
	text := make([dynamic]u8, 0, SIZE)
	defer delete(text)
	for len(text) + WORD_MAX + 1 <= SIZE {
		w := random_next(&r) % VOCABULARY
		append(&text, ..vocabulary[w][:lengths[w]])
		append(&text, random_next(&r) % 12 == 0 ? '\n' : ' ')
	}

	lines, words, hashes, hash: u64
	in_word := false
	for c in text {
		if c >= 'a' && c <= 'z' {
			if !in_word {
				words += 1
				hash = 0xcbf29ce484222325
				in_word = true
			}
			hash = (hash ~ u64(c)) * 0x100000001b3
		} else {
			if in_word {
				hashes += hash
				in_word = false
			}
			if c == '\n' do lines += 1
		}
	}
	if in_word do hashes += hash

	// Odin dev-2026-11 refuses to index or slice this constant string; a local copy is a normal string.
	pattern := PATTERN
	found: u64
	#no_bounds_check for i in 0..=len(text) - len(pattern) {
		if text[i] == pattern[0] && string(text[i + 1:i + len(pattern)]) == pattern[1:] do found += 1
	}
	fmt.println(lines, words, hashes, found)
}
