// Counts the substrings of length k of LENGTH random bases (A, C, G, T) for
// each k of SIZES, in hash tables with string keys: FNV-1a over the bytes of
// the key, open addressing with linear probing, a key compared byte by byte.
// The result is the sum over k of the counts of different keys, the sum of
// the greatest counts, and the counts of two fixed keys.
package knucleotide

import "core:fmt"

LENGTH :: 2_000_000

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
Random :: struct {
	state: u64,
}

random_next :: proc(r: ^Random) -> u32 {
	r.state = r.state * 6364136223846793005 + 1442695040888963407
	return u32(r.state >> 32)
}

// An entry names its key by its start in the bases; a count of 0 marks an
// empty slot.
Entry :: struct {
	start: u32,
	count: u32,
}

Table :: struct {
	entries: []Entry,
	mask:    u64,
	k:       int,
	bases:   string,
}

hash_of :: proc(key: string) -> u64 {
	hash: u64 = 0xcbf29ce484222325
	for i in 0..<len(key) do hash = (hash ~ u64(key[i])) * 0x100000001b3
	return hash
}

slot_of :: proc(t: ^Table, key: string) -> ^Entry {
	slot := hash_of(key) & t.mask
	#no_bounds_check for {
		e := &t.entries[slot]
		if e.count == 0 || t.bases[e.start:int(e.start) + t.k] == key do return e
		slot = (slot + 1) & t.mask
	}
}

main :: proc() {
	codes := "ACGT"
	bases := make([]u8, LENGTH)
	defer delete(bases)
	r := Random{42}
	for &b in bases do b = codes[random_next(&r) >> 30]

	unique, greatest, found12, found18: u64
	for k in ([?]int{1, 2, 3, 4, 6, 12, 18}) {
		// At least twice the slots of the keys that can exist.
		keys: u64 = k < 11 ? 1 << uint(2 * k) : LENGTH
		slots: u64 = 1
		for slots < 2 * keys do slots <<= 1
		t := Table{make([]Entry, slots), slots - 1, k, string(bases)}
		defer delete(t.entries)
		table_greatest: u64
		#no_bounds_check for start in 0..=LENGTH - k {
			e := slot_of(&t, t.bases[start:start + k])
			if e.count == 0 {
				e.start = u32(start)
				unique += 1
			}
			e.count += 1
			table_greatest = max(table_greatest, u64(e.count))
		}
		greatest += table_greatest
		if k == 12 do found12 = u64(slot_of(&t, "CGGGGCGCTCCT").count)
		if k == 18 do found18 = u64(slot_of(&t, "GCGGGGCGCTCCTCTCTA").count)
	}
	fmt.println(unique, greatest, found12, found18)
}
