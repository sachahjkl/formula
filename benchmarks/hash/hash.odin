// A hash table with open addressing and linear probing: 2,000,000 random keys
// go into 4,194,304 slots, then 4,000,000 lookups (the same keys, then as
// many new keys). The checksum is the sum of the values found and the misses.
package hash

import "core:fmt"

KEYS :: 2_000_000
SLOT_BITS :: 22
SLOTS :: 1 << SLOT_BITS

// A key of 0 marks an empty slot.
Table :: struct {
	keys:   []u64,
	values: []u64,
}

// Fibonacci hashing: the high bits of the product with 2^64 / golden ratio.
slot_of :: proc(key: u64) -> u64 {
	return (key * 0x9E3779B97F4A7C15) >> (64 - SLOT_BITS)
}

insert :: proc(t: ^Table, key, value: u64) {
	slot := slot_of(key)
	#no_bounds_check for {
		k := t.keys[slot]
		if k == 0 {
			t.keys[slot] = key
			t.values[slot] = value
			break
		}
		if k == key {
			t.values[slot] += value
			break
		}
		slot = (slot + 1) & (SLOTS - 1)
	}
}

find :: proc(t: ^Table, key: u64) -> (value: u64, found: bool) {
	slot := slot_of(key)
	#no_bounds_check for {
		k := t.keys[slot]
		if k == key {
			value = t.values[slot]
			found = true
			break
		}
		if k == 0 do break
		slot = (slot + 1) & (SLOTS - 1)
	}
	return
}

// A linear congruential generator of 64 bits (the constants of Knuth's MMIX),
// the same in the four languages.
Random :: struct {
	state: u64,
}

random_next :: proc(r: ^Random) -> u32 {
	r.state = r.state * 6364136223846793005 + 1442695040888963407
	return u32(r.state >> 32)
}

key_next :: proc(r: ^Random) -> u64 {
	high := u64(random_next(r))
	low := u64(random_next(r))
	return (high << 32 | low) | 1
}

main :: proc() {
	t := Table{make([]u64, SLOTS), make([]u64, SLOTS)}
	defer delete(t.keys)
	defer delete(t.values)
	r := Random{42}
	for i in 0..<KEYS do insert(&t, key_next(&r), u64(i + 1))
	r = Random{42}
	sum: u64
	misses: u64
	for _ in 0..<2 * KEYS {
		value, found := find(&t, key_next(&r))
		if found {
			sum += value
		} else {
			misses += 1
		}
	}
	fmt.println(sum + misses)
}
